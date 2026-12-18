// LUMEN audio8 — preview-only repair. See repair.hpp.
#include "lumen/audio8/repair.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace lumen::audio8 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double rmsDbOf(std::span<const float> x) {
    if (x.empty()) return -120.0;
    double s = 0.0;
    for (float v : x) s += double(v) * v;
    double rms = std::sqrt(s / double(x.size()));
    return rms > 1e-9 ? 20.0 * std::log10(rms) : -120.0;
}
double peakOf(std::span<const float> x) {
    double p = 0.0;
    for (float v : x) p = std::max(p, std::abs(double(v)));
    return p;
}
double goertzelAmp(std::span<const float> x, int sr, double hz) {
    if (x.empty() || sr <= 0 || hz <= 0.0 || hz >= sr / 2.0) return 0.0;
    double w = 2.0 * kPi * hz / sr;
    double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        double win = 0.5 - 0.5 * std::cos(2.0 * kPi * double(i) / double(x.size() - 1));
        double s0 = double(x[i]) * win + coeff * s1 - s2;
        s2 = s1; s1 = s0;
    }
    double power = std::max(0.0, s1 * s1 + s2 * s2 - coeff * s1 * s2);
    return 4.0 * std::sqrt(power) / double(x.size());  // Hann coherent gain
}
bool fftInPlace(std::vector<std::complex<double>>& x, bool inverse) {
    const std::size_t n = x.size();
    if (n == 0 || (n & (n - 1)) != 0) return false;
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = (inverse ? 2.0 : -2.0) * kPi / double(len);
        std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (std::size_t i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (std::size_t k = 0; k < len / 2; ++k) {
                auto u = x[i + k];
                auto v = x[i + k + len / 2] * w;
                x[i + k] = u + v;
                x[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse)
        for (auto& v : x) v /= double(n);
    return true;
}
} // namespace

std::vector<float> removeDc(std::span<const float> mono) {
    std::vector<float> out(mono.begin(), mono.end());
    if (out.empty()) return out;
    double mean = 0.0;
    for (float v : out) mean += v;
    mean /= double(out.size());
    for (auto& v : out) v = float(v - mean);
    return out;
}

std::vector<float> dcBlock(std::span<const float> mono, int sampleRate, double cutoffHz) {
    std::vector<float> out(mono.size());
    if (mono.empty() || sampleRate <= 0) return out;
    double r = std::exp(-2.0 * kPi * std::max(1.0, cutoffHz) / sampleRate);
    double xPrev = 0.0, yPrev = 0.0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double y = double(mono[i]) - xPrev + r * yPrev;
        xPrev = mono[i]; yPrev = y;
        out[i] = float(y);
    }
    return out;
}

HumReport detectHum(std::span<const float> mono, int sampleRate) {
    HumReport rep;
    if (sampleRate <= 0 || mono.size() < std::size_t(sampleRate / 4)) return rep;
    rep.valid = true;
    double rms = std::pow(10.0, rmsDbOf(mono) / 20.0);
    if (rms < 1e-6) return rep;
    double bestScore = 0.0;
    for (double base : {50.0, 60.0}) {
        std::vector<double> harmDb;
        double score = 0.0;
        for (int h = 1; h <= 5; ++h) {
            double amp = goertzelAmp(mono, sampleRate, base * h);
            double db = 20.0 * std::log10(amp / (rms * std::sqrt(2.0)) + 1e-12);
            harmDb.push_back(db);
            // Fundamental counts most; harmonics corroborate.
            score += std::pow(10.0, db / 10.0) / h;
        }
        if (score > bestScore) {
            bestScore = score;
            rep.baseHz = base;
            rep.harmonicDb = harmDb;
            rep.levelDb = harmDb.empty() ? -120.0 : harmDb[0];
        }
    }
    // Confidence: fundamental share of total energy. Below -45 dB rel RMS
    // treat as no hum (musical bass can fake a weak reading).
    if (rep.levelDb < -45.0) {
        rep.baseHz = 0.0;
        rep.confidence01 = 0.0;
    } else {
        rep.confidence01 = std::clamp((rep.levelDb + 45.0) / 35.0, 0.0, 1.0);
    }
    return rep;
}

std::vector<float> applyNotch(std::span<const float> mono, int sampleRate,
                              double hz, double q) {
    std::vector<float> out(mono.begin(), mono.end());
    if (mono.empty() || sampleRate <= 0 || hz <= 0.0 || hz >= sampleRate / 2.0 || q <= 0.0)
        return out;
    double w = 2.0 * kPi * hz / sampleRate;
    double alpha = std::sin(w) / (2.0 * q);
    double cw = std::cos(w);
    double b0 = 1.0, b1 = -2.0 * cw, b2 = 1.0;
    double a0 = 1.0 + alpha, a1 = -2.0 * cw, a2 = 1.0 - alpha;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double x0 = mono[i];
        double y0 = (b0 * x0 + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2) / a0;
        x2 = x1; x1 = x0; y2 = y1; y1 = y0;
        out[i] = float(y0);
    }
    return out;
}

std::vector<float> removeHum(std::span<const float> mono, int sampleRate,
                             double baseHz, double q, int harmonics) {
    std::vector<float> cur(mono.begin(), mono.end());
    if (baseHz <= 0.0) return cur;
    for (int h = 1; h <= harmonics; ++h) {
        double hz = baseHz * h;
        if (hz >= sampleRate / 2.0) break;
        cur = applyNotch(cur, sampleRate, hz, q);
    }
    return cur;
}

std::vector<ClickEvent> detectClicks(std::span<const float> mono, int sampleRate,
                                     double sensitivity) {
    std::vector<ClickEvent> clicks;
    if (sampleRate <= 0 || mono.size() < 64 || sensitivity <= 0.0) return clicks;
    std::vector<double> deriv(mono.size() - 1);
    for (std::size_t i = 0; i + 1 < mono.size(); ++i)
        deriv[i] = std::abs(double(mono[i + 1]) - double(mono[i]));
    std::vector<double> sorted = deriv;
    std::nth_element(sorted.begin(), sorted.begin() + sorted.size() / 2, sorted.end());
    double median = sorted[sorted.size() / 2];
    // Absolute floor keeps quiet material from flagging normal transients.
    double thresh = std::max(0.25, 14.0 * median) / sensitivity;
    std::size_t refractory = std::max<std::size_t>(1, std::size_t(sampleRate / 500));
    std::size_t last = 0;
    bool haveLast = false;
    for (std::size_t i = 0; i < deriv.size(); ++i) {
        if (deriv[i] <= thresh) continue;
        if (haveLast && i - last < refractory) {
            if (deriv[i] > clicks.back().amplitude) {
                clicks.back().sample = i + 1;
                clicks.back().timeSec = double(i + 1) / sampleRate;
                clicks.back().amplitude = deriv[i];
                last = i;
            }
            continue;
        }
        clicks.push_back({i + 1, double(i + 1) / sampleRate, deriv[i]});
        last = i;
        haveLast = true;
    }
    return clicks;
}

std::vector<float> repairClicks(std::span<const float> mono, int sampleRate,
                                const std::vector<ClickEvent>& clicks, double windowMs) {
    std::vector<float> out(mono.begin(), mono.end());
    if (mono.empty() || sampleRate <= 0) return out;
    std::size_t half = std::max<std::size_t>(
        1, std::size_t(windowMs * sampleRate / 2000.0));
    for (const auto& c : clicks) {
        std::size_t a = c.sample > half ? c.sample - half : 0;
        std::size_t b = std::min(out.size() - 1, c.sample + half);
        if (b <= a) continue;
        double va = mono[a], vb = mono[b];
        for (std::size_t i = a; i <= b; ++i) {
            double t = double(i - a) / double(b - a);
            out[i] = float(va + (vb - va) * t);
        }
    }
    return out;
}

DeclipResult declip(std::span<const float> mono, double threshold,
                    std::size_t maxRunSamples) {
    DeclipResult res;
    res.samples.assign(mono.begin(), mono.end());
    res.peakBefore = peakOf(mono);
    res.peakAfter = res.peakBefore;
    if (mono.empty() || threshold <= 0.0) return res;
    std::size_t i = 0;
    while (i < mono.size()) {
        if (std::abs(double(mono[i])) < threshold) { ++i; continue; }
        std::size_t start = i;
        while (i < mono.size() && std::abs(double(mono[i])) >= threshold) ++i;
        std::size_t end = i;  // exclusive
        res.clippedSamples += end - start;
        if (end - start > maxRunSamples || start == 0 || end >= mono.size()) continue;
        double va = mono[start - 1], vb = mono[end];
        double sign = (va + vb) >= 0.0 ? 1.0 : -1.0;
        double peakEst = std::min(1.5, std::max(std::abs(va), std::abs(vb)) * 1.18 +
                                           0.02);
        for (std::size_t j = start; j < end; ++j) {
            double t = double(j - start + 1) / double(end - start + 1);
            double arc = std::sin(kPi * t);  // 0 at shoulders, 1 mid-run
            double base = va + (vb - va) * t;
            double v = base + sign * (peakEst - std::abs(base)) * arc;
            res.samples[j] = float(v);
        }
        ++res.repairedRuns;
    }
    res.peakAfter = peakOf(res.samples);
    return res;
}

std::vector<float> spectralDenoise(std::span<const float> mono, int sampleRate,
                                   double strength, double gainFloor) {
    std::vector<float> out(mono.size(), 0.0f);
    if (mono.empty() || sampleRate <= 0) return out;
    strength = std::clamp(strength, 0.0, 1.0);
    gainFloor = std::clamp(gainFloor, 0.0, 1.0);
    const int fft = 2048, hop = 512, bins = fft / 2 + 1;
    if (mono.size() < std::size_t(fft)) return std::vector<float>(mono.begin(), mono.end());
    std::vector<std::vector<std::complex<double>>> spectra;
    std::vector<std::complex<double>> buf(fft);
    auto window = [&](int i) { return 0.5 - 0.5 * std::cos(2.0 * kPi * i / (fft - 1)); };
    for (std::size_t s = 0; s + fft <= mono.size(); s += hop) {
        for (int i = 0; i < fft; ++i)
            buf[std::size_t(i)] = double(mono[s + std::size_t(i)]) * window(i);
        fftInPlace(buf, false);
        spectra.push_back(buf);
    }
    // Noise profile: per-bin 10th-percentile magnitude, scaled toward the
    // mean noise magnitude and smoothed across frequency. Smoothing is not
    // cosmetic: a jagged per-bin gain curve has a long impulse response and
    // overlap-add then creates large artefacts (measured: output RMS grew
    // >2x on synthetic noise without it).
    auto smoothFreq = [](const std::vector<double>& v, int half) {
        std::vector<double> out(v.size(), 0.0);
        std::vector<double> prefix(v.size() + 1, 0.0);
        for (std::size_t i = 0; i < v.size(); ++i) prefix[i + 1] = prefix[i] + v[i];
        for (std::size_t i = 0; i < v.size(); ++i) {
            std::size_t a = i > std::size_t(half) ? i - std::size_t(half) : 0;
            std::size_t b = std::min(v.size(), i + std::size_t(half) + 1);
            out[i] = (prefix[b] - prefix[a]) / double(b - a);
        }
        return out;
    };
    std::vector<double> noise(std::size_t(bins), 0.0);
    std::vector<double> col;
    col.reserve(spectra.size());
    for (int b = 0; b < bins; ++b) {
        col.clear();
        for (auto& sp : spectra) col.push_back(std::abs(sp[std::size_t(b)]));
        std::size_t idx = std::size_t(0.10 * double(col.size() - 1));
        std::nth_element(col.begin(), col.begin() + idx, col.end());
        noise[std::size_t(b)] = col[idx] * 2.2;  // 10th pct -> mean-ish
    }
    noise = smoothFreq(noise, 24);
    // Smoothed magnitude estimate per frame (temporal IIR + freq smoothing)
    // so the gain curve moves slowly in both dimensions.
    std::vector<std::vector<double>> magSmooth;
    std::vector<double> prevMag(std::size_t(bins), 0.0);
    for (std::size_t f = 0; f < spectra.size(); ++f) {
        std::vector<double> mag;
        mag.resize(std::size_t(bins));
        for (int b = 0; b < bins; ++b) {
            double m = std::abs(spectra[f][std::size_t(b)]);
            mag[std::size_t(b)] = f == 0 ? m : 0.75 * prevMag[std::size_t(b)] + 0.25 * m;
        }
        prevMag = mag;
        magSmooth.push_back(smoothFreq(mag, 8));
    }
    std::vector<double> accum(mono.size(), 0.0), wsum(mono.size(), 0.0);
    for (std::size_t f = 0; f < spectra.size(); ++f) {
        auto& sp = spectra[f];
        for (int b = 0; b < fft; ++b) {
            int bin = b < bins ? b : fft - b;
            double mag = magSmooth[f][std::size_t(bin)];
            double gain = mag > 1e-12
                              ? std::max(gainFloor, 1.0 - strength * noise[std::size_t(bin)] / mag)
                              : gainFloor;
            sp[std::size_t(b)] *= gain;
        }
        fftInPlace(sp, true);
        std::size_t s = f * hop;
        for (int i = 0; i < fft; ++i) {
            double w = window(i);
            accum[s + std::size_t(i)] += sp[std::size_t(i)].real() * w;
            wsum[s + std::size_t(i)] += w * w;
        }
    }
    for (std::size_t i = 0; i < mono.size(); ++i)
        out[i] = wsum[i] > 1e-9 ? float(accum[i] / wsum[i]) : mono[i];
    return out;
}

DeEssResult deEss(std::span<const float> mono, int sampleRate, double splitHz,
                  double thresholdDb, double maxReductionDb) {
    DeEssResult res;
    res.samples.assign(mono.begin(), mono.end());
    if (mono.empty() || sampleRate <= 0 || splitHz <= 0.0 ||
        splitHz >= sampleRate / 2.0)
        return res;
    // One-pole complementary split: lp + (x - lp) == x exactly.
    double a = 1.0 - std::exp(-2.0 * kPi * splitHz / sampleRate);
    double lp = 0.0, envHf = 0.0, envAll = 0.0, gain = 1.0;
    double attack = 1.0 - std::exp(-1.0 / (0.001 * sampleRate));
    double release = 1.0 - std::exp(-1.0 / (0.060 * sampleRate));
    double sumGr = 0.0;
    std::size_t grCount = 0;
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double x = mono[i];
        lp += a * (x - lp);
        double hf = x - lp;
        envHf += (std::abs(hf) > envHf ? attack : release) * (std::abs(hf) - envHf);
        envAll += (std::abs(x) > envAll ? attack : release) * (std::abs(x) - envAll);
        double ratioDb = 20.0 * std::log10((envHf + 1e-9) / (envAll + 1e-9));
        double excess = ratioDb - thresholdDb;
        double targetGain = excess > 0.0
                                ? std::pow(10.0, -std::min(maxReductionDb, excess) / 20.0)
                                : 1.0;
        gain += (targetGain < gain ? attack : release) * (targetGain - gain);
        double grDb = -20.0 * std::log10(std::max(gain, 1e-6));
        res.maxGainReductionDb = std::max(res.maxGainReductionDb, grDb);
        if (grDb > 0.5) { sumGr += grDb; ++grCount; }
        res.samples[i] = float(lp + hf * gain);
    }
    res.meanGainReductionDb = grCount ? sumGr / double(grCount) : 0.0;
    return res;
}

RepairResult repairPreview(std::span<const float> mono, int sampleRate,
                           const RepairOptions& opts) {
    RepairResult res;
    res.samples.assign(mono.begin(), mono.end());
    res.report.rmsDbBefore = rmsDbOf(mono);
    res.report.peakBefore = peakOf(mono);
    if (mono.empty() || sampleRate <= 0) return res;
    res.report.hum = detectHum(mono, sampleRate);
    auto clicks = detectClicks(mono, sampleRate);
    res.report.clickCount = clicks.size();

    std::vector<float> cur(mono.begin(), mono.end());
    if (opts.dc) {
        cur = dcBlock(cur, sampleRate);
        res.report.stepsApplied.push_back("dc-block");
    }
    if (opts.hum && res.report.hum.baseHz > 0.0 &&
        res.report.hum.confidence01 > 0.25) {
        cur = removeHum(cur, sampleRate, res.report.hum.baseHz);
        char buf[64];
        std::snprintf(buf, sizeof buf, "hum-notch-%.0fHz", res.report.hum.baseHz);
        res.report.stepsApplied.push_back(buf);
    }
    if (opts.clicks && !clicks.empty()) {
        cur = repairClicks(cur, sampleRate, clicks);
        res.report.stepsApplied.push_back("click-repair");
    }
    if (opts.declipStage) {
        auto d = declip(cur);
        res.report.clippedSamples = d.clippedSamples;
        if (d.repairedRuns > 0) {
            cur = d.samples;
            res.report.stepsApplied.push_back("declip");
        }
    }
    if (opts.denoise) {
        cur = spectralDenoise(cur, sampleRate, opts.denoiseStrength);
        res.report.stepsApplied.push_back("spectral-denoise");
    }
    res.samples = cur;
    res.report.rmsDbAfter = rmsDbOf(cur);
    res.report.peakAfter = peakOf(cur);
    return res;
}

std::string explainRepair(const RepairReport& r) {
    char buf[640];
    std::string steps = r.stepsApplied.empty() ? "none" : "";
    for (std::size_t i = 0; i < r.stepsApplied.size(); ++i) {
        if (i) steps += ", ";
        steps += r.stepsApplied[i];
    }
    std::snprintf(buf, sizeof buf,
                  "repair preview: steps [%s]; RMS %.1f -> %.1f dBFS, peak %.3f "
                  "-> %.3f; hum %s, %zu click(s), %zu clipped sample(s)",
                  steps.c_str(), r.rmsDbBefore, r.rmsDbAfter, r.peakBefore,
                  r.peakAfter,
                  r.hum.baseHz > 0.0 ? "detected" : "none", r.clickCount,
                  r.clippedSamples);
    return buf;
}

std::string repairJson(const RepairReport& r) {
    char buf[640];
    std::snprintf(buf, sizeof buf,
                  "{\"rmsDbBefore\":%.2f,\"rmsDbAfter\":%.2f,\"peakBefore\":%.4f,"
                  "\"peakAfter\":%.4f,\"humBaseHz\":%.0f,\"humLevelDb\":%.1f,"
                  "\"humConfidence01\":%.3f,\"clickCount\":%zu,"
                  "\"clippedSamples\":%zu,\"steps\":[",
                  r.rmsDbBefore, r.rmsDbAfter, r.peakBefore, r.peakAfter,
                  r.hum.baseHz, r.hum.levelDb, r.hum.confidence01, r.clickCount,
                  r.clippedSamples);
    std::string out = buf;
    for (std::size_t i = 0; i < r.stepsApplied.size(); ++i) {
        out += (i ? ",\"" : "\"") + r.stepsApplied[i] + "\"";
    }
    out += "]}";
    return out;
}

} // namespace lumen::audio8
