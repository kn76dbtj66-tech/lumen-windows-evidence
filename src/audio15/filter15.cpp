// LUMEN audio15 — Butterworth SOS design/response, SVF.
#include "lumen/audio15/filter15.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace lumen::audio15 {
namespace {
constexpr double kPi = 3.14159265358979323846;

// Bilinear-transform an analog biquad (n2 s^2+n1 s+n0)/(s^2+d1 s+d0).
Biquad15 bilinear2(double n2, double n1, double n0, double d1, double d0,
                   double K) {
    const double a0 = K * K + d1 * K + d0;
    Biquad15 b;
    b.b0 = (n2 * K * K + n1 * K + n0) / a0;
    b.b1 = (-2.0 * n2 * K * K + 2.0 * n0) / a0;
    b.b2 = (n2 * K * K - n1 * K + n0) / a0;
    b.a1 = (-2.0 * K * K + 2.0 * d0) / a0;
    b.a2 = (K * K - d1 * K + d0) / a0;
    return b;
}
// Analog first-order section (n1 s+n0)/(s+d0) as a biquad with b2=a2=0.
Biquad15 bilinear1(double n1, double n0, double d0, double K) {
    const double a0 = K + d0;
    Biquad15 b;
    b.b0 = (n1 * K + n0) / a0;
    b.b1 = (-n1 * K + n0) / a0;
    b.b2 = 0.0;
    b.a1 = (-K + d0) / a0;
    b.a2 = 0.0;
    return b;
}
double poleRadius(const Biquad15& b) {
    // Roots of z^2 + a1 z + a2.
    const double disc = b.a1 * b.a1 - 4.0 * b.a2;
    if (disc >= 0.0) {
        const double sq = std::sqrt(disc);
        return std::max(std::abs((-b.a1 + sq) / 2.0),
                        std::abs((-b.a1 - sq) / 2.0));
    }
    return std::sqrt(std::abs(b.a2));  // conjugate pair: |z|^2 = a2
}
}  // namespace

SosFilter15 butterworth(int order, double cutoffHz, double sampleRate,
                        bool highpass) {
    SosFilter15 f;
    f.order = order;
    f.cutoffHz = cutoffHz;
    f.sampleRate = sampleRate;
    f.highpass = highpass;
    if (order < 1 || order > 12 || sampleRate <= 0.0 || cutoffHz <= 0.0 ||
        cutoffHz >= sampleRate / 2.0) {
        f.diagnosticsJson = "{\"valid\":false}";
        return f;
    }
    const double K = 2.0 * sampleRate;
    const double wc = K * std::tan(kPi * cutoffHz / sampleRate);  // prewarp
    // Analog prototype poles on the unit circle, left half plane:
    // theta_k = pi/2 + (2k+1) pi / (2N). Pair conjugates (Im > 0);
    // an odd order leaves one real pole at s = -wc.
    for (int k = 0; k < order; ++k) {
        const double theta = kPi / 2.0 + (2.0 * k + 1.0) * kPi / (2.0 * order);
        const double re = std::cos(theta), im = std::sin(theta);
        if (im > 1e-12) {
            // Denominator s^2 - 2 Re(p) wc s + wc^2 (same LP and HP).
            const double d1 = -2.0 * re * wc, d0 = wc * wc;
            if (highpass)
                f.sections.push_back(bilinear2(1.0, 0.0, 0.0, d1, d0, K));
            else
                f.sections.push_back(bilinear2(0.0, 0.0, wc * wc, d1, d0, K));
        } else if (std::abs(im) <= 1e-12) {
            if (highpass)
                f.sections.push_back(bilinear1(1.0, 0.0, wc, K));
            else
                f.sections.push_back(bilinear1(0.0, wc, wc, K));
        }
    }
    // Normalise passband gain to exactly 1 (DC for LP, Nyquist for HP).
    double gain = 1.0;
    for (const Biquad15& b : f.sections) {
        if (highpass)
            gain *= (b.b0 - b.b1 + b.b2) / (1.0 - b.a1 + b.a2);
        else
            gain *= (b.b0 + b.b1 + b.b2) / (1.0 + b.a1 + b.a2);
    }
    if (std::abs(gain) > 1e-300 && !f.sections.empty()) {
        f.sections[0].b0 /= gain;
        f.sections[0].b1 /= gain;
        f.sections[0].b2 /= gain;
    }
    f.maxPoleRadius = 0.0;
    for (const Biquad15& b : f.sections)
        f.maxPoleRadius = std::max(f.maxPoleRadius, poleRadius(b));
    f.valid = f.maxPoleRadius < 1.0;
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"order\":%d,\"cutoffHz\":%.3f,"
                  "\"sampleRate\":%.1f,\"highpass\":%s,\"sections\":%zu,"
                  "\"maxPoleRadius\":%.9f}",
                  f.valid ? "true" : "false", order, cutoffHz, sampleRate,
                  highpass ? "true" : "false", f.sections.size(),
                  f.maxPoleRadius);
    f.diagnosticsJson = buf;
    return f;
}

FreqResponse15 freqResponse(const SosFilter15& f, double freqHz) {
    FreqResponse15 r;
    if (!f.valid || f.sampleRate <= 0.0) return r;
    const double w = 2.0 * kPi * freqHz / f.sampleRate;
    const std::complex<double> z1 = std::polar(1.0, -w);       // z^-1
    const std::complex<double> z2 = std::polar(1.0, -2.0 * w); // z^-2
    std::complex<double> h(1.0, 0.0);
    double delay = 0.0;
    for (const Biquad15& b : f.sections) {
        const std::complex<double> num = b.b0 + b.b1 * z1 + b.b2 * z2;
        const std::complex<double> den = 1.0 + b.a1 * z1 + b.a2 * z2;
        h *= num / den;
        // tau = Re{ (b1 z^-1 + 2 b2 z^-2)/num - (a1 z^-1 + 2 a2 z^-2)/den }
        delay += ((b.b1 * z1 + 2.0 * b.b2 * z2) / num -
                  (b.a1 * z1 + 2.0 * b.a2 * z2) / den)
                     .real();
    }
    const double mag = std::abs(h);
    r.magnitudeDb = mag > 0.0 ? 20.0 * std::log10(mag) : -400.0;
    r.phaseRad = std::arg(h);
    r.groupDelaySamples = delay;
    return r;
}

SosProcessor15::SosProcessor15(const SosFilter15& f)
    : sections_(f.valid ? f.sections : std::vector<Biquad15>{}),
      s1_(sections_.size(), 0.0),
      s2_(sections_.size(), 0.0) {}

void SosProcessor15::reset() {
    std::fill(s1_.begin(), s1_.end(), 0.0);
    std::fill(s2_.begin(), s2_.end(), 0.0);
}

double SosProcessor15::processSample(double x) {
    double v = x;
    for (std::size_t i = 0; i < sections_.size(); ++i) {
        const Biquad15& b = sections_[i];
        const double y = b.b0 * v + s1_[i];       // DF2T
        s1_[i] = b.b1 * v - b.a1 * y + s2_[i];
        s2_[i] = b.b2 * v - b.a2 * y;
        v = y;
    }
    return v;
}

std::vector<float> SosProcessor15::process(std::span<const float> x) {
    std::vector<float> y(x.size());
    for (std::size_t i = 0; i < x.size(); ++i)
        y[i] = float(processSample(double(x[i])));
    return y;
}

StateVariable15::StateVariable15(double sampleRate, double cutoffHz, double q)
    : sr_(sampleRate), cutoff_(cutoffHz), q_(q) {
    updateCoeffs();
}
void StateVariable15::updateCoeffs() {
    const double fc = std::clamp(cutoff_, 1.0, 0.49 * sr_);
    g_ = std::tan(kPi * fc / sr_);
    k_ = 1.0 / std::max(q_, 0.05);
}
void StateVariable15::setCutoff(double cutoffHz) {
    cutoff_ = cutoffHz;
    updateCoeffs();
}
void StateVariable15::setQ(double q) {
    q_ = q;
    updateCoeffs();
}
void StateVariable15::reset() { ic1_ = ic2_ = 0.0; }

StateVariable15::Outputs StateVariable15::processSample(double x) {
    const double a1 = 1.0 / (1.0 + g_ * (g_ + k_));
    const double a2 = g_ * a1;
    const double a3 = g_ * a2;
    const double v3 = x - ic2_;
    const double v1 = a1 * ic1_ + a2 * v3;             // band
    const double v2 = ic2_ + a2 * ic1_ + a3 * v3;      // low
    ic1_ = 2.0 * v1 - ic1_;
    ic2_ = 2.0 * v2 - ic2_;
    Outputs o;
    o.low = v2;
    o.band = v1;
    o.high = x - k_ * v1 - v2;
    o.notch = x - k_ * v1;
    return o;
}

std::vector<float> svfSweepLowpass(std::span<const float> x, double sampleRate,
                                   double startHz, double endHz, double q) {
    std::vector<float> y(x.size(), 0.0f);
    if (x.empty() || sampleRate <= 0.0 || startHz <= 0.0 || endHz <= 0.0)
        return y;
    StateVariable15 svf(sampleRate, startHz, q);
    const double logRatio = std::log(endHz / startHz);
    for (std::size_t i = 0; i < x.size(); ++i) {
        const double t = x.size() > 1 ? double(i) / double(x.size() - 1) : 0.0;
        svf.setCutoff(startHz * std::exp(logRatio * t));
        y[i] = float(svf.processSample(double(x[i])).low);
    }
    return y;
}

double onePoleAlpha(double cutoffHz, double sampleRate) {
    if (sampleRate <= 0.0 || cutoffHz <= 0.0) return 0.0;
    return 1.0 - std::exp(-2.0 * kPi * cutoffHz / sampleRate);
}

std::string explainSos(const SosFilter15& f) {
    if (!f.valid) return "butterworth: invalid parameters or unstable";
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "butterworth %s order %d, cutoff %.1f Hz, %zu sections, "
                  "max pole radius %.6f (stable)",
                  f.highpass ? "highpass" : "lowpass", f.order, f.cutoffHz,
                  f.sections.size(), f.maxPoleRadius);
    return buf;
}

}  // namespace lumen::audio15
