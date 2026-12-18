#include "lumen/audio11/stretch.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
namespace lumen::audio11 {
namespace {
constexpr double PI = 3.14159265358979323846;
using Cx = std::complex<double>;
void fft(std::vector<Cx>& a, bool inverse) {
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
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
double wrapPhase(double p) { while (p > PI) p -= 2 * PI; while (p <= -PI) p += 2 * PI; return p; }
bool finiteSpan(std::span<const float> x) {
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
} // namespace

StretchSpec sanitize(StretchSpec s) {
    if (!std::isfinite(s.rate)) s.rate = 1.0;
    s.rate = std::clamp(s.rate, 0.25, 4.0);
    int f = 256; while (f < s.fftSize && f < 8192) f <<= 1;
    s.fftSize = std::clamp(f, 256, 8192);
    if (s.hop <= 0) s.hop = s.fftSize / 4;
    s.hop = std::clamp(s.hop, 32, s.fftSize / 2);
    return s;
}

std::vector<float> timeStretch(std::span<const float> x, int sampleRate, StretchSpec spec) {
    if (x.empty() || sampleRate <= 0 || !finiteSpan(x)) return {};
    spec = sanitize(spec);
    if (std::abs(spec.rate - 1.0) < 1e-9) return {x.begin(), x.end()};
    const int N = spec.fftSize, H = spec.hop, bins = N / 2 + 1;
    std::vector<double> win(N);
    for (int i = 0; i < N; ++i) win[i] = 0.5 - 0.5 * std::cos(2 * PI * i / N);
    // Analysis frames (zero-padded both ends by N).
    std::vector<std::vector<Cx>> frames;
    for (std::size_t start = 0;; start += std::size_t(H)) {
        std::vector<Cx> buf(N, Cx(0, 0));
        for (int i = 0; i < N; ++i) {
            long idx = long(start) + i - N;
            if (idx >= 0 && idx < long(x.size())) buf[i] = Cx(x[std::size_t(idx)] * win[i], 0);
        }
        fft(buf, false);
        frames.push_back(std::move(buf));
        if (start > x.size() + std::size_t(N)) break;
    }
    const std::size_t outFrames = std::size_t(std::ceil(double(frames.size()) / spec.rate));
    std::vector<double> outAcc(outFrames * std::size_t(H) + N, 0.0), winAcc(outAcc.size(), 0.0);
    std::vector<double> prevPhase(bins, 0.0), synthPhase(bins, 0.0), prevDev(bins, 0.0);
    bool first = true;
    std::size_t prevIndex = 0;
    for (std::size_t of = 0; of < outFrames; ++of) {
        double pos = double(of) * spec.rate;
        std::size_t i0 = std::min<std::size_t>(std::size_t(pos), frames.size() - 1);
        std::size_t i1 = std::min(i0 + 1, frames.size() - 1);
        double frac = pos - double(i0);
        std::vector<Cx> buf(N, Cx(0, 0));
        for (int k = 0; k < bins; ++k) {
            double mag = (1 - frac) * std::abs(frames[i0][k]) + frac * std::abs(frames[i1][k]);
            double phase = std::arg(frames[i0][k]);
            if (first) { synthPhase[k] = phase; }
            else {
                // Synthesis hop == analysis hop, so phase advances by the
                // true per-hop amount regardless of rate (pitch preserved);
                // the deviation is measured over however many analysis
                // frames the time pointer moved (0 when slowing down).
                double expected = 2 * PI * H * k / N;
                long di = long(i0) - long(prevIndex);
                if (di > 0)
                    prevDev[k] = wrapPhase(phase - prevPhase[k] - expected * double(di)) / double(di);
                synthPhase[k] += expected + prevDev[k];
            }
            if (first || i0 != prevIndex) prevPhase[k] = phase;
            buf[k] = std::polar(mag, synthPhase[k]);
            if (k > 0 && k < N / 2) buf[N - k] = std::conj(buf[k]);
        }
        first = false;
        prevIndex = i0;
        fft(buf, true);
        std::size_t base = of * std::size_t(H);
        for (int i = 0; i < N; ++i) {
            outAcc[base + i] += buf[i].real() * win[i];
            winAcc[base + i] += win[i] * win[i];
        }
    }
    std::size_t target = std::size_t(std::llround(double(x.size()) / spec.rate));
    std::vector<float> out(target);
    for (std::size_t i = 0; i < target; ++i) {
        // The N-sample analysis pad maps to N/rate output samples.
        std::size_t idx = i + std::size_t(std::llround(double(N) / spec.rate));
        double v = (idx < outAcc.size() && winAcc[idx] > 1e-8) ? outAcc[idx] / winAcc[idx] : 0.0;
        out[i] = float(std::clamp(v, -4.0, 4.0));
    }
    // Phase-vocoder overlap incoherence loses a few dB; restore input RMS
    // (gain capped so near-silence is not blown up).
    double inE = 0, outE = 0;
    for (float v : x) inE += double(v) * v;
    for (float v : out) outE += double(v) * v;
    if (inE > 1e-12 && outE > 1e-12) {
        double g = std::clamp(std::sqrt((inE / double(x.size())) / (outE / double(out.size()))), 0.5, 2.0);
        for (auto& v : out) v = float(std::clamp(v * g, -4.0, 4.0));
    }
    return out;
}

std::vector<float> wsolaStretch(std::span<const float> x, int sampleRate, double rate) {
    if (x.empty() || sampleRate <= 0 || !finiteSpan(x)) return {};
    rate = std::clamp(std::isfinite(rate) ? rate : 1.0, 0.25, 4.0);
    if (std::abs(rate - 1.0) < 1e-9) return {x.begin(), x.end()};
    const int W = 1024, Hs = W / 4;
    const double Ha = Hs * rate;
    std::size_t target = std::size_t(std::llround(double(x.size()) / rate));
    std::vector<double> acc(target + W, 0.0), wacc(target + W, 0.0);
    std::vector<double> win(W);
    for (int i = 0; i < W; ++i) win[i] = 0.5 - 0.5 * std::cos(2 * PI * i / W);
    std::size_t outPos = 0;
    double inPos = 0.0;
    const int tol = W / 4;
    while (outPos < target) {
        long best = long(std::llround(inPos));
        if (outPos > 0) { // search best overlap correlation with synthesised tail
            double bestScore = -1e100;
            for (long cand = best - tol; cand <= best + tol; cand += 4) {
                if (cand < 0 || cand + Hs >= long(x.size())) continue;
                double score = 0, e1 = 0, e2 = 0;
                for (int i = 0; i < Hs; ++i) {
                    double ref = (wacc[outPos + i] > 1e-8) ? acc[outPos + i] / wacc[outPos + i] : 0.0;
                    double v = x[std::size_t(cand + i)];
                    score += ref * v; e1 += ref * ref; e2 += v * v;
                }
                score /= std::sqrt(e1 * e2 + 1e-12);
                if (score > bestScore) { bestScore = score; best = cand; }
            }
        }
        for (int i = 0; i < W; ++i) {
            long idx = best + i;
            double v = (idx >= 0 && idx < long(x.size())) ? x[std::size_t(idx)] : 0.0;
            acc[outPos + i] += v * win[i];
            wacc[outPos + i] += win[i];
        }
        outPos += Hs; inPos += Ha;
        if (inPos > double(x.size()) + W) break;
    }
    std::vector<float> out(target);
    for (std::size_t i = 0; i < target; ++i)
        out[i] = float(wacc[i] > 1e-8 ? std::clamp(acc[i] / wacc[i], -4.0, 4.0) : 0.0);
    return out;
}

std::vector<float> resampleRate(std::span<const float> x, double factor) {
    if (x.empty() || !std::isfinite(factor) || factor <= 0) return {};
    factor = std::clamp(factor, 0.1, 10.0);
    std::size_t n = std::max<std::size_t>(1, std::size_t(std::llround(double(x.size()) / factor)));
    std::vector<float> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        double pos = double(i) * factor;
        std::size_t i0 = std::min<std::size_t>(std::size_t(pos), x.size() - 1);
        std::size_t i1 = std::min(i0 + 1, x.size() - 1);
        double f = pos - double(i0);
        out[i] = float((1 - f) * x[i0] + f * x[i1]);
    }
    return out;
}

std::vector<float> pitchShift(std::span<const float> x, int sampleRate, double semitones, StretchSpec spec) {
    if (x.empty() || sampleRate <= 0) return {};
    semitones = std::clamp(std::isfinite(semitones) ? semitones : 0.0, -24.0, 24.0);
    if (std::abs(semitones) < 1e-9) return {x.begin(), x.end()};
    double factor = std::pow(2.0, semitones / 12.0);
    spec.rate = 1.0 / factor; // longer for pitch-up
    auto stretched = timeStretch(x, sampleRate, spec);
    auto out = resampleRate(stretched, factor);
    out.resize(x.size(), 0.0f);
    return out;
}

double dominantFreq(std::span<const float> x, int sampleRate) {
    if (x.size() < 64 || sampleRate <= 0) return 0.0;
    std::size_t n = 256; while (n * 2 <= std::min<std::size_t>(x.size(), 16384)) n <<= 1;
    std::vector<Cx> buf(n);
    double energy = 0;
    std::size_t off = (x.size() - n) / 2;
    for (std::size_t i = 0; i < n; ++i) {
        double w = 0.5 - 0.5 * std::cos(2 * PI * double(i) / double(n));
        buf[i] = Cx(x[off + i] * w, 0); energy += double(x[off + i]) * x[off + i];
    }
    if (energy < 1e-12) return 0.0;
    fft(buf, false);
    std::size_t peak = 1; double best = 0;
    for (std::size_t k = 1; k < n / 2; ++k) {
        double m = std::abs(buf[k]);
        if (m > best) { best = m; peak = k; }
    }
    double a = std::abs(buf[peak - 1]), b = best, c = std::abs(buf[std::min(peak + 1, n / 2 - 1)]);
    double denom = a - 2 * b + c;
    double shift = std::abs(denom) > 1e-12 ? 0.5 * (a - c) / denom : 0.0;
    return (double(peak) + std::clamp(shift, -0.5, 0.5)) * sampleRate / double(n);
}

std::string stretchToJson(const StretchSpec& s, std::size_t inLen, std::size_t outLen, int sampleRate) {
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "{\"rate\":%.4f,\"fftSize\":%d,\"inSec\":%.3f,\"outSec\":%.3f,\"previewOnly\":true}",
        s.rate, s.fftSize, sampleRate ? double(inLen) / sampleRate : 0.0,
        sampleRate ? double(outLen) / sampleRate : 0.0);
    return buf;
}
std::string explainStretch(const StretchSpec& s, std::size_t inLen, std::size_t outLen, int sampleRate) {
    char buf[256];
    std::snprintf(buf, sizeof buf, "Phase-vocoder stretch x%.2f: %.2fs -> %.2fs, pitch preserved (preview).",
        s.rate, sampleRate ? double(inLen) / sampleRate : 0.0,
        sampleRate ? double(outLen) / sampleRate : 0.0);
    return buf;
}
} // namespace lumen::audio11
