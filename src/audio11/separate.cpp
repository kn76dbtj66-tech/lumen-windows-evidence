#include "lumen/audio11/separate.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
namespace lumen::audio11 {
namespace {
constexpr double PI = 3.14159265358979323846;
using Cx = std::complex<double>;
void fft(std::vector<Cx>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit; if (i < j) std::swap(a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2 * PI / double(len) * (inverse ? 1 : -1);
        Cx wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            Cx w(1, 0);
            for (std::size_t j = 0; j < len / 2; ++j) {
                Cx u = a[i + j], v = a[i + j + len / 2] * w;
                a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wlen;
            }
        }
    }
    if (inverse) for (auto& v : a) v /= double(n);
}
struct Spectrogram {
    int fftSize = 0, hop = 0, bins = 0;
    std::size_t origLen = 0;
    std::vector<std::vector<Cx>> frames; // [frame][bin]
};
Spectrogram stft(std::span<const float> x, StftSpec spec) {
    Spectrogram s; s.fftSize = spec.fftSize; s.hop = spec.hop;
    s.bins = spec.fftSize / 2 + 1; s.origLen = x.size();
    const int N = spec.fftSize;
    for (std::size_t start = 0;; start += std::size_t(spec.hop)) {
        std::vector<Cx> buf(N, Cx(0, 0));
        for (int i = 0; i < N; ++i) {
            long idx = long(start) + i - N;
            double w = 0.5 - 0.5 * std::cos(2 * PI * i / N);
            if (idx >= 0 && idx < long(x.size())) buf[i] = Cx(x[std::size_t(idx)] * w, 0);
        }
        fft(buf, false);
        buf.resize(std::size_t(s.bins));
        s.frames.push_back(std::move(buf));
        if (start > x.size() + std::size_t(N)) break;
    }
    return s;
}
std::vector<float> istft(const Spectrogram& s) {
    const int N = s.fftSize;
    std::vector<double> acc(s.frames.size() * std::size_t(s.hop) + N, 0.0), wacc(acc.size(), 0.0);
    std::vector<double> win(N);
    for (int i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos(2 * PI * i / N);
    for (std::size_t f = 0; f < s.frames.size(); ++f) {
        std::vector<Cx> buf(N, Cx(0, 0));
        for (int k = 0; k < s.bins; ++k) {
            buf[k] = s.frames[f][k];
            if (k > 0 && k < N / 2) buf[N - k] = std::conj(buf[k]);
        }
        fft(buf, true);
        std::size_t base = f * std::size_t(s.hop);
        for (int i = 0; i < N; ++i) { acc[base + i] += buf[i].real() * win[i]; wacc[base + i] += win[i] * win[i]; }
    }
    std::vector<float> out(s.origLen);
    for (std::size_t i = 0; i < s.origLen; ++i) {
        std::size_t idx = i + std::size_t(N);
        out[i] = float(idx < acc.size() && wacc[idx] > 1e-8 ? std::clamp(acc[idx] / wacc[idx], -4.0, 4.0) : 0.0);
    }
    return out;
}
double medianOf(std::vector<double> v) {
    if (v.empty()) return 0;
    std::size_t m = v.size() / 2;
    std::nth_element(v.begin(), v.begin() + long(m), v.end());
    return v[m];
}
bool ok(std::span<const float> x, int sr) {
    if (x.size() < 256 || sr <= 0) return false;
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
double energy(std::span<const float> x) { double e = 0; for (float v : x) e += double(v) * v; return e; }
} // namespace

StftSpec sanitize(StftSpec s) {
    int f = 256; while (f < s.fftSize && f < 8192) f <<= 1;
    s.fftSize = std::clamp(f, 256, 8192);
    if (s.hop <= 0) s.hop = s.fftSize / 4;
    s.hop = std::clamp(s.hop, 32, s.fftSize / 2);
    return s;
}

HpssResult hpss(std::span<const float> x, int sampleRate, StftSpec spec, int kernelFrames, int kernelBins) {
    HpssResult r;
    if (!ok(x, sampleRate)) return r;
    spec = sanitize(spec);
    kernelFrames = std::clamp(kernelFrames | 1, 3, 51);
    kernelBins = std::clamp(kernelBins | 1, 3, 51);
    auto sg = stft(x, spec);
    const std::size_t F = sg.frames.size(); const int B = sg.bins;
    std::vector<std::vector<double>> mag(F, std::vector<double>(B));
    for (std::size_t f = 0; f < F; ++f) for (int b = 0; b < B; ++b) mag[f][b] = std::abs(sg.frames[f][b]);
    Spectrogram harm = sg, perc = sg;
    std::vector<double> tmp; tmp.reserve(51);
    for (std::size_t f = 0; f < F; ++f) {
        for (int b = 0; b < B; ++b) {
            tmp.clear();
            for (int d = -kernelFrames / 2; d <= kernelFrames / 2; ++d) {
                long ff = long(f) + d;
                if (ff >= 0 && ff < long(F)) tmp.push_back(mag[std::size_t(ff)][b]);
            }
            double hMed = medianOf(tmp);
            tmp.clear();
            for (int d = -kernelBins / 2; d <= kernelBins / 2; ++d) {
                int bb = b + d;
                if (bb >= 0 && bb < B) tmp.push_back(mag[f][bb]);
            }
            double pMed = medianOf(tmp);
            double h2 = hMed * hMed, p2 = pMed * pMed, denom = h2 + p2 + 1e-12;
            harm.frames[f][b] = sg.frames[f][b] * (h2 / denom);
            perc.frames[f][b] = sg.frames[f][b] * (p2 / denom);
        }
    }
    r.harmonic = istft(harm); r.percussive = istft(perc);
    double eh = energy(r.harmonic), ep = energy(r.percussive);
    r.harmonicEnergyRatio01 = (eh + ep) > 0 ? eh / (eh + ep) : 0.5;
    r.valid = true;
    return r;
}

RepetResult repet(std::span<const float> x, int sampleRate, double periodSec, StftSpec spec) {
    RepetResult r;
    if (!ok(x, sampleRate) || !std::isfinite(periodSec) || periodSec <= 0) return r;
    spec = sanitize(spec);
    auto sg = stft(x, spec);
    const std::size_t F = sg.frames.size(); const int B = sg.bins;
    std::size_t period = std::max<std::size_t>(1, std::size_t(std::llround(periodSec * sampleRate / spec.hop)));
    if (period >= F) return r;
    Spectrogram bg = sg, fg = sg;
    std::vector<double> tmp;
    for (std::size_t f = 0; f < F; ++f) {
        std::size_t phase = f % period;
        for (int b = 0; b < B; ++b) {
            tmp.clear();
            for (std::size_t g = phase; g < F; g += period) tmp.push_back(std::abs(sg.frames[g][b]));
            double bgMag = medianOf(tmp);
            double mag = std::abs(sg.frames[f][b]) + 1e-12;
            double bgMask = std::clamp(bgMag / mag, 0.0, 1.0);
            bg.frames[f][b] = sg.frames[f][b] * bgMask;
            fg.frames[f][b] = sg.frames[f][b] * (1.0 - bgMask);
        }
    }
    r.background = istft(bg); r.foreground = istft(fg);
    double eb = energy(r.background), ef = energy(r.foreground);
    r.backgroundEnergyRatio01 = (eb + ef) > 0 ? eb / (eb + ef) : 0.0;
    r.valid = true;
    return r;
}

std::vector<double> estimateNoiseProfile(std::span<const float> noise, StftSpec spec) {
    if (noise.empty()) return {};
    spec = sanitize(spec);
    auto sg = stft(noise, spec);
    std::vector<double> prof(std::size_t(sg.bins), 0.0);
    std::size_t used = 0;
    for (std::size_t f = 0; f < sg.frames.size(); ++f) {
        // Skip pad frames at both ends.
        if (f < 2 || f + 2 >= sg.frames.size()) continue;
        for (int b = 0; b < sg.bins; ++b) prof[std::size_t(b)] += std::abs(sg.frames[f][b]);
        ++used;
    }
    if (used) for (auto& v : prof) v /= double(used);
    return prof;
}

namespace {
DenoiseResult spectralProcess(std::span<const float> x, int sr, StftSpec spec,
                              const std::function<double(int, std::size_t, double)>& gainFn,
                              double floorDb) {
    DenoiseResult r; r.gainFloorDb = floorDb;
    if (!ok(x, sr)) return r;
    spec = sanitize(spec);
    auto sg = stft(x, spec);
    double floorGain = std::pow(10.0, std::clamp(floorDb, -60.0, 0.0) / 20.0);
    double gainSum = 0; std::size_t count = 0;
    for (std::size_t f = 0; f < sg.frames.size(); ++f)
        for (int b = 0; b < sg.bins; ++b) {
            double mag = std::abs(sg.frames[f][b]);
            double g = std::clamp(gainFn(b, f, mag), floorGain, 1.0);
            sg.frames[f][b] *= g; gainSum += g; ++count;
        }
    r.cleaned = istft(sg);
    r.meanGain01 = count ? gainSum / double(count) : 1.0;
    r.valid = true;
    return r;
}
} // namespace

DenoiseResult spectralGate(std::span<const float> x, int sr, std::span<const double> noise,
                           StftSpec spec, double overSub, double floorDb) {
    overSub = std::clamp(std::isfinite(overSub) ? overSub : 1.0, 0.0, 4.0);
    return spectralProcess(x, sr, spec, [&](int b, std::size_t, double mag) {
        double n = b < int(noise.size()) ? std::abs(noise[std::size_t(b)]) : 0.0;
        return mag > 1e-12 ? 1.0 - overSub * n / mag : 0.0;
    }, floorDb);
}
DenoiseResult wienerDenoise(std::span<const float> x, int sr, std::span<const double> noise,
                            StftSpec spec, double floorDb) {
    return spectralProcess(x, sr, spec, [&](int b, std::size_t, double mag) {
        double n = b < int(noise.size()) ? std::abs(noise[std::size_t(b)]) : 0.0;
        double p = mag * mag;
        return p > 1e-24 ? 1.0 - n * n / p : 0.0;
    }, floorDb);
}
DenoiseResult dereverbSpectral(std::span<const float> x, int sr, double rt60Sec,
                               double strength01, StftSpec spec, double floorDb) {
    spec = sanitize(spec);
    double rt60 = std::clamp(std::isfinite(rt60Sec) ? rt60Sec : 1.0, 0.05, 10.0);
    double strength = std::clamp(std::isfinite(strength01) ? strength01 : 0.7, 0.0, 1.0);
    // Late-energy estimate: exponentially decaying running power per bin,
    // precomputed frame by frame (stateful, so not via spectralProcess).
    DenoiseResult r; r.gainFloorDb = floorDb;
    if (!ok(x, sr)) return r;
    auto sg = stft(x, spec);
    double frameSec = double(spec.hop) / sr;
    double decay = std::pow(10.0, -6.0 * frameSec / rt60); // power decay for -60dB in RT60
    double floorGain = std::pow(10.0, std::clamp(floorDb, -60.0, 0.0) / 20.0);
    std::vector<double> late(std::size_t(sg.bins), 0.0);
    double gainSum = 0; std::size_t count = 0;
    for (std::size_t f = 0; f < sg.frames.size(); ++f) {
        for (int b = 0; b < sg.bins; ++b) {
            double mag = std::abs(sg.frames[f][b]);
            double p = mag * mag;
            double g = p > 1e-24 ? std::sqrt(std::max(0.0, 1.0 - strength * late[std::size_t(b)] / p)) : 0.0;
            g = std::clamp(g, floorGain, 1.0);
            sg.frames[f][b] *= g; gainSum += g; ++count;
            late[std::size_t(b)] = decay * late[std::size_t(b)] + (1.0 - decay) * p;
        }
    }
    r.cleaned = istft(sg);
    r.meanGain01 = count ? gainSum / double(count) : 1.0;
    r.valid = true;
    return r;
}
std::string explainSeparation(const HpssResult& r) {
    if (!r.valid) return "HPSS unavailable (signal too short or invalid).";
    char buf[192];
    std::snprintf(buf, sizeof buf, "Harmonic %.0f%% / percussive %.0f%% of separated energy (preview).",
                  100 * r.harmonicEnergyRatio01, 100 * (1 - r.harmonicEnergyRatio01));
    return buf;
}
} // namespace lumen::audio11
