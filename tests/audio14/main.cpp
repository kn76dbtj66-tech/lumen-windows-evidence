// LUMEN audio14 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio14/*.cpp
//       tests/audio14/main.cpp -o /tmp/audio14_tests
#include "lumen/audio14/audio14.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <vector>
using namespace lumen::audio14;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 42424242;
static double noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 8388608.0 - 1.0;
}
static std::vector<float> mix(int sr, double dur,
                              std::vector<std::pair<double, double>> tones) {
    std::vector<float> x(std::size_t(dur * sr), 0.0f);
    for (auto [hz, amp] : tones)
        for (std::size_t i = 0; i < x.size(); ++i)
            x[i] += float(amp * std::sin(2 * PI * hz * double(i) / sr));
    return x;
}
static double rmsOf(std::span<const float> x) {
    if (x.empty()) return 0;
    double s = 0;
    for (float v : x) s += double(v) * v;
    return std::sqrt(s / double(x.size()));
}
static double snrDb(std::span<const float> ref, std::span<const float> y,
                    std::size_t lo = 0, std::size_t hi = 0) {
    if (hi == 0 || hi > ref.size()) hi = ref.size();
    double sig = 0, err = 0;
    for (std::size_t i = lo; i < hi && i < y.size(); ++i) {
        sig += double(ref[i]) * ref[i];
        double d = double(ref[i]) - y[i];
        err += d * d;
    }
    return err <= 0 ? 999.0 : 10.0 * std::log10(sig / err);
}
static bool hasIntent(const Session14Report& r, const char* kind) {
    for (const auto& i : r.intents)
        if (i.kind == kind && i.previewOnly) return true;
    return false;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int sr = 44100;

    // ---- sinusoidal model: peak picking ----------------------------------
    {
        auto x = mix(sr, 0.5, {{440, 0.5}, {880, 0.25}, {1320, 0.1}});
        auto peaks = pickPeaks(x, sr, 4096);
        CHECK(peaks.size() >= 3, "peaks found");
        CHECK(near(peaks[0].freqHz, 440, 3), "strongest peak 440");
        CHECK(near(peaks[0].magnitude, 0.5, 0.05), "peak magnitude ~ amp");
        bool has880 = false, has1320 = false;
        for (auto& p : peaks) {
            if (near(p.freqHz, 880, 4)) has880 = true;
            if (near(p.freqHz, 1320, 5)) has1320 = true;
        }
        CHECK(has880 && has1320, "harmonic peaks found");
        // Off-bin tone: parabolic interpolation beats bin resolution.
        auto y = mix(sr, 0.5, {{445.3, 0.6}});
        auto py = pickPeaks(y, sr, 2048);
        CHECK(!py.empty() && near(py[0].freqHz, 445.3, 2.0),
              "off-bin freq interpolated");
        CHECK(pickPeaks(std::vector<float>(4096, 0.0f), sr).empty(),
              "silence no peaks");
        CHECK(pickPeaks(x, 0).empty(), "invalid sr no peaks");
        CHECK(pickPeaks({}, sr).empty(), "empty no peaks");
        auto capped = pickPeaks(x, sr, 4096, 2);
        CHECK(capped.size() == 2, "maxPeaks cap");
        CHECK(peaks[0].bin > 0 && peaks[0].phaseRad >= -PI &&
              peaks[0].phaseRad <= PI, "peak bin/phase ranges");
        CHECK(peaksToJson(peaks).find("freqHz") != std::string::npos,
              "peaks json");
    }
    // ---- partial tracking + resynthesis -----------------------------------
    {
        auto x = mix(sr, 1.0, {{220, 0.5}, {440, 0.3}, {660, 0.15}});
        auto frames = analyzeFrames(x, sr, 2048, 512);
        CHECK(frames.size() > 80, "frame count");
        auto tracks = trackPartials(frames, 100.0, 5);
        CHECK(tracks.size() >= 3, "harmonic tracks");
        CHECK(near(tracks[0].meanFreqHz, 220, 3), "strongest track 220");
        CHECK(tracks[0].freqStdCents < 25, "stationary track stable");
        CHECK(tracks[0].length() > 60, "track spans most frames");
        CHECK(tracks[0].id == 0, "track ids assigned");
        auto resynth = resynthesizePartials(tracks, sr, x.size(), 2048);
        CHECK(resynth.size() == x.size(), "resynth length");
        double snr = snrDb(x, resynth, x.size() / 4, 3 * x.size() / 4);
        std::printf("  partial resynth interior SNR %.1f dB\n", snr);
        CHECK(snr > 30.0, "resynth interior SNR");
        CHECK(near(rmsOf(resynth), rmsOf(x), 0.05), "resynth rms close");
        // Chirp 440 -> 880: one long track follows it.
        std::vector<float> chirp(static_cast<std::size_t>(sr));
        double phase = 0;
        for (std::size_t i = 0; i < chirp.size(); ++i) {
            double f = 440.0 * std::pow(2.0, double(i) / chirp.size());
            phase += 2 * PI * f / sr;
            chirp[i] = float(0.5 * std::sin(phase));
        }
        auto ct = trackPartials(analyzeFrames(chirp, sr, 2048, 512), 150, 5);
        std::size_t longest = 0;
        for (auto& t : ct) longest = std::max(longest, t.length());
        CHECK(longest > 50, "chirp tracked as long partial");
        CHECK(trackPartials({}, 100, 2).empty(), "no frames no tracks");
        CHECK(resynthesizePartials({}, sr, 100).size() == 100,
              "empty resynth zeros");
        CHECK(tracks[0].startFrame() == 0 && tracks[0].endFrame() > 60,
              "track frame span");
        CHECK(tracksToJson(tracks).find("meanFreqHz") != std::string::npos,
              "tracks json");
    }
    // ---- LPC ---------------------------------------------------------------
    {
        // Vowel-like: impulse train through two formant resonators.
        std::vector<float> vowel(std::size_t(sr / 2), 0.0f);
        auto resonator = [&](double f, double bw, std::vector<float>& io) {
            double R = std::exp(-PI * bw / sr);
            double theta = 2 * PI * f / sr;
            double b0 = 1 - R, a1 = -2 * R * std::cos(theta), a2 = R * R;
            double y1 = 0, y2 = 0;
            for (auto& v : io) {
                double y = b0 * v - a1 * y1 - a2 * y2;
                y2 = y1; y1 = y; v = float(y);
            }
        };
        for (std::size_t i = 0; i < vowel.size(); i += std::size_t(sr / 120))
            vowel[i] = 1.0f;
        resonator(730, 80, vowel);
        resonator(1090, 90, vowel);
        double pk = 0;
        for (float v : vowel) pk = std::max(pk, double(std::abs(v)));
        for (auto& v : vowel) v = float(v / pk * 0.7);
        auto slice = std::span<const float>(vowel).subspan(4096, 8192);
        auto m = lpcAnalyze(slice, 18, 0.0);
        CHECK(m.valid && m.stable, "lpc stable");
        CHECK(m.order() == 18, "lpc order");
        bool reflOk = true;
        for (double k : m.reflection) reflOk &= std::abs(k) < 1.0;
        CHECK(reflOk, "reflection coeffs inside unit circle");
        CHECK(m.predictionGainDb > 5, "vowel prediction gain");
        auto formants = lpcFormants(m, sr, 4);
        CHECK(formants.size() >= 2, "formants found");
        bool f1 = false, f2 = false;
        for (auto& f : formants) {
            if (near(f.freqHz, 730, 130)) f1 = true;
            if (near(f.freqHz, 1090, 150)) f2 = true;
            CHECK(f.bandwidthHz > 0, "formant bandwidth positive");
        }
        CHECK(f1 && f2, "formants near 730/1090");
        // Exact inverse/synthesis round trip (shared zero history).
        auto resid = lpcResidual(slice, m);
        std::vector<float> sliceVec(slice.begin(), slice.end());
        auto recon = lpcSynthesize(resid, m);
        CHECK(snrDb(sliceVec, recon) > 60, "lpc round trip exact");
        CHECK(rmsOf(resid) < rmsOf(sliceVec), "residual smaller");
        // Pre-emphasis round trip too.
        auto mPre = lpcAnalyze(slice, 12, 0.97);
        auto reconPre = lpcSynthesize(lpcResidual(slice, mPre), mPre);
        CHECK(snrDb(sliceVec, reconPre) > 60, "lpc preemph round trip");
        // Pure tone: very predictable, spectrum peaks at the tone.
        auto tone = mix(sr, 0.25, {{1000, 0.5}});
        auto mt = lpcAnalyze(tone, 16);
        CHECK(mt.predictionGainDb > 15, "tone prediction gain high");
        auto spec = lpcSpectrumDb(mt, sr, 1024);
        int argmax = int(std::max_element(spec.begin(), spec.end()) -
                         spec.begin());
        double peakHz = double(argmax) / 1023 * sr / 2;
        CHECK(near(peakHz, 1000, 120), "lpc spectrum peak at tone");
        // Noise: low gain; silence: zero model.
        std::vector<float> nz(8192);
        for (auto& v : nz) v = float(0.3 * noise());
        auto mn = lpcAnalyze(nz, 16);
        CHECK(mn.stable && mn.predictionGainDb < 6, "noise low gain");
        auto ms = lpcAnalyze(std::vector<float>(4096, 0.0f), 16);
        CHECK(ms.valid && ms.gain == 0 && ms.stable, "silence lpc zero");
        CHECK(formants.size() < 2 || formants[0].freqHz < formants[1].freqHz,
              "formants ascending");
        CHECK(m.gain > 0 && m.gain < rmsOf(sliceVec), "lpc gain sane");
        CHECK(lpcToJson(m, formants).find("formants") != std::string::npos,
              "lpc json");
        CHECK(!explainModel({}, m, formants).empty(), "explain model");
    }
    // ---- auditory scales ---------------------------------------------------
    {
        CHECK(near(melToHz(hzToMel(1000)), 1000, 1e-6), "mel round trip");
        CHECK(near(hzToMel(1000), 999.99, 1.0), "mel 1000Hz ~1000 mel");
        CHECK(near(barkToHz(hzToBark(1000)), 1000, 2.0), "bark round trip");
        CHECK(near(erbRateToHz(hzToErbRate(2000)), 2000, 1e-6),
              "erb rate round trip");
        CHECK(near(erbBandwidthHz(1000), 132.6, 0.5), "erb bw at 1k");
        CHECK(hzToMel(2000) > hzToMel(1000), "mel monotone");
        CHECK(hzToBark(0) == 0 && hzToErbRate(0) == 0, "scales at zero");
    }
    // ---- gammatone ---------------------------------------------------------
    {
        auto x = mix(sr, 0.5, {{1000, 0.5}});
        GammatoneSpec gs;
        gs.channels = 32;
        auto g = gammatoneFilterbank(x, sr, gs);
        CHECK(g.valid && g.centerHz.size() == 32, "gammatone channels");
        CHECK(near(g.dominantHz, 1000, 180), "gammatone dominant ~1k");
        double domRms = g.bandRms[std::size_t(g.dominantChannel)];
        std::printf("  gammatone dominant %.0f Hz rms %.3f\n",
                    g.dominantHz, domRms);
        CHECK(domRms > 0.3 && domRms < 0.65, "gammatone envelope ~ amp");
        CHECK(g.envelopes[std::size_t(g.dominantChannel)].size() ==
                  x.size() / 64 + 1, "envelope decimation");
        // Far channel much quieter.
        CHECK(g.bandRms[0] < domRms * 0.3, "off channel quiet");
        // Stronger of two tones dominates.
        auto y = mix(sr, 0.5, {{300, 0.2}, {3000, 0.6}});
        auto g2 = gammatoneFilterbank(y, sr, gs);
        CHECK(near(g2.dominantHz, 3000, 500), "gammatone picks stronger");
        auto gSil = gammatoneFilterbank(
            std::vector<float>(4096, 0.0f), sr, gs);
        CHECK(gSil.valid && gSil.bandPeak[16] < 1e-9, "gammatone silence");
        CHECK(!gammatoneFilterbank({}, sr, gs).valid, "gammatone empty");
        CHECK(g.bandPeak[std::size_t(g.dominantChannel)] > 0.35,
              "gammatone envelope peak");
        CHECK(g.centerHz.front() < g.centerHz.back(), "gammatone centres ordered");
        CHECK(gammatoneToJson(g).find("dominantHz") != std::string::npos,
              "gammatone json");
    }
    // ---- MFCC ----------------------------------------------------------------
    {
        auto fb = melFilterbank(sr, 1024);
        CHECK(fb.size() == 26 && fb[0].size() == 513, "mel fb shape");
        bool nonneg = true, anyPos = false;
        for (auto& row : fb)
            for (double w : row) { nonneg &= w >= 0; anyPos |= w > 0; }
        CHECK(nonneg && anyPos, "mel fb weights");
        auto a = mix(sr, 0.5, {{440, 0.5}, {880, 0.2}});
        auto b = mix(sr, 0.5, {{440, 0.5}, {880, 0.2}});
        auto c = mix(sr, 0.5, {{3000, 0.5}, {5200, 0.2}});
        auto ma = computeMfcc(a, sr), mb = computeMfcc(b, sr),
             mc = computeMfcc(c, sr);
        CHECK(ma.valid && ma.frames[0].size() == 13, "mfcc coeffs");
        CHECK(ma.frames.size() > 30, "mfcc frames");
        CHECK(ma.delta.size() == ma.frames.size() &&
              ma.deltaDelta.size() == ma.frames.size(), "mfcc deltas shape");
        double dSame = mfccDistance(ma.frames, mb.frames);
        double dDiff = mfccDistance(ma.frames, mc.frames);
        CHECK(dSame >= 0 && dSame < 1e-9, "mfcc identical distance 0");
        CHECK(dDiff > 1.0, "mfcc different tones far");
        CHECK(mfccDistance({}, ma.frames) == -1, "mfcc distance invalid");
        // Silence: deltas ~ 0.
        auto mSil = computeMfcc(std::vector<float>(std::size_t(sr / 2), 0.0f), sr);
        double maxDelta = 0;
        for (auto& row : mSil.delta)
            for (double v : row) maxDelta = std::max(maxDelta, std::abs(v));
        CHECK(mSil.valid && maxDelta < 1e-6, "silence mfcc delta zero");
        // CMVN: zero mean, unit variance per coefficient.
        auto frames = ma.frames;
        applyCmvn(frames);
        double mean0 = 0, var1 = 0, mean1 = 0;
        for (auto& f : frames) { mean0 += f[0]; mean1 += f[1]; }
        mean0 /= double(frames.size()); mean1 /= double(frames.size());
        for (auto& f : frames) var1 += (f[1] - mean1) * (f[1] - mean1);
        var1 /= double(frames.size());
        CHECK(near(mean0, 0, 1e-9), "cmvn mean zero");
        CHECK(var1 < 1.01 && var1 > 0.5, "cmvn variance ~1 or degenerate");
        CHECK(ma.logMel.size() == ma.frames.size() &&
              ma.logMel[0].size() == 26, "log-mel shape");
        CHECK(ma.mean.size() == 13, "mfcc mean shape");
        CHECK(mfccToJson(ma).find("frames") != std::string::npos, "mfcc json");
        CHECK(!explainAuditory(gammatoneFilterbank(a, sr), ma).empty(),
              "explain auditory");
    }
    // ---- STFT / NMF ----------------------------------------------------------
    {
        auto x = mix(sr, 0.5, {{440, 0.4}, {990, 0.2}});
        auto spec = stft(x, sr, 1024, 256);
        CHECK(spec.valid && spec.bins() == 513, "stft shape");
        auto recon = istft(spec, spec.magnitude);
        double snr = snrDb(x, recon, 1024, x.size() - 1024);
        std::printf("  stft round trip SNR %.1f dB\n", snr);
        CHECK(snr > 40, "stft/istft reconstruction");
        CHECK(!stft({}, sr).valid, "stft empty invalid");

        // Exact rank-2 synthetic V.
        const std::size_t T = 40, F = 30;
        std::vector<std::vector<double>> V(T, std::vector<double>(F, 0.0));
        for (std::size_t t = 0; t < T; ++t)
            for (std::size_t f = 0; f < F; ++f) {
                double w1 = std::exp(-std::pow(double(f) - 6, 2) / 8);
                double w2 = std::exp(-std::pow(double(f) - 22, 2) / 8);
                double h1 = t < 20 ? 2.0 : 0.1;
                double h2 = t < 20 ? 0.1 : 3.0;
                V[t][f] = w1 * h1 + w2 * h2;
            }
        auto nmf = nmfDecompose(V, 2, 300);
        CHECK(nmf.valid, "nmf valid");
        std::printf("  nmf rank2 final rel err %.4f\n",
                    nmf.finalRelativeError);
        CHECK(nmf.finalRelativeError < 0.05, "nmf rank2 recovered");
        bool monotone = true;
        for (std::size_t i = 1; i < nmf.relativeError.size(); ++i)
            monotone &= nmf.relativeError[i] <=
                        nmf.relativeError[i - 1] + 1e-9;
        CHECK(monotone, "nmf error non-increasing");
        bool nonneg = true;
        for (auto& row : nmf.W) for (double v : row) nonneg &= v >= 0;
        for (auto& row : nmf.H) for (double v : row) nonneg &= v >= 0;
        CHECK(nonneg, "nmf factors non-negative");
        auto shares = nmfComponentShares(nmf);
        CHECK(shares.size() == 2 &&
              near(shares[0] + shares[1], 1.0, 1e-9), "nmf shares sum 1");
        auto rec = nmfReconstruct(nmf);
        CHECK(rec.size() == T && rec[0].size() == F, "nmf reconstruct shape");
        // Determinism.
        auto nmf2 = nmfDecompose(V, 2, 300);
        CHECK(near(nmf2.finalRelativeError, nmf.finalRelativeError, 1e-12),
              "nmf deterministic");
        // Component masks partition the energy roughly.
        auto m0 = nmfComponentMagnitude(V, nmf, 0);
        auto m1 = nmfComponentMagnitude(V, nmf, 1);
        double eV = 0, eM = 0;
        for (std::size_t t = 0; t < T; ++t)
            for (std::size_t f = 0; f < F; ++f) {
                eV += V[t][f];
                eM += m0[t][f] + m1[t][f];
            }
        CHECK(near(eM, eV, eV * 0.1), "nmf masks partition");
        CHECK(nmfComponentMagnitude(V, nmf, 5).empty(), "nmf bad component");
        CHECK(!nmfDecompose({}, 2).valid, "nmf empty invalid");
        auto nmfZero = nmfDecompose(
            std::vector<std::vector<double>>(4, std::vector<double>(5, 0.0)),
            2, 10);
        CHECK(nmfZero.valid && nmfZero.finalRelativeError == 0,
              "nmf zero matrix");
        CHECK(near(hoyerSparsity(std::vector<double>{1, 0, 0, 0}), 1, 1e-9),
              "hoyer one-hot");
        CHECK(near(hoyerSparsity(std::vector<double>{1, 1, 1, 1}), 0, 1e-9),
              "hoyer uniform");
        auto nmfK1 = nmfDecompose(V, 1, 200);
        CHECK(nmfK1.finalRelativeError > nmf.finalRelativeError + 0.05,
              "nmf K=1 worse than K=2 on rank-2");
        CHECK(nmfToJson(nmf).find("shares") != std::string::npos, "nmf json");
        CHECK(!explainNmf(nmf).empty(), "explain nmf");

        // Alternating tones separated by component render.
        std::vector<float> alt(std::size_t(sr), 0.0f);
        for (std::size_t i = 0; i < alt.size(); ++i) {
            double hz = i < alt.size() / 2 ? 440 : 1760;
            alt[i] = float(0.5 * std::sin(2 * PI * hz * double(i) / sr));
        }
        auto aspec = stft(alt, sr, 1024, 512);
        auto anmf = nmfDecompose(aspec.magnitude, 2, 150);
        CHECK(anmf.valid && anmf.finalRelativeError < 0.4,
              "nmf alternating tones fit");
        double bestRatio = 0;
        for (int k = 0; k < 2; ++k) {
            auto render = nmfRenderComponent(aspec, anmf, k);
            CHECK(render.size() == alt.size(), "nmf render length");
            double r1 = rmsOf(std::span<const float>(render).first(
                render.size() / 2));
            double r2 = rmsOf(std::span<const float>(render).subspan(
                render.size() / 2));
            bestRatio = std::max(bestRatio,
                                 std::max(r1, r2) / std::max(std::min(r1, r2), 1e-9));
        }
        std::printf("  nmf component half-energy ratio %.1f\n", bestRatio);
        CHECK(bestRatio > 3.0, "nmf component isolates one half");
    }
    // ---- DTW -----------------------------------------------------------------
    {
        std::vector<double> a(20), b;
        for (int i = 0; i < 20; ++i) a[std::size_t(i)] = std::sin(i * 0.5);
        auto same = dtw1d(a, a);
        CHECK(same.valid && near(same.totalCost, 0, 1e-12), "dtw identical");
        CHECK(same.path.size() == 20, "dtw diagonal path");
        // Time-stretched copy: each sample duplicated.
        for (double v : a) { b.push_back(v); b.push_back(v); }
        auto stretched = dtw1d(a, b);
        CHECK(stretched.valid && stretched.normalizedCost < 0.05,
              "dtw stretch low cost");
        CHECK(stretched.path.front() == std::make_pair(std::size_t(0),
                                                       std::size_t(0)),
              "dtw path start");
        CHECK(stretched.path.back().first == 19 &&
              stretched.path.back().second == 39, "dtw path end");
        bool monotone = true;
        for (std::size_t i = 1; i < stretched.path.size(); ++i)
            monotone &= stretched.path[i].first >= stretched.path[i - 1].first &&
                        stretched.path[i].second >= stretched.path[i - 1].second;
        CHECK(monotone, "dtw path monotone");
        // Different contour costs more.
        std::vector<double> c(20, 5.0);
        CHECK(dtw1d(a, c).normalizedCost > 3.0, "dtw different high cost");
        // Band too narrow for very different lengths => invalid.
        CHECK(!dtw1d(a, b, 0).valid, "dtw band unreachable");
        CHECK(dtw1d(a, b, 25).valid, "dtw wide band ok");
        CHECK(!dtw1d({}, a).valid, "dtw empty invalid");
        // Subsequence: pattern embedded at offset 30 in noise-ish ref.
        std::vector<std::vector<double>> query, ref;
        for (int i = 0; i < 10; ++i) query.push_back({double(i)});
        for (int i = 0; i < 60; ++i) ref.push_back({100.0 + (i % 7)});
        for (int i = 0; i < 10; ++i) ref[std::size_t(30 + i)] = {double(i)};
        auto sub = subsequenceDtw(query, ref);
        CHECK(sub.valid && sub.normalizedCost < 0.01, "subseq dtw found");
        CHECK(sub.path.front().second >= 28 &&
              sub.path.front().second <= 32, "subseq dtw offset ~30");
        CHECK(!subsequenceDtw(ref, query).valid, "subseq query longer");
        std::vector<std::vector<double>> fa{{0,0},{1,1},{2,2},{3,3}};
        auto multi = dtw(fa, fa);
        CHECK(multi.valid && near(multi.totalCost, 0, 1e-12),
              "dtw multivariate identical");
        CHECK(dtwToJson(same).find("pathLength") != std::string::npos,
              "dtw json");
    }
    // ---- HMM -------------------------------------------------------------------
    {
        HmmModel m;
        m.pi = {0.5, 0.5};
        m.A = {{0.9, 0.1}, {0.1, 0.9}};
        m.B = {{0.9, 0.1}, {0.1, 0.9}};
        std::vector<int> obs;
        for (int i = 0; i < 30; ++i) obs.push_back(i % 10 == 9 ? 1 : 0);
        for (int i = 0; i < 30; ++i) obs.push_back(i % 10 == 9 ? 0 : 1);
        double ll = hmmLogLikelihood(m, obs);
        CHECK(std::isfinite(ll) && ll < 0, "hmm loglik finite");
        auto path = hmmViterbi(m, obs);
        CHECK(path.size() == obs.size(), "viterbi length");
        CHECK(path[5] == 0 && path[55] == 1, "viterbi recovers blocks");
        int switches = 0;
        for (std::size_t i = 1; i < path.size(); ++i)
            switches += path[i] != path[i - 1];
        CHECK(switches <= 3, "viterbi few switches");
        // Baum-Welch from a perturbed start improves likelihood.
        HmmModel init;
        init.pi = {0.5, 0.5};
        init.A = {{0.7, 0.3}, {0.3, 0.7}};
        init.B = {{0.6, 0.4}, {0.4, 0.6}};
        auto bw = baumWelch(init, obs, 30);
        CHECK(bw.valid, "baum-welch valid");
        bool mono = true;
        for (std::size_t i = 1; i < bw.logLikelihood.size(); ++i)
            mono &= bw.logLikelihood[i] >= bw.logLikelihood[i - 1] - 1e-6;
        CHECK(mono, "baum-welch loglik non-decreasing");
        CHECK(bw.logLikelihood.back() > bw.logLikelihood.front() + 1.0,
              "baum-welch improves");
        double rowSum = bw.model.A[0][0] + bw.model.A[0][1];
        CHECK(near(rowSum, 1.0, 1e-9), "baum-welch rows normalised");
        CHECK(bw.model.B[0][0] > 0.7, "baum-welch learns emissions");
        // Invalid inputs.
        CHECK(!std::isfinite(hmmLogLikelihood(m, {0, 5})), "hmm bad symbol");
        CHECK(hmmViterbi(m, {}).empty(), "viterbi empty");
        HmmModel bad = m;
        bad.A[0][0] = -1;
        CHECK(!hmmNormalize(bad), "hmm normalize rejects negative");
        HmmModel unnorm = m;
        unnorm.pi = {2, 2};
        CHECK(hmmNormalize(unnorm) && near(unnorm.pi[0], 0.5, 1e-9),
              "hmm normalize pi");
        CHECK(hmmToJson(m, ll).find("logLikelihood") != std::string::npos,
              "hmm json");
        CHECK(!explainAlign(dtw1d(std::vector<double>{1, 2},
                                  std::vector<double>{1, 2}), path).empty(),
              "explain align");
        // Label smoothing removes a single-frame flip.
        std::vector<std::vector<double>> scores(11, {2.0, 0.0});
        scores[5] = {0.0, 2.5};  // one-frame glitch
        auto smoothed = smoothLabels(scores, 3.0);
        CHECK(smoothed.size() == 11 &&
              std::all_of(smoothed.begin(), smoothed.end(),
                          [](int v) { return v == 0; }),
              "smoothLabels removes glitch");
        auto raw = smoothLabels(scores, 0.0);
        CHECK(raw[5] == 1, "smoothLabels no bonus keeps glitch");
        CHECK(smoothLabels({}, 1).empty(), "smoothLabels empty");
    }
    // ---- Kalman ------------------------------------------------------------------
    {
        // Noisy ramp: smoothed RMSE beats raw.
        std::vector<double> obs;
        for (int i = 0; i < 100; ++i)
            obs.push_back(0.1 * i + 0.3 * noise());
        auto smoothed = kalmanSmooth(obs, 1.0, 0.001, 0.09);
        double rawErr = 0, smErr = 0;
        for (int i = 0; i < 100; ++i) {
            rawErr += std::pow(obs[std::size_t(i)] - 0.1 * i, 2);
            smErr += std::pow(smoothed[std::size_t(i)] - 0.1 * i, 2);
        }
        std::printf("  kalman raw RMSE %.3f smoothed %.3f\n",
                    std::sqrt(rawErr / 100), std::sqrt(smErr / 100));
        CHECK(smErr < rawErr * 0.6, "kalman smooth improves RMSE");
        CHECK(near(smoothed.back(), 9.9, 0.5), "kalman tracks ramp end");
        // Constant signal stays put.
        auto flat = kalmanSmooth(std::vector<double>(20, 3.0), 1.0, 0.001,
                                 0.01);
        CHECK(near(flat.back(), 3.0, 1e-6), "kalman constant");
        CHECK(kalmanSmooth({}).empty(), "kalman empty");
        // Online filter + outlier gate.
        Kalman1D kf(0.0, 0.0, 0.01, 0.01);
        for (int i = 0; i < 50; ++i) {
            kf.predict(1.0, 0.001);
            kf.update(0.2 * (i + 1), 0.01);
        }
        CHECK(near(kf.position(), 10.0, 0.5), "kalman online position");
        CHECK(near(kf.velocity(), 0.2, 0.05), "kalman online velocity");
        double before = kf.position();
        kf.predict(1.0, 0.001);
        bool accepted = kf.update(before + 100.0, 0.01, 4.0);
        CHECK(!accepted, "kalman gate rejects outlier");
        CHECK(std::abs(kf.position() - before) < 1.0,
              "kalman state survives outlier");
        CHECK(kf.positionVariance() > 0, "kalman variance positive");
        Kalman1D kf2(5.0, 0.0, 1.0, 1.0);
        CHECK(kf2.update(5.1, 0.1, 4.0), "kalman accepts normal obs");
    }
    // ---- session -------------------------------------------------------------------
    {
        Session14 session(sr);
        auto x = mix(sr, 1.0, {{220, 0.45}, {440, 0.25}, {660, 0.12}});
        auto r = session.analyze(x);
        CHECK(r.valid, "session valid");
        CHECK(!r.tracks.empty(), "session tracks");
        CHECK(r.gammatone.valid && r.mfcc.valid && r.nmf.valid,
              "session sub-analyses");
        CHECK(hasIntent(r, "tonal-partials"), "session tonal intent");
        CHECK(hasIntent(r, "reactive-ok"), "session reactive intent");
        CHECK(r.diagnosticsJson.find("previewOnly") != std::string::npos,
              "session json previewOnly");
        CHECK(!session.explain(r).empty(), "session explain");
        auto sil = session.analyze(std::vector<float>(std::size_t(sr), 0.0f));
        CHECK(!sil.valid && hasIntent(sil, "hold-safe"),
              "session silence hold-safe");
        auto shorty = session.analyze(std::vector<float>(100, 0.5f));
        CHECK(hasIntent(shorty, "hold-safe"), "session short hold-safe");
        auto clip = mix(sr, 0.5, {{440, 1.0}});
        auto rc = session.analyze(clip);
        CHECK(hasIntent(rc, "clipping-risk"), "session clipping intent");
        std::vector<float> nz(static_cast<std::size_t>(sr));
        for (auto& v : nz) v = float(0.3 * noise());
        auto rn = session.analyze(nz);
        std::printf("  session noise lpc gain %.1f dB tracks %zu\n",
                    rn.lpc.predictionGainDb, rn.tracks.size());
        CHECK(hasIntent(rn, "broadband-noise") ||
              !hasIntent(rn, "tonal-partials"),
              "session noise not tonal");
        Session14 badSr(0);
        CHECK(hasIntent(badSr.analyze(x), "hold-safe"), "session bad sr");
    }

    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::printf("audio14: %d passed, %d failed (%.0f ms)\n", g_pass, g_fail,
                ms);
    return g_fail == 0 ? 0 : 1;
}
