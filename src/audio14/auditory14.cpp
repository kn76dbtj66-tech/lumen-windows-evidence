// LUMEN audio14 — auditory scales, gammatone bank, MFCC implementation.
#include "lumen/audio14/auditory14.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace lumen::audio14 {
namespace {
constexpr double PI = 3.14159265358979323846;
int pow2Clamp(int n, int lo, int hi) {
    int p = lo;
    while (p < n && p < hi) p <<= 1;
    return p;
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
        double ang = 2 * PI / double(len) * (inverse ? 1 : -1);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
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
std::string num(double v) {
    char b[64];
    std::snprintf(b, sizeof b, "%.6g", std::isfinite(v) ? v : 0.0);
    return b;
}
}  // namespace

double hzToMel(double hz) {
    return 2595.0 * std::log10(1.0 + std::max(hz, 0.0) / 700.0);
}
double melToHz(double mel) {
    return 700.0 * (std::pow(10.0, std::max(mel, 0.0) / 2595.0) - 1.0);
}
double hzToBark(double hz) {
    double f = std::max(hz, 0.0);
    return 13.0 * std::atan(0.00076 * f) + 3.5 * std::atan((f / 7500.0) *
                                                          (f / 7500.0));
}
double barkToHz(double bark) {
    double lo = 0, hi = 40000;
    for (int i = 0; i < 60; ++i) {
        double mid = 0.5 * (lo + hi);
        if (hzToBark(mid) < bark) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}
double erbBandwidthHz(double hz) {
    return 24.7 * (4.37 * std::max(hz, 0.0) / 1000.0 + 1.0);
}
double hzToErbRate(double hz) {
    return 21.4 * std::log10(1.0 + 0.00437 * std::max(hz, 0.0));
}
double erbRateToHz(double rate) {
    return (std::pow(10.0, std::max(rate, 0.0) / 21.4) - 1.0) / 0.00437;
}

GammatoneResult gammatoneFilterbank(std::span<const float> x, int sampleRate,
                                    const GammatoneSpec& spec) {
    GammatoneResult r;
    if (x.empty() || sampleRate <= 0) return r;
    const int channels = std::clamp(spec.channels, 1, 128);
    const double fMin = std::clamp(spec.fMinHz, 20.0, sampleRate / 2.0);
    const double fMax = std::clamp(spec.fMaxHz, fMin, sampleRate / 2.0);
    const int dec = std::clamp(spec.envelopeDecimation, 1, 100000);
    r.centerHz.resize(std::size_t(channels));
    double eLo = hzToErbRate(fMin), eHi = hzToErbRate(fMax);
    for (int c = 0; c < channels; ++c) {
        double t = channels == 1 ? 0.0 : double(c) / double(channels - 1);
        r.centerHz[std::size_t(c)] = erbRateToHz(eLo + t * (eHi - eLo));
    }
    // Longest kernel determines FFT size (cap taps for bounded cost).
    const std::size_t maxTaps = 8192;
    std::size_t fftSize = 1;
    while (fftSize < x.size() + maxTaps) fftSize <<= 1;
    std::vector<std::complex<double>> X(fftSize);
    for (std::size_t i = 0; i < x.size(); ++i) X[i] = double(x[i]);
    fft(X, false);
    r.bandRms.assign(std::size_t(channels), 0.0);
    r.bandPeak.assign(std::size_t(channels), 0.0);
    r.envelopes.resize(std::size_t(channels));
    std::vector<std::complex<double>> H(fftSize), Y(fftSize);
    for (int c = 0; c < channels; ++c) {
        double cf = r.centerHz[std::size_t(c)];
        double b = 1.019 * erbBandwidthHz(cf);
        // Kernel length: envelope t^3 exp(-2 pi b t) negligible past ~6/b.
        std::size_t taps = std::min<std::size_t>(
            maxTaps, std::max<std::size_t>(32,
                std::size_t(6.0 / b * sampleRate)));
        std::fill(H.begin(), H.end(), std::complex<double>(0, 0));
        std::complex<double> respAtCf(0, 0);
        for (std::size_t i = 0; i < taps; ++i) {
            double t = double(i) / sampleRate;
            double env = t * t * t * std::exp(-2 * PI * b * t);
            double ph = 2 * PI * cf * t;
            std::complex<double> h = env *
                std::complex<double>(std::cos(ph), std::sin(ph));
            H[i] = h;
            respAtCf += h * std::complex<double>(std::cos(-ph), std::sin(-ph));
        }
        double norm = std::abs(respAtCf);
        if (norm <= 1e-300) continue;
        // Factor 2: a real sine's positive-frequency half carries A/2,
        // so this makes the envelope read ~= A at the centre frequency.
        for (std::size_t i = 0; i < taps; ++i) H[i] *= 2.0 / norm;
        fft(H, false);
        for (std::size_t i = 0; i < fftSize; ++i) Y[i] = X[i] * H[i];
        fft(Y, true);
        double ss = 0;
        auto& env = r.envelopes[std::size_t(c)];
        env.reserve(x.size() / std::size_t(dec) + 1);
        for (std::size_t i = 0; i < x.size(); ++i) {
            double e = std::abs(Y[i]);
            ss += e * e;
            r.bandPeak[std::size_t(c)] =
                std::max(r.bandPeak[std::size_t(c)], e);
            if (i % std::size_t(dec) == 0) env.push_back(float(e));
        }
        r.bandRms[std::size_t(c)] = std::sqrt(ss / double(x.size()));
    }
    r.valid = true;
    r.dominantChannel = int(std::max_element(r.bandRms.begin(),
                                             r.bandRms.end()) -
                            r.bandRms.begin());
    r.dominantHz = r.centerHz[std::size_t(r.dominantChannel)];
    return r;
}

std::vector<std::vector<double>> melFilterbank(int sampleRate, int fftSize,
                                               const MfccSpec& spec) {
    std::vector<std::vector<double>> fb;
    if (sampleRate <= 0) return fb;
    fftSize = pow2Clamp(fftSize, 128, 8192);
    const int filters = std::clamp(spec.melFilters, 4, 64);
    const double fMin = std::clamp(spec.fMinHz, 0.0, sampleRate / 2.0);
    double fMax = spec.fMaxHz > 0 ? spec.fMaxHz : sampleRate / 2.0;
    fMax = std::clamp(fMax, fMin + 1.0, sampleRate / 2.0);
    std::vector<double> pts(std::size_t(filters) + 2);
    double mLo = hzToMel(fMin), mHi = hzToMel(fMax);
    for (int i = 0; i < filters + 2; ++i)
        pts[std::size_t(i)] = melToHz(mLo + (mHi - mLo) * i / (filters + 1));
    const int bins = fftSize / 2 + 1;
    fb.assign(std::size_t(filters),
              std::vector<double>(std::size_t(bins), 0.0));
    for (int f = 0; f < filters; ++f) {
        double lo = pts[std::size_t(f)], mid = pts[std::size_t(f + 1)],
               hi = pts[std::size_t(f + 2)];
        double scale = 2.0 / std::max(hi - lo, 1e-9);
        for (int k = 0; k < bins; ++k) {
            double freq = double(k) * sampleRate / fftSize;
            double w = 0;
            if (freq > lo && freq <= mid)
                w = (freq - lo) / std::max(mid - lo, 1e-9);
            else if (freq > mid && freq < hi)
                w = (hi - freq) / std::max(hi - mid, 1e-9);
            fb[std::size_t(f)][std::size_t(k)] = w * scale;
        }
    }
    return fb;
}

namespace {
std::vector<std::vector<double>> deltas(
    const std::vector<std::vector<double>>& frames) {
    std::vector<std::vector<double>> out = frames;
    const int T = int(frames.size());
    for (int t = 0; t < T; ++t) {
        for (std::size_t c = 0; c < frames[std::size_t(t)].size(); ++c) {
            double num = 0;
            for (int n = 1; n <= 2; ++n) {
                int tp = std::min(t + n, T - 1), tm = std::max(t - n, 0);
                num += n * (frames[std::size_t(tp)][c] -
                            frames[std::size_t(tm)][c]);
            }
            out[std::size_t(t)][c] = num / 10.0;  // 2*sum(n^2), n=1..2
        }
    }
    return out;
}
}  // namespace

MfccResult computeMfcc(std::span<const float> x, int sampleRate,
                       const MfccSpec& spec) {
    MfccResult r;
    if (x.empty() || sampleRate <= 0) return r;
    const int frameSize = pow2Clamp(spec.frameSize, 128, 8192);
    const int hop = std::clamp(spec.hop, 1, frameSize);
    const int filters = std::clamp(spec.melFilters, 4, 64);
    const int coeffs = std::clamp(spec.coeffs, 1, filters);
    const double pre = std::clamp(spec.preEmphasis, 0.0, 0.99);
    std::vector<double> y(x.size());
    double prev = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        y[i] = double(x[i]) - pre * prev;
        prev = double(x[i]);
    }
    auto fb = melFilterbank(sampleRate, frameSize, spec);
    std::vector<std::complex<double>> buf(static_cast<std::size_t>(frameSize));
    for (std::size_t start = 0; start < y.size();
         start += std::size_t(hop)) {
        std::fill(buf.begin(), buf.end(), std::complex<double>(0, 0));
        std::size_t len = std::min<std::size_t>(std::size_t(frameSize),
                                                y.size() - start);
        for (std::size_t i = 0; i < len; ++i) {
            double w = 0.5 - 0.5 * std::cos(2 * PI * double(i) /
                                            double(frameSize - 1));
            buf[i] = y[start + i] * w;
        }
        fft(buf, false);
        std::vector<double> logMel(static_cast<std::size_t>(filters));
        for (int f = 0; f < filters; ++f) {
            double e = 0;
            for (std::size_t k = 0; k < fb[std::size_t(f)].size(); ++k) {
                double mag = std::abs(buf[k]);
                e += fb[std::size_t(f)][k] * mag * mag;
            }
            logMel[std::size_t(f)] = std::log(std::max(e, 1e-12));
        }
        std::vector<double> cep(static_cast<std::size_t>(coeffs));
        for (int c = 0; c < coeffs; ++c) {
            double s = 0;
            for (int f = 0; f < filters; ++f)
                s += logMel[std::size_t(f)] *
                     std::cos(PI * c * (f + 0.5) / filters);
            cep[std::size_t(c)] = s;
            if (spec.lifter > 0)
                cep[std::size_t(c)] *=
                    1.0 + (spec.lifter / 2.0) *
                              std::sin(PI * c / spec.lifter);
        }
        r.logMel.push_back(logMel);
        r.frames.push_back(cep);
        if (start + std::size_t(hop) >= y.size() &&
            len < std::size_t(frameSize))
            break;
    }
    if (r.frames.empty()) return r;
    r.delta = deltas(r.frames);
    r.deltaDelta = deltas(r.delta);
    r.mean.assign(std::size_t(coeffs), 0.0);
    for (const auto& f : r.frames)
        for (int c = 0; c < coeffs; ++c) r.mean[std::size_t(c)] += f[std::size_t(c)];
    for (double& v : r.mean) v /= double(r.frames.size());
    r.valid = true;
    return r;
}

void applyCmvn(std::vector<std::vector<double>>& frames) {
    if (frames.empty()) return;
    const std::size_t C = frames[0].size();
    for (std::size_t c = 0; c < C; ++c) {
        double mean = 0;
        for (const auto& f : frames) mean += f[c];
        mean /= double(frames.size());
        double var = 0;
        for (const auto& f : frames) var += (f[c] - mean) * (f[c] - mean);
        var /= double(frames.size());
        double sd = std::sqrt(var);
        for (auto& f : frames)
            f[c] = sd > 1e-12 ? (f[c] - mean) / sd : 0.0;
    }
}

double mfccDistance(const std::vector<std::vector<double>>& a,
                    const std::vector<std::vector<double>>& b, bool skipC0) {
    std::size_t T = std::min(a.size(), b.size());
    if (T == 0 || a[0].empty() || b[0].empty()) return -1.0;
    std::size_t C = std::min(a[0].size(), b[0].size());
    std::size_t c0 = skipC0 && C > 1 ? 1 : 0;
    double total = 0;
    for (std::size_t t = 0; t < T; ++t) {
        double ss = 0;
        for (std::size_t c = c0; c < C; ++c) {
            double d = a[t][c] - b[t][c];
            ss += d * d;
        }
        total += std::sqrt(ss);
    }
    return total / double(T);
}

std::string gammatoneToJson(const GammatoneResult& r) {
    std::string s = "{\"valid\":" + std::string(r.valid ? "true" : "false") +
        ",\"channels\":" + std::to_string(r.centerHz.size()) +
        ",\"dominantHz\":" + num(r.dominantHz) + ",\"bandRms\":[";
    for (std::size_t i = 0; i < r.bandRms.size(); ++i) {
        if (i) s += ",";
        s += num(r.bandRms[i]);
    }
    return s + "]}";
}
std::string mfccToJson(const MfccResult& r) {
    std::string s = "{\"valid\":" + std::string(r.valid ? "true" : "false") +
        ",\"frames\":" + std::to_string(r.frames.size()) + ",\"mean\":[";
    for (std::size_t i = 0; i < r.mean.size(); ++i) {
        if (i) s += ",";
        s += num(r.mean[i]);
    }
    return s + "]}";
}
std::string explainAuditory(const GammatoneResult& g, const MfccResult& m) {
    char b[384];
    std::snprintf(b, sizeof b,
        "Gammatone: %zu ERB channels, dominant %.0f Hz. MFCC: %zu frame(s), "
        "%zu coefficient(s). Features for suggestion/template matching only.",
        g.centerHz.size(), g.dominantHz, m.frames.size(), m.mean.size());
    return b;
}

}  // namespace lumen::audio14
