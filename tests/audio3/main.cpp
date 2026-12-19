// LUMEN audio3 tests: fully synthetic signals (kick/hat/chord songs built
// sample-by-sample with known beat/downbeat/phrase ground truth).
// Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio3/*.cpp
//       tests/audio3/main.cpp -o /tmp/audio3_tests
#include "lumen/audio3/audio3.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace lumen::audio3;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static const int SR = 44100;
static std::uint32_t g_rng = 4242;
static double noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 8388608.0 - 1.0;
}
static void addKick(std::vector<float>& s, double t, double amp, double freq = 55.0) {
    const std::size_t a = std::size_t(t * SR);
    for (std::size_t i = a; i < std::min(s.size(), a + std::size_t(0.25 * SR)); ++i) {
        const double dt = double(i - a) / SR;
        s[i] += float(amp * std::sin(2 * PI * freq * dt) * std::exp(-dt * 22.0));
    }
}
static void addHat(std::vector<float>& s, double t, double amp) {
    const std::size_t a = std::size_t(t * SR);
    double prev = 0;
    for (std::size_t i = a; i < std::min(s.size(), a + std::size_t(0.06 * SR)); ++i) {
        const double dt = double(i - a) / SR;
        const double n = noise();
        s[i] += float(amp * (n - prev) * std::exp(-dt * 120.0));  // crude highpass
        prev = n;
    }
}
static void addTone(std::vector<float>& s, double t, double dur, double freq, double amp) {
    const std::size_t a = std::size_t(t * SR);
    const std::size_t b = std::min(s.size(), std::size_t((t + dur) * SR));
    for (std::size_t i = a; i < b; ++i) {
        const double dt = double(i - a) / SR;
        const double env = std::min(1.0, dt / 0.02) * std::min(1.0, double(b - i) / (0.05 * SR));
        s[i] += float(amp * env * (std::sin(2 * PI * freq * dt) +
                                   0.4 * std::sin(2 * PI * 2 * freq * dt)));
    }
}
struct Song {
    std::vector<float> pcm;
    std::vector<double> beats, downbeats;
    double bpm = 120;
    int beatsPerBar = 4;
    double firstBeat = 0.5;
};
// sections: {bars, level 0..1} — level scales kick/hat/bass/chord density.
static Song makeSong(double bpm, int beatsPerBar,
                     std::vector<std::pair<int, double>> sections, bool accentDownbeat = true) {
    Song song;
    song.bpm = bpm;
    song.beatsPerBar = beatsPerBar;
    const double beatSec = 60.0 / bpm;
    int totalBars = 0;
    for (auto& sec : sections) totalBars += sec.first;
    const double dur = song.firstBeat + totalBars * beatsPerBar * beatSec + 0.5;
    song.pcm.assign(std::size_t(dur * SR), 0.0f);
    int bar = 0;
    for (auto& sec : sections) {
        for (int b = 0; b < sec.first; ++b, ++bar) {
            const double level = sec.second;
            // Chord root changes per bar (harmonic movement for accents).
            static const double roots[4] = {110.0, 87.31, 130.81, 98.0};
            const double root = roots[bar % 4];
            for (int beat = 0; beat < beatsPerBar; ++beat) {
                const double t = song.firstBeat + (bar * beatsPerBar + beat) * beatSec;
                song.beats.push_back(t);
                const bool down = beat == 0;
                if (down) song.downbeats.push_back(t);
                const double kickAmp = (0.25 + 0.75 * level) * (down && accentDownbeat ? 1.0 : 0.62);
                addKick(song.pcm, t, kickAmp, down ? 50.0 : 68.0);
                if (level > 0.25) addHat(song.pcm, t + beatSec / 2, 0.10 + 0.25 * level);
                if (level > 0.55 && beat % 2 == 1) addHat(song.pcm, t, 0.18);  // snare-ish
                addTone(song.pcm, t, beatSec * 0.95, root, 0.05 + 0.16 * level);
                if (down) addTone(song.pcm, t, beatSec * beatsPerBar * 0.98, root * 2, 0.03 + 0.10 * level);
            }
        }
    }
    for (float& v : song.pcm) v = std::clamp(v, -0.98f, 0.98f);
    return song;
}

int main() {
    // ---- Tempo + beat grid ---------------------------------------------------
    {
        auto song = makeSong(120, 4, {{8, 0.9}});
        auto est = estimateTempoPcm(song.pcm, SR);
        std::printf("tempo120 est=%.2f conf=%.2f (%s)\n", est.bpm, est.confidence,
                    est.provenance.c_str());
        CHECK(near(est.bpm, 120, 3), "tempo 120");
        CHECK(est.candidates.size() >= 2, "tempo candidates listed");
        auto grid = analyzeBeatGrid(song.pcm, SR);
        auto ev = evaluateBeatGrid(grid, song.beats, 0.07);
        std::printf("grid120 bpm=%.2f beats=%zu F1=%.2f err=%.1fms conf=%.2f\n", grid.bpm,
                    grid.beats.size(), ev.f1, ev.meanAbsErrorSec * 1000, grid.confidence);
        CHECK(near(grid.bpm, 120, 3), "grid bpm 120");
        CHECK(ev.f1 > 0.85, "grid F1 > 0.85 at 120");
        CHECK(grid.confidence > 0.3, "grid confidence");
        std::printf("grid first=%.2f last=%.2f ibiStd=%.1fms strengths first=%.2f last=%.2f\n",
                    grid.beats.front().timeSec, grid.beats.back().timeSec,
                    grid.ibiStdSec()*1000, grid.beats.front().strength, grid.beats.back().strength);
        CHECK(grid.ibiStdSec() < 0.03, "grid IBI stable");
        // Queries.
        CHECK(grid.phaseAt(grid.beats[4].timeSec) < 0.05, "phase 0 on beat");
        CHECK(near(grid.phaseAt(grid.beats[4].timeSec + 0.25), 0.5, 0.08), "phase .5 mid-beat");
        CHECK(grid.nextBeatTime(grid.beats[4].timeSec).has_value(), "next beat exists");
        CHECK(near(*grid.nextBeatTime(grid.beats[4].timeSec), grid.beats[5].timeSec, 0.01),
              "next beat correct");
        CHECK(near(grid.snap(grid.beats[4].timeSec + 0.05), grid.beats[4].timeSec, 0.001),
              "snap to beat");
        CHECK(near(grid.snap(grid.beats[4].timeSec + 0.2, 0.05),
                   grid.beats[4].timeSec + 0.2, 0.001), "snap respects max distance");
        auto subs = grid.subdivisions(4, grid.beats[0].timeSec, grid.beats[4].timeSec);
        CHECK(subs.size() >= 16 && subs.size() <= 17, "16th subdivisions");
        auto trip = grid.subdivisions(3, grid.beats[0].timeSec, grid.beats[3].timeSec);
        CHECK(trip.size() >= 9, "triplet subdivisions");
        CHECK(explainBeatGrid(grid).find("120") != std::string::npos ||
              explainBeatGrid(grid).find("BPM") != std::string::npos, "explain grid");
        // CSV round-trip + JSON.
        BeatGrid back;
        std::string err;
        CHECK(beatGridFromCsv(beatGridToCsv(grid), back, &err), "grid CSV parse");
        CHECK(back.beats.size() == grid.beats.size() && near(back.bpm, grid.bpm, 1.0),
              "grid CSV round-trip");
        CHECK(beatGridToJson(grid).find("\"beats\"") != std::string::npos, "grid JSON");
        CHECK(!beatGridFromCsv("timeSec\nabc\n", back, &err) && !err.empty(), "grid CSV error");
    }
    for (double bpm : {90.0, 128.0}) {
        auto song = makeSong(bpm, 4, {{8, 0.9}});
        auto grid = analyzeBeatGrid(song.pcm, SR);
        auto ev = evaluateBeatGrid(grid, song.beats, 0.07);
        std::printf("grid%.0f bpm=%.2f F1=%.2f\n", bpm, grid.bpm, ev.f1);
        CHECK(near(grid.bpm, bpm, 4), "grid bpm other tempos");
        CHECK(ev.f1 > 0.8, "grid F1 other tempos");
    }
    {
        std::vector<float> silence(SR * 8, 0.0f);
        auto grid = analyzeBeatGrid(silence, SR);
        CHECK(grid.beats.empty() && grid.bpm == 0, "silence -> empty grid");
        CHECK(estimateTempoPcm(silence, SR).bpm == 0, "silence -> no tempo");
        std::vector<float> tiny(SR / 2, 0.1f);
        CHECK(analyzeBeatGrid(tiny, SR).beats.empty(), "too short -> empty grid");
        // Known-BPM mode.
        auto song = makeSong(120, 4, {{4, 0.9}});
        BeatGridOptions opt;
        opt.knownBpm = 120;
        auto g2 = analyzeBeatGrid(song.pcm, SR, opt);
        CHECK(evaluateBeatGrid(g2, song.beats, 0.07).f1 > 0.85, "known-BPM grid");
        // Evaluation metrics sanity.
        BeatGrid perfect;
        for (double t : song.beats) { Beat b; b.timeSec = t; perfect.beats.push_back(b); }
        auto evp = evaluateBeatGrid(perfect, song.beats, 0.07);
        CHECK(near(evp.f1, 1.0, 1e-9) && evp.meanAbsErrorSec < 1e-9, "perfect evaluation");
    }
    // ---- Editor / tap ----------------------------------------------------------
    {
        auto song = makeSong(120, 4, {{4, 0.9}});
        GridEditor ed(analyzeBeatGrid(song.pcm, SR));
        const std::size_t n0 = ed.grid().beats.size();
        const double t0 = ed.grid().beats[2].timeSec;
        CHECK(ed.nudgeBeat(2, 0.03) && near(ed.grid().beats[2].timeSec, t0 + 0.03, 1e-6),
              "nudge beat");
        CHECK(ed.undo() && near(ed.grid().beats[2].timeSec, t0, 1e-6), "undo nudge");
        CHECK(ed.redo() && near(ed.grid().beats[2].timeSec, t0 + 0.03, 1e-6), "redo nudge");
        CHECK(ed.undo(), "undo again");
        CHECK(ed.insertBeat(ed.grid().beats[2].timeSec + 0.25), "insert beat");
        CHECK(ed.grid().beats.size() == n0 + 1, "insert count");
        CHECK(!ed.insertBeat(ed.grid().beats[2].timeSec + 0.01), "insert too close rejected");
        CHECK(ed.deleteBeat(3) && ed.grid().beats.size() == n0, "delete beat");
        CHECK(!ed.deleteBeat(9999), "delete out of range");
        ed.shiftAll(0.1);
        CHECK(near(ed.grid().beats[2].timeSec, t0 + 0.1, 1e-6), "shift all");
        CHECK(ed.setTempo(60.0, 0) && near(ed.grid().bpm, 60, 2), "set tempo anchored");
        TapTempo tap;
        double bpm = 0;
        for (int i = 0; i < 8; ++i) bpm = tap.tap(1.0 + i * 0.5);
        CHECK(near(bpm, 120, 1) && tap.confidence() > 0.9, "tap tempo 120");
        tap.tap(20.0);  // long gap restarts
        CHECK(tap.tapCount() == 1, "tap restart after gap");
    }
    // ---- Downbeat ----------------------------------------------------------------
    {
        auto song = makeSong(120, 4, {{12, 0.9}});
        auto grid = analyzeBeatGrid(song.pcm, SR);
        auto accents = extractBeatAccents(song.pcm, SR, grid);
        for (int pos = 0; pos < 4; ++pos) {
            double lo=0,to=0,ch=0; int n=0;
            for (std::size_t i=0;i<accents.size();++i) if (int(i)%4==pos){lo+=accents[i].low;to+=accents[i].total;ch+=accents[i].spectralChange;++n;}
            std::printf("accent pos%d low=%.3f total=%.3f change=%.3f (firstBeat=%.2f)\n",pos,lo/n,to/n,ch/n,grid.beats[0].timeSec);
        }
        auto est = estimateDownbeatPcm(song.pcm, SR, grid);
        std::printf("downbeat4/4 meter=%s phase=%d conf=%.2f (%s)\n", est.meter.name().c_str(),
                    est.phase, est.confidence, est.provenance.c_str());
        CHECK(est.meter.beatsPerBar == 4, "meter 4/4 detected");
        applyDownbeat(grid, est.phase, est.meter.beatsPerBar);
        int matched = 0, downs = 0;
        for (auto& b : grid.beats) {
            if (!b.downbeat) continue;
            ++downs;
            for (double d : song.downbeats) if (std::abs(b.timeSec - d) < 0.09) ++matched;
        }
        std::printf("downbeats matched %d/%d\n", matched, downs);
        CHECK(downs > 0 && double(matched) / downs > 0.75, "downbeats align with truth");
        auto bars = barsFromGrid(grid, 4);
        CHECK(bars.size() >= 10, "bars built");
        auto pos = barPositionAt(grid, 4, grid.beats[9].timeSec + 0.05);
        CHECK(pos.bar >= 0 && pos.beatInBar >= 0, "bar position");
        const int phaseBefore = est.phase;
        rotateDownbeatPhase(grid, 4, 1);
        int newPhase = -1;
        for (std::size_t i = 0; i < grid.beats.size(); ++i)
            if (grid.beats[i].downbeat) { newPhase = int(i) % 4; break; }
        CHECK(newPhase == (phaseBefore + 1) % 4, "rotate phase");
        CHECK(!explainDownbeat(est).empty(), "explain downbeat");
    }
    {
        auto song = makeSong(120, 3, {{12, 0.9}});
        auto grid = analyzeBeatGrid(song.pcm, SR);
        DownbeatOptions opt;
        opt.knownBeatsPerBar = 3;
        auto est = estimateDownbeatPcm(song.pcm, SR, grid, opt);
        applyDownbeat(grid, est.phase, 3);
        int matched = 0, downs = 0;
        for (auto& b : grid.beats) {
            if (!b.downbeat) continue;
            ++downs;
            for (double d : song.downbeats) if (std::abs(b.timeSec - d) < 0.09) ++matched;
        }
        std::printf("downbeat3/4 phase=%d matched %d/%d\n", est.phase, matched, downs);
        CHECK(downs > 0 && double(matched) / downs > 0.7, "3/4 downbeats align");
    }
    // ---- Energy curve --------------------------------------------------------------
    {
        // Quiet 6 s -> loud 6 s step, plus a ramp song for build detection.
        std::vector<float> step(SR * 12, 0.0f);
        for (std::size_t i = 0; i < step.size(); ++i) {
            const double t = double(i) / SR;
            const double amp = t < 6.0 ? 0.03 : 0.7;
            step[i] = float(amp * std::sin(2 * PI * 110 * t) +
                            amp * 0.5 * std::sin(2 * PI * 440 * t));
        }
        auto curve = extractEnergyCurve(step, SR);
        CHECK(!curve.points.empty(), "energy points");
        CHECK(curve.normAt(3.0) < 0.3 && curve.normAt(9.0) > 0.8, "energy step norm");
        CHECK(curve.meanNorm(8, 11) > curve.meanNorm(1, 5), "energy mean ordering");
        CHECK(curve.resampleNorm(10).size() > 100, "energy resample");
        auto events = detectEnergyEvents(curve);
        bool hasDrop = false;
        for (auto& e : events) if (e.kind == EnergyEventKind::Drop) hasDrop = true;
        std::printf("energy events=%zu drop=%d (%s)\n", events.size(), int(hasDrop),
                    explainEnergyCurve(curve).c_str());
        CHECK(hasDrop, "drop event detected");
        CHECK(levelAt(curve, 9.0) == EnergyLevel::Peak || levelAt(curve, 9.0) == EnergyLevel::High,
              "level high");
        EnergyCurve back;
        std::string err;
        CHECK(energyCurveFromCsv(energyCurveToCsv(curve), back, &err), "energy CSV parse");
        CHECK(back.points.size() == curve.points.size() &&
              near(back.normAt(9.0), curve.normAt(9.0), 0.02), "energy CSV round-trip");
        CHECK(energyCurveToJson(curve).find("\"norm\"") != std::string::npos, "energy JSON");
        auto cmp = compareEnergyCurves(curve, curve);
        CHECK(near(cmp.correlation, 1.0, 0.01) && cmp.meanAbsDiff < 0.01, "curve self-compare");
        // Ramp -> build.
        std::vector<float> ramp(SR * 14, 0.0f);
        for (std::size_t i = 0; i < ramp.size(); ++i) {
            const double t = double(i) / SR;
            const double amp = 0.02 + 0.65 * std::clamp(t / 12.0, 0.0, 1.0);
            ramp[i] = float(amp * std::sin(2 * PI * 130 * t));
        }
        auto rc = extractEnergyCurve(ramp, SR);
        bool hasBuild = false;
        for (auto& e : detectEnergyEvents(rc)) if (e.kind == EnergyEventKind::Build) hasBuild = true;
        CHECK(hasBuild, "build event detected");
        CHECK(rc.slopeAt(6.0) > 0, "positive slope on ramp");
        // Per-beat aggregation.
        auto song = makeSong(120, 4, {{4, 0.9}});
        auto grid = analyzeBeatGrid(song.pcm, SR);
        auto perBeat = extractEnergyCurve(song.pcm, SR).perBeat(grid);
        CHECK(perBeat.size() == grid.beats.size(), "per-beat energy size");
    }
    // ---- Phrase + full structure ------------------------------------------------------
    {
        // intro 4 (low) | build 4 (rising via two levels) | drop 8 (high) |
        // breakdown 4 (low) | drop 8 (high)  = 28 bars @120 = 56 s
        auto song = makeSong(120, 4, {{4, 0.15}, {2, 0.4}, {2, 0.65}, {8, 0.95},
                                      {4, 0.2}, {8, 0.95}});
        const auto t0 = std::chrono::steady_clock::now();
        auto ms = analyzeMusicalStructure(song.pcm, SR);
        const double secs = std::chrono::duration<double>(
                                std::chrono::steady_clock::now() - t0).count();
        std::printf("structure: %.2fs analysis, %s\n  phrases: %s\n", secs,
                    ms.provenance.c_str(), explainPhrases(ms.phrases).c_str());
        CHECK(near(ms.grid.bpm, 120, 3), "structure bpm");
        CHECK(ms.downbeat.meter.beatsPerBar == 4, "structure meter");
        CHECK(ms.barFeatures.size() >= 24, "structure bars");
        CHECK(ms.phrases.size() >= 3 && ms.phrases.size() <= 8, "phrase count sane");
        bool tiles = !ms.phrases.empty() && ms.phrases.front().startBar == 0 &&
                     ms.phrases.back().endBar == int(ms.barFeatures.size());
        for (std::size_t i = 1; i < ms.phrases.size(); ++i)
            tiles = tiles && ms.phrases[i].startBar == ms.phrases[i - 1].endBar;
        CHECK(tiles, "phrases tile all bars");
        bool hasHigh = false, hasLow = false;
        for (auto& p : ms.phrases) {
            if (p.label == PhraseLabel::Drop || p.label == PhraseLabel::Chorus) hasHigh = true;
            if (p.label == PhraseLabel::Intro || p.label == PhraseLabel::Breakdown ||
                p.label == PhraseLabel::Bridge) hasLow = true;
            CHECK(!p.provenance.empty(), "phrase provenance");
        }
        CHECK(hasHigh && hasLow, "phrase labels include high and low sections");
        // A boundary should land near the drop start (bar 8) within 2 bars.
        bool nearDrop = false;
        for (auto& p : ms.phrases) if (std::abs(p.startBar - 8) <= 2) nearDrop = true;
        CHECK(nearDrop, "phrase boundary near drop (bar 8)");
        auto pos = phrasePositionAt(ms.phrases, ms.barFeatures, ms.phrases[0].startSec + 0.1);
        CHECK(pos.phrase == 0 && pos.barsRemaining >= 1 && pos.nextBoundarySec > 0,
              "phrase countdown");
        auto cues = suggestPhraseCues(ms.phrases);
        CHECK(cues.size() == ms.phrases.size() && !cues[0].kind.empty(), "phrase cues");
        CHECK(phrasesToJson(ms.phrases).find("\"phrases\"") != std::string::npos, "phrase JSON");
        CHECK(secs < 20.0, "structure analysis perf (loose VM bound)");
    }
    // ---- Streaming tracker ---------------------------------------------------------------
    {
        auto song = makeSong(120, 4, {{8, 0.9}});  // ~16.5 s
        StreamingBeatTracker tracker(StreamingOptions{SR, 60, 200, 4.0});
        std::vector<BeatEvent> events;
        for (std::size_t i = 0; i < song.pcm.size(); i += 1024) {
            const std::size_t n = std::min<std::size_t>(1024, song.pcm.size() - i);
            tracker.pushSamples(std::span<const float>(song.pcm.data() + i, n));
            auto ev = tracker.pollBeatEvents();
            events.insert(events.end(), ev.begin(), ev.end());
        }
        std::printf("streaming bpm=%.2f conf=%.2f events=%zu onsets=%llu\n", tracker.bpm(),
                    tracker.confidence(), events.size(),
                    (unsigned long long)tracker.onsetCount());
        CHECK(near(tracker.bpm(), 120, 5), "streaming bpm lock");
        CHECK(events.size() >= 12, "streaming beat events");
        CHECK(tracker.nextBeatInSec(tracker.elapsedSec()) > 0, "streaming next beat");
        tracker.setKnownBpm(128);
        CHECK(near(tracker.bpm(), 128, 0.01), "streaming known bpm override");
        tracker.reset();
        CHECK(tracker.bpm() == 0 && tracker.beatCount() == 0, "streaming reset");
    }
    // ---- Live input: negotiation / mock / memory / unsupported ------------------------------
    {
        DeviceDescriptor dev{"dev", "Test", SourceKind::Mock, 2, {44100, 48000}, true, true};
        auto nf = negotiateFormat(dev, FormatRequest{48000, 2, 512, 4096});
        CHECK(nf.exact && nf.format.sampleRate == 48000, "negotiate exact");
        auto nf2 = negotiateFormat(dev, FormatRequest{96000, 8, 300, 4096});
        CHECK(!nf2.exact && nf2.format.sampleRate == 48000 && nf2.format.channels == 2 &&
              nf2.format.blockFrames == 512 && nf2.needsResample, "negotiate clamped");
        auto wasapi = createLiveSource(SourceKind::Wasapi);
        CHECK(wasapi->kind() == SourceKind::Unsupported && wasapi->devices().empty() &&
              !wasapi->open("", AudioFormat{}), "WASAPI honest unsupported");
        CHECK(wasapi->lastError().find("WASAPI") != std::string::npos, "unsupported reason");

        MockSource mock(MockSourceConfig{MockSignal::ClickTrack, 120, 4, 440, 0.6, 7, 0, 0});
        CHECK(mock.devices().size() == 2, "mock devices");
        CHECK(!mock.open("nope", AudioFormat{44100, 2, 512}), "mock bad device rejected");
        CHECK(mock.open("mock-0", AudioFormat{44100, 2, 512}), "mock open");
        std::uint64_t frames = 0;
        double lastTs = -1;
        mock.setCallback([&](std::span<const float> s, std::uint64_t first, double ts) {
            frames += s.size() / 2;
            CHECK(first + s.size() / 2 > first, "callback frame index");
            lastTs = ts;
        });
        CHECK(mock.pump(44100) == 44100 && frames == 44100, "mock pump 1s");
        CHECK(mock.stats().peak > 0.1, "mock click peak");
        CHECK(lastTs >= 0, "mock timestamp");

        // Xrun injection.
        MockSource drop(MockSourceConfig{MockSignal::Sine, 120, 4, 440, 0.5, 7, 0.5, 0});
        drop.open("", AudioFormat{44100, 1, 512});
        drop.setCallback([](std::span<const float>, std::uint64_t, double) {});
        for (int i = 0; i < 60; ++i) drop.pump(512);
        CHECK(drop.stats().xruns >= 1 && drop.stats().droppedFrames >= 512, "xrun injection");

        // Memory source loop/seek/rate.
        std::vector<float> buf(4410, 0.25f);
        MemorySource mem(buf, 1, 44100, true);
        CHECK(!mem.open("", AudioFormat{48000, 1, 512}), "memory rate mismatch rejected");
        CHECK(mem.open("", AudioFormat{44100, 2, 512}), "memory open");
        std::size_t got = 0;
        mem.setCallback([&](std::span<const float> s, std::uint64_t, double) { got += s.size() / 2; });
        CHECK(mem.pump(10000) == 10000 && got == 10000, "memory loop pump");
        CHECK(mem.seekFrame(100) && mem.positionFrame() == 100, "memory seek");
        CHECK(!mem.seekFrame(999999), "memory seek out of range");
    }
    // ---- Live: channel map / ring / clock / chain --------------------------------------------
    {
        std::vector<float> stereo = {1, 0, 0, 1, 0.5f, 0.5f};
        std::vector<float> out;
        ChannelMap::downmixMono(2).apply(stereo, out);
        CHECK(out.size() == 3 && near(out[0], 0.5, 1e-6) && near(out[2], 0.5, 1e-6), "downmix");
        ChannelMap::select(2, 1).apply(stereo, out);
        CHECK(near(out[0], 0, 1e-6) && near(out[1], 1, 1e-6), "select channel");
        ChannelMap::swapStereo().apply(stereo, out);
        CHECK(near(out[0], 0, 1e-6) && near(out[1], 1, 1e-6), "swap stereo");
        ChannelMap::stereo(1).apply(std::vector<float>{0.3f, -0.2f}, out);
        CHECK(out.size() == 4 && near(out[0], 0.3, 1e-6) && near(out[1], 0.3, 1e-6),
              "mono to stereo");

        FrameRing ring(1024, 1);
        std::vector<float> in(2000, 0.5f), buf(2000);
        CHECK(ring.push(in) == 1024 && ring.droppedFrames() == 976, "ring overflow drops");
        CHECK(ring.availableFrames() == 1024, "ring available");
        CHECK(ring.pop(std::span<float>(buf.data(), 512)) == 512, "ring pop");
        CHECK(ring.push(std::span<const float>(in.data(), 512)) == 512, "ring wrap push");
        CHECK(ring.pop(std::span<float>(buf.data(), 1024)) == 1024, "ring drain");

        ClockSync clock;
        // Device clock 100 ppm fast: wall = stream * 1.0001 + 5.
        for (int i = 0; i <= 10; ++i) {
            const std::uint64_t frame = std::uint64_t(i * 48000);
            clock.addObservation(frame, 5.0 + i * 1.0001, 48000);
        }
        CHECK(clock.locked() && near(clock.driftPpm(), 100, 5), "clock drift ppm");
        CHECK(near(clock.wallTimeForFrame(48000 * 20), 5.0 + 20 * 1.0001, 0.001),
              "clock prediction");

        InputChainConfig cc;
        cc.map = ChannelMap::downmixMono(2);
        cc.gainDb = 6.0;
        cc.gateThresholdDb = -70;
        InputChain chain(cc);
        std::vector<float> loud(1024, 0.9f), processed;
        chain.process(loud, processed);  // DC: blocked after settle
        for (int i = 0; i < 20; ++i) chain.process(loud, processed);
        CHECK(chain.clippedSamples() > 0, "clip counting pre-limiter");
        double pk = 0;
        for (float v : processed) pk = std::max(pk, double(std::abs(v)));
        CHECK(pk <= 0.99, "limiter ceiling");
        CHECK(chain.peakHoldDbfs() > -20, "peak hold meter");
        InputChainConfig gc;
        gc.map = ChannelMap::downmixMono(1);
        gc.gateThresholdDb = -40;
        InputChain gate(gc);
        std::vector<float> quiet(512, 0.0001f), gated;
        gate.process(quiet, gated);
        CHECK(!gate.gateOpen(), "gate closed on quiet");
    }
    // ---- Live: manager failover + session ------------------------------------------------------
    {
        SourceManager mgr;
        auto primary = std::make_unique<MockSource>(
            MockSourceConfig{MockSignal::ClickTrack, 120, 4, 440, 0.6, 7, 0, 2.0});
        auto fallback = createLiveSource(SourceKind::Null);
        CHECK(mgr.attach(std::move(primary), std::move(fallback), "",
                         AudioFormat{44100, 2, 512}), "manager attach");
        std::uint64_t frames = 0;
        mgr.setCallback([&](std::span<const float> s, std::uint64_t, double) {
            frames += s.size() / 2;
        });
        for (int i = 0; i < 40; ++i) mgr.pump(4096);  // ~3.7 s: crosses fail point
        std::printf("manager health=%s failovers=%d frames=%llu log=%zu\n",
                    toString(mgr.health()), mgr.failoverCount(),
                    (unsigned long long)frames, mgr.eventLog().size());
        CHECK(mgr.failoverCount() == 1 && mgr.health() == SourceHealth::FailedOver,
              "failover on device loss");
        CHECK(frames > 44100 * 3, "delivery continues after failover");
    }
    {
        LiveBeatSession session(4);
        auto primary = std::make_unique<MockSource>(
            MockSourceConfig{MockSignal::ClickTrack, 120, 4, 440, 0.7, 7, 0, 0});
        auto fallback = createLiveSource(SourceKind::Null);
        CHECK(session.attach(std::move(primary), std::move(fallback), "",
                             AudioFormat{44100, 2, 512}), "session attach");
        for (int i = 0; i < 160; ++i) session.pump(4096);  // ~14.9 s
        auto snap = session.snapshot();
        auto events = session.pollBeatEvents();
        std::printf("session bpm=%.2f conf=%.2f beats=%llu events=%zu energy=%.2f "
                    "beatInBar=%d next=%.2f health=%s\n",
                    snap.bpm, snap.bpmConfidence, (unsigned long long)snap.beatCount,
                    events.size(), snap.energyNorm, snap.beatInBar, snap.nextBeatInSec,
                    toString(snap.health));
        CHECK(near(snap.bpm, 120, 6), "live session bpm");
        CHECK(snap.beatCount >= 10, "live session beats");
        CHECK(snap.beatInBar >= 0 && snap.beatInBar < 4, "live beat in bar");
        CHECK(snap.energyNorm > 0.05, "live energy");
        session.tap(100.0); session.tap(100.5); session.tap(101.0);
        CHECK(near(session.snapshot().bpm, 120, 2), "tap override keeps 120");
        session.stop();
        CHECK(session.snapshot().health == SourceHealth::Stopped, "session stop");
    }

    std::printf("audio3 tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
