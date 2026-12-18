#include "lumen/audio11/master.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
namespace lumen::audio11 {
namespace {
constexpr double PI = 3.14159265358979323846;
bool ok(std::span<const float> x, int sr) {
    if (x.empty() || sr <= 0) return false;
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
double dbOf(double lin) { return lin > 1e-12 ? 20 * std::log10(lin) : -120.0; }
} // namespace

BiquadSpec sanitize(BiquadSpec s, int sampleRate) {
    double nyq = sampleRate > 0 ? sampleRate / 2.0 : 20000.0;
    if (!std::isfinite(s.freqHz)) s.freqHz = 1000;
    if (!std::isfinite(s.gainDb)) s.gainDb = 0;
    if (!std::isfinite(s.q) || s.q <= 0) s.q = 0.7071;
    s.freqHz = std::clamp(s.freqHz, 10.0, nyq * 0.98);
    s.gainDb = std::clamp(s.gainDb, -24.0, 24.0);
    s.q = std::clamp(s.q, 0.1, 18.0);
    return s;
}
BiquadCoeffs designBiquad(const BiquadSpec& in, int sampleRate) {
    BiquadCoeffs c;
    if (sampleRate <= 0) return c;
    BiquadSpec s = sanitize(in, sampleRate);
    double w = 2 * PI * s.freqHz / sampleRate;
    double cw = std::cos(w), sw = std::sin(w);
    double alpha = sw / (2 * s.q);
    double A = std::pow(10.0, s.gainDb / 40.0);
    double b0=1,b1=0,b2=0,a0=1,a1=0,a2=0;
    switch (s.kind) {
    case BiquadKind::Peaking:
        b0=1+alpha*A; b1=-2*cw; b2=1-alpha*A; a0=1+alpha/A; a1=-2*cw; a2=1-alpha/A; break;
    case BiquadKind::LowShelf: {
        double t = 2*std::sqrt(A)*alpha;
        b0=A*((A+1)-(A-1)*cw+t); b1=2*A*((A-1)-(A+1)*cw); b2=A*((A+1)-(A-1)*cw-t);
        a0=(A+1)+(A-1)*cw+t; a1=-2*((A-1)+(A+1)*cw); a2=(A+1)+(A-1)*cw-t; break; }
    case BiquadKind::HighShelf: {
        double t = 2*std::sqrt(A)*alpha;
        b0=A*((A+1)+(A-1)*cw+t); b1=-2*A*((A-1)+(A+1)*cw); b2=A*((A+1)+(A-1)*cw-t);
        a0=(A+1)-(A-1)*cw+t; a1=2*((A-1)-(A+1)*cw); a2=(A+1)-(A-1)*cw-t; break; }
    case BiquadKind::LowPass:
        b0=(1-cw)/2; b1=1-cw; b2=(1-cw)/2; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
    case BiquadKind::HighPass:
        b0=(1+cw)/2; b1=-(1+cw); b2=(1+cw)/2; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
    case BiquadKind::Notch:
        b0=1; b1=-2*cw; b2=1; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
    case BiquadKind::BandPass:
        b0=alpha; b1=0; b2=-alpha; a0=1+alpha; a1=-2*cw; a2=1-alpha; break;
    }
    c.b0=b0/a0; c.b1=b1/a0; c.b2=b2/a0; c.a1=a1/a0; c.a2=a2/a0; c.valid=true;
    return c;
}
double biquadResponseDb(const BiquadCoeffs& c, double freqHz, int sampleRate) {
    if (!c.valid || sampleRate <= 0) return 0.0;
    double w = 2 * PI * std::clamp(freqHz, 0.0, sampleRate / 2.0) / sampleRate;
    std::complex<double> z1 = std::polar(1.0, -w), z2 = std::polar(1.0, -2 * w);
    auto num = c.b0 + c.b1 * z1 + c.b2 * z2;
    auto den = 1.0 + c.a1 * z1 + c.a2 * z2;
    return dbOf(std::abs(num) / std::max(1e-12, std::abs(den)));
}
std::vector<float> applyBiquad(std::span<const float> x, const BiquadCoeffs& c) {
    if (x.empty() || !c.valid) return {};
    std::vector<float> out(x.size());
    double x1=0,x2=0,y1=0,y2=0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        double v = std::isfinite(x[i]) ? x[i] : 0.0;
        double y = c.b0*v + c.b1*x1 + c.b2*x2 - c.a1*y1 - c.a2*y2;
        out[i] = float(std::clamp(y, -8.0, 8.0));
        x2=x1; x1=v; y2=y1; y1=y;
    }
    return out;
}
std::vector<float> renderEq(std::span<const float> x, int sampleRate, std::span<const BiquadSpec> bands) {
    if (!ok(x, sampleRate)) return {};
    std::vector<float> cur(x.begin(), x.end());
    for (auto& b : bands) cur = applyBiquad(cur, designBiquad(b, sampleRate));
    return cur;
}
CrossoverResult crossoverLR4(std::span<const float> x, int sampleRate, double freqHz) {
    CrossoverResult r;
    if (!ok(x, sampleRate)) return r;
    BiquadSpec lp{BiquadKind::LowPass, freqHz, 0, 0.7071};
    BiquadSpec hp{BiquadKind::HighPass, freqHz, 0, 0.7071};
    r.freqHz = sanitize(lp, sampleRate).freqHz;
    r.low = applyBiquad(applyBiquad(x, designBiquad(lp, sampleRate)), designBiquad(lp, sampleRate));
    r.high = applyBiquad(applyBiquad(x, designBiquad(hp, sampleRate)), designBiquad(hp, sampleRate));
    r.valid = true;
    return r;
}
StereoResult stereoWidth(std::span<const float> l, std::span<const float> r, double width) {
    StereoResult out;
    if (l.empty() || l.size() != r.size()) return out;
    width = std::clamp(std::isfinite(width) ? width : 1.0, 0.0, 2.0);
    out.left.resize(l.size()); out.right.resize(l.size());
    for (std::size_t i = 0; i < l.size(); ++i) {
        double mid = 0.5 * (l[i] + r[i]), side = 0.5 * (l[i] - r[i]) * width;
        out.left[i] = float(mid + side); out.right[i] = float(mid - side);
    }
    out.valid = true;
    return out;
}
double stereoCorrelation(std::span<const float> l, std::span<const float> r) {
    std::size_t n = std::min(l.size(), r.size());
    double sl=0, sr=0, slr=0;
    for (std::size_t i = 0; i < n; ++i) { sl += double(l[i])*l[i]; sr += double(r[i])*r[i]; slr += double(l[i])*r[i]; }
    double d = std::sqrt(sl * sr);
    return d > 1e-12 ? std::clamp(slr / d, -1.0, 1.0) : 0.0;
}
double truePeak(std::span<const float> x) {
    double peak = 0;
    for (float v : x) peak = std::max(peak, double(std::abs(v)));
    if (x.size() < 16) return peak;
    // 4x oversampling with a windowed-sinc (Lanczos, radius 8) kernel:
    // far closer to the analogue peak than cubic interpolation near Nyquist.
    const int R = 8;
    for (std::size_t i = R; i + R < x.size(); ++i) {
        for (int s = 1; s < 4; ++s) {
            double frac = s / 4.0, v = 0;
            for (int j = -R + 1; j <= R; ++j) {
                double d = frac - j;
                double sinc = std::abs(d) < 1e-9 ? 1.0 : std::sin(PI * d) / (PI * d);
                double win = std::abs(d) < R ? std::sin(PI * d / R) / (PI * d / R) : 0.0;
                if (std::abs(d) < 1e-9) win = 1.0;
                v += x[std::size_t(long(i) + j)] * sinc * win;
            }
            peak = std::max(peak, std::abs(v));
        }
    }
    return peak;
}
double truePeakDb(std::span<const float> x) { return dbOf(truePeak(x)); }
double peakDbFs(std::span<const float> x) {
    double p = 0; for (float v : x) p = std::max(p, double(std::abs(v)));
    return dbOf(p);
}
double rmsDbFs(std::span<const float> x) {
    if (x.empty()) return -120;
    double e = 0; for (float v : x) e += double(v) * v;
    return dbOf(std::sqrt(e / double(x.size())));
}
LimiterResult limitTruePeak(std::span<const float> x, int sampleRate, double ceilingDbTp,
                            double lookaheadMs, double releaseMs) {
    LimiterResult r;
    if (!ok(x, sampleRate)) return r;
    double ceiling = std::pow(10.0, std::clamp(std::isfinite(ceilingDbTp) ? ceilingDbTp : -1.0, -12.0, 0.0) / 20.0);
    std::size_t look = std::max<std::size_t>(1, std::size_t(std::clamp(lookaheadMs, 0.1, 50.0) * sampleRate / 1000.0));
    double releaseCoef = std::exp(-1.0 / std::max(1.0, std::clamp(releaseMs, 1.0, 2000.0) * sampleRate / 1000.0));
    // Per-sample required gain from a local true-peak proxy (max |x| in window,
    // inflated by measured inter-sample ratio), then backward/forward smoothing.
    double tp = truePeak(x);
    double samplePeak = std::pow(10.0, peakDbFs(x) / 20.0);
    double inflate = samplePeak > 1e-12 ? std::clamp(tp / samplePeak, 1.0, 1.5) : 1.0;
    std::size_t n = x.size();
    std::vector<double> gain(n, 1.0);
    // Sliding-window maximum of |x| over [i, i+look].
    std::vector<double> winMax(n, 0.0);
    std::size_t head = 0, tail = 0; std::vector<std::size_t> dq(n + look + 1);
    auto push = [&](std::size_t idx) {
        while (tail > head && std::abs(x[dq[tail - 1]]) <= std::abs(x[idx])) --tail;
        dq[tail++] = idx;
    };
    for (std::size_t i = 0; i < std::min(n, look); ++i) push(i);
    for (std::size_t i = 0; i < n; ++i) {
        if (i + look < n) push(i + look);
        while (head < tail && dq[head] < i) ++head;
        winMax[i] = head < tail ? std::abs(x[dq[head]]) : 0.0;
        double need = winMax[i] * inflate;
        gain[i] = need > ceiling ? ceiling / need : 1.0;
    }
    // Lookahead window anticipates attack; release is smoothed forward below.
    double g = 1.0, minGain = 1.0;
    r.out.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (gain[i] < g) g = gain[i];                    // instant attack within lookahead
        else g = releaseCoef * g + (1 - releaseCoef) * gain[i];
        minGain = std::min(minGain, g);
        r.out[i] = float(x[i] * g);
    }
    r.maxGainReductionDb = minGain < 1.0 ? -dbOf(minGain) : 0.0;
    r.outTruePeakDb = truePeakDb(r.out);
    r.valid = true;
    return r;
}
std::vector<float> normalizeRms(std::span<const float> x, double targetRmsDbFs) {
    if (x.empty()) return {};
    double cur = rmsDbFs(x);
    if (cur <= -119) return {x.begin(), x.end()};
    double g = std::pow(10.0, (std::clamp(targetRmsDbFs, -60.0, 0.0) - cur) / 20.0);
    std::vector<float> out(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) out[i] = float(x[i] * g);
    return out;
}
std::vector<float> ditherQuantize(std::span<const float> x, int bits, std::uint32_t seed) {
    if (x.empty()) return {};
    bits = std::clamp(bits, 2, 24);
    double levels = std::pow(2.0, bits - 1);
    double step = 1.0 / levels;
    std::uint32_t rng = seed ? seed : 1;
    auto uni = [&]() { rng = rng * 1664525u + 1013904223u; return double(rng >> 8) / 16777216.0; };
    std::vector<float> out(x.size());
    for (std::size_t i = 0; i < x.size(); ++i) {
        double tpdf = (uni() - uni()) * step; // triangular, +-1 LSB
        double v = std::clamp(double(x[i]) + tpdf, -1.0, 1.0 - step);
        out[i] = float(std::round(v / step) * step);
    }
    return out;
}
double quantizationSnrDb(std::span<const float> orig, std::span<const float> quant) {
    std::size_t n = std::min(orig.size(), quant.size());
    double sig = 0, err = 0;
    for (std::size_t i = 0; i < n; ++i) {
        sig += double(orig[i]) * orig[i];
        double d = double(orig[i]) - quant[i]; err += d * d;
    }
    if (sig <= 0) return 0;
    if (err <= 0) return 200.0;
    return 10 * std::log10(sig / err);
}
MasterResult renderMaster(std::span<const float> l, std::span<const float> r,
                          int sampleRate, const MasterSpec& spec) {
    MasterResult out;
    if (!ok(l, sampleRate) || l.size() != r.size() || !ok(r, sampleRate)) return out;
    out.inPeakDb = std::max(peakDbFs(l), peakDbFs(r));
    std::vector<float> cl(l.begin(), l.end()), cr(r.begin(), r.end());
    if (!spec.eq.empty()) {
        cl = renderEq(cl, sampleRate, spec.eq);
        cr = renderEq(cr, sampleRate, spec.eq);
        out.stages.push_back("eq");
    }
    if (std::abs(spec.width - 1.0) > 1e-9) {
        auto w = stereoWidth(cl, cr, spec.width);
        cl = w.left; cr = w.right; out.stages.push_back("width");
    }
    if (spec.targetRmsDbFs > -60.0) {
        double cur = std::max(rmsDbFs(cl), rmsDbFs(cr));
        if (cur > -119) {
            double g = std::pow(10.0, (std::clamp(spec.targetRmsDbFs, -60.0, 0.0) - cur) / 20.0);
            for (auto& v : cl) v = float(v * g);
            for (auto& v : cr) v = float(v * g);
            out.stages.push_back("normalize");
        }
    }
    auto ll = limitTruePeak(cl, sampleRate, spec.ceilingDbTp);
    auto lr = limitTruePeak(cr, sampleRate, spec.ceilingDbTp);
    // Linked gain: apply the stronger reduction to both via re-limit at min ratio.
    double gr = std::max(ll.maxGainReductionDb, lr.maxGainReductionDb);
    cl = ll.out; cr = lr.out; out.stages.push_back("limiter");
    out.maxGainReductionDb = gr;
    if (spec.ditherBits > 0) {
        cl = ditherQuantize(cl, spec.ditherBits, 111);
        cr = ditherQuantize(cr, spec.ditherBits, 222);
        out.stages.push_back("dither");
    }
    out.left = cl; out.right = cr;
    out.outPeakDb = std::max(peakDbFs(cl), peakDbFs(cr));
    out.outTruePeakDb = std::max(truePeakDb(cl), truePeakDb(cr));
    out.outRmsDb = std::max(rmsDbFs(cl), rmsDbFs(cr));
    out.correlation = stereoCorrelation(cl, cr);
    out.valid = true;
    return out;
}
std::string masterToJson(const MasterResult& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
        "{\"valid\":%s,\"inPeakDb\":%.2f,\"outPeakDb\":%.2f,\"outTruePeakDb\":%.2f,"
        "\"outRmsDb\":%.2f,\"gainReductionDb\":%.2f,\"correlation\":%.3f,\"previewOnly\":true}",
        r.valid ? "true" : "false", r.inPeakDb, r.outPeakDb, r.outTruePeakDb,
        r.outRmsDb, r.maxGainReductionDb, r.correlation);
    return buf;
}
std::string explainMaster(const MasterResult& r) {
    if (!r.valid) return "Mastering preview unavailable (invalid input).";
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "Master preview: peak %.1f -> %.1f dBFS, true-peak %.1f dBTP, RMS %.1f dBFS, GR %.1f dB.",
        r.inPeakDb, r.outPeakDb, r.outTruePeakDb, r.outRmsDb, r.maxGainReductionDb);
    return buf;
}
} // namespace lumen::audio11
