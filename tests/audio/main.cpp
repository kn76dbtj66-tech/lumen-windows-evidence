// LUMEN audio slice tests: own harness, synthetic signals only.
// Build: g++ -std=c++20 -Iinclude src/audio/*.cpp tests/audio/main.cpp -o /tmp/lumen_audio_tests
#include "lumen/audio/audio_intelligence.h"
#include "lumen/audio/fingerprint.h"
#include "lumen/audio/director.h"
#include <cmath>
#include <cstdio>
#include <vector>
using namespace lumen::audio;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static const int SR = 44100;

static std::vector<float> sine(double freq, double sec, double amp = 0.8) {
    std::vector<float> s(std::size_t(sec * SR));
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = float(amp * std::sin(2 * PI * freq * i / SR));
    return s;
}
static std::vector<AnalysisFrame> feed(AudioIntelligence& ai, const std::vector<float>& s) {
    std::vector<AnalysisFrame> all;
    for (std::size_t i = 0; i < s.size(); i += 4096) {
        std::size_t n = std::min<std::size_t>(4096, s.size() - i);
        ai.pushSamples(std::span<const float>(s.data() + i, n));
        auto f = ai.processAvailable();
        all.insert(all.end(), f.begin(), f.end());
    }
    return all;
}
// Deterministic pseudo-melody track for fingerprint tests.
static std::vector<float> melodyTrack(unsigned seed, double sec) {
    static const double notes[] = {220,261.6,329.6,392,440,523.3,587.3,659.3,784,880,1046.5,1318.5};
    std::vector<float> s(std::size_t(sec * SR), 0);
    unsigned rng = seed;
    const double noteSec = 0.22;
    for (double t = 0; t < sec; t += noteSec) {
        rng = rng * 1664525u + 1013904223u;
        double f = notes[(rng >> 16) % 12];
        std::size_t a = std::size_t(t * SR), b = std::min(s.size(), std::size_t((t + noteSec) * SR));
        for (std::size_t i = a; i < b; ++i) {
            double env = std::min(1.0, double(i - a) / 400.0);
            s[i] = float(0.6 * env * std::sin(2 * PI * f * i / SR) +
                         0.25 * env * std::sin(2 * PI * 2 * f * i / SR));
        }
    }
    return s;
}

int main() {
    // ---- Ring buffer ----
    {
        RingBuffer rb(1024);
        std::vector<float> in(2000), out(100);
        for (int i = 0; i < 2000; ++i) in[i] = float(i);
        rb.write(in);
        CHECK(rb.totalWritten() == 2000, "ring total");
        CHECK(rb.readAbsolute(1900, out) && out[0] == 1900 && out[99] == 1999, "ring recent read");
        CHECK(!rb.readAbsolute(0, out), "ring overwritten read rejected");
        CHECK(!rb.readAbsolute(1950, out), "ring future read rejected");
    }
    // ---- FFT + windowing ----
    {
        auto w = hannWindow(2048);
        CHECK(near(w.front(), 0, 1e-9) && near(w[1024], 1, 0.01), "hann shape");
        std::vector<std::complex<double>> x(2048);
        for (int i = 0; i < 2048; ++i) x[i] = std::sin(2 * PI * 100 * i / 2048);  // bin 100
        CHECK(fftRadix2(x), "fft pow2 ok");
        int best = 0; for (int i = 1; i < 1024; ++i) if (std::abs(x[i]) > std::abs(x[best])) best = i;
        CHECK(best == 100, "fft peak bin exact");
        std::vector<std::complex<double>> bad(1000);
        CHECK(!fftRadix2(bad), "fft non-pow2 rejected");
    }
    // ---- Sine: RMS/peak/dominant/bands ----
    {
        AudioIntelligence ai; auto frames = feed(ai, sine(440, 2));
        auto& f = frames.back();
        CHECK(near(f.rms, 0.8 / std::sqrt(2), 0.02), "sine rms");
        CHECK(near(f.peak, 0.8, 0.02), "sine peak");
        CHECK(near(f.dominantFreqHz, 440, 25), "sine dominant freq");
        CHECK(f.bands.mid > f.bands.bass && f.bands.mid > f.bands.high, "440Hz in mid band");
        CHECK(!f.silence, "sine not silence");
        AudioIntelligence ai2; auto fb = feed(ai2, sine(55, 2)).back();
        CHECK(fb.bands.bassRatio() > 0.8, "55Hz bass ratio high");
    }
    // ---- Silence ----
    {
        AudioIntelligence ai; auto frames = feed(ai, std::vector<float>(SR * 2, 0));
        CHECK(frames.back().silence && frames.back().rms == 0, "silence detected");
        auto sec = ai.estimateSection();
        CHECK(sec.section == Section::Intro && sec.confidence > 0.5, "silence at start = intro");
        CHECK(!sec.provenance.empty(), "section provenance present");
    }
    // ---- Sweep: dominant frequency rises ----
    {
        std::vector<float> s(SR * 3); double ph = 0;
        for (std::size_t i = 0; i < s.size(); ++i) {
            double f = 100 + 1900.0 * i / s.size(); ph += 2 * PI * f / SR; s[i] = float(0.7 * std::sin(ph));
        }
        AudioIntelligence ai; auto frames = feed(ai, s);
        CHECK(frames[20].dominantFreqHz < 400, "sweep starts low");
        CHECK(frames.back().dominantFreqHz > 1500, "sweep ends high");
    }
    // ---- Click track 128 BPM: onsets + BPM + beat phase ----
    {
        std::vector<float> s(SR * 12, 0);
        double period = 60.0 / 128;
        for (double t = 0.25; t < 12; t += period)
            for (int i = 0; i < 1323 && std::size_t(t * SR) + i < s.size(); ++i)  // 30 ms burst
                s[std::size_t(t * SR) + i] += float(0.9 * std::exp(-i / 220.0) * std::sin(2 * PI * 1500 * i / SR));
        AudioIntelligence ai; auto frames = feed(ai, s);
        std::printf("click128: onsets=%llu bpm=%.2f conf=%.2f\n",
                    (unsigned long long)ai.onsetCount(), ai.bpm(), ai.bpmConfidence());
        CHECK(ai.onsetCount() >= 18, "click onsets detected");
        CHECK(near(ai.bpm(), 128, 3), "BPM 128 recovered");
        CHECK(ai.bpmConfidence() > 0.3, "BPM confidence meaningful");
        double ph = ai.beatPhaseAt(ai.elapsedSec());
        CHECK(ph >= 0 && ph < 1, "beat phase in [0,1)");
        CHECK(frames.back().bpm > 0, "frame carries bpm");
    }
    // ---- Drop pattern: loud bass + kick pulses ----
    {
        std::vector<float> s(SR * 8);
        for (std::size_t i = 0; i < s.size(); ++i)
            s[i] = float(0.65 * std::sin(2 * PI * 55 * i / SR) + 0.2 * std::sin(2 * PI * 110 * i / SR));
        for (double t = 0.1; t < 8; t += 60.0 / 128)
            for (int i = 0; i < 4000 && std::size_t(t * SR) + i < s.size(); ++i)
                s[std::size_t(t * SR) + i] += float(0.8 * std::exp(-i / 900.0) * std::sin(2 * PI * 90 * i / SR));
        AudioIntelligence ai; feed(ai, s);
        auto sec = ai.estimateSection();
        std::printf("drop pattern: section=%s conf=%.2f (%s)\n", toString(sec.section), sec.confidence, sec.provenance.c_str());
        CHECK(sec.section == Section::Drop, "drop pattern classified drop");
    }
    // ---- Fingerprint: recognise excerpt, estimate position, reject unknown ----
    {
        TrackDatabase db;
        auto trackA = melodyTrack(12345, 12), trackB = melodyTrack(777, 12);
        db.addTrack("A", trackA); db.addTrack("B", trackB);
        CHECK(db.trackCount() == 2 && db.indexedLandmarks() > 100, "db enrolled");
        // Excerpt of A from 4.4 s, 3 s long, gain 0.7 + light noise.
        std::vector<float> q(SR * 3);
        unsigned rng = 42;
        for (std::size_t i = 0; i < q.size(); ++i) {
            rng = rng * 1664525u + 1013904223u;
            double noise = ((rng >> 16) % 1000 / 1000.0 - 0.5) * 0.04;
            q[i] = float(0.7 * trackA[std::size_t(4.4 * SR) + i] + noise);
        }
        auto r = db.query(q);
        std::printf("fingerprint excerpt: state=%d best=%s votes=%zu/%zu pos=%.2fs (%s)\n",
                    int(r.state), r.candidates.empty() ? "-" : r.candidates[0].trackId.c_str(),
                    r.candidates.empty() ? 0 : r.candidates[0].votes, r.queryLandmarks,
                    r.candidates.empty() ? 0 : r.candidates[0].positionSec, r.provenance.c_str());
        CHECK(r.state == MatchState::Recognized, "excerpt recognised");
        CHECK(!r.candidates.empty() && r.candidates[0].trackId == "A", "correct track ranked first");
        CHECK(!r.candidates.empty() && near(r.candidates[0].positionSec, 4.4, 0.4), "position estimated");
        // Gain invariance: 0.4x copy must extract/recognise like the original
        // (RMS normalisation; regression for absolute-threshold failure).
        std::vector<float> qGain(SR * 3);
        for (std::size_t i = 0; i < qGain.size(); ++i)
            qGain[i] = 0.4f * trackA[std::size_t(4.4 * SR) + i];
        auto rGain = db.query(qGain);
        CHECK(rGain.state == MatchState::Recognized &&
              !rGain.candidates.empty() && rGain.candidates[0].trackId == "A",
              "gain 0.4 excerpt recognised");
        // Noise robustness: excerpt + white noise at ~15 dB SNR recognised.
        std::vector<float> qNoise(SR * 3);
        double sigSq = 0;
        for (std::size_t i = 0; i < qNoise.size(); ++i) {
            qNoise[i] = trackA[std::size_t(4.4 * SR) + i];
            sigSq += double(qNoise[i]) * qNoise[i];
        }
        double sigma = std::sqrt(sigSq / qNoise.size()) / std::pow(10.0, 15.0 / 20.0);
        unsigned nrng = 1234;
        for (std::size_t i = 0; i < qNoise.size(); ++i) {
            // Approx. Gaussian from summed uniforms (deterministic).
            double g = 0;
            for (int k = 0; k < 4; ++k) {
                nrng = nrng * 1664525u + 1013904223u;
                g += ((nrng >> 16) % 1000) / 1000.0 - 0.5;
            }
            qNoise[i] += float(sigma * g * 1.732);  // var(g)=1/12*... scaled ~unit
        }
        auto rNoise = db.query(qNoise);
        std::printf("fingerprint noise15: state=%d best=%s votes=%zu/%zu (%s)\n",
                    int(rNoise.state),
                    rNoise.candidates.empty() ? "-" : rNoise.candidates[0].trackId.c_str(),
                    rNoise.candidates.empty() ? 0 : rNoise.candidates[0].votes,
                    rNoise.queryLandmarks, rNoise.provenance.c_str());
        CHECK(rNoise.state == MatchState::Recognized &&
              !rNoise.candidates.empty() && rNoise.candidates[0].trackId == "A",
              "noise 15dB excerpt recognised");
        // Unknown track (never enrolled) must be rejected, not force-matched.
        auto unknown = melodyTrack(999999, 6);
        std::vector<float> uq(unknown.begin() + SR, unknown.begin() + SR * 4);
        auto ru = db.query(uq);
        std::printf("fingerprint unknown: state=%d bestVotes=%zu/%zu (%s)\n", int(ru.state),
                    ru.candidates.empty() ? 0 : ru.candidates[0].votes, ru.queryLandmarks, ru.provenance.c_str());
        CHECK(ru.state == MatchState::Unknown, "unknown track rejected (open set)");
        // Too-short query: must not confidently recognise.
        std::vector<float> tiny(trackA.begin(), trackA.begin() + SR / 3);
        CHECK(db.query(tiny).state != MatchState::Recognized, "tiny query not recognised");
        // Silence query: unknown.
        CHECK(db.query(std::vector<float>(SR * 2, 0)).state == MatchState::Unknown, "silence unknown");
    }
    // ---- Director modes + intent semantics ----
    {
        NeuralDirector dir; ProfileStore store;
        DirectorInput in; in.section = Section::Drop; in.sectionConfidence = 0.9;
        in.bpm = 128; in.rms = 0.5; in.bassRatio = 0.5; in.silence = false;
        in.mode = DirectorMode::Live;
        auto live = dir.decide(in, store.active());
        CHECK(live.intensity > 0.7 && live.movement == Movement::FastChase, "drop intent energetic");
        CHECK(live.provenance.find("not a trained model") != std::string::npos, "honest provenance");
        in.mode = DirectorMode::Track; in.trackKnown = false;
        auto trackUnknown = dir.decide(in, store.active());
        in.trackKnown = true; in.trackConfidence = 0.95; in.trackPositionSec = 42;
        auto trackKnown = dir.decide(in, store.active());
        CHECK(trackKnown.confidence > trackUnknown.confidence, "track-known confidence higher");
        in.mode = DirectorMode::Hybrid;
        auto hybrid = dir.decide(in, store.active());
        CHECK(hybrid.confidence > 0.5 && hybrid.provenance.find("hybrid") != std::string::npos, "hybrid mode");
        in.section = Section::Intro; in.rms = 0.05; in.mode = DirectorMode::Live;
        auto intro = dir.decide(in, store.active());
        CHECK(intro.intensity < live.intensity && intro.spatial == Spatial::CenterFocus, "intro intent calmer");
    }
    // ---- Stage Adapter fallbacks + symmetry ----
    {
        StageAdapter adapter;
        LightingIntent intent; intent.palette = {{1,0,0},{0,0,1}};
        intent.intensity = 1.0; intent.movement = Movement::FastChase;
        intent.spatial = Spatial::Alternating; intent.strobeHz = 3;
        std::vector<FixtureCapability> fx;
        FixtureCapability a; a.id="moverL"; a.type=FixtureType::Spot; a.zone="left"; a.hasPanTilt=true;
        FixtureCapability b; b.id="moverR"; b.type=FixtureType::Spot; b.zone="right"; b.hasPanTilt=true; b.symmetricPair=0;
        FixtureCapability c; c.id="dimmer"; c.type=FixtureType::Wash; c.zone="center"; c.hasColor=false; c.maxIntensity=0.5;
        fx = {a,b,c};
        auto cmds = adapter.translate(intent, fx, 0.25);
        CHECK(cmds.size() == 3, "adapter one command per fixture");
        CHECK(cmds[0].pan.has_value() && cmds[1].pan.has_value() &&
              near(*cmds[0].pan, -*cmds[1].pan, 1e-9), "symmetric pan mirrored");
        CHECK(cmds[0].color.r == cmds[1].color.r, "symmetric pair shares colour");
        CHECK(!cmds[2].pan.has_value() && !cmds[2].fallbacks.empty(), "declared fallbacks for limited fixture");
        CHECK(cmds[2].intensity <= 0.5, "fixture maxIntensity honoured");
        CHECK(cmds[0].strobeHz == 0, "no strobe channel -> no strobe emitted");
    }
    // ---- Safety guards ----
    {
        SafetyGuards safety;  // maxStrobe 3 Hz, maxIntensity 0.9
        LightingIntent intent; intent.intensity = 1.0; intent.strobeHz = 12; intent.confidence = 0.9;
        auto g = safety.apply(intent, {});
        CHECK(g.intent.strobeHz <= 3.0 && g.intent.intensity <= 0.9, "strobe+intensity capped");
        CHECK(g.violations.size() >= 2, "violations reported");
        SafetyState blackout; blackout.blackout = true;
        auto gb = safety.apply(intent, blackout);
        CHECK(gb.intent.intensity == 0 && gb.intent.strobeHz == 0, "blackout wins");
        LightingIntent lowConf = intent; lowConf.confidence = 0.1; lowConf.strobeHz = 2;
        auto gl = safety.apply(lowConf, {});
        CHECK(gl.intent.intensity <= 0.3 && gl.intent.strobeHz == 0, "low-confidence guard");
        SafetyState manual; manual.manualOverride = true;
        manual.manualIntent = intent;  // even manual intent stays safety-capped
        auto gm = safety.apply(LightingIntent{}, manual);
        CHECK(gm.intent.strobeHz <= 3.0, "manual override still safety-capped");
    }
    // ---- TeachAI profile versioning ----
    {
        ProfileStore store;
        CHECK(store.active().version == 1, "seed profile v1 active");
        auto v2 = store.createDraft("club", "more energy");
        CHECK(store.draft(v2) != nullptr, "draft editable");
        store.draft(v2)->intensityScale = 0.5;
        CHECK(store.active().version == 1, "draft does not affect active");
        CHECK(store.approve(v2) && store.active().version == v2, "approve activates draft");
        CHECK(near(store.active().intensityScale, 0.5, 1e-9), "approved values live");
        CHECK(store.rollback(1) && store.active().version == 1, "rollback to v1");
        auto v3 = store.createDraft("x");
        CHECK(!store.rollback(v3), "cannot rollback to a draft");
        CHECK(store.history().size() == 3, "history retained");
    }
    std::printf("audio tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
