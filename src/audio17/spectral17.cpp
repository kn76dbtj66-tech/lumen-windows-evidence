// LUMEN audio17 — spectral estimation implementation.
#include "lumen/audio17/spectral17.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <limits>

namespace lumen::audio17 {
namespace {
constexpr double kPi = 3.14159265358979323846;

int pow2Floor(int v) {
    int p = 1;
    while (p * 2 <= v) p *= 2;
    return p;
}
int pow2Ceil(std::size_t v) {
    std::size_t p = 1;
    while (p < v) p *= 2;
    return int(p);
}

void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * kPi / double(len) * (inverse ? 1.0 : -1.0);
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
    if (inverse)
        for (auto& v : a) v /= double(n);
}

std::string fmt(const char* pattern, double a) {
    char buf[128];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}

// Shared Welch segmentation; returns segment spectra (windowed FFTs).
struct SegSpectra {
    bool ok = false;
    int seg = 0;
    double winPower = 0.0;  // sum w^2
    std::vector<std::vector<std::complex<double>>> fx, fy;
};
SegSpectra segmentSpectra(std::span<const double> x, std::span<const double> y,
                          int segment, double overlap01) {
    SegSpectra s;
    if (x.size() < 16 || segment < 16 || overlap01 < 0.0 || overlap01 >= 0.95)
        return s;
    if (!y.empty() && y.size() != x.size()) return s;
    s.seg = std::min(pow2Floor(segment), pow2Floor(int(x.size())));
    if (s.seg < 16) return s;
    const int hop = std::max(1, int(std::round(s.seg * (1.0 - overlap01))));
    std::vector<double> win((std::size_t(s.seg)));
    double meanX = 0.0, meanY = 0.0;
    for (double v : x) meanX += v;
    meanX /= double(x.size());
    if (!y.empty()) {
        for (double v : y) meanY += v;
        meanY /= double(y.size());
    }
    for (int i = 0; i < s.seg; ++i) {
        win[std::size_t(i)] =
            0.5 - 0.5 * std::cos(2 * kPi * i / double(s.seg - 1));
        s.winPower += win[std::size_t(i)] * win[std::size_t(i)];
    }
    for (std::size_t start = 0; start + std::size_t(s.seg) <= x.size();
         start += std::size_t(hop)) {
        std::vector<std::complex<double>> a((std::size_t(s.seg)));
        for (int i = 0; i < s.seg; ++i)
            a[std::size_t(i)] =
                (x[start + std::size_t(i)] - meanX) * win[std::size_t(i)];
        fft(a, false);
        s.fx.push_back(std::move(a));
        if (!y.empty()) {
            std::vector<std::complex<double>> b((std::size_t(s.seg)));
            for (int i = 0; i < s.seg; ++i)
                b[std::size_t(i)] =
                    (y[start + std::size_t(i)] - meanY) * win[std::size_t(i)];
            fft(b, false);
            s.fy.push_back(std::move(b));
        }
    }
    s.ok = !s.fx.empty();
    return s;
}
}  // namespace

WelchResult17 welchPsd17(std::span<const double> x, int sampleRate,
                         int segment, double overlap01) {
    WelchResult17 r;
    if (sampleRate <= 0) return r;
    auto s = segmentSpectra(x, {}, segment, overlap01);
    if (!s.ok) return r;
    const int bins = s.seg / 2 + 1;
    r.freqsHz.resize(std::size_t(bins));
    r.psd.assign(std::size_t(bins), 0.0);
    const double scale = 1.0 / (double(sampleRate) * s.winPower *
                                double(s.fx.size()));
    for (const auto& f : s.fx)
        for (int k = 0; k < bins; ++k) {
            double p = std::norm(f[std::size_t(k)]) * scale;
            if (k > 0 && k < s.seg / 2) p *= 2.0;  // one-sided
            r.psd[std::size_t(k)] += p;
        }
    const double df = double(sampleRate) / s.seg;
    double logSum = 0.0, arith = 0.0;
    for (int k = 0; k < bins; ++k) {
        r.freqsHz[std::size_t(k)] = k * df;
        double p = r.psd[std::size_t(k)];
        r.totalPower += p * df;
        r.spectralCentroidHz += r.freqsHz[std::size_t(k)] * p;
        if (p > r.peakPsd) {
            r.peakPsd = p;
            r.peakFreqHz = r.freqsHz[std::size_t(k)];
        }
        logSum += std::log(std::max(p, 1e-300));
        arith += p;
    }
    double psdSum = arith;
    if (psdSum > 0) r.spectralCentroidHz /= psdSum;
    if (arith > 0)
        r.spectralFlatness =
            std::exp(logSum / bins) / (arith / bins);
    r.segments = int(s.fx.size());
    r.valid = true;
    return r;
}

std::string welchJson17(const WelchResult17& r) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"peakFreqHz\":%.3f,\"totalPower\":%.6g,"
                  "\"centroidHz\":%.3f,\"flatness\":%.4f,\"segments\":%d}",
                  r.valid ? "true" : "false", r.peakFreqHz, r.totalPower,
                  r.spectralCentroidHz, r.spectralFlatness, r.segments);
    return buf;
}
std::string welchExplain17(const WelchResult17& r) {
    if (!r.valid) return "Welch PSD: invalid input.";
    return "Welch PSD peak " + fmt("%.1f", r.peakFreqHz) + " Hz, centroid " +
           fmt("%.1f", r.spectralCentroidHz) + " Hz, flatness " +
           fmt("%.3f", r.spectralFlatness) + " over " +
           std::to_string(r.segments) + " segments.";
}

ArResult17 arYuleWalker17(std::span<const double> x, int order, int sampleRate,
                          int nFreq) {
    ArResult17 r;
    const int n = int(x.size());
    if (n < 32 || order < 1 || order > 64 || order >= n || sampleRate <= 0 ||
        nFreq < 8)
        return r;
    double mean = 0.0;
    for (double v : x) mean += v;
    mean /= n;
    std::vector<double> ac(std::size_t(order + 1), 0.0);
    for (int lag = 0; lag <= order; ++lag) {
        double s = 0.0;
        for (int i = lag; i < n; ++i)
            s += (x[std::size_t(i)] - mean) * (x[std::size_t(i - lag)] - mean);
        ac[std::size_t(lag)] = s / n;  // biased: PSD sequence, stable AR
    }
    if (ac[0] <= 0.0) return r;
    // Levinson-Durbin.
    std::vector<double> a(std::size_t(order), 0.0);
    double e = ac[0];
    r.reflection.reserve(std::size_t(order));
    for (int k = 0; k < order; ++k) {
        double acc = ac[std::size_t(k + 1)];
        for (int i = 0; i < k; ++i)
            acc -= a[std::size_t(i)] * ac[std::size_t(k - i)];
        double refl = acc / e;
        r.reflection.push_back(refl);
        std::vector<double> prev = a;
        a[std::size_t(k)] = refl;
        for (int i = 0; i < k; ++i)
            a[std::size_t(i)] = prev[std::size_t(i)] - refl * prev[std::size_t(k - 1 - i)];
        e *= (1.0 - refl * refl);
        if (e <= 0.0) return ArResult17{};
    }
    r.coeffs = a;
    r.innovationVar = e;
    r.stable = true;
    for (double v : r.reflection)
        if (std::abs(v) >= 1.0) r.stable = false;
    const double ll = -0.5 * n * (std::log(2 * kPi * e) + 1.0);
    r.aic = 2.0 * (order + 1) - 2.0 * ll;
    r.bic = std::log(double(n)) * (order + 1) - 2.0 * ll;
    r.freqsHz.resize(std::size_t(nFreq));
    r.psd.resize(std::size_t(nFreq));
    double best = -1.0;
    for (int i = 0; i < nFreq; ++i) {
        double f = (sampleRate / 2.0) * i / double(nFreq - 1);
        double w = 2 * kPi * f / sampleRate;
        std::complex<double> denom(1.0, 0.0);
        for (int k = 0; k < order; ++k)
            denom -= a[std::size_t(k)] *
                     std::exp(std::complex<double>(0.0, -w * (k + 1)));
        double p = e / (sampleRate * std::norm(denom));
        if (i > 0 && i < nFreq - 1) p *= 2.0;
        r.freqsHz[std::size_t(i)] = f;
        r.psd[std::size_t(i)] = p;
        if (p > best) {
            best = p;
            r.peakFreqHz = f;
        }
    }
    r.valid = true;
    return r;
}

std::string arJson17(const ArResult17& r) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"order\":%zu,\"innovationVar\":%.6g,"
                  "\"aic\":%.3f,\"bic\":%.3f,\"peakFreqHz\":%.3f,\"stable\":%s}",
                  r.valid ? "true" : "false", r.coeffs.size(),
                  r.innovationVar, r.aic, r.bic, r.peakFreqHz,
                  r.stable ? "true" : "false");
    return buf;
}
std::string arExplain17(const ArResult17& r) {
    if (!r.valid) return "AR spectrum: invalid input.";
    return "AR(" + std::to_string(r.coeffs.size()) + ") peak " +
           fmt("%.1f", r.peakFreqHz) + " Hz, innovation var " +
           fmt("%.4g", r.innovationVar) + (r.stable ? ", stable." : ", UNSTABLE.");
}

CoherenceResult17 coherenceH1_17(std::span<const double> x,
                                 std::span<const double> y, int sampleRate,
                                 int segment, double overlap01) {
    CoherenceResult17 r;
    if (sampleRate <= 0) return r;
    auto s = segmentSpectra(x, y, segment, overlap01);
    if (!s.ok || s.fy.size() != s.fx.size()) return r;
    const int bins = s.seg / 2 + 1;
    std::vector<double> sxx(std::size_t(bins), 0.0), syy(std::size_t(bins), 0.0);
    std::vector<std::complex<double>> sxy((std::size_t(bins)));
    for (std::size_t m = 0; m < s.fx.size(); ++m)
        for (int k = 0; k < bins; ++k) {
            auto X = s.fx[m][std::size_t(k)];
            auto Y = s.fy[m][std::size_t(k)];
            sxx[std::size_t(k)] += std::norm(X);
            syy[std::size_t(k)] += std::norm(Y);
            sxy[std::size_t(k)] += std::conj(X) * Y;
        }
    r.freqsHz.resize(std::size_t(bins));
    r.coherence.resize(std::size_t(bins));
    r.h1Magnitude.resize(std::size_t(bins));
    r.h1PhaseRad.resize(std::size_t(bins));
    const double df = double(sampleRate) / s.seg;
    double sum = 0.0;
    for (int k = 0; k < bins; ++k) {
        r.freqsHz[std::size_t(k)] = k * df;
        double denom = sxx[std::size_t(k)] * syy[std::size_t(k)];
        double coh = denom > 0 ? std::norm(sxy[std::size_t(k)]) / denom : 0.0;
        r.coherence[std::size_t(k)] = std::clamp(coh, 0.0, 1.0);
        if (sxx[std::size_t(k)] > 0) {
            auto h = sxy[std::size_t(k)] / sxx[std::size_t(k)];
            r.h1Magnitude[std::size_t(k)] = std::abs(h);
            r.h1PhaseRad[std::size_t(k)] = std::arg(h);
        }
        sum += r.coherence[std::size_t(k)];
        if (r.coherence[std::size_t(k)] > r.peakCoherence) {
            r.peakCoherence = r.coherence[std::size_t(k)];
            r.peakCoherenceFreqHz = r.freqsHz[std::size_t(k)];
        }
    }
    r.meanCoherence = sum / bins;
    r.segments = int(s.fx.size());
    r.valid = true;
    return r;
}

std::string coherenceJson17(const CoherenceResult17& r) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"meanCoherence\":%.4f,\"peakCoherence\":%.4f,"
                  "\"peakFreqHz\":%.3f,\"segments\":%d}",
                  r.valid ? "true" : "false", r.meanCoherence, r.peakCoherence,
                  r.peakCoherenceFreqHz, r.segments);
    return buf;
}
std::string coherenceExplain17(const CoherenceResult17& r) {
    if (!r.valid) return "Coherence: invalid input.";
    return "Mean coherence " + fmt("%.3f", r.meanCoherence) + ", peak " +
           fmt("%.3f", r.peakCoherence) + " at " +
           fmt("%.1f", r.peakCoherenceFreqHz) + " Hz.";
}

CepstrumResult17 realCepstrum17(std::span<const double> x, int sampleRate,
                                double minF0Hz, double maxF0Hz) {
    CepstrumResult17 r;
    if (x.size() < 64 || sampleRate <= 0 || minF0Hz <= 0 ||
        maxF0Hz <= minF0Hz || maxF0Hz >= sampleRate / 2.0)
        return r;
    const int n = pow2Ceil(x.size());
    double mean = 0.0;
    for (double v : x) mean += v;
    mean /= double(x.size());
    std::vector<std::complex<double>> a((std::size_t(n)));
    for (std::size_t i = 0; i < x.size(); ++i) {
        double w = 0.5 - 0.5 * std::cos(2 * kPi * double(i) /
                                        double(x.size() - 1));
        a[i] = (x[i] - mean) * w;
    }
    fft(a, false);
    for (auto& v : a) v = std::log(std::max(std::abs(v), 1e-12));
    fft(a, true);
    r.quefrencySec.resize(std::size_t(n / 2));
    r.cepstrum.resize(std::size_t(n / 2));
    for (int i = 0; i < n / 2; ++i) {
        r.quefrencySec[std::size_t(i)] = double(i) / sampleRate;
        r.cepstrum[std::size_t(i)] = a[std::size_t(i)].real();
    }
    const int lo = std::max(1, int(std::floor(sampleRate / maxF0Hz)));
    const int hi = std::min(n / 2 - 1, int(std::ceil(sampleRate / minF0Hz)));
    if (hi <= lo) return CepstrumResult17{};
    int best = lo;
    for (int i = lo; i <= hi; ++i)
        if (r.cepstrum[std::size_t(i)] > r.cepstrum[std::size_t(best)])
            best = i;
    // Parabolic interpolation of the peak position.
    double shift = 0.0;
    if (best > lo && best < hi) {
        double y0 = r.cepstrum[std::size_t(best - 1)];
        double y1 = r.cepstrum[std::size_t(best)];
        double y2 = r.cepstrum[std::size_t(best + 1)];
        double d = y0 - 2 * y1 + y2;
        if (std::abs(d) > 1e-300) shift = 0.5 * (y0 - y2) / d;
        shift = std::clamp(shift, -1.0, 1.0);
    }
    r.peakQuefrencySec = (best + shift) / sampleRate;
    r.peakValue = r.cepstrum[std::size_t(best)];
    r.estimatedF0Hz = 1.0 / r.peakQuefrencySec;
    r.valid = true;
    return r;
}

std::string cepstrumJson17(const CepstrumResult17& r) {
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"f0Hz\":%.3f,\"peakQuefrencySec\":%.6f,"
                  "\"peakValue\":%.4f}",
                  r.valid ? "true" : "false", r.estimatedF0Hz,
                  r.peakQuefrencySec, r.peakValue);
    return buf;
}
std::string cepstrumExplain17(const CepstrumResult17& r) {
    if (!r.valid) return "Cepstrum: invalid input.";
    return "Cepstral f0 estimate " + fmt("%.1f", r.estimatedF0Hz) +
           " Hz (peak " + fmt("%.3f", r.peakValue) + ").";
}

}  // namespace lumen::audio17
