// LUMEN audio9 — psychoacoustics heuristics (Bark bands, masking,
// roughness/fluctuation, sharpness, tonality). Synthetic-tested models,
// not certified ISO 532 / DIN 45692 implementations.
#include "lumen/audio9/psycho.hpp"
#include "lumen/audio9/measure.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace lumen::audio9 {
namespace {
constexpr double PI = 3.14159265358979323846;
void fft(std::vector<std::complex<double>>& a) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * PI / double(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                auto u = a[i + k];
                auto v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}
std::string num(double v, const char* f = "%.4f") {
    char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
// Envelope modulation analysis: RMS envelope at ~200 Hz, detrended,
// Goertzel scan of modulation rates; returns {strength01, peakHz} where
// strength is modulation depth weighted toward the perceptual peak rate.
std::pair<double, double> modulation(std::span<const float> x, int sr,
                                     double loHz, double hiHz, double peakHz) {
    const int hop = std::max(1, sr / 200);
    std::vector<double> env;
    for (std::size_t start = 0; start + std::size_t(hop) <= x.size();
         start += std::size_t(hop)) {
        double s = 0;
        for (int i = 0; i < hop; ++i) {
            double v = x[start + std::size_t(i)];
            s += v * v;
        }
        env.push_back(std::sqrt(s / hop));
    }
    if (env.size() < 32) return {0.0, 0.0};
    double mean = 0;
    for (double v : env) mean += v;
    mean /= double(env.size());
    if (mean < 1e-6) return {0.0, 0.0};
    double envRate = double(sr) / hop;
    double bestScore = 0, bestHz = 0;
    for (int i = 0; i <= 120; ++i) {
        double f = loHz * std::pow(hiHz / loHz, i / 120.0);
        if (f >= envRate / 2.0) break;
        double re = 0, im = 0;
        for (std::size_t k = 0; k < env.size(); ++k) {
            double win = 0.5 - 0.5 * std::cos(2.0 * PI * double(k) / env.size());
            double v = (env[k] - mean) * win;
            double ph = 2.0 * PI * f * double(k) / envRate;
            re += v * std::cos(ph);
            im -= v * std::sin(ph);
        }
        double depth = 2.0 * std::sqrt(re * re + im * im) /
                       (0.5 * double(env.size()) * mean);  // ~modulation index
        // Perceptual weighting: log-Gaussian around the peak rate.
        double w = std::exp(-std::pow(std::log2(f / peakHz), 2.0) / 2.0);
        double score = depth * w;
        if (score > bestScore) { bestScore = score; bestHz = f; }
    }
    return {std::clamp(bestScore, 0.0, 1.0), bestHz};
}
} // namespace

double hzToBark(double hz) {
    if (hz <= 0) return 0.0;
    return 13.0 * std::atan(0.00076 * hz) + 3.5 * std::atan(std::pow(hz / 7500.0, 2.0));
}
double barkToHz(double bark) {
    // Monotone inverse by bisection (bark scale has no closed form here).
    double lo = 1.0, hi = 24000.0;
    for (int i = 0; i < 60; ++i) {
        double mid = 0.5 * (lo + hi);
        if (hzToBark(mid) < bark) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}
double erbBandwidthHz(double hz) { return 24.7 * (4.37 * hz / 1000.0 + 1.0); }

PsychoReport analyzePsycho(std::span<const float> mono, int sampleRate) {
    PsychoReport r;
    r.label = "silent";
    const int N = 4096, hop = 2048;
    if (sampleRate <= 0 || mono.size() < std::size_t(N)) return r;
    // Welch power spectrum.
    std::vector<double> power(std::size_t(N / 2 + 1), 0.0);
    std::vector<double> win; win.resize(std::size_t(N));
    double winPow = 0;
    for (int i = 0; i < N; ++i) {
        win[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * PI * i / N);
        winPow += win[std::size_t(i)] * win[std::size_t(i)];
    }
    std::vector<std::complex<double>> buf; buf.resize(std::size_t(N));
    int frames = 0;
    double totalPower = 0;
    for (std::size_t start = 0; start + std::size_t(N) <= mono.size();
         start += std::size_t(hop)) {
        for (int i = 0; i < N; ++i)
            buf[std::size_t(i)] = double(mono[start + std::size_t(i)]) * win[std::size_t(i)];
        fft(buf);
        for (int k = 0; k <= N / 2; ++k)
            power[std::size_t(k)] += std::norm(buf[std::size_t(k)]);
        ++frames;
    }
    if (!frames) return r;
    const double binHz = double(sampleRate) / N;
    const double norm = 1.0 / (frames * double(N) * winPow);
    for (auto& p : power) { p *= norm; totalPower += p; }
    r.valid = true;
    if (totalPower < 1e-12) {  // silence: bands at floor
        for (int b = 0; b < 24; ++b) {
            r.bandCentreHz.push_back(barkToHz(b + 0.5));
            r.bandLevelDb.push_back(-120.0);
            r.maskingDb.push_back(-120.0);
        }
        return r;
    }
    // Bark band levels (power summed per band, dB rel. full-scale power 0.5).
    std::vector<double> bandPower(24, 0.0);
    for (int k = 1; k <= N / 2; ++k) {
        double hz = k * binHz;
        int b = std::clamp(int(hzToBark(hz)), 0, 23);
        bandPower[std::size_t(b)] += 2.0 * power[std::size_t(k)];
    }
    for (int b = 0; b < 24; ++b) {
        r.bandCentreHz.push_back(barkToHz(b + 0.5));
        r.bandLevelDb.push_back(
            10.0 * std::log10(std::max(1e-15, bandPower[std::size_t(b)] / 0.5)));
    }
    int peakBand = int(std::max_element(r.bandLevelDb.begin(), r.bandLevelDb.end()) -
                       r.bandLevelDb.begin());
    r.peakBandHz = r.bandCentreHz[std::size_t(peakBand)];
    // Masking: excitation spreading (upward shallower than downward,
    // Schroeder-style slopes) minus a tonal-masker offset (~14 dB).
    r.maskingDb.assign(24, -120.0);
    for (int target = 0; target < 24; ++target) {
        double exc = 0.0;  // power sum of spread excitation
        for (int src = 0; src < 24; ++src) {
            double dz = target - src;  // in Bark
            double slopeDb = dz >= 0 ? -12.0 * dz   // upward spread
                                     : 27.0 * dz;   // downward (dz<0)
            double lvl = r.bandLevelDb[std::size_t(src)] + slopeDb;
            exc += std::pow(10.0, lvl / 10.0);
        }
        r.maskingDb[std::size_t(target)] = 10.0 * std::log10(std::max(1e-15, exc)) - 14.0;
    }
    // Tonality: peak bin vs median bin (dB), mapped to [0,1].
    {
        std::vector<double> mags;
        for (int k = 2; k <= N / 2; ++k)
            if (k * binHz >= 50 && k * binHz <= 12000)
                mags.push_back(10.0 * std::log10(std::max(1e-18, power[std::size_t(k)])));
        std::vector<double> sorted = mags;
        std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2,
                         sorted.end());
        double median = sorted[sorted.size() / 2];
        double peak = *std::max_element(mags.begin(), mags.end());
        r.tonality01 = std::clamp((peak - median - 10.0) / 50.0, 0.0, 1.0);
    }
    // Sharpness (acum-like): specific-loudness-weighted Bark centroid with
    // the Aures high-band weighting g(z), scaled so ~1 kHz narrowband = 1.
    {
        double numS = 0, denS = 0;
        for (int b = 0; b < 24; ++b) {
            double z = b + 0.5;
            double g = z < 16.0 ? 1.0 : 0.066 * std::exp(0.171 * z);
            double loud = std::pow(10.0, r.bandLevelDb[std::size_t(b)] / 30.0);
            numS += loud * g * z;
            denS += loud;
        }
        r.sharpness = denS > 0 ? 0.11 * numS / denS : 0.0;
    }
    auto rough = modulation(mono, sampleRate, 15.0, 300.0, 70.0);
    r.roughness01 = rough.first;
    r.roughnessHz = rough.second;
    auto fluct = modulation(mono, sampleRate, 0.5, 20.0, 4.0);
    r.fluctuation01 = fluct.first;
    r.fluctuationHz = fluct.second;
    // Rough sone estimate: assume 0 dBFS(A) = 100 phon at the ear, sone
    // doubles every 10 phon above 40.
    double aDb = weightedLevelDbFs(mono, sampleRate, Weighting::A);
    double phon = aDb + 100.0;
    r.loudnessSoneApprox = phon > 40 ? std::pow(2.0, (phon - 40.0) / 10.0) : 0.0;
    if (r.roughness01 > 0.45) r.label = "rough";
    else if (r.tonality01 > 0.6) r.label = "tonal";
    else if (r.sharpness > 1.8) r.label = "bright";
    else if (r.tonality01 < 0.2) r.label = "noisy";
    else r.label = "balanced";
    return r;
}

double maskingHeadroomDb(const PsychoReport& r, double hz, double levelDb) {
    if (!r.valid || r.maskingDb.size() != 24 || hz <= 0) return 0.0;
    int b = std::clamp(int(hzToBark(hz)), 0, 23);
    return levelDb - r.maskingDb[std::size_t(b)];
}

std::string psychoJson(const PsychoReport& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"peakBandHz\":" + num(r.peakBandHz, "%.1f") +
           ",\"roughness01\":" + num(r.roughness01) +
           ",\"roughnessHz\":" + num(r.roughnessHz, "%.1f") +
           ",\"fluctuation01\":" + num(r.fluctuation01) +
           ",\"fluctuationHz\":" + num(r.fluctuationHz, "%.2f") +
           ",\"sharpness\":" + num(r.sharpness, "%.3f") +
           ",\"tonality01\":" + num(r.tonality01) +
           ",\"label\":\"" + r.label + "\"}";
}
std::string explainPsycho(const PsychoReport& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "psycho: %s, peak band %.0f Hz, roughness %.2f (@%.0f Hz), "
                  "fluctuation %.2f (@%.1f Hz), sharpness %.2f acum-like, "
                  "tonality %.2f",
                  r.label.c_str(), r.peakBandHz, r.roughness01, r.roughnessHz,
                  r.fluctuation01, r.fluctuationHz, r.sharpness, r.tonality01);
    return buf;
}

} // namespace lumen::audio9
