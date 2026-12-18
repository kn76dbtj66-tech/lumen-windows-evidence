// LUMEN audio15 — resampling / fractional delay / quantization.
#include "lumen/audio15/resample15.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::audio15 {
namespace {
constexpr double kPi = 3.14159265358979323846;

double sinc(double t) {
    if (std::abs(t) < 1e-12) return 1.0;
    return std::sin(kPi * t) / (kPi * t);
}
// Blackman window over u in [-1, 1].
double blackman(double u) {
    if (u <= -1.0 || u >= 1.0) return 0.0;
    const double a = kPi * (u + 1.0);  // 0..2pi
    return 0.42 - 0.5 * std::cos(a) + 0.08 * std::cos(2.0 * a);
}
struct Rng {
    std::uint32_t s;
    explicit Rng(std::uint32_t seed) : s(seed ? seed : 0x9E3779B9u) {}
    double uniform() {  // [0,1)
        s = s * 1664525u + 1013904223u;
        return double(s >> 8) / 16777216.0;
    }
};
std::string fmt(const char* pattern, double a, double b, double c) {
    char buf[256];
    std::snprintf(buf, sizeof buf, pattern, a, b, c);
    return buf;
}
}  // namespace

std::vector<float> fractionalDelay(std::span<const float> x,
                                   double delaySamples, int taps) {
    std::vector<float> y(x.size(), 0.0f);
    if (x.empty() || !std::isfinite(delaySamples)) return y;
    taps = std::clamp(taps, 8, 256);
    if (taps % 2) ++taps;
    const int half = taps / 2;
    // Kernel weights depend only on the fractional part: w[k] for input
    // offset k relative to floor(n - delay).
    const double frac = delaySamples - std::floor(delaySamples);
    std::vector<double> w{std::vector<double>(std::size_t(taps))};
    double sum = 0.0;
    for (int k = -half; k < half; ++k) {
        const double t = double(k) + frac;  // distance from kernel centre
        w[std::size_t(k + half)] = sinc(t) * blackman(t / half);
        sum += w[std::size_t(k + half)];
    }
    if (std::abs(sum) > 1e-12)
        for (double& v : w) v /= sum;  // exact DC gain
    const long long base = static_cast<long long>(std::floor(delaySamples));
    for (std::size_t n = 0; n < x.size(); ++n) {
        double acc = 0.0;
        for (int k = -half; k < half; ++k) {
            const long long idx = static_cast<long long>(n) - base + k;
            if (idx >= 0 && idx < static_cast<long long>(x.size()))
                acc += w[std::size_t(k + half)] * double(x[std::size_t(idx)]);
        }
        y[n] = float(acc);
    }
    return y;
}

std::vector<float> farrowDelay(std::span<const float> x, double delaySamples,
                               int order) {
    std::vector<float> y(x.size(), 0.0f);
    if (x.empty() || !std::isfinite(delaySamples)) return y;
    order = std::clamp(order, 1, 7);
    const int nodes = order + 1;
    const int start = -(order / 2);  // node offsets around the target
    const double frac = delaySamples - std::floor(delaySamples);
    // Lagrange weights for evaluating at position -frac relative to the
    // integer sample floor(n - delay): nodes at start..start+order.
    std::vector<double> w(std::size_t(nodes), 1.0);
    const double pos = -frac;
    for (int i = 0; i < nodes; ++i) {
        double wi = 1.0;
        for (int j = 0; j < nodes; ++j) {
            if (j == i) continue;
            wi *= (pos - double(start + j)) / double(i - j);
        }
        w[std::size_t(i)] = wi;
    }
    const long long base = static_cast<long long>(std::floor(delaySamples));
    for (std::size_t n = 0; n < x.size(); ++n) {
        double acc = 0.0;
        for (int i = 0; i < nodes; ++i) {
            const long long idx =
                static_cast<long long>(n) - base + start + i;
            if (idx >= 0 && idx < static_cast<long long>(x.size()))
                acc += w[std::size_t(i)] * double(x[std::size_t(idx)]);
        }
        y[n] = float(acc);
    }
    return y;
}

ResampleResult resampleSinc(std::span<const float> x, int inRate, int outRate,
                            int halfTaps) {
    ResampleResult r;
    r.inRate = inRate;
    r.outRate = outRate;
    if (x.empty() || inRate <= 0 || outRate <= 0) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    halfTaps = std::clamp(halfTaps, 4, 128);
    const double ratio = double(outRate) / double(inRate);
    const double cutoff = std::min(1.0, ratio) * 0.92;  // of input Nyquist
    r.cutoffFraction = cutoff;
    const std::size_t outLen =
        std::size_t(std::llround(double(x.size()) * ratio));
    r.samples.assign(outLen, 0.0f);
    // Kernel support widens when downsampling so the anti-alias filter
    // keeps the same transition width in output-rate terms.
    const double support = halfTaps / std::min(1.0, ratio);
    for (std::size_t m = 0; m < outLen; ++m) {
        const double centre = double(m) / ratio;  // in input samples
        const long long lo =
            static_cast<long long>(std::ceil(centre - support));
        const long long hi =
            static_cast<long long>(std::floor(centre + support));
        double acc = 0.0, wsum = 0.0;
        for (long long i = lo; i <= hi; ++i) {
            const double t = (centre - double(i)) * cutoff;
            const double w = cutoff * sinc(t) *
                             blackman((centre - double(i)) / support);
            wsum += w;
            if (i >= 0 && i < static_cast<long long>(x.size()))
                acc += w * double(x[std::size_t(i)]);
        }
        r.samples[m] = float(std::abs(wsum) > 1e-12 ? acc / wsum : 0.0);
    }
    double e = 0.0;
    for (float v : r.samples) {
        e += double(v) * v;
        r.peak = std::max(r.peak, double(std::abs(v)));
    }
    r.rms = outLen ? std::sqrt(e / double(outLen)) : 0.0;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"inRate\":%d,\"outRate\":%d,"
                  "\"samples\":%zu,\"rms\":%.6f,\"peak\":%.6f,"
                  "\"cutoffFraction\":%.4f}",
                  inRate, outRate, outLen, r.rms, r.peak, cutoff);
    r.diagnosticsJson = buf;
    return r;
}

double theoreticalSnrDb(int bits) { return 6.0206 * bits + 1.7609; }

QuantizeResult quantize(std::span<const float> x, int bits, DitherMode mode,
                        std::uint32_t seed) {
    QuantizeResult r;
    r.bits = bits;
    r.mode = mode;
    if (bits < 2 || bits > 24) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const double levels = std::ldexp(1.0, bits - 1);  // 2^(bits-1)
    r.step = 1.0 / levels;
    const double lo = -levels, hi = levels - 1.0;
    r.codes.resize(x.size());
    r.samples.resize(x.size());
    Rng rng(seed);
    double e1 = 0.0, e2 = 0.0;  // previous quantization errors
    double sig = 0.0, err = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        double v = double(x[i]);
        if (std::abs(v) >= 1.0) ++r.clipped;
        if (mode == DitherMode::Tpdf)
            v += (rng.uniform() - rng.uniform()) * r.step;
        else if (mode == DitherMode::NoiseShape1 ||
                 mode == DitherMode::NoiseShape2)
            // TPDF dither inside the loop decorrelates the error so the
            // NTF actually shapes white noise (undithered sine inputs
            // limit-cycle and the shaping gain largely disappears).
            v += (rng.uniform() - rng.uniform()) * r.step;
        if (mode == DitherMode::NoiseShape1)
            v += e1;  // e1 = base_prev - Q_prev, so this is NTF (1-z^-1)
        else if (mode == DitherMode::NoiseShape2)
            v += 2.0 * e1 - e2;  // NTF (1-z^-1)^2
        // Error is measured against the undithered base (x + feedback):
        // measuring against the dithered v would let the dither itself
        // pass through unshaped and swamp the in-band gain.
        const double base = double(x[i]) +
            (mode == DitherMode::NoiseShape1 ? e1
             : mode == DitherMode::NoiseShape2 ? 2.0 * e1 - e2 : 0.0);
        double code = std::clamp(std::round(v * levels), lo, hi);
        const double recon = code / levels;
        if (mode == DitherMode::NoiseShape1 ||
            mode == DitherMode::NoiseShape2) {
            e2 = e1;
            e1 = base - recon;
        }
        r.codes[i] = std::int32_t(code);
        r.samples[i] = float(recon);
        const double d = double(x[i]) - recon;
        sig += double(x[i]) * double(x[i]);
        err += d * d;
        r.maxAbsError = std::max(r.maxAbsError, std::abs(d));
    }
    r.rmsError = x.empty() ? 0.0 : std::sqrt(err / double(x.size()));
    r.snrDb = err <= 0.0 ? 999.0
                         : (sig <= 0.0 ? 0.0 : 10.0 * std::log10(sig / err));
    r.valid = true;
    const char* modeName = mode == DitherMode::None    ? "none"
                           : mode == DitherMode::Tpdf  ? "tpdf"
                           : mode == DitherMode::NoiseShape1 ? "ns1" : "ns2";
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"bits\":%d,\"mode\":\"%s\","
                  "\"snrDb\":%.3f,\"maxAbsError\":%.8f,\"clipped\":%zu}",
                  bits, modeName, r.snrDb, r.maxAbsError, r.clipped);
    r.diagnosticsJson = buf;
    return r;
}

std::string explainResample(const ResampleResult& r) {
    if (!r.valid) return "resample: invalid input";
    return fmt("resampled to %zu samples, rms %.4f, peak %.4f",
               double(r.samples.size()), r.rms, r.peak) +
           " (preview buffer only)";
}
std::string explainQuantize(const QuantizeResult& r) {
    if (!r.valid) return "quantize: invalid bit depth";
    return fmt("quantized: SNR %.2f dB, max error %.6f, clipped %.0f",
               r.snrDb, r.maxAbsError, double(r.clipped));
}

}  // namespace lumen::audio15
