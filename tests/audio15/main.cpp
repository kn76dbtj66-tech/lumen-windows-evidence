// LUMEN audio15 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio15/*.cpp
//       tests/audio15/main.cpp -o /tmp/audio15_tests
#include "lumen/audio15/audio15.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
#include <vector>
using namespace lumen::audio15;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) {
    return std::abs(a - b) <= tol;
}
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 987654321;
static double uni() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 16777216.0;
}
static double gauss() {
    double u1 = std::max(uni(), 1e-12), u2 = uni();
    return std::sqrt(-2.0 * std::log(u1)) * std::cos(2 * PI * u2);
}
static std::vector<float> sine(int sr, double dur, double hz, double amp) {
    std::vector<float> x(std::size_t(dur * sr));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = float(amp * std::sin(2 * PI * hz * double(i) / sr));
    return x;
}
static double rmsSpan(std::span<const float> x, std::size_t lo = 0,
                      std::size_t hi = 0) {
    if (hi == 0 || hi > x.size()) hi = x.size();
    double s = 0;
    for (std::size_t i = lo; i < hi; ++i) s += double(x[i]) * x[i];
    return hi > lo ? std::sqrt(s / double(hi - lo)) : 0;
}
static bool hasIntent(const Session15Report& r, const char* kind) {
    for (const auto& i : r.intents)
        if (i.kind == kind && i.previewOnly) return true;
    return false;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int sr = 44100;

    // ---- fractional delay -------------------------------------------------
    {
        auto x = sine(sr, 0.5, 440, 0.5);
        auto y = fractionalDelay(x, 10.5, 64);
        double err = 0;
        std::size_t cnt = 0;
        for (std::size_t i = 200; i < x.size() - 200; ++i) {
            const double ref =
                0.5 * std::sin(2 * PI * 440 * (double(i) - 10.5) / sr);
            err += (y[i] - ref) * (y[i] - ref);
            ++cnt;
        }
        CHECK(std::sqrt(err / cnt) < 1e-3, "sinc frac delay accurate");
        auto dc = fractionalDelay(std::vector<float>(1000, 0.7f), 3.25);
        CHECK(near(dc[500], 0.7, 1e-6), "frac delay DC exact");
        std::vector<float> imp(200, 0.0f);
        imp[50] = 1.0f;
        auto di = fractionalDelay(imp, 20.0);
        CHECK(di[70] > 0.99f && std::abs(di[69]) < 0.01f,
              "integer delay shifts impulse");
        auto adv = fractionalDelay(x, -5.5, 64);
        double e2 = 0;
        cnt = 0;
        for (std::size_t i = 200; i < x.size() - 200; ++i) {
            const double ref =
                0.5 * std::sin(2 * PI * 440 * (double(i) + 5.5) / sr);
            e2 += (adv[i] - ref) * (adv[i] - ref);
            ++cnt;
        }
        CHECK(std::sqrt(e2 / cnt) < 1e-3, "negative delay advances");
        auto f = farrowDelay(x, 10.5, 3);
        double e3 = 0;
        cnt = 0;
        for (std::size_t i = 200; i < x.size() - 200; ++i) {
            const double ref =
                0.5 * std::sin(2 * PI * 440 * (double(i) - 10.5) / sr);
            e3 += (f[i] - ref) * (f[i] - ref);
            ++cnt;
        }
        CHECK(std::sqrt(e3 / cnt) < 0.01, "farrow cubic delay close");
        CHECK(fractionalDelay({}, 1.5).empty(), "frac delay empty");
    }

    // ---- resampling -------------------------------------------------------
    {
        auto x = sine(sr, 1.0, 1000, 0.8);
        auto down = resampleSinc(x, sr, 22050);
        CHECK(down.valid && down.samples.size() == 22050, "downsample length");
        CHECK(near(rmsSpan(down.samples, 1000, 21050), 0.8 / std::sqrt(2),
                   0.01),
              "downsample preserves level");
        double err = 0;
        std::size_t cnt = 0;
        for (std::size_t i = 1000; i < 21050; ++i) {
            const double ref =
                0.8 * std::sin(2 * PI * 1000 * double(i) / 22050);
            err += (down.samples[i] - ref) * (down.samples[i] - ref);
            ++cnt;
        }
        CHECK(std::sqrt(err / cnt) < 0.01, "downsample phase/freq correct");
        auto up = resampleSinc(down.samples, 22050, sr);
        CHECK(up.valid && up.samples.size() == 44100, "upsample length");
        CHECK(near(rmsSpan(up.samples, 2000, 42000), 0.8 / std::sqrt(2), 0.01),
              "upsample preserves level");
        // Anti-alias: 18 kHz must not fold back when going to 22050.
        auto hf = sine(sr, 0.5, 18000, 0.8);
        auto hfDown = resampleSinc(hf, sr, 22050);
        CHECK(rmsSpan(hfDown.samples, 1000, 10000) < 0.05,
              "anti-alias filter suppresses foldback");
        auto dc = resampleSinc(std::vector<float>(4410, 0.5f), sr, 16000);
        CHECK(near(dc.samples[dc.samples.size() / 2], 0.5, 1e-5),
              "resample DC exact");
        CHECK(!resampleSinc(x, 0, 16000).valid, "resample invalid rate");
        CHECK(!explainResample(down).empty() &&
                  down.diagnosticsJson.find("22050") != std::string::npos,
              "resample json/explain");
    }

    // ---- quantization -----------------------------------------------------
    {
        auto x = sine(sr, 1.0, 997, 0.99);
        auto q16 = quantize(x, 16, DitherMode::None);
        CHECK(q16.valid && q16.snrDb > 94 && q16.snrDb < 102,
              "16-bit SNR near theory");
        CHECK(q16.maxAbsError <= q16.step / 2 + 1e-9,
              "undithered max error half LSB");
        auto q8 = quantize(x, 8, DitherMode::None);
        CHECK(q8.snrDb > 44 && q8.snrDb < 54, "8-bit SNR near theory");
        CHECK(near(theoreticalSnrDb(16), 98.09, 0.1), "theory formula");
        auto qt = quantize(x, 16, DitherMode::Tpdf);
        CHECK(qt.snrDb > 88 && qt.snrDb < q16.snrDb,
              "TPDF costs a few dB");
        auto sil = quantize(std::vector<float>(1000, 0.0f), 16,
                            DitherMode::NoiseShape2);
        CHECK(std::all_of(sil.codes.begin(), sil.codes.end(),
                          [](std::int32_t c) { return c >= -6 && c <= 6; }),
              "noise-shaped silence idles within a few LSB");
        auto silT = quantize(std::vector<float>(4000, 0.0f), 16,
                             DitherMode::Tpdf);
        CHECK(std::all_of(silT.codes.begin(), silT.codes.end(),
                          [](std::int32_t c) { return c >= -1 && c <= 1; }),
              "TPDF silence within 1 LSB");
        // Noise shaping: in-band error spectrum must drop (Goertzel at a
        // non-harmonic frequency; a moving average would leak the HF
        // shaped noise through its sidelobes and hide the effect).
        auto low = sine(sr, 1.0, 100, 0.9);
        auto goertzelErr = [&](const QuantizeResult& q, double hz) {
            double re = 0, im = 0;
            for (std::size_t i = 0; i < low.size(); ++i) {
                const double e = double(low[i]) - q.samples[i];
                const double ph = 2 * PI * hz * double(i) / sr;
                re += e * std::cos(ph);
                im -= e * std::sin(ph);
            }
            return std::hypot(re, im) / double(low.size());
        };
        // Reference is TPDF (white error): undithered sine error is
        // purely harmonic, so an off-harmonic bin would read ~0.
        const auto qNone = quantize(low, 8, DitherMode::Tpdf);
        const auto qNs1 = quantize(low, 8, DitherMode::NoiseShape1);
        const auto qNs2 = quantize(low, 8, DitherMode::NoiseShape2);
        CHECK(goertzelErr(qNs1, 317) < goertzelErr(qNone, 317),
              "NS1 pushes error out of band");
        CHECK(goertzelErr(qNs2, 317) < goertzelErr(qNs1, 317),
              "NS2 pushes error further");
        CHECK(goertzelErr(qNs2, 15000) > goertzelErr(qNone, 15000),
              "NS2 error reappears at HF");
        auto clip = quantize(std::vector<float>{1.5f, -1.5f, 0.5f}, 16,
                             DitherMode::None);
        CHECK(clip.clipped == 2 && clip.codes[0] == 32767 &&
                  clip.codes[1] == -32768,
              "clipping counted and saturated");
        CHECK(!quantize(x, 1, DitherMode::None).valid, "bits too small");
        CHECK(!explainQuantize(q16).empty(), "quantize explain");
    }

    // ---- PCA / whitening --------------------------------------------------
    {
        Matrix15 data;
        for (int i = 0; i < 500; ++i) {
            const double t = gauss();
            data.push_back({t, 2.0 * t + 0.05 * gauss(), 0.1 * gauss()});
        }
        auto p = pca(data);
        CHECK(p.valid && p.components.size() == 3, "pca shapes");
        CHECK(p.eigenvalues[0] >= p.eigenvalues[1] &&
                  p.eigenvalues[1] >= p.eigenvalues[2],
              "eigenvalues descending");
        CHECK(p.explainedRatio[0] > 0.95, "first PC dominates");
        double sumRatio = 0;
        for (double v : p.explainedRatio) sumRatio += v;
        CHECK(near(sumRatio, 1.0, 1e-9), "explained ratios sum to 1");
        // Projected sample variance equals the eigenvalue.
        double mean0 = 0;
        for (auto& row : p.projected) mean0 += row[0];
        mean0 /= data.size();
        double var0 = 0;
        for (auto& row : p.projected) var0 += (row[0] - mean0) * (row[0] - mean0);
        var0 /= double(data.size() - 1);
        CHECK(near(var0, p.eigenvalues[0], 1e-6 * p.eigenvalues[0] + 1e-9),
              "projected variance = eigenvalue");
        // Components orthonormal.
        double dot01 = 0, n0 = 0;
        for (int j = 0; j < 3; ++j) {
            dot01 += p.components[0][j] * p.components[1][j];
            n0 += p.components[0][j] * p.components[0][j];
        }
        CHECK(near(dot01, 0, 1e-9) && near(n0, 1, 1e-9), "PCs orthonormal");
        auto p2 = pca(data, 2);
        CHECK(p2.projected[0].size() == 2, "pca component cap");
        auto w = whiten(data);
        CHECK(w.size() == data.size() && w[0].size() == 3, "whiten shape");
        double cov01 = 0, varW = 0;
        for (auto& row : w) {
            cov01 += row[0] * row[1];
            varW += row[0] * row[0];
        }
        cov01 /= double(data.size() - 1);
        varW /= double(data.size() - 1);
        CHECK(near(varW, 1.0, 0.02) && std::abs(cov01) < 0.02,
              "whitened covariance ~ identity");
        CHECK(!pca({{1, 2}}).valid, "pca too few rows");
        CHECK(!explainPca(p).empty(), "pca explain");
    }

    // ---- FastICA ----------------------------------------------------------
    {
        const int n = 4000;
        std::vector<double> s1(n), s2(n);
        Matrix15 mix(n);
        for (int i = 0; i < n; ++i) {
            s1[i] = std::sin(2 * PI * 3 * i / n);            // smooth
            s2[i] = (std::sin(2 * PI * 17 * i / n) > 0 ? 1 : -1);  // square
            mix[i] = {s1[i] + 0.6 * s2[i], 0.5 * s1[i] + s2[i]};
        }
        auto ica = fastIca(mix, 2);
        CHECK(ica.valid && ica.sources.size() == std::size_t(n), "ica shapes");
        auto corr = [&](const std::vector<double>& a, int col) {
            double ma = 0, mb = 0;
            for (int i = 0; i < n; ++i) { ma += a[i]; mb += ica.sources[i][col]; }
            ma /= n; mb /= n;
            double num = 0, da = 0, db = 0;
            for (int i = 0; i < n; ++i) {
                num += (a[i] - ma) * (ica.sources[i][col] - mb);
                da += (a[i] - ma) * (a[i] - ma);
                db += (ica.sources[i][col] - mb) * (ica.sources[i][col] - mb);
            }
            return std::abs(num / std::sqrt(da * db));
        };
        const double c1 = std::max(corr(s1, 0), corr(s1, 1));
        const double c2 = std::max(corr(s2, 0), corr(s2, 1));
        CHECK(c1 > 0.95, "ica recovers sine source");
        CHECK(c2 > 0.95, "ica recovers square source");
        // Reconstruction mean + sources * mixing^T ~= data (k == dims).
        double err = 0;
        for (int i = 0; i < n; i += 13)
            for (int d = 0; d < 2; ++d) {
                double rec = ica.mean[d];
                for (int c = 0; c < 2; ++c) rec += ica.sources[i][c] * ica.mixing[d][c];
                err = std::max(err, std::abs(rec - mix[i][d]));
            }
        CHECK(err < 1e-6, "ica mixing reconstructs data");
        CHECK(!fastIca(mix, 3).valid, "ica too many components");
        CHECK(!explainIca(ica).empty(), "ica explain");
    }

    // ---- k-means / GMM ----------------------------------------------------
    {
        Matrix15 blobs;
        std::vector<int> truth;
        for (int i = 0; i < 300; ++i) {
            blobs.push_back({-3 + 0.4 * gauss(), 0.4 * gauss()});
            truth.push_back(0);
            blobs.push_back({3 + 0.4 * gauss(), 2 + 0.4 * gauss()});
            truth.push_back(1);
        }
        auto km = kmeans(blobs, 2);
        CHECK(km.valid && km.centroids.size() == 2, "kmeans shapes");
        const double dA = std::hypot(km.centroids[0][0] + 3, km.centroids[0][1]);
        const double dB = std::hypot(km.centroids[1][0] - 3, km.centroids[1][1] - 2);
        const double dA2 = std::hypot(km.centroids[1][0] + 3, km.centroids[1][1]);
        const double dB2 = std::hypot(km.centroids[0][0] - 3, km.centroids[0][1] - 2);
        CHECK(std::min(dA + dB, dA2 + dB2) < 0.3, "kmeans centroids recovered");
        CHECK(km.meanSilhouette > 0.6, "kmeans silhouette high");
        auto km1 = kmeans(blobs, 1);
        CHECK(km.inertia < km1.inertia * 0.2, "k=2 inertia much lower");
        auto kmAgain = kmeans(blobs, 2);
        CHECK(kmAgain.labels == km.labels, "kmeans deterministic");
        CHECK(!kmeans(blobs, 0).valid, "kmeans k=0 invalid");
        CHECK(!explainKMeans(km).empty(), "kmeans explain");

        Matrix15 oneD;
        std::vector<int> truth1;
        for (int i = 0; i < 400; ++i) {
            oneD.push_back({-2 + 0.5 * gauss()});
            truth1.push_back(0);
        }
        for (int i = 0; i < 600; ++i) {
            oneD.push_back({3 + 1.0 * gauss()});
            truth1.push_back(1);
        }
        auto g = gmm(oneD, 2);
        CHECK(g.valid && g.means.size() == 2, "gmm shapes");
        const int lo = g.means[0][0] < g.means[1][0] ? 0 : 1;
        CHECK(near(g.means[lo][0], -2, 0.2), "gmm low mean");
        CHECK(near(g.means[1 - lo][0], 3, 0.2), "gmm high mean");
        CHECK(near(g.weights[lo], 0.4, 0.07), "gmm weight");
        CHECK(near(std::sqrt(g.variances[lo][0]), 0.5, 0.12), "gmm sd");
        bool mono = true;
        for (std::size_t i = 1; i < g.logLikelihoodHistory.size(); ++i)
            if (g.logLikelihoodHistory[i] <
                g.logLikelihoodHistory[i - 1] - 1e-6)
                mono = false;
        CHECK(mono, "gmm log-likelihood non-decreasing");
        int correct = 0;
        for (std::size_t i = 0; i < oneD.size(); ++i)
            if ((g.labels[i] == lo) == (truth1[i] == 0)) ++correct;
        CHECK(double(correct) / oneD.size() > 0.92, "gmm labels accurate");
        double wsum = g.weights[0] + g.weights[1];
        CHECK(near(wsum, 1.0, 1e-9), "gmm weights sum to 1");
        CHECK(!gmm(oneD, 0).valid, "gmm k=0 invalid");
        CHECK(!explainGmm(g).empty(), "gmm explain");
    }

    // ---- entropy / Huffman ------------------------------------------------
    {
        std::vector<int> coin;
        for (int i = 0; i < 1000; ++i) coin.push_back(i % 2);
        CHECK(near(shannonEntropyBits(coin), 1.0, 1e-9), "coin entropy 1 bit");
        CHECK(near(shannonEntropyBits(std::vector<int>(100, 7)), 0.0, 1e-12),
              "constant entropy 0");
        std::vector<int> skewed;
        for (int i = 0; i < 5000; ++i) {
            const double u = uni();
            skewed.push_back(u < 0.7 ? 0 : u < 0.85 ? 1 : u < 0.93 ? 2
                             : u < 0.97 ? 3 : 4);
        }
        auto h = huffmanEncode(skewed);
        CHECK(h.valid, "huffman valid");
        CHECK(h.bitsPerSymbol >= h.entropyBits - 1e-9 &&
                  h.bitsPerSymbol < h.entropyBits + 1.0,
              "huffman within 1 bit of entropy");
        double kraft = 0;
        for (auto& c : h.codes) kraft += std::pow(2.0, -c.length);
        CHECK(kraft <= 1.0 + 1e-9, "huffman Kraft inequality");
        CHECK(huffmanDecode(h.stream, h.codes, skewed.size()) == skewed,
              "huffman round trip");
        std::vector<int> neg = {-5, 100, -5, -5, 42, 100, -5};
        auto hn = huffmanEncode(neg);
        CHECK(huffmanDecode(hn.stream, hn.codes, neg.size()) == neg,
              "huffman negative symbols");
        auto h1 = huffmanEncode(std::vector<int>(50, 9));
        CHECK(huffmanDecode(h1.stream, h1.codes, 50) ==
                  std::vector<int>(50, 9),
              "huffman single symbol");
        CHECK(!huffmanEncode({}).valid, "huffman empty invalid");
        CHECK(huffmanDecode(h.stream, h.codes, skewed.size() + 100).empty(),
              "huffman truncated stream rejected");
        CHECK(!explainHuffman(h).empty(), "huffman explain");
    }

    // ---- Rice -------------------------------------------------------------
    {
        std::vector<std::uint32_t> vals;
        for (int i = 0; i < 2000; ++i)
            vals.push_back(std::uint32_t(std::abs(gauss()) * 4));
        for (int k : {0, 1, 3, 6}) {
            auto enc = riceEncode(vals, k);
            CHECK(riceDecode(enc, k, vals.size()) == vals, "rice round trip");
        }
        const int kOpt = optimalRiceK(vals);
        auto encOpt = riceEncode(vals, kOpt);
        CHECK(encOpt.bitLength < riceEncode(vals, 0).bitLength &&
                  encOpt.bitLength <= riceEncode(vals, 8).bitLength,
              "optimal rice k beats extremes");
        bool zz = true;
        for (std::int32_t v : {-100000, -2, -1, 0, 1, 2, 100000})
            if (zigzagDecode(zigzagEncode(v)) != v) zz = false;
        CHECK(zz, "zigzag round trip");
        CHECK(zigzagEncode(-1) == 1 && zigzagEncode(1) == 2, "zigzag mapping");
    }

    // ---- arithmetic coding --------------------------------------------------
    {
        std::vector<int> skewed;
        for (int i = 0; i < 5000; ++i) {
            const double u = uni();
            skewed.push_back(u < 0.7 ? 0 : u < 0.85 ? 1 : u < 0.93 ? 2
                             : u < 0.97 ? 3 : 4);
        }
        auto a = arithmeticEncode(skewed, 5);
        CHECK(a.valid, "arithmetic valid");
        CHECK(arithmeticDecode(a) == skewed, "arithmetic round trip");
        const double ent = shannonEntropyBits(skewed);
        CHECK(a.bitsPerSymbol < ent + 0.05 && a.bitsPerSymbol > ent - 0.05,
              "arithmetic near entropy bound");
        auto h = huffmanEncode(skewed);
        CHECK(a.bitsPerSymbol <= h.bitsPerSymbol + 0.01,
              "arithmetic beats/matches huffman");
        std::vector<int> uniform;
        for (int i = 0; i < 8000; ++i) uniform.push_back(int(uni() * 256) % 256);
        auto au = arithmeticEncode(uniform, 256);
        CHECK(arithmeticDecode(au) == uniform, "arithmetic uniform round trip");
        CHECK(au.bitsPerSymbol > 7.8 && au.bitsPerSymbol < 8.2,
              "uniform bytes ~8 bits/symbol");
        auto a1 = arithmeticEncode(std::vector<int>(100, 0), 1);
        CHECK(arithmeticDecode(a1) == std::vector<int>(100, 0),
              "arithmetic single symbol");
        CHECK(!arithmeticEncode(std::vector<int>{0, 5}, 3).valid,
              "arithmetic out-of-alphabet rejected");
        CHECK(!explainArithmetic(a).empty(), "arithmetic explain");
    }

    // ---- LZ77 ---------------------------------------------------------------
    {
        std::string text;
        for (int i = 0; i < 60; ++i)
            text += "LUMEN director preview look chase strobe blackout ";
        std::vector<std::uint8_t> bytes(text.begin(), text.end());
        auto lz = lz77Tokenize(bytes);
        CHECK(lz.valid && lz77Detokenize(lz.tokens) == bytes, "lz round trip");
        CHECK(lz.estimatedBytes < bytes.size() / 3, "lz compresses repeats");
        std::vector<std::uint8_t> rnd(3000);
        for (auto& b : rnd) b = std::uint8_t(uni() * 256);
        auto lzR = lz77Tokenize(rnd);
        CHECK(lz77Detokenize(lzR.tokens) == rnd, "lz random round trip");
        std::vector<std::uint8_t> run(1000, 'A');
        auto lzRun = lz77Tokenize(run);
        CHECK(lz77Detokenize(lzRun.tokens) == run &&
                  lzRun.tokens.size() < 10,
              "lz overlapping match run");
        CHECK(lz77Tokenize({}).tokens.empty(), "lz empty");
        CHECK(!explainLz(lz).empty(), "lz explain");
    }

    // ---- Butterworth SOS ----------------------------------------------------
    {
        const double fs = 48000;
        auto lp = butterworth(4, 1000, fs);
        CHECK(lp.valid && lp.sections.size() == 2, "butterworth LP sections");
        CHECK(near(freqResponse(lp, 0).magnitudeDb, 0.0, 0.01), "LP DC unity");
        CHECK(near(freqResponse(lp, 1000).magnitudeDb, -3.0103, 0.05),
              "LP -3dB at cutoff");
        CHECK(freqResponse(lp, 10000).magnitudeDb < -70,
              "LP stopband slope order 4");
        CHECK(freqResponse(lp, 100).magnitudeDb > -0.05, "LP passband flat");
        auto hp = butterworth(4, 1000, fs, true);
        CHECK(near(freqResponse(hp, 1000).magnitudeDb, -3.0103, 0.05),
              "HP -3dB at cutoff");
        CHECK(freqResponse(hp, 100).magnitudeDb < -70, "HP stopband");
        CHECK(freqResponse(hp, 20000).magnitudeDb > -0.1, "HP passband");
        bool allStable = true;
        for (int order = 1; order <= 12; ++order) {
            auto f = butterworth(order, 5000, fs, order % 2 == 0);
            if (!f.valid || f.maxPoleRadius >= 1.0) allStable = false;
            if (int(f.sections.size()) != (order + 1) / 2) allStable = false;
        }
        CHECK(allStable, "orders 1..12 stable, section count");
        CHECK(!butterworth(4, 24000, fs).valid, "cutoff at Nyquist invalid");
        CHECK(!butterworth(0, 1000, fs).valid, "order 0 invalid");
        const double gd2 = freqResponse(butterworth(2, 1000, fs), 0)
                               .groupDelaySamples;
        const double gd8 = freqResponse(butterworth(8, 1000, fs), 0)
                               .groupDelaySamples;
        CHECK(gd2 > 0 && gd8 > gd2, "group delay positive, grows with order");
        // Time domain: sine at cutoff settles to 1/sqrt(2) amplitude.
        auto x = sine(int(fs), 0.5, 1000, 1.0);
        SosProcessor15 proc(lp);
        auto y = proc.process(x);
        CHECK(near(rmsSpan(y, y.size() / 2) * std::sqrt(2), 0.7071, 0.01),
              "LP sine at cutoff amplitude");
        // Block processing identical to whole buffer.
        SosProcessor15 blockProc(lp);
        std::vector<float> blocked;
        for (std::size_t off = 0; off < x.size(); off += 333) {
            const std::size_t len = std::min<std::size_t>(333, x.size() - off);
            auto part = blockProc.process(
                std::span<const float>(x).subspan(off, len));
            blocked.insert(blocked.end(), part.begin(), part.end());
        }
        CHECK(blocked == y, "SOS block == whole buffer");
        // Step response settles at 1.
        SosProcessor15 stepProc(lp);
        auto step = stepProc.process(std::vector<float>(48000, 1.0f));
        CHECK(near(step.back(), 1.0, 1e-6), "LP step settles to 1");
        CHECK(!explainSos(lp).empty() &&
                  lp.diagnosticsJson.find("maxPoleRadius") != std::string::npos,
              "sos json/explain");
    }

    // ---- SVF ------------------------------------------------------------------
    {
        StateVariable15 svf(48000, 1000, 0.7071);
        StateVariable15::Outputs o;
        for (int i = 0; i < 48000; ++i) o = svf.processSample(1.0);
        CHECK(near(o.low, 1.0, 1e-6) && near(o.high, 0.0, 1e-6) &&
                  near(o.notch, 1.0, 1e-6),
              "SVF DC outputs");
        // Bandpass peaks near cutoff: compare band RMS at fc vs far away.
        auto bandRms = [](double hz) {
            StateVariable15 s(48000, 1000, 4.0);
            double e = 0;
            int cnt = 0;
            for (int i = 0; i < 48000; ++i) {
                auto out = s.processSample(
                    std::sin(2 * PI * hz * i / 48000));
                if (i > 24000) { e += out.band * out.band; ++cnt; }
            }
            return std::sqrt(e / cnt);
        };
        CHECK(bandRms(1000) > 3 * bandRms(100), "SVF band peaks at cutoff");
        // Sweep opening up lets a 5 kHz tone through by the end.
        auto tone = sine(48000, 1.0, 5000, 0.8);
        auto swept = svfSweepLowpass(tone, 48000, 200, 12000, 0.7071);
        CHECK(rmsSpan(swept, 40000) > 5 * rmsSpan(swept, 1000, 8000),
              "SVF sweep opens up");
        bool finite = true;
        for (float v : swept) finite = finite && std::isfinite(v);
        CHECK(finite, "SVF sweep finite");
        CHECK(onePoleAlpha(0, 48000) == 0 &&
                  onePoleAlpha(100, 48000) < onePoleAlpha(1000, 48000) &&
                  onePoleAlpha(1000, 48000) < 1.0,
              "one-pole alpha monotonic");
    }

    // ---- session --------------------------------------------------------------
    {
        Session15 sess(sr);
        auto sil = sess.analyze(std::vector<float>(sr, 0.0f));
        CHECK(sil.valid && !sil.intents.empty() &&
                  sil.intents[0].kind == "hold-safe",
              "session silence hold-safe first");
        auto tone = sine(sr, 2.0, 220, 0.6);
        auto rt = sess.analyze(tone);
        CHECK(rt.valid && hasIntent(rt, "reactive-ok"), "session tone reactive");
        CHECK(hasIntent(rt, "hf-calm"), "session low tone hf-calm");
        CHECK(rt.quantize16.snrDb > 85, "session quantize SNR");
        CHECK(rt.resampled16k == 32000, "session resample preview length");
        auto loud = sine(sr, 1.0, 440, 1.0);
        auto rc = sess.analyze(loud);
        CHECK(hasIntent(rc, "clipping-risk"), "session clipping intent");
        std::vector<float> noise(sr * 2);
        for (auto& v : noise) v = float(0.5 * gauss());
        auto rn = sess.analyze(noise);
        CHECK(rn.hfEnergyRatio > rt.hfEnergyRatio, "noise more HF than tone");
        // Quiet then loud halves -> dynamic contrast.
        std::vector<float> dyn;
        auto quiet = sine(sr, 1.5, 330, 0.02);
        auto loudHalf = sine(sr, 1.5, 330, 0.8);
        dyn.insert(dyn.end(), quiet.begin(), quiet.end());
        dyn.insert(dyn.end(), loudHalf.begin(), loudHalf.end());
        auto rd = sess.analyze(dyn);
        CHECK(hasIntent(rd, "dynamic-contrast"), "session dynamic contrast");
        CHECK(rd.loudFrameShare > 0.3 && rd.loudFrameShare < 0.7,
              "session loud share ~half");
        bool allPreview = true;
        for (auto& i : rd.intents) allPreview = allPreview && i.previewOnly;
        CHECK(allPreview, "all intents preview-only");
        Session15 bad(0);
        auto rb = bad.analyze(tone);
        CHECK(!rb.valid && hasIntent(rb, "hold-safe"), "session invalid sr");
        CHECK(!sess.explain(rt).empty() &&
                  rt.diagnosticsJson.find("hfEnergyRatio") != std::string::npos,
              "session json/explain");
    }

    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
    std::printf("audio15: %d passed, %d failed (%.0f ms)\n", g_pass, g_fail, ms);
    return g_fail == 0 ? 0 : 1;
}
