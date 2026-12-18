// LUMEN audio9 — test signals, transfer function, weighting/Leq/dose, THD.
#include "lumen/audio9/measure.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace lumen::audio9 {
namespace {
constexpr double PI = 3.14159265358979323846;
bool isPow2(int n) { return n >= 64 && (n & (n - 1)) == 0; }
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
std::uint32_t lcg(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s;
}
double white(std::uint32_t& s) { return double(lcg(s) >> 8) / 8388608.0 - 1.0; }
double goertzelMag(std::span<const float> x, int sr, double hz,
                   const std::vector<double>& win) {
    double w = 2.0 * PI * hz / sr;
    double coeff = 2.0 * std::cos(w), s0 = 0, s1 = 0, s2 = 0;
    std::size_t n = x.size();
    for (std::size_t i = 0; i < n; ++i) {
        s0 = double(x[i]) * win[i] + coeff * s1 - s2;
        s2 = s1; s1 = s0;
    }
    double power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
    return std::sqrt(std::max(0.0, power)) * 4.0 / double(n);  // sine amplitude
}
std::string num(double v, const char* f = "%.4f") {
    char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
} // namespace

double logSweepHzAt(const TestSignalSpec& spec, double tSec) {
    if (spec.durationSec <= 0 || tSec < 0 || tSec > spec.durationSec ||
        spec.startHz <= 0 || spec.endHz <= 0)
        return 0.0;
    double ratio = spec.endHz / spec.startHz;
    return spec.startHz * std::pow(ratio, tSec / spec.durationSec);
}

std::vector<float> generateTestSignal(const TestSignalSpec& spec, int sampleRate) {
    std::vector<float> out;
    if (sampleRate <= 0 || spec.durationSec <= 0) return out;
    std::size_t n = std::size_t(spec.durationSec * sampleRate);
    out.assign(n, 0.0f);
    double amp = std::clamp(spec.amplitude, 0.001, 1.0);
    std::uint32_t rng = spec.seed ? spec.seed : 1;
    const double fade = std::min(0.01, spec.durationSec / 4.0);
    auto envelope = [&](double t) {
        if (spec.kind == TestSignalKind::Impulse) return 1.0;
        double e = 1.0;
        if (t < fade) e = 0.5 - 0.5 * std::cos(PI * t / fade);
        double rem = spec.durationSec - t;
        if (rem < fade) e *= 0.5 - 0.5 * std::cos(PI * rem / fade);
        return e;
    };
    switch (spec.kind) {
    case TestSignalKind::LogSweep: {
        // Phase integral of the exponential sweep (Farina ESS).
        double f0 = std::max(1.0, spec.startHz), f1 = std::max(f0 * 1.01, spec.endHz);
        double T = spec.durationSec, R = std::log(f1 / f0);
        for (std::size_t i = 0; i < n; ++i) {
            double t = double(i) / sampleRate;
            double phase = 2.0 * PI * f0 * T / R * (std::exp(t / T * R) - 1.0);
            out[i] = float(amp * envelope(t) * std::sin(phase));
        }
        break;
    }
    case TestSignalKind::Tone:
        for (std::size_t i = 0; i < n; ++i) {
            double t = double(i) / sampleRate;
            out[i] = float(amp * envelope(t) *
                           std::sin(2.0 * PI * spec.startHz * t));
        }
        break;
    case TestSignalKind::WhiteNoise:
        for (std::size_t i = 0; i < n; ++i)
            out[i] = float(amp * envelope(double(i) / sampleRate) * white(rng));
        break;
    case TestSignalKind::PinkNoise: {
        // Paul Kellet economy pink filter, peak-normalised afterwards.
        double b0 = 0, b1 = 0, b2 = 0, peak = 0;
        std::vector<double> tmp(n);
        for (std::size_t i = 0; i < n; ++i) {
            double w = white(rng);
            b0 = 0.99765 * b0 + w * 0.0990460;
            b1 = 0.96300 * b1 + w * 0.2965164;
            b2 = 0.57000 * b2 + w * 1.0526913;
            tmp[i] = b0 + b1 + b2 + w * 0.1848;
            peak = std::max(peak, std::abs(tmp[i]));
        }
        for (std::size_t i = 0; i < n; ++i)
            out[i] = float(amp * envelope(double(i) / sampleRate) *
                           (peak > 0 ? tmp[i] / peak : 0.0));
        break;
    }
    case TestSignalKind::Mls: {
        int order = std::clamp(spec.mlsOrder, 4, 20);
        std::uint32_t state = (1u << order) - 1;
        // Primitive-polynomial taps for common orders (fallback: x^n+x+1).
        std::uint32_t taps = 0;
        switch (order) {
        case 7: taps = (1u << 6) | (1u << 0); break;
        case 10: taps = (1u << 9) | (1u << 2); break;
        case 15: taps = (1u << 14) | (1u << 0); break;
        case 16: taps = (1u << 15) | (1u << 4) | (1u << 2) | (1u << 0); break;
        default: taps = (1u << (order - 1)) | 1u; break;
        }
        for (std::size_t i = 0; i < n; ++i) {
            out[i] = float(amp * envelope(double(i) / sampleRate) *
                           ((state & 1u) ? 1.0 : -1.0));
            std::uint32_t fb = 0;
            std::uint32_t s = state & taps;
            while (s) { fb ^= (s & 1u); s >>= 1; }
            state = (state >> 1) | (fb << (order - 1));
            if (state == 0) state = (1u << order) - 1;
        }
        break;
    }
    case TestSignalKind::Impulse:
        if (n > 0) out[0] = float(amp);
        break;
    }
    return out;
}

TransferReport transferFunction(std::span<const float> ref,
                                std::span<const float> meas, int sampleRate,
                                TransferOptions opt) {
    TransferReport r;
    r.verdict = "invalid";
    std::size_t n = std::min(ref.size(), meas.size());
    if (sampleRate <= 0 || !isPow2(opt.fftSize) || n < std::size_t(opt.fftSize))
        return r;
    const int N = opt.fftSize, hop = N / 2, bins = N / 2 + 1;
    std::vector<std::complex<double>> sxy(std::size_t(bins), {0, 0});
    std::vector<double> sxx(std::size_t(bins), 0.0), syy(std::size_t(bins), 0.0);
    std::vector<double> win; win.resize(std::size_t(N));
    for (int i = 0; i < N; ++i) win[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * PI * i / N);
    std::vector<std::complex<double>> X; X.resize(std::size_t(N)); std::vector<std::complex<double>> Y; Y.resize(std::size_t(N));
    int frames = 0;
    for (std::size_t start = 0; start + std::size_t(N) <= n; start += std::size_t(hop)) {
        for (int i = 0; i < N; ++i) {
            X[std::size_t(i)] = double(ref[start + std::size_t(i)]) * win[std::size_t(i)];
            Y[std::size_t(i)] = double(meas[start + std::size_t(i)]) * win[std::size_t(i)];
        }
        fft(X); fft(Y);
        for (int k = 0; k < bins; ++k) {
            sxy[std::size_t(k)] += std::conj(X[std::size_t(k)]) * Y[std::size_t(k)];
            sxx[std::size_t(k)] += std::norm(X[std::size_t(k)]);
            syy[std::size_t(k)] += std::norm(Y[std::size_t(k)]);
        }
        ++frames;
    }
    if (frames == 0) return r;
    r.valid = true;
    const double binHz = double(sampleRate) / N;
    double wSum = 0, gainSum = 0, cohSum = 0;
    std::vector<double> bandMag;
    for (int k = 0; k < bins; ++k) {
        TfBin b;
        b.hz = k * binHz;
        if (sxx[std::size_t(k)] > 1e-20) {
            auto H = sxy[std::size_t(k)] / sxx[std::size_t(k)];
            b.magDb = 20.0 * std::log10(std::max(1e-12, std::abs(H)));
            b.phaseDeg = std::arg(H) * 180.0 / PI;
        } else {
            b.magDb = -120.0;
        }
        double denom = sxx[std::size_t(k)] * syy[std::size_t(k)];
        b.coherence01 = denom > 1e-20
            ? std::clamp(std::norm(sxy[std::size_t(k)]) / denom, 0.0, 1.0) : 0.0;
        r.bins.push_back(b);
        if (b.hz >= 100.0 && b.hz <= 8000.0 && sxx[std::size_t(k)] > 1e-12) {
            double w = b.coherence01;
            wSum += w; gainSum += w * b.magDb; cohSum += b.coherence01;
            bandMag.push_back(b.magDb);
        }
    }
    if (!bandMag.empty()) {
        r.bandGainDb = wSum > 0 ? gainSum / wSum : 0.0;
        r.meanCoherence01 = cohSum / double(bandMag.size());
        double mean = 0;
        for (double v : bandMag) mean += v;
        mean /= double(bandMag.size());
        double var = 0;
        for (double v : bandMag) var += (v - mean) * (v - mean);
        r.rippleDb = std::sqrt(var / double(bandMag.size()));
    }
    // Delay + polarity: FFT cross-correlation over +-50 ms (first 2 s).
    {
        int maxLag = std::min<int>(int(0.05 * sampleRate), int(n) / 2);
        std::size_t use = std::min<std::size_t>(n, std::size_t(sampleRate) * 2);
        std::size_t fsize = 1;
        while (fsize < 2 * use) fsize <<= 1;
        std::vector<std::complex<double>> R(fsize), M(fsize);
        for (std::size_t i = 0; i < use; ++i) { R[i] = ref[i]; M[i] = meas[i]; }
        fft(R); fft(M);
        for (std::size_t i = 0; i < fsize; ++i) R[i] = std::conj(R[i]) * M[i];
        // Inverse FFT via conjugate trick.
        for (auto& v : R) v = std::conj(v);
        fft(R);
        auto corrAt = [&](int lag) {
            std::size_t idx = lag >= 0 ? std::size_t(lag) : fsize - std::size_t(-lag);
            return std::conj(R[idx]).real() / double(fsize);
        };
        double best = 0.0; int bestLag = 0;
        for (int lag = -maxLag; lag <= maxLag; ++lag) {
            double c = corrAt(lag);
            if (std::abs(c) > std::abs(best)) { best = c; bestLag = lag; }
        }
        double frac = 0.0;
        if (bestLag > -maxLag && bestLag < maxLag) {
            double a = std::abs(corrAt(bestLag - 1)), b = std::abs(best);
            double c = std::abs(corrAt(bestLag + 1));
            double d = a - 2 * b + c;
            if (std::abs(d) > 1e-20) frac = std::clamp(0.5 * (a - c) / d, -1.0, 1.0);
        }
        r.delayMs = (bestLag + frac) * 1000.0 / sampleRate;
        r.polarity = best > 0 ? 1 : (best < 0 ? -1 : 0);
    }
    // Octave-band EQ suggestions: half the measured deviation, bounded,
    // only where coherence supports trusting the measurement.
    for (double centre : {63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0}) {
        double lo = centre / std::sqrt(2.0), hi = centre * std::sqrt(2.0);
        double wSumB = 0, magSum = 0, cohSumB = 0;
        int cnt = 0;
        for (auto& b : r.bins)
            if (b.hz >= lo && b.hz < hi) {
                wSumB += b.coherence01;
                magSum += b.coherence01 * b.magDb;
                cohSumB += b.coherence01;
                ++cnt;
            }
        if (!cnt || wSumB <= 0) continue;
        double coh = cohSumB / cnt;
        if (coh < opt.eqMinCoherence) continue;
        double deviation = magSum / wSumB - r.bandGainDb;
        double gain = std::clamp(-0.5 * deviation, -opt.eqMaxCutDb, opt.eqMaxBoostDb);
        if (std::abs(gain) < 0.5) continue;
        EqSuggestion9 e;
        e.hz = centre; e.gainDb = gain; e.coherence01 = coh;
        e.reason = deviation > 0 ? "band sits above the broadband level (preview cut)"
                                 : "band sits below the broadband level (preview boost)";
        r.eq.push_back(e);
    }
    if (r.meanCoherence01 < 0.5) r.verdict = "low-coherence";
    else if (r.polarity < 0) r.verdict = "inverted";
    else if (std::abs(r.delayMs) > 1.0) r.verdict = "check-delay";
    else r.verdict = "aligned";
    return r;
}

std::string transferJson(const TransferReport& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"delayMs\":" + num(r.delayMs, "%.3f") +
           ",\"polarity\":" + std::to_string(r.polarity) +
           ",\"bandGainDb\":" + num(r.bandGainDb, "%.2f") +
           ",\"meanCoherence01\":" + num(r.meanCoherence01) +
           ",\"rippleDb\":" + num(r.rippleDb, "%.2f") +
           ",\"eqSuggestions\":" + std::to_string(r.eq.size()) +
           ",\"verdict\":\"" + r.verdict + "\"}";
}
std::string explainTransfer(const TransferReport& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "transfer: %s, delay %+.2f ms, polarity %s, band gain %+.1f dB, "
                  "coherence %.2f, ripple %.1f dB, %zu EQ suggestion(s) (preview)",
                  r.verdict.c_str(), r.delayMs,
                  r.polarity < 0 ? "INVERTED" : "normal", r.bandGainDb,
                  r.meanCoherence01, r.rippleDb, r.eq.size());
    return buf;
}

double weightingGainDb(Weighting w, double hz) {
    if (hz <= 0) return -120.0;
    if (w == Weighting::Z) return 0.0;
    double f2 = hz * hz;
    auto ra = [&] {
        double numA = 12194.0 * 12194.0 * f2 * f2;
        double den = (f2 + 20.6 * 20.6) *
                     std::sqrt((f2 + 107.7 * 107.7) * (f2 + 737.9 * 737.9)) *
                     (f2 + 12194.0 * 12194.0);
        return 20.0 * std::log10(numA / den) + 2.00;
    };
    auto rc = [&] {
        double numC = 12194.0 * 12194.0 * f2;
        double den = (f2 + 20.6 * 20.6) * (f2 + 12194.0 * 12194.0);
        return 20.0 * std::log10(numC / den) + 0.06;
    };
    return w == Weighting::A ? ra() : rc();
}

double weightedLevelDbFs(std::span<const float> mono, int sampleRate, Weighting w) {
    if (sampleRate <= 0 || mono.empty()) return -120.0;
    const int N = 4096, hop = 2048;
    if (mono.size() < std::size_t(N)) {
        // Short buffer: time-domain RMS (weighting unresolvable, documented).
        double s = 0;
        for (float v : mono) s += double(v) * v;
        double rms = std::sqrt(s / double(mono.size()));
        return rms > 0 ? 20.0 * std::log10(rms) : -120.0;
    }
    std::vector<double> win; win.resize(std::size_t(N));
    double winPow = 0;
    for (int i = 0; i < N; ++i) {
        win[std::size_t(i)] = 0.5 - 0.5 * std::cos(2.0 * PI * i / N);
        winPow += win[std::size_t(i)] * win[std::size_t(i)];
    }
    std::vector<std::complex<double>> buf; buf.resize(std::size_t(N));
    double powerSum = 0.0;
    int frames = 0;
    for (std::size_t start = 0; start + std::size_t(N) <= mono.size();
         start += std::size_t(hop)) {
        for (int i = 0; i < N; ++i)
            buf[std::size_t(i)] = double(mono[start + std::size_t(i)]) * win[std::size_t(i)];
        fft(buf);
        double framePower = 0.0;
        for (int k = 0; k <= N / 2; ++k) {
            double hz = double(k) * sampleRate / N;
            double g = std::pow(10.0, weightingGainDb(w, std::max(hz, 1.0)) / 10.0);
            double p = std::norm(buf[std::size_t(k)]) * g;
            framePower += (k == 0 || k == N / 2) ? p : 2.0 * p;
        }
        // Parseval: sum|x*w|^2 = (1/N) * sum|X|^2; normalise by window power.
        powerSum += framePower / (double(N) * winPow);
        ++frames;
    }
    if (!frames) return -120.0;
    double meanPower = powerSum / frames;
    return meanPower > 0 ? 10.0 * std::log10(meanPower) : -120.0;
}

double leqDb(std::span<const double> levelsDb) {
    if (levelsDb.empty()) return -120.0;
    double s = 0;
    for (double l : levelsDb) s += std::pow(10.0, l / 10.0);
    return 10.0 * std::log10(s / double(levelsDb.size()));
}
double splAllowedMinutes(double levelDbA, double criterionDbA, double exchangeDb) {
    if (exchangeDb <= 0) return 0.0;
    return 480.0 * std::pow(2.0, -(levelDbA - criterionDbA) / exchangeDb);
}
double splDosePercent(double levelDbA, double durationMinutes,
                      double criterionDbA, double exchangeDb) {
    double allowed = splAllowedMinutes(levelDbA, criterionDbA, exchangeDb);
    return allowed > 0 ? 100.0 * durationMinutes / allowed : 0.0;
}

DistortionReport measureThd(std::span<const float> mono, int sampleRate,
                            double fundamentalHz, int harmonics) {
    DistortionReport r;
    r.verdict = "invalid";
    if (sampleRate <= 0 || mono.size() < 1024) return r;
    // Hann window shared by all Goertzel probes (leakage control).
    std::vector<double> win(mono.size());
    for (std::size_t i = 0; i < mono.size(); ++i)
        win[i] = 0.5 - 0.5 * std::cos(2.0 * PI * double(i) / double(mono.size()));
    double f0 = fundamentalHz;
    if (f0 <= 0) {
        // Strongest Goertzel probe on a log grid 30 Hz - 4 kHz, refined.
        double bestMag = -1;
        for (int i = 0; i <= 240; ++i) {
            double hz = 30.0 * std::pow(4000.0 / 30.0, i / 240.0);
            double m = goertzelMag(mono, sampleRate, hz, win);
            if (m > bestMag) { bestMag = m; f0 = hz; }
        }
        for (double step : {4.0, 1.0, 0.25}) {
            for (double cand : {f0 - step, f0 + step}) {
                if (cand <= 10) continue;
                double m = goertzelMag(mono, sampleRate, cand, win);
                if (m > bestMag) { bestMag = m; f0 = cand; }
            }
        }
    }
    double fund = goertzelMag(mono, sampleRate, f0, win);
    if (fund < 1e-6) return r;
    r.valid = true;
    r.fundamentalHz = f0;
    r.fundamentalDbFs = 20.0 * std::log10(fund);
    double harmPower = 0.0;
    for (int h = 2; h <= std::max(2, harmonics); ++h) {
        double hz = f0 * h;
        if (hz >= sampleRate / 2.0) break;
        double m = goertzelMag(mono, sampleRate, hz, win);
        r.harmonicDbRel.push_back(20.0 * std::log10(std::max(1e-12, m / fund)));
        harmPower += m * m;
    }
    double ratio = std::sqrt(harmPower) / fund;
    r.thdPercent = 100.0 * ratio;
    r.thdDb = 20.0 * std::log10(std::max(1e-12, ratio));
    r.verdict = r.thdPercent < 0.1 ? "clean" : (r.thdPercent < 3.0 ? "audible" : "heavy");
    return r;
}

} // namespace lumen::audio9
