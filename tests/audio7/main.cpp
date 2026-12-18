// LUMEN audio7 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio7/*.cpp
//       tests/audio7/main.cpp -o /tmp/audio7_tests
#include "lumen/audio7/audio7.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace lumen::audio7;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 4242;
static double noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 8388608.0 - 1.0;
}
static std::vector<float> tone(int sr, double hz, double dur, double amp = 0.6) {
    std::vector<float> x(std::size_t(dur * sr));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = float(amp * std::sin(2 * PI * hz * double(i) / sr));
    return x;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int sr = 44100;

    // ---- pitch helpers / YIN -------------------------------------------------
    {
        CHECK(near(hzToMidi(440.0), 69.0, 1e-9), "A440 = MIDI 69");
        CHECK(near(midiToHz(69.0), 440.0, 1e-6), "MIDI 69 = 440 Hz");
        CHECK(near(centsBetween(880.0, 440.0), 1200.0, 1e-6), "octave = 1200 cents");
        CHECK(hzToMidi(0) == -1 && centsBetween(0, 440) == 0, "invalid pitch helpers");

        for (double hz : {110.0, 220.0, 440.0, 659.25}) {
            auto x = tone(sr, hz, 0.2);
            auto est = estimatePitchYin(x, sr);
            CHECK(est.voiced, "YIN voiced on sine");
            CHECK(near(est.hz, hz, hz * 0.01), "YIN frequency within 1%");
            CHECK(est.confidence01 > 0.8, "YIN confidence high on sine");
        }
        std::vector<float> silence(sr / 2, 0.0f);
        CHECK(!estimatePitchYin(silence, sr).voiced, "YIN silence unvoiced");
        std::vector<float> nz(sr / 2);
        for (auto& s : nz) s = float(0.5 * noise());
        CHECK(!estimatePitchYin(nz, sr).voiced, "YIN noise unvoiced");
        CHECK(!estimatePitchYin({}, sr).voiced, "YIN empty unvoiced");
        CHECK(!estimatePitchYin(tone(sr, 440, 0.1), 0).voiced, "YIN bad sr unvoiced");
    }
    // ---- pitch track / notes / tuning / vibrato / glide ----------------------
    {
        std::vector<float> mel(std::size_t(1.5 * sr), 0.0f);
        auto add = [&](double hz, double start, double dur) {
            for (std::size_t i = std::size_t(start * sr);
                 i < std::min(mel.size(), std::size_t((start + dur) * sr)); ++i)
                mel[i] += float(0.6 * std::sin(2 * PI * hz * double(i) / sr));
        };
        add(261.63, 0.05, 0.4); add(329.63, 0.55, 0.4); add(392.0, 1.05, 0.4);
        auto frames = smoothPitchTrack(trackPitch(mel, sr));
        auto sum = summarizePitch(frames);
        CHECK(sum.voicedFraction01 > 0.6, "melody mostly voiced");
        CHECK(sum.notes.size() >= 3, "melody segmented into >=3 notes");
        bool hasC = false, hasE = false, hasG = false;
        for (auto& n : sum.notes) {
            if (n.midi == 60) hasC = true;
            if (n.midi == 64) hasE = true;
            if (n.midi == 67) hasG = true;
        }
        CHECK(hasC && hasE && hasG, "melody notes C4 E4 G4");
        CHECK(std::abs(sum.tuningCents) < 15, "in-tune melody tuning ~0");

        auto sharp = tone(sr, 440.0 * std::pow(2.0, 30.0 / 1200.0), 0.8);
        auto sharpSum = summarizePitch(smoothPitchTrack(trackPitch(sharp, sr)));
        CHECK(near(sharpSum.tuningCents, 30.0, 12.0), "tuning offset +30 cents");

        // Vibrato: 440 Hz, 5 Hz rate, +-50 cents.
        std::vector<float> vib(std::size_t(2.0 * sr));
        double phase = 0;
        for (std::size_t i = 0; i < vib.size(); ++i) {
            const double t = double(i) / sr;
            const double hz = 440.0 * std::pow(2.0, 50.0 * std::sin(2 * PI * 5 * t) / 1200.0);
            phase += 2 * PI * hz / sr;
            vib[i] = float(0.6 * std::sin(phase));
        }
        auto vibSum = summarizePitch(smoothPitchTrack(trackPitch(vib, sr)));
        CHECK(vibSum.vibrato.present, "vibrato detected");
        CHECK(near(vibSum.vibrato.rateHz, 5.0, 1.2), "vibrato rate ~5 Hz");
        CHECK(vibSum.vibrato.extentCents > 20 && vibSum.vibrato.extentCents < 90,
              "vibrato extent plausible");
        auto steadySum = summarizePitch(smoothPitchTrack(trackPitch(tone(sr, 440, 1.5), sr)));
        CHECK(!steadySum.vibrato.present, "steady tone no vibrato");

        // Glide 220 -> 440 over 1 s.
        std::vector<float> glide(std::size_t(1.2 * sr));
        phase = 0;
        for (std::size_t i = 0; i < glide.size(); ++i) {
            const double t = double(i) / sr;
            const double hz = 220.0 * std::pow(2.0, std::min(1.0, t));
            phase += 2 * PI * hz / sr;
            glide[i] = float(0.6 * std::sin(phase));
        }
        auto glideSum = summarizePitch(smoothPitchTrack(trackPitch(glide, sr)));
        CHECK(glideSum.glides.glideCount >= 1, "glide counted");
        CHECK(glideSum.glides.maxSlopeCentsPerSec > 600, "glide slope large");
        CHECK(!explainPitch(sum).empty(), "explain pitch");
        CHECK(summarizePitch({}).voicedFraction01 == 0, "empty pitch summary");
    }
    // ---- drum onsets / groove -------------------------------------------------
    {
        std::vector<float> drums(std::size_t(2.0 * sr), 0.0f);
        auto kick = [&](double start) {
            for (std::size_t i = 0; i < std::size_t(0.15 * sr); ++i) {
                const double t = double(i) / sr;
                drums[std::size_t(start * sr) + i] +=
                    float(0.9 * std::exp(-t * 30) * std::sin(2 * PI * 55 * t));
            }
        };
        auto hat = [&](double start) {
            float prev = 0;
            for (std::size_t i = 0; i < std::size_t(0.05 * sr); ++i) {
                const double t = double(i) / sr;
                const float n = float(noise());
                drums[std::size_t(start * sr) + i] +=
                    float(0.5 * std::exp(-t * 120) * (n - prev));
                prev = n;
            }
        };
        kick(0.0); hat(0.25); kick(0.5); hat(0.75); kick(1.0); hat(1.25); kick(1.5);
        auto onsets = detectDrumOnsets(drums, sr);
        CHECK(onsets.size() >= 5, "drum onsets found");
        int kicks = 0, hats = 0;
        for (auto& o : onsets) {
            if (o.cls == DrumClass::Kick) ++kicks;
            if (o.cls == DrumClass::Hat) ++hats;
            CHECK(o.strength01 > 0 && o.strength01 <= 1.0, "onset strength normalised");
        }
        CHECK(kicks >= 2, "kicks classified");
        CHECK(hats >= 1, "hats classified");
        CHECK(detectDrumOnsets(std::vector<float>(sr, 0.0f), sr).empty(),
              "silence no drum onsets");

        // Groove from constructed times: 120 bpm, swung offbeats.
        std::vector<DrumOnset> swung;
        for (int beat = 0; beat < 8; ++beat) {
            swung.push_back({beat * 0.5, 1.0, 1, 0, 0, DrumClass::Kick});
            swung.push_back({beat * 0.5 + 0.5 * (2.0 / 3.0), 0.7, 0, 0, 1, DrumClass::Hat});
        }
        auto g = analyzeGroove(swung, 120.0, 0.0);
        CHECK(g.valid, "groove valid");
        CHECK(g.swingRatio > 0.58, "triplet swing detected");
        CHECK(g.feel == "swung", "feel = swung");
        CHECK(g.stepDeviationMs.size() == 16, "16 step deviations");
        std::vector<DrumOnset> straight;
        for (int i = 0; i < 32; ++i)
            straight.push_back({i * 0.125, 1.0, 1, 0, 0, DrumClass::Kick});
        auto gs = analyzeGroove(straight, 120.0, 0.0);
        CHECK(near(gs.swingRatio, 0.5, 0.03), "straight swing ~0.5");
        CHECK(gs.syncopation01 > 0.3, "16ths syncopation counted");
        CHECK(gs.stdDeviationMs < 2, "on-grid deviation tiny");
        CHECK(!analyzeGroove({}, 120).valid && !analyzeGroove(straight, 0).valid,
              "groove invalid inputs");

        auto grid = quantizeToSteps(straight, 120.0, 0.0);
        CHECK(grid.bars == 2 && grid.occupiedSteps == 32, "step grid 2 bars full");
        CHECK(grid.drumClass[0] == int(DrumClass::Kick), "step grid class kept");

        std::vector<double> beats;
        double t = 0;
        for (int i = 0; i < 20; ++i) { beats.push_back(t); t += 0.5 - i * 0.002; }
        auto drift = analyzeTempoDrift(beats);
        CHECK(drift.valid && drift.endBpm > drift.startBpm + 3, "tempo speeding up");
        CHECK(drift.driftBpmPerMinute > 0, "positive drift per minute");
        CHECK(!analyzeTempoDrift({0, 0.5, 1.0}).valid, "drift needs >=4 beats");

        auto swungTimes = applySwing({0.0, 0.25, 0.5, 0.75}, 120.0, 0.0, 2.0 / 3.0);
        CHECK(near(swungTimes[0], 0.0, 1e-9) && near(swungTimes[2], 0.5, 1e-9),
              "swing leaves downbeats");
        CHECK(swungTimes[1] > 0.30 && swungTimes[3] > 0.80, "swing delays offbeats");
        CHECK(!explainGroove(g, swung).empty(), "explain groove");
    }
    // ---- dynamics --------------------------------------------------------------
    {
        auto x = tone(sr, 440, 1.0, 0.5);
        auto env = envelopeFollow(x, sr, 1.0, 50.0);
        CHECK(env.size() == x.size(), "envelope length");
        CHECK(env.back() > 0.4 && env.back() < 0.55, "envelope tracks amplitude");

        std::vector<float> perc(std::size_t(0.8 * sr));
        for (std::size_t i = 0; i < perc.size(); ++i) {
            const double t = double(i) / sr;
            perc[i] = float(0.9 * std::exp(-t * 12) * std::sin(2 * PI * 200 * t));
        }
        auto shape = analyzeEnvelope(perc, sr);
        CHECK(shape.valid && shape.percussive, "percussive envelope");
        CHECK(shape.attackSec < 0.05, "fast attack");
        CHECK(shape.decaySec > 0.02 && shape.decaySec < 0.6, "decay measured");
        auto sustained = analyzeEnvelope(tone(sr, 440, 1.0, 0.6), sr);
        CHECK(sustained.valid && !sustained.percussive && sustained.sustain01 > 0.7,
              "sustained envelope");
        CHECK(!analyzeEnvelope(std::vector<float>(1000, 0.0f), sr).valid,
              "silent envelope invalid");

        auto dyn = analyzeDynamics(x, sr);
        CHECK(near(dyn.peakDb, -6.02, 0.3), "peak dB of 0.5 sine");
        CHECK(dyn.crestDb > 2.5 && dyn.crestDb < 3.6, "sine crest ~3 dB");
        CHECK(dyn.silenceFraction01 == 0, "no silence in tone");
        std::vector<float> half(std::size_t(2.0 * sr), 0.0f);
        std::copy(x.begin(), x.end(), half.begin());
        auto dynHalf = analyzeDynamics(half, sr);
        CHECK(dynHalf.silenceFraction01 > 0.4, "half silence counted");
        std::vector<float> twoLevel(std::size_t(2.0 * sr));
        for (std::size_t i = 0; i < twoLevel.size(); ++i) {
            const double amp = i < twoLevel.size() / 2 ? 0.05 : 0.7;
            twoLevel[i] = float(amp * std::sin(2 * PI * 440 * double(i) / sr));
        }
        CHECK(analyzeDynamics(twoLevel, sr).dynamicRangeDb > 10,
              "dynamic range across quiet/loud halves");

        auto gate = suggestGate(dynHalf);
        CHECK(gate.thresholdDb >= -70 && gate.thresholdDb <= -20, "gate threshold bounded");
        CHECK(!gate.reason.empty(), "gate reason");
        auto comp = suggestCompressor(dyn, sustained);
        CHECK(comp.ratio >= 1.5 && comp.ratio <= 8, "comp ratio bounded");
        CHECK(comp.attackMs > 0 && comp.releaseMs >= 80, "comp times sane");
        CHECK(!comp.reason.empty(), "comp reason");

        auto duck = simulateDuckingDb({0.0, 0.5}, {1.0, 0.5}, 1.0, 6.0, 250.0, 100.0);
        CHECK(duck.size() == 101, "ducking curve length");
        CHECK(near(duck[0], -6.0, 0.01), "ducking full depth at trigger");
        CHECK(duck[25] > duck[0] && duck[25] < 0, "ducking releases");
        CHECK(near(duck[50], -3.0, 0.6), "ducking half-strength trigger");
        CHECK(simulateDuckingDb({}, {}, 0).empty(), "ducking invalid duration");

        std::vector<float> hot(std::size_t(0.5 * sr));
        for (std::size_t i = 0; i < hot.size(); ++i)
            hot[i] = float(1.4 * std::sin(2 * PI * 100 * double(i) / sr));
        auto lim = simulateLimiter(hot, sr, -1.0);
        CHECK(lim.outputPeakDb <= -0.95, "limiter ceiling respected");
        CHECK(lim.maxGainReductionDb > 2.0, "limiter gain reduction reported");
        CHECK(lim.fractionLimited01 > 0.3, "limiter fraction reported");
        auto clean = simulateLimiter(tone(sr, 440, 0.2, 0.3), sr, -1.0);
        CHECK(clean.maxGainReductionDb < 0.01, "clean signal untouched by limiter");
        CHECK(!explainDynamics(dyn, sustained).empty(), "explain dynamics");
    }
    // ---- arrangement -------------------------------------------------------------
    {
        // Quiet intro 2 s, loud body 4 s, quiet outro 2 s (loopable body).
        std::vector<float> song(std::size_t(8.0 * sr), 0.0f);
        for (std::size_t i = 0; i < song.size(); ++i) {
            const double t = double(i) / sr;
            const double amp = (t < 2.0 || t >= 6.0) ? 0.05 : 0.7;
            song[i] = float(amp * (std::sin(2 * PI * 110 * t) +
                                   0.5 * std::sin(2 * PI * 440 * t)));
        }
        auto timeline = activityTimeline(song, sr);
        CHECK(timeline.size() >= 30, "activity windows");
        CHECK(timeline[12].rmsDb > timeline[2].rmsDb + 10, "body louder than intro");
        CHECK(timeline[12].low01 + timeline[12].mid01 > 0.5, "band fractions sane");
        auto arr = analyzeArrangement(timeline);
        CHECK(arr.valid, "arrangement valid");
        CHECK(arr.introEndSec > 1.0 && arr.introEndSec < 3.0, "intro end near 2 s");
        CHECK(arr.outroStartSec > 5.0 && arr.outroStartSec < 6.5, "outro start near 6 s");
        CHECK(arr.dropTimeSec > 1.5 && arr.dropTimeSec < 3.5, "drop near 2 s");
        CHECK(arr.breakdownTimeSec > 5.5, "breakdown near 6 s");
        CHECK(arr.peakTimeSec >= 2.0 && arr.peakTimeSec < 6.0, "peak in body");

        auto loop = findBestLoop(timeline);
        CHECK(loop.valid && loop.score01 > 0.5, "loop found in steady body");
        CHECK(loop.lengthSec >= 1.0 && loop.lengthSec <= 8.0, "loop length bounded");
        CHECK(!findBestLoop({}).valid, "no loop on empty timeline");
        std::vector<float> silentSong(std::size_t(4.0 * sr), 0.0f);
        CHECK(!findBestLoop(activityTimeline(silentSong, sr)).valid,
              "no loop in silence");

        auto ep = crossfadeCurve(CrossfadeCurve::EqualPower);
        CHECK(ep.size() == 17, "crossfade points");
        CHECK(near(ep.front().gainOut, 1, 1e-9) && near(ep.front().gainIn, 0, 1e-9),
              "crossfade start");
        CHECK(near(ep.back().gainOut, 0, 1e-9) && near(ep.back().gainIn, 1, 1e-9),
              "crossfade end");
        const auto& mid = ep[8];
        CHECK(near(mid.gainOut * mid.gainOut + mid.gainIn * mid.gainIn, 1.0, 1e-6),
              "equal-power centre");
        auto lin = crossfadeCurve(CrossfadeCurve::Linear, 5);
        CHECK(near(lin[2].gainOut, 0.5, 1e-9) && near(lin[2].gainIn, 0.5, 1e-9),
              "linear centre");

        auto plan = planTransition(arr, 120.0, 0.9, 0.3);
        CHECK(plan.durationBars == 16 && near(plan.durationSec, 32.0, 0.01),
              "big energy step = long transition");
        CHECK(plan.startAtSec >= arr.introEndSec, "transition start sane");
        CHECK(!plan.explain.empty(), "transition explain");
        auto planSmall = planTransition(arr, 120.0, 0.55, 0.5);
        CHECK(planSmall.durationBars == 4, "small energy step = short transition");

        // Rising-energy timeline forecast.
        std::vector<ActivityWindow> rising;
        for (int i = 0; i < 20; ++i) {
            ActivityWindow w; w.timeSec = i * 0.25; w.rmsDb = -30 + i * 1.0;
            rising.push_back(w);
        }
        auto fc = forecastEnergy(rising, 2.0);
        CHECK(fc.direction == "building", "forecast building");
        CHECK(fc.slopeDbPerSec > 3 && fc.confidence01 > 0.9, "forecast slope/confidence");
        CHECK(fc.predictedRmsDb > rising.back().rmsDb, "forecast extrapolates up");
        std::vector<ActivityWindow> flat = rising;
        for (auto& w : flat) w.rmsDb = -15;
        CHECK(forecastEnergy(flat).direction == "steady", "forecast steady");
        CHECK(!explainArrangement(arr, loop).empty(), "explain arrangement");
    }
    // ---- session ------------------------------------------------------------------
    {
        std::vector<float> mix(std::size_t(4.0 * sr), 0.0f);
        double phase = 0;
        for (std::size_t i = 0; i < mix.size(); ++i) {
            const double t = double(i) / sr;
            const double hz = 440.0 * std::pow(2.0, 40.0 * std::sin(2 * PI * 5 * t) / 1200.0);
            phase += 2 * PI * hz / sr;
            const double amp = t < 2.0 ? 0.15 : 0.65;
            mix[i] = float(amp * std::sin(phase));
        }
        Session7Config cfg; cfg.bpm = 120.0;
        Session7 session(cfg);
        auto snap = session.analyze(mix, sr);
        CHECK(!snap.silent, "session not silent");
        CHECK(snap.pitch.voicedFraction01 > 0.5, "session pitch voiced");
        CHECK(snap.arrangement.dropTimeSec > 1.5, "session drop found");
        CHECK(!snap.intents.empty(), "session intents present");
        for (auto& in : snap.intents) CHECK(in.previewOnly, "intents preview-only");
        bool vocal = false;
        for (auto& in : snap.intents) if (in.kind == "vocal-follow") vocal = true;
        CHECK(vocal, "vocal-follow intent");
        auto json = session.diagnosticsJson(snap);
        CHECK(json.find("\"intents\"") != std::string::npos, "diagnostics json intents");
        CHECK(json.find("\"previewOnly\":true") != std::string::npos, "json preview flag");
        CHECK(!session.explain(snap).empty(), "session explain");

        auto silentSnap = session.analyze(std::vector<float>(sr, 0.0f), sr);
        CHECK(silentSnap.silent, "silent session flagged");
        CHECK(silentSnap.intents.size() == 1 &&
              silentSnap.intents[0].kind == "hold-safe", "hold-safe on silence");
        auto emptySnap = session.analyze({}, sr);
        CHECK(emptySnap.silent && !emptySnap.intents.empty(), "empty session safe");
    }

    const double ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
    std::printf("audio7: %d passed, %d failed (%.0f ms)\n", g_pass, g_fail, ms);
    return g_fail ? 1 : 0;
}
