// LUMEN audio8 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio8/*.cpp
//       tests/audio8/main.cpp -o /tmp/audio8_tests
#include "lumen/audio8/audio8.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace lumen::audio8;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 987654321;
static double noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 8388608.0 - 1.0;
}
static std::vector<float> tone(int sr, double hz, double dur, double amp = 0.5) {
    std::vector<float> x; x.resize(std::size_t(dur * sr));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = float(amp * std::sin(2 * PI * hz * double(i) / sr));
    return x;
}
static double rmsOf(const std::vector<float>& x, std::size_t a = 0) {
    double s = 0.0;
    for (std::size_t i = a; i < x.size(); ++i) s += double(x[i]) * x[i];
    return x.size() > a ? std::sqrt(s / double(x.size() - a)) : 0.0;
}
// Speech-like: harmonic bursts (120 Hz fundamental) 150 ms on / 100 ms off.
static std::vector<float> speechLike(int sr, double dur) {
    std::vector<float> x(std::size_t(dur * sr), 0.0f);
    for (std::size_t i = 0; i < x.size(); ++i) {
        double t = double(i) / sr;
        double phase = std::fmod(t, 0.25);
        if (phase > 0.15) continue;
        double env = std::sin(PI * phase / 0.15);
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
            v += std::sin(2 * PI * 120.0 * h * t) / h;
        x[i] = float(0.35 * env * v);
    }
    return x;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int sr = 44100;

    // ---- feedback ------------------------------------------------------------
    {
        // Growing 1 kHz ring over low noise: the pre-howl signature.
        std::vector<float> grow; grow.resize(std::size_t(2.0 * sr));
        for (std::size_t i = 0; i < grow.size(); ++i) {
            double t = double(i) / sr;
            double amp = 0.02 * std::pow(25.0, t / 2.0);  // 0.02 -> 0.5
            grow[i] = float(amp * std::sin(2 * PI * 1000.0 * t) + 0.01 * noise());
        }
        auto rep = analyzeFeedback(grow, sr);
        CHECK(rep.valid, "feedback valid on growing ring");
        CHECK(!rep.candidates.empty(), "feedback candidate found");
        if (!rep.candidates.empty()) {
            CHECK(near(rep.candidates.front().hz, 1000.0, 30.0),
                  "feedback candidate at 1 kHz");
            CHECK(rep.candidates.front().growthDbPerSec > 3.0,
                  "feedback growth detected");
            CHECK(rep.candidates.front().persistence01 > 0.5,
                  "feedback persistence high");
        }
        CHECK(rep.risk01 >= 0.55, "growing ring is warning or worse");
        auto plan = ringOutPlan(rep);
        CHECK(!plan.empty(), "ring-out plan non-empty");
        if (!plan.empty()) {
            CHECK(near(plan[0].hz, 1000.0, 30.0), "notch at candidate hz");
            CHECK(plan[0].depthDb >= 3.0 && plan[0].depthDb <= 12.0,
                  "notch depth bounded");
            CHECK(plan[0].q >= 8.0 && plan[0].q <= 48.0, "notch Q bounded");
        }
        // Steady sustained note: persists, does not grow -> lower risk.
        auto steady = analyzeFeedback(tone(sr, 440, 2.0, 0.4), sr);
        CHECK(steady.valid, "feedback valid on steady tone");
        if (!steady.candidates.empty())
            CHECK(std::abs(steady.candidates.front().growthDbPerSec) < 2.0,
                  "steady tone growth ~0");
        CHECK(steady.risk01 < rep.risk01, "steady tone safer than growing ring");
        // White noise / silence: safe.
        std::vector<float> nz; nz.resize(std::size_t(1.5 * sr));
        for (auto& s : nz) s = float(0.3 * noise());
        auto noiseRep = analyzeFeedback(nz, sr);
        CHECK(noiseRep.risk01 < 0.55, "white noise not a howl");
        std::vector<float> silence(sr, 0.0f);
        auto silRep = analyzeFeedback(silence, sr);
        CHECK(silRep.valid && silRep.candidates.empty() && silRep.verdict == "safe",
              "silence safe, no candidates");
        CHECK(silRep.gainMarginDb > 20.0, "silence gain margin high");
        CHECK(!analyzeFeedback(tone(sr, 440, 0.01), sr).valid, "too short invalid");
        CHECK(!analyzeFeedback({}, sr).valid, "empty invalid");
        CHECK(!analyzeFeedback(tone(sr, 440, 1.0), 0).valid, "bad sr invalid");
        CHECK(feedbackJson(rep).find("\"risk01\"") != std::string::npos,
              "feedback JSON");
        CHECK(explainFeedback(rep).find("feedback:") == 0, "feedback explain");
        CHECK(ringOutPlan(silRep).empty(), "no notches when safe");
    }

    // ---- voice ---------------------------------------------------------------
    {
        auto sp = speechLike(sr, 2.0);
        auto frames = vadFrames(sp, sr);
        CHECK(frames.size() > 50, "VAD frames produced");
        auto segs = speechSegments(frames);
        CHECK(!segs.empty(), "speech segments found");
        auto rep = analyzeVoice(sp, sr);
        CHECK(rep.valid, "voice valid");
        CHECK(rep.speechFraction01 > 0.4, "speech fraction high");
        CHECK(rep.syllableRate > 2.0 && rep.syllableRate < 8.0,
              "syllable rate plausible (~4/s)");
        CHECK(rep.label == "speech", "labelled speech");

        std::vector<float> silence(sr, 0.0f);
        auto silRep = analyzeVoice(silence, sr);
        CHECK(silRep.label == "silence" && silRep.speechFraction01 == 0.0,
              "silence labelled");
        CHECK(silRep.hnrDb <= -5.0, "silence HNR low");

        auto sine = tone(sr, 220, 1.0, 0.5);
        CHECK(estimateHnrDb(sine, sr) > 15.0, "sine HNR high");
        std::vector<float> nz(sr);
        for (auto& s : nz) s = float(0.4 * noise());
        CHECK(estimateHnrDb(nz, sr) < 6.0, "noise HNR low");
        CHECK(estimateHnrDb({}, sr) == -10.0, "HNR empty");

        CHECK(lpcCoefficients(silence).empty(), "LPC silence empty");
        auto lpc = lpcCoefficients(sp);
        CHECK(lpc.size() == 14, "LPC order honoured");

        // Vowel-like: impulse train through two resonators (730 / 1090 Hz).
        std::vector<float> vowel(std::size_t(0.6 * sr), 0.0f);
        double y1[2] = {0, 0}, y2[2] = {0, 0};
        auto reson = [&](double hz, double bw, double* y, double in) {
            double r = std::exp(-PI * bw / sr);
            double out = in + 2 * r * std::cos(2 * PI * hz / sr) * y[0] -
                         r * r * y[1];
            y[1] = y[0]; y[0] = out;
            return out;
        };
        for (std::size_t i = 0; i < vowel.size(); ++i) {
            double exc = (i % std::size_t(sr / 120) == 0) ? 1.0 : 0.0;
            vowel[i] = float(0.02 * (reson(730, 80, y1, exc) +
                                     0.6 * reson(1090, 90, y2, exc)));
        }
        auto formants = estimateFormants(vowel, sr);
        CHECK(!formants.empty(), "formants found on vowel synth");
        bool nearF1 = false;
        for (auto& f : formants) {
            CHECK(f.hz >= 150.0 && f.hz <= 5500.0, "formant in range");
            if (near(f.hz, 730.0, 180.0)) nearF1 = true;
        }
        CHECK(nearF1, "F1 near 730 Hz");
        CHECK(estimateFormants(silence, sr).empty(), "no formants in silence");

        CHECK(sibilanceRatio01(tone(sr, 7000, 0.5, 0.5), sr) > 0.6,
              "7 kHz is sibilant");
        CHECK(sibilanceRatio01(tone(sr, 500, 0.5, 0.5), sr) < 0.25,
              "500 Hz not sibilant");
        CHECK(sibilanceRatio01(silence, sr) == 0.0, "silence sibilance 0");
        CHECK(voiceJson(rep).find("\"label\"") != std::string::npos, "voice JSON");
        CHECK(explainVoice(rep).find("voice:") == 0, "voice explain");
        CHECK(vadFrames({}, sr).empty() && speechSegments({}).empty(),
              "VAD empty safe");
    }

    // ---- repair --------------------------------------------------------------
    {
        auto x = tone(sr, 440, 1.0, 0.5);
        for (auto& s : x) s += 0.3f;
        auto dc = removeDc(x);
        double mean = 0.0;
        for (float s : dc) mean += s;
        CHECK(std::abs(mean / double(dc.size())) < 1e-4, "removeDc zeroes mean");
        auto blocked = dcBlock(x, sr);
        double meanB = 0.0;
        for (std::size_t i = blocked.size() / 2; i < blocked.size(); ++i)
            meanB += blocked[i];
        CHECK(std::abs(meanB / double(blocked.size() / 2)) < 0.01,
              "dcBlock removes offset");

        // Hum: 440 Hz programme + 50 Hz family.
        auto humSig = tone(sr, 440, 1.0, 0.5);
        for (std::size_t i = 0; i < humSig.size(); ++i) {
            double t = double(i) / sr;
            humSig[i] += float(0.12 * std::sin(2 * PI * 50 * t) +
                               0.06 * std::sin(2 * PI * 100 * t));
        }
        auto hum = detectHum(humSig, sr);
        CHECK(hum.valid && hum.baseHz == 50.0, "50 Hz hum detected");
        CHECK(hum.confidence01 > 0.25, "hum confidence");
        auto cleaned = removeHum(humSig, sr, 50.0);
        auto humAfter = detectHum(cleaned, sr);
        CHECK(humAfter.levelDb < hum.levelDb - 12.0, "hum notch cascade works");
        auto hum60 = tone(sr, 440, 1.0, 0.5);
        for (std::size_t i = 0; i < hum60.size(); ++i)
            hum60[i] += float(0.12 * std::sin(2 * PI * 60 * double(i) / sr));
        CHECK(detectHum(hum60, sr).baseHz == 60.0, "60 Hz hum detected");
        CHECK(detectHum(tone(sr, 440, 1.0, 0.5), sr).baseHz == 0.0,
              "clean tone: no hum");
        CHECK(removeHum(humSig, sr, 0.0) == humSig, "removeHum identity at 0 Hz");
        auto notchTone = applyNotch(tone(sr, 1000, 1.0, 0.5), sr, 1000.0, 20.0);
        CHECK(rmsOf(notchTone, notchTone.size() / 2) < 0.05,
              "notch kills its centre frequency");

        // Clicks.
        auto clickSig = tone(sr, 440, 1.0, 0.3);
        std::vector<std::size_t> at = {5000, 15000, 25000, 35000};
        for (auto p : at) clickSig[p] += 0.9f;
        auto clicks = detectClicks(clickSig, sr);
        CHECK(clicks.size() >= 4, "clicks detected");
        auto fixed = repairClicks(clickSig, sr, clicks);
        double maxDeriv = 0.0;
        for (std::size_t i = 1; i < fixed.size(); ++i)
            maxDeriv = std::max(maxDeriv,
                                std::abs(double(fixed[i]) - fixed[i - 1]));
        CHECK(maxDeriv < 0.2, "click repair removes spikes");
        CHECK(detectClicks(tone(sr, 440, 1.0, 0.3), sr).empty(),
              "clean tone: no clicks");

        // Declip: 1.4-amp sine hard-clipped at 1.0.
        auto loud = tone(sr, 220, 0.5, 1.4);
        std::vector<float> clipped = loud;
        for (auto& s : clipped) s = std::clamp(s, -1.0f, 1.0f);
        auto dec = declip(clipped);
        CHECK(dec.clippedSamples > 100, "clipped samples counted");
        CHECK(dec.repairedRuns > 10, "clip runs repaired");
        CHECK(dec.peakAfter > 1.02 && dec.peakAfter <= 1.5,
              "declip reconstructs peak above ceiling, bounded");
        double errClip = 0.0, errDec = 0.0;
        for (std::size_t i = 0; i < loud.size(); ++i) {
            errClip += std::pow(clipped[i] - loud[i], 2);
            errDec += std::pow(dec.samples[i] - loud[i], 2);
        }
        CHECK(errDec < errClip, "declip closer to original than clipped");
        CHECK(declip(tone(sr, 220, 0.5, 0.5)).repairedRuns == 0,
              "no declip when clean");

        // Spectral denoise: noise-only head, then sine+noise.
        std::vector<float> noisy; noisy.resize(std::size_t(1.5 * sr));
        std::vector<float> cleanRef(noisy.size(), 0.0f);
        for (std::size_t i = 0; i < noisy.size(); ++i) {
            double t = double(i) / sr;
            cleanRef[i] = t > 0.5 ? float(0.5 * std::sin(2 * PI * 440 * t)) : 0.0f;
            noisy[i] = cleanRef[i] + float(0.12 * noise());
        }
        auto denoised = spectralDenoise(noisy, sr, 0.9);
        CHECK(denoised.size() == noisy.size(), "denoise preserves length");
        double errNoisy = 0.0, errDen = 0.0;
        for (std::size_t i = std::size_t(0.7 * sr); i < noisy.size(); ++i) {
            errNoisy += std::pow(noisy[i] - cleanRef[i], 2);
            errDen += std::pow(denoised[i] - cleanRef[i], 2);
        }
        CHECK(errDen < errNoisy, "denoise improves SNR in signal region");
        CHECK(spectralDenoise({}, sr).empty(), "denoise empty safe");

        // De-esser: 500 Hz voice + loud 7 kHz sibilance bursts.
        std::vector<float> sib; sib.resize(std::size_t(1.0 * sr));
        for (std::size_t i = 0; i < sib.size(); ++i) {
            double t = double(i) / sr;
            double burst = std::fmod(t, 0.25) < 0.1 ? 1.0 : 0.0;
            sib[i] = float(0.4 * std::sin(2 * PI * 500 * t) +
                           burst * 0.45 * std::sin(2 * PI * 7000 * t));
        }
        auto deessed = deEss(sib, sr);
        CHECK(deessed.maxGainReductionDb > 1.0, "de-esser reduces HF bursts");
        CHECK(rmsOf(deessed.samples) < rmsOf(sib), "de-essed RMS lower");
        auto calm = deEss(tone(sr, 500, 0.5, 0.4), sr);
        CHECK(calm.maxGainReductionDb < 1.0, "de-esser idle on LF-only signal");

        // Full preview chain on hum+click+DC material.
        auto messy = humSig;
        for (auto& s : messy) s += 0.15f;
        messy[10000] += 0.9f;
        messy[30000] -= 0.9f;
        RepairOptions opts;
        opts.denoise = true;
        auto prev = repairPreview(messy, sr, opts);
        CHECK(prev.samples.size() == messy.size(), "repair preserves length");
        CHECK(prev.report.hum.baseHz == 50.0, "repair report hum");
        CHECK(prev.report.clickCount >= 2, "repair report clicks");
        CHECK(prev.report.stepsApplied.size() >= 3, "repair steps recorded");
        CHECK(repairJson(prev.report).find("\"steps\"") != std::string::npos,
              "repair JSON");
        CHECK(explainRepair(prev.report).find("repair preview:") == 0,
              "repair explain");
        CHECK(repairPreview({}, sr).samples.empty(), "repair empty safe");
    }

    // ---- multiband -----------------------------------------------------------
    {
        CHECK(defaultBands().size() == 7, "seven bands");
        auto bands = splitBands(tone(sr, 1000, 1.0, 0.5), sr, defaultCrossovers());
        CHECK(bands.size() == 7, "split into 7 bands");
        // LR4 bands sum to all-pass: magnitude preserved for a sine.
        std::vector<float> sum(bands[0].size(), 0.0f);
        for (auto& b : bands)
            for (std::size_t i = 0; i < b.size(); ++i) sum[i] += b[i];
        double ratio = rmsOf(sum, sum.size() / 2) /
                       rmsOf(tone(sr, 1000, 1.0, 0.5), std::size_t(sr / 2));
        CHECK(ratio > 0.85 && ratio < 1.15, "LR4 sum magnitude ~flat");
        CHECK(splitBands({}, sr, defaultCrossovers()).empty(), "split empty");
        CHECK(splitBands(tone(sr, 440, 0.1), sr, {5.0}).empty(),
              "split rejects bad crossover");

        auto sub = analyzeMultiband(tone(sr, 40, 1.0, 0.6), sr);
        CHECK(sub.valid && (sub.dominantBand == "sub" || sub.dominantBand == "bass"),
              "40 Hz dominates sub/bass");
        auto pres = analyzeMultiband(tone(sr, 8000, 1.0, 0.6), sr);
        CHECK(pres.dominantBand == "presence" || pres.dominantBand == "air" ||
                  pres.dominantBand == "high-mid",
              "8 kHz dominates presence region");
        CHECK(!pres.eq.empty(), "EQ suggestions for skewed spectrum");
        for (auto& eq : pres.eq)
            CHECK(std::abs(eq.gainDb) <= 6.0, "EQ gain bounded +-6 dB");

        // Pink-ish noise via cascaded one-pole lowpasses on white noise.
        std::vector<float> pink; pink.resize(std::size_t(2.0 * sr));
        double lp1 = 0, lp2 = 0, lp3 = 0;
        for (std::size_t i = 0; i < pink.size(); ++i) {
            double w = noise();
            lp1 += 0.02 * (w - lp1);
            lp2 += 0.10 * (w - lp2);
            lp3 += 0.40 * (w - lp3);
            pink[i] = float(1.6 * lp1 + 0.7 * lp2 + 0.35 * lp3 + 0.08 * w);
        }
        auto pinkRep = analyzeMultiband(pink, sr);
        CHECK(pinkRep.balanceScore01 > pres.balanceScore01,
              "pink-ish balance beats single sine");
        double fracSum = 0.0;
        for (auto& b : pinkRep.bands) fracSum += b.energyFraction01;
        CHECK(near(fracSum, 1.0, 0.02), "band fractions sum to 1");
        CHECK(multibandJson(pinkRep).find("\"bands\"") != std::string::npos,
              "multiband JSON");
        CHECK(explainMultiband(pinkRep).find("multiband:") == 0,
              "multiband explain");
        CHECK(!analyzeMultiband({}, sr).valid, "multiband empty invalid");

        // Coherence: identical channels vs inverted.
        auto monoSig = tone(sr, 440, 1.0, 0.5);
        auto same = bandCoherence(monoSig, monoSig, sr);
        CHECK(same.size() == 7, "coherence per band");
        bool allCorr = true;
        for (auto& bc : same) if (bc.correlation < 0.99) allCorr = false;
        CHECK(allCorr, "identical channels correlate ~1");
        std::vector<float> inv = monoSig;
        for (auto& s : inv) s = -s;
        auto inverted = bandCoherence(monoSig, inv, sr);
        bool anyRisk = false, anyLoss = false;
        for (auto& bc : inverted) {
            if (bc.phaseRisk) anyRisk = true;
            if (bc.monoLossDb < -20.0) anyLoss = true;
        }
        CHECK(anyRisk, "inverted channels flag phase risk");
        CHECK(anyLoss, "inverted channels lose mono level");
        CHECK(bandCoherence({}, monoSig, sr).empty(), "coherence empty safe");
    }

    // ---- session -------------------------------------------------------------
    {
        Session8 session;
        auto sil = session.analyze(std::vector<float>(sr, 0.0f), sr);
        CHECK(sil.silent, "session silence flag");
        CHECK(!sil.intents.empty() && sil.intents[0].kind == "hold-safe",
              "silence -> hold-safe");
        CHECK(sil.intents[0].previewOnly, "intents preview-only");

        auto sp = session.analyze(speechLike(sr, 2.0), sr);
        bool speechHold = false;
        for (auto& i : sp.intents) if (i.kind == "speech-hold") speechHold = true;
        CHECK(speechHold, "speech -> speech-hold intent");

        std::vector<float> grow; grow.resize(std::size_t(2.0 * sr));
        for (std::size_t i = 0; i < grow.size(); ++i) {
            double t = double(i) / sr;
            grow[i] = float(0.02 * std::pow(25.0, t / 2.0) *
                                std::sin(2 * PI * 1000.0 * t) +
                            0.01 * noise());
        }
        auto fb = session.analyze(grow, sr);
        bool guard = false;
        for (auto& i : fb.intents) if (i.kind == "feedback-guard") guard = true;
        CHECK(guard, "growing ring -> feedback-guard intent");
        CHECK(!fb.ringOut.empty(), "session ring-out plan present");

        auto humSig = tone(sr, 440, 1.0, 0.5);
        for (std::size_t i = 0; i < humSig.size(); ++i)
            humSig[i] += float(0.12 * std::sin(2 * PI * 50 * double(i) / sr));
        Session8Config cfg;
        cfg.computeRepair = true;
        Session8 repairing(cfg);
        auto humSnap = repairing.analyze(humSig, sr);
        bool humCaution = false;
        for (auto& i : humSnap.intents) if (i.kind == "hum-caution") humCaution = true;
        CHECK(humCaution, "hum -> hum-caution intent");
        CHECK(humSnap.repairComputed, "repair computed when configured");

        auto json = session.diagnosticsJson(fb);
        CHECK(json.find("\"feedback\"") != std::string::npos &&
                  json.find("\"voice\"") != std::string::npos &&
                  json.find("\"intents\"") != std::string::npos,
              "session diagnostics JSON complete");
        CHECK(session.explain(fb).find("intents:") != std::string::npos,
              "session explain lists intents");
        auto empty = session.analyze({}, sr);
        CHECK(empty.silent && !empty.intents.empty(), "empty session safe");
        // Intents sorted by confidence.
        bool sorted = true;
        for (std::size_t i = 1; i < fb.intents.size(); ++i)
            if (fb.intents[i].confidence01 > fb.intents[i - 1].confidence01)
                sorted = false;
        CHECK(sorted, "intents ranked by confidence");
    }

    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0)
                  .count();
    std::printf("audio8: %d passed, %d failed (%lld ms)\n", g_pass, g_fail,
                (long long)ms);
    return g_fail == 0 ? 0 : 1;
}
