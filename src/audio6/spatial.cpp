#include "lumen/audio6/spatial.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <numeric>

namespace lumen::audio6 {
namespace {
constexpr double kPi = 3.14159265358979323846;
std::size_t commonLen(std::span<const float> a, std::span<const float> b) {
    return std::min(a.size(), b.size());
}
double energy(std::span<const float> x) {
    double e = 0; for (float v : x) e += double(v) * v; return e;
}
void fft(std::vector<std::complex<double>>& x, bool inverse) {
    const std::size_t n = x.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * kPi / double(len) * (inverse ? 1 : -1);
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1, 0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                const auto u = x[i + k], v = x[i + k + len / 2] * w;
                x[i + k] = u + v; x[i + k + len / 2] = u - v; w *= wlen;
            }
        }
    }
    if (inverse) for (auto& v : x) v /= double(n);
}
} // namespace

const char* toString(BiquadType t) {
    switch (t) {
        case BiquadType::LowPass: return "lowpass";
        case BiquadType::HighPass: return "highpass";
        case BiquadType::BandPass: return "bandpass";
        case BiquadType::Peaking: return "peaking";
        case BiquadType::LowShelf: return "lowshelf";
        case BiquadType::HighShelf: return "highshelf";
        case BiquadType::Notch: return "notch";
    }
    return "?";
}

Biquad::Biquad(BiquadType type, double sr, double freqHz, double q, double gainDb) {
    if (sr <= 0 || freqHz <= 0 || freqHz >= sr / 2 || q <= 0) return; // identity
    const double w = 2 * kPi * freqHz / sr;
    const double alpha = std::sin(w) / (2 * q);
    const double cw = std::cos(w);
    const double A = std::pow(10.0, gainDb / 40.0);
    double b0 = 1, b1 = 0, b2 = 0, a0 = 1, a1 = 0, a2 = 0;
    switch (type) {
        case BiquadType::LowPass:
            b0 = (1 - cw) / 2; b1 = 1 - cw; b2 = (1 - cw) / 2;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
        case BiquadType::HighPass:
            b0 = (1 + cw) / 2; b1 = -(1 + cw); b2 = (1 + cw) / 2;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
        case BiquadType::BandPass:
            b0 = alpha; b1 = 0; b2 = -alpha;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
        case BiquadType::Notch:
            b0 = 1; b1 = -2 * cw; b2 = 1;
            a0 = 1 + alpha; a1 = -2 * cw; a2 = 1 - alpha; break;
        case BiquadType::Peaking:
            b0 = 1 + alpha * A; b1 = -2 * cw; b2 = 1 - alpha * A;
            a0 = 1 + alpha / A; a1 = -2 * cw; a2 = 1 - alpha / A; break;
        case BiquadType::LowShelf: {
            const double s = 2 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1) - (A - 1) * cw + s);
            b1 = 2 * A * ((A - 1) - (A + 1) * cw);
            b2 = A * ((A + 1) - (A - 1) * cw - s);
            a0 = (A + 1) + (A - 1) * cw + s;
            a1 = -2 * ((A - 1) + (A + 1) * cw);
            a2 = (A + 1) + (A - 1) * cw - s; break;
        }
        case BiquadType::HighShelf: {
            const double s = 2 * std::sqrt(A) * alpha;
            b0 = A * ((A + 1) + (A - 1) * cw + s);
            b1 = -2 * A * ((A - 1) + (A + 1) * cw);
            b2 = A * ((A + 1) + (A - 1) * cw - s);
            a0 = (A + 1) - (A - 1) * cw + s;
            a1 = 2 * ((A - 1) - (A + 1) * cw);
            a2 = (A + 1) - (A - 1) * cw - s; break;
        }
    }
    b0_ = b0 / a0; b1_ = b1 / a0; b2_ = b2 / a0; a1_ = a1 / a0; a2_ = a2 / a0;
    valid_ = true;
}

double Biquad::process(double x) {
    const double y = b0_ * x + b1_ * x1_ + b2_ * x2_ - a1_ * y1_ - a2_ * y2_;
    x2_ = x1_; x1_ = x; y2_ = y1_; y1_ = y;
    return y;
}
std::vector<float> Biquad::process(std::span<const float> in) {
    std::vector<float> out(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) out[i] = float(process(double(in[i])));
    return out;
}
double Biquad::magnitudeAt(double freqHz, double sr) const {
    if (sr <= 0 || freqHz < 0) return 0;
    const double w = 2 * kPi * freqHz / sr;
    const std::complex<double> z1(std::cos(w), -std::sin(w));
    const std::complex<double> z2 = z1 * z1;
    const auto num = b0_ + b1_ * z1 + b2_ * z2;
    const auto den = 1.0 + a1_ * z1 + a2_ * z2;
    return std::abs(den) > 1e-12 ? std::abs(num) / std::abs(den) : 0.0;
}
double Biquad::magnitudeDbAt(double freqHz, double sr) const {
    const double m = magnitudeAt(freqHz, sr);
    return m > 1e-12 ? 20 * std::log10(m) : -240.0;
}

MidSide encodeMidSide(std::span<const float> l, std::span<const float> r) {
    const std::size_t n = commonLen(l, r);
    MidSide ms; ms.mid.resize(n); ms.side.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        ms.mid[i] = 0.5f * (l[i] + r[i]);
        ms.side[i] = 0.5f * (l[i] - r[i]);
    }
    return ms;
}
StereoPair decodeMidSide(std::span<const float> mid, std::span<const float> side) {
    const std::size_t n = commonLen(mid, side);
    StereoPair p; p.left.resize(n); p.right.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        p.left[i] = mid[i] + side[i];
        p.right[i] = mid[i] - side[i];
    }
    return p;
}

StereoMetrics stereoMetrics(std::span<const float> l, std::span<const float> r) {
    StereoMetrics m;
    const std::size_t n = commonLen(l, r);
    if (n == 0) return m;
    double el = 0, er = 0, cross = 0, mono = 0;
    for (std::size_t i = 0; i < n; ++i) {
        el += double(l[i]) * l[i]; er += double(r[i]) * r[i];
        cross += double(l[i]) * r[i];
        const double s = 0.5 * (double(l[i]) + r[i]); mono += s * s;
        m.peakLeft = std::max(m.peakLeft, std::abs(double(l[i])));
        m.peakRight = std::max(m.peakRight, std::abs(double(r[i])));
    }
    m.rmsLeft = std::sqrt(el / n); m.rmsRight = std::sqrt(er / n);
    m.silent = (el + er) < 1e-12;
    if (!m.silent) {
        m.correlation = (el > 0 && er > 0) ? std::clamp(cross / std::sqrt(el * er), -1.0, 1.0) : 0.0;
        m.balance01 = (er - el) / (er + el);
        const auto ms = encodeMidSide(l.first(n), r.first(n));
        const double em = energy(ms.mid), es = energy(ms.side);
        m.width01 = (em + es) > 0 ? es / (em + es) : 0.0;
        const double ref = 0.5 * (el + er);
        m.monoLossDb = (mono > 1e-12 && ref > 0) ? std::min(0.0, 10 * std::log10(mono / ref)) : -60.0;
        m.phaseRisk = m.correlation < 0.0;
    }
    return m;
}

DelayEstimate gccPhatDelay(std::span<const float> l, std::span<const float> r,
                           int sr, double maxLagSec) {
    DelayEstimate d;
    if (sr <= 0) return d;
    std::size_t n = std::min(commonLen(l, r), std::size_t(2 * sr));
    if (n < 256) return d;
    std::size_t fftSize = 1;
    while (fftSize < 2 * n) fftSize <<= 1;
    std::vector<std::complex<double>> fl(fftSize), fr(fftSize);
    double meanL = 0, meanR = 0;
    for (std::size_t i = 0; i < n; ++i) { meanL += l[i]; meanR += r[i]; }
    meanL /= double(n); meanR /= double(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double hann = 0.5 - 0.5 * std::cos(2 * kPi * double(i) / double(n));
        fl[i] = (double(l[i]) - meanL) * hann;
        fr[i] = (double(r[i]) - meanR) * hann;
    }
    fft(fl, false); fft(fr, false);
    std::vector<std::complex<double>> cross(fftSize);
    for (std::size_t i = 0; i < fftSize; ++i) {
        const auto c = fl[i] * std::conj(fr[i]);
        const double mag = std::abs(c);
        cross[i] = mag > 1e-12 ? c / mag : std::complex<double>(0, 0);
    }
    fft(cross, true);
    const int maxLag = std::max(1, int(maxLagSec * sr));
    int bestLag = 0; double best = -1e30, sum = 0; int cnt = 0;
    for (int lag = -maxLag; lag <= maxLag; ++lag) {
        // cross[k] peaks at k = delay of L relative to R; right later => lag<0 here.
        const std::size_t idx = lag >= 0 ? std::size_t(lag) : fftSize - std::size_t(-lag);
        const double v = cross[idx].real();
        sum += std::abs(v); ++cnt;
        if (v > best) { best = v; bestLag = lag; }
    }
    // Parabolic refinement around the peak.
    auto at = [&](int lag) {
        const std::size_t idx = lag >= 0 ? std::size_t(lag) : fftSize - std::size_t(-lag);
        return cross[idx].real();
    };
    double frac = 0;
    if (bestLag > -maxLag && bestLag < maxLag) {
        const double a = at(bestLag - 1), b = at(bestLag), c = at(bestLag + 1);
        const double den = a - 2 * b + c;
        if (std::abs(den) > 1e-12) frac = std::clamp(0.5 * (a - c) / den, -1.0, 1.0);
    }
    d.lagSamples = -(double(bestLag) + frac); // >0: right arrives later
    d.lagSec = d.lagSamples / sr;
    const double meanAbs = cnt ? sum / cnt : 0;
    d.confidence01 = std::clamp(best / (best + 4 * meanAbs + 1e-12), 0.0, 1.0);
    d.valid = best > 0;
    return d;
}

double azimuthDegrees(double lagSec, double micSpacingM, double speedOfSound) {
    if (micSpacingM <= 0 || speedOfSound <= 0) return 0;
    const double s = std::clamp(lagSec * speedOfSound / micSpacingM, -1.0, 1.0);
    return std::asin(s) * 180.0 / kPi;
}

std::vector<float> delayChannel(std::span<const float> in, double delaySamples) {
    std::vector<float> out(in.size(), 0.0f);
    for (std::size_t i = 0; i < in.size(); ++i) {
        const double src = double(i) - delaySamples;
        if (src < 0 || src > double(in.size() - 1)) continue;
        const std::size_t j = std::size_t(src);
        const double frac = src - double(j);
        const double a = in[j], b = j + 1 < in.size() ? in[j + 1] : a;
        out[i] = float(a + (b - a) * frac);
    }
    return out;
}

PanGains panGains(double pan01, PanLaw law) {
    const double p = std::clamp(pan01, -1.0, 1.0);
    switch (law) {
        case PanLaw::Linear:
            return {p <= 0 ? 1.0 : 1.0 - p, p >= 0 ? 1.0 : 1.0 + p};
        case PanLaw::Minus45Db: {
            const double a = (p + 1) * kPi / 4;
            const double k = std::pow(10.0, -4.5 / 20.0) / std::cos(kPi / 4);
            return {k * std::cos(a), k * std::sin(a)};
        }
        case PanLaw::ConstantPower:
        default: {
            const double a = (p + 1) * kPi / 4;
            return {std::cos(a), std::sin(a)};
        }
    }
}

StereoPair applyPan(std::span<const float> mono, double pan01, PanLaw law) {
    const auto g = panGains(pan01, law);
    StereoPair p; p.left.resize(mono.size()); p.right.resize(mono.size());
    for (std::size_t i = 0; i < mono.size(); ++i) {
        p.left[i] = float(mono[i] * g.left);
        p.right[i] = float(mono[i] * g.right);
    }
    return p;
}

std::vector<double> downmixGains(const std::string& layout) {
    const double c = 0.7071; // -3 dB
    if (layout == "mono") return {1.0};
    if (layout == "stereo") return {1.0, 1.0};
    if (layout == "5.1") return {1.0, 1.0, c, 0.0, c, c};          // L R C LFE Ls Rs
    if (layout == "7.1") return {1.0, 1.0, c, 0.0, c, c, c, c};    // + Lrs Rrs
    return {};
}

StemSet extractStems(std::span<const float> l, std::span<const float> r, int sr) {
    StemSet s;
    const std::size_t n = commonLen(l, r);
    if (n == 0 || sr <= 0) return s;
    const auto ms = encodeMidSide(l.first(n), r.first(n));
    std::vector<float> mono(n);
    for (std::size_t i = 0; i < n; ++i) mono[i] = ms.mid[i];
    Biquad hp(BiquadType::HighPass, sr, 250.0), lp(BiquadType::LowPass, sr, 3400.0);
    s.center = lp.process(hp.process(ms.mid));
    s.sides = ms.side;
    Biquad bassLp(BiquadType::LowPass, sr, 150.0);
    s.bass = bassLp.process(mono);
    Biquad brightHp(BiquadType::HighPass, sr, 6000.0);
    s.bright = brightHp.process(mono);
    const double total = energy(l.first(n)) + energy(r.first(n)) + 1e-12;
    s.centerEnergy01 = std::clamp(2 * energy(s.center) / total, 0.0, 1.0);
    s.sidesEnergy01 = std::clamp(2 * energy(s.sides) / total, 0.0, 1.0);
    s.bassEnergy01 = std::clamp(2 * energy(s.bass) / total, 0.0, 1.0);
    s.brightEnergy01 = std::clamp(2 * energy(s.bright) / total, 0.0, 1.0);
    return s;
}

std::string explainSpatial(const StereoMetrics& m, const DelayEstimate& d) {
    if (m.silent) return "Stereo input is silent.";
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "Correlation %.2f, balance %+.2f, width %.2f, mono loss %.1f dB%s; "
                  "inter-channel delay %.2f samples (confidence %.2f).",
                  m.correlation, m.balance01, m.width01, m.monoLossDb,
                  m.phaseRisk ? " — PHASE RISK: mono playback will cancel" : "",
                  d.lagSamples, d.confidence01);
    return buf;
}

} // namespace lumen::audio6
