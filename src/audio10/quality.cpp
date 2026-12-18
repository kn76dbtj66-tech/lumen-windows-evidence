// LUMEN audio10 quality metrics + listening-test stats. See quality.hpp.
#include "lumen/audio10/quality.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::audio10 {
namespace {
const double PI = 3.14159265358979323846;
double clampd(double v, double lo, double hi) {
    return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : lo;
}
void fft(std::vector<std::complex<double>>& a, bool inverse) {
    std::size_t n = a.size();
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
            for (std::size_t j = 0; j < len / 2; ++j) {
                auto u = a[i + j];
                auto v = a[i + j + len / 2] * w;
                a[i + j] = u + v;
                a[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
    if (inverse) for (auto& v : a) v /= double(n);
}
std::size_t nextPow2(std::size_t n) {
    std::size_t p = 1;
    while (p < n) p <<= 1;
    return p;
}
// Lag of test vs reference in [-maxLag, maxLag]: positive = test delayed.
int findLag(std::span<const float> ref, std::span<const float> test,
            int maxLag) {
    std::size_t n = std::min(ref.size(), test.size());
    // Cap the correlation length for speed; alignment only needs a window.
    std::size_t use = std::min<std::size_t>(n, 1u << 18);
    std::size_t fftN = nextPow2(use * 2);
    std::vector<std::complex<double>> fr(fftN), ft(fftN);
    double meanR = 0, meanT = 0;
    for (std::size_t i = 0; i < use; ++i) { meanR += ref[i]; meanT += test[i]; }
    meanR /= double(use); meanT /= double(use);
    for (std::size_t i = 0; i < use; ++i) {
        fr[i] = ref[i] - meanR;
        ft[i] = test[i] - meanT;
    }
    fft(fr, false); fft(ft, false);
    for (std::size_t i = 0; i < fftN; ++i) fr[i] = std::conj(fr[i]) * ft[i];
    fft(fr, true);
    // fr[lag] = sum ref[i] * test[i+lag]  (circular, zero-padded)
    int best = 0;
    double bestVal = -1e300;
    for (int lag = -maxLag; lag <= maxLag; ++lag) {
        std::size_t idx = lag >= 0 ? std::size_t(lag) : fftN - std::size_t(-lag);
        double v = fr[idx].real();
        if (v > bestVal) { bestVal = v; best = lag; }
    }
    return best;
}
} // namespace

QualityReport compareSignals(std::span<const float> reference,
                             std::span<const float> test, int sr,
                             bool align, double maxLagMs) {
    QualityReport r;
    if (reference.empty() || test.empty() || sr <= 0) return r;
    int maxLag = int(clampd(maxLagMs, 0.0, 1000.0) * 0.001 * sr);
    int lag = align && maxLag > 0 ? findLag(reference, test, maxLag) : 0;
    r.lagSamples = lag;
    r.lagMs = double(lag) / sr * 1000.0;
    // Overlap: ref[i] vs test[i+lag].
    std::size_t i0 = lag < 0 ? std::size_t(-lag) : 0;
    std::size_t i1 = std::min(reference.size(),
                              lag >= 0 ? test.size() - std::min<std::size_t>(
                                             test.size(), std::size_t(lag))
                                       : test.size() + std::size_t(-lag));
    if (i1 <= i0 + 16) return r;
    std::size_t n = i1 - i0;
    auto refAt = [&](std::size_t i) { return double(reference[i0 + i]); };
    auto testAt = [&](std::size_t i) {
        return double(test[std::size_t(int(i0 + i) + lag)]);
    };
    double refP = 0, testP = 0, errP = 0, dot = 0, peak = 0;
    std::size_t clipped = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double a = refAt(i), b = testAt(i);
        if (!std::isfinite(a)) a = 0;
        if (!std::isfinite(b)) b = 0;
        refP += a * a; testP += b * b; errP += (a - b) * (a - b);
        dot += a * b;
        peak = std::max(peak, std::abs(b));
        if (std::abs(b) >= 0.999) ++clipped;
    }
    r.valid = true;
    r.peakDbFs = peak > 1e-12 ? 20 * std::log10(peak) : -120.0;
    r.clippingFraction01 = double(clipped) / double(n);
    if (refP <= 1e-24) {
        r.verdict = "silent-ref";
        r.mosProxy = 1.0;
        return r;
    }
    r.correlation01 = (testP > 0) ? dot / std::sqrt(refP * testP) : 0.0;
    r.snrDb = errP > 1e-24 ? 10 * std::log10(refP / errP) : 99.0;
    // SI-SDR: optimal scale alpha = <test,ref>/<ref,ref>.
    double alpha = dot / refP;
    double targetP = 0, residP = 0;
    for (std::size_t i = 0; i < n; ++i) {
        double t = alpha * refAt(i);
        double e = testAt(i) - t;
        targetP += t * t; residP += e * e;
    }
    r.siSdrDb = residP > 1e-24 ? 10 * std::log10(targetP / residP) : 99.0;
    r.gainErrorDb = testP > 0 ? 10 * std::log10(testP / refP) : -120.0;
    // Segmental SNR, 20 ms frames.
    std::size_t frame = std::max<std::size_t>(16, std::size_t(sr * 0.02));
    double segSum = 0;
    int segCount = 0;
    for (std::size_t s = 0; s + frame <= n; s += frame) {
        double rp = 0, ep = 0;
        for (std::size_t i = s; i < s + frame; ++i) {
            double a = refAt(i), b = testAt(i);
            rp += a * a; ep += (a - b) * (a - b);
        }
        if (rp < 1e-12) continue;  // skip silent frames
        double seg = ep > 1e-24 ? 10 * std::log10(rp / ep) : 35.0;
        segSum += clampd(seg, -10.0, 35.0);
        ++segCount;
    }
    r.segmentalSnrDb = segCount ? segSum / segCount : r.snrDb;
    // Log-spectral distance + spectral convergence (1024/512 STFT).
    const std::size_t F = 1024, H = 512;
    double lsdAcc = 0, convNum = 0, convDen = 0;
    int frames = 0;
    std::vector<std::complex<double>> fa(F), fb(F);
    for (std::size_t s = 0; s + F <= n; s += H) {
        for (std::size_t i = 0; i < F; ++i) {
            double win = 0.5 - 0.5 * std::cos(2 * PI * double(i) / double(F - 1));
            fa[i] = refAt(s + i) * win;
            fb[i] = testAt(s + i) * win;
        }
        fft(fa, false); fft(fb, false);
        double acc = 0;
        int bins = 0;
        for (std::size_t k = 1; k < F / 2; ++k) {
            double ma = std::abs(fa[k]), mb = std::abs(fb[k]);
            double d = 20 * std::log10((ma + 1e-9) / (mb + 1e-9));
            acc += d * d; ++bins;
            convNum += (ma - mb) * (ma - mb);
            convDen += ma * ma;
        }
        lsdAcc += std::sqrt(acc / bins);
        ++frames;
    }
    r.logSpectralDistanceDb = frames ? lsdAcc / frames : 0.0;
    r.spectralConvergence01 = convDen > 0
        ? clampd(std::sqrt(convNum / convDen), 0.0, 1.0) : 0.0;
    // Heuristic MOS proxy: logistic in SI-SDR, penalised by LSD.
    double mos = 1.0 + 4.0 / (1.0 + std::exp(-(r.siSdrDb - 8.0) / 6.0));
    mos -= clampd((r.logSpectralDistanceDb - 1.0) * 0.15, 0.0, 1.5);
    r.mosProxy = clampd(mos, 1.0, 5.0);
    r.verdict = r.siSdrDb >= 30 ? "excellent" :
                r.siSdrDb >= 18 ? "good" :
                r.siSdrDb >= 8  ? "fair" :
                r.siSdrDb >= 0  ? "poor" : "bad";
    return r;
}
std::string qualityJson(const QualityReport& r) {
    char buf[640];
    std::snprintf(buf, sizeof buf,
        "{\"valid\":%s,\"lagSamples\":%d,\"lagMs\":%.3f,\"correlation01\":%.4f,"
        "\"snrDb\":%.2f,\"siSdrDb\":%.2f,\"segmentalSnrDb\":%.2f,"
        "\"logSpectralDistanceDb\":%.3f,\"spectralConvergence01\":%.4f,"
        "\"gainErrorDb\":%.2f,\"peakDbFs\":%.2f,\"clippingFraction01\":%.5f,"
        "\"mosProxy\":%.2f,\"verdict\":\"%s\"}",
        r.valid ? "true" : "false", r.lagSamples, r.lagMs, r.correlation01,
        r.snrDb, r.siSdrDb, r.segmentalSnrDb, r.logSpectralDistanceDb,
        r.spectralConvergence01, r.gainErrorDb, r.peakDbFs,
        r.clippingFraction01, r.mosProxy, r.verdict.c_str());
    return buf;
}
std::string explainQuality(const QualityReport& r) {
    if (!r.valid) return "quality: invalid input";
    char buf[320];
    std::snprintf(buf, sizeof buf,
        "quality: %s (SI-SDR %.1f dB, SNR %.1f dB, LSD %.2f dB, "
        "lag %.2f ms, MOS proxy %.2f)",
        r.verdict.c_str(), r.siSdrDb, r.snrDb, r.logSpectralDistanceDb,
        r.lagMs, r.mosProxy);
    return buf;
}

MushraReport analyzeMushra(const std::vector<MushraRating>& ratings,
                           const std::string& hiddenRefCondition,
                           double refThreshold) {
    MushraReport r;
    if (ratings.empty()) return r;
    std::set<std::string> listeners;
    std::map<std::string, double> refScore;
    for (const auto& x : ratings) {
        listeners.insert(x.listener);
        if (x.condition == hiddenRefCondition)
            refScore[x.listener] = clampd(x.score, 0, 100);
    }
    std::set<std::string> unreliable;
    for (const auto& [listener, score] : refScore)
        if (score < refThreshold) unreliable.insert(listener);
    r.unreliableListeners.assign(unreliable.begin(), unreliable.end());
    r.listeners = int(listeners.size());
    std::map<std::string, std::vector<double>> byCondition;
    for (const auto& x : ratings) {
        if (unreliable.count(x.listener)) continue;
        byCondition[x.condition].push_back(clampd(x.score, 0, 100));
        ++r.ratingsUsed;
    }
    for (const auto& [cond, scores] : byCondition) {
        MushraCondition c;
        c.condition = cond;
        c.n = int(scores.size());
        double mean = 0;
        for (double s : scores) mean += s;
        mean /= scores.size();
        double var = 0;
        for (double s : scores) var += (s - mean) * (s - mean);
        var /= std::max<std::size_t>(1, scores.size() - 1);
        c.mean = mean;
        c.stdDev = std::sqrt(var);
        c.ci95HalfWidth = scores.size() > 1
            ? 1.96 * c.stdDev / std::sqrt(double(scores.size())) : 0.0;
        r.conditions.push_back(c);
    }
    std::sort(r.conditions.begin(), r.conditions.end(),
              [](const MushraCondition& a, const MushraCondition& b) {
                  return a.mean > b.mean;
              });
    r.valid = !r.conditions.empty();
    return r;
}
std::string mushraJson(const MushraReport& r) {
    std::string out = "{\"valid\":";
    out += r.valid ? "true" : "false";
    char buf[256];
    std::snprintf(buf, sizeof buf, ",\"listeners\":%d,\"ratingsUsed\":%d,"
                  "\"unreliable\":%zu,\"conditions\":[",
                  r.listeners, r.ratingsUsed, r.unreliableListeners.size());
    out += buf;
    for (std::size_t i = 0; i < r.conditions.size(); ++i) {
        const auto& c = r.conditions[i];
        std::snprintf(buf, sizeof buf,
            "%s{\"condition\":\"%s\",\"n\":%d,\"mean\":%.2f,\"stdDev\":%.2f,"
            "\"ci95\":%.2f}",
            i ? "," : "", c.condition.c_str(), c.n, c.mean, c.stdDev,
            c.ci95HalfWidth);
        out += buf;
    }
    out += "]}";
    return out;
}

double binomialTailP(int trials, int atLeast) {
    if (trials <= 0) return 1.0;
    if (atLeast <= 0) return 1.0;
    if (atLeast > trials) return 0.0;
    // Sum via log-combinations for stability.
    auto logC = [](int n, int k) {
        double s = 0;
        for (int i = 1; i <= k; ++i) s += std::log(double(n - k + i) / i);
        return s;
    };
    double p = 0;
    for (int k = atLeast; k <= trials; ++k)
        p += std::exp(logC(trials, k) - trials * std::log(2.0));
    return clampd(p, 0.0, 1.0);
}
AbxReport analyzeAbx(int trials, int correct) {
    AbxReport r;
    if (trials <= 0 || correct < 0 || correct > trials) return r;
    r.trials = trials; r.correct = correct;
    r.pValue = binomialTailP(trials, correct);
    r.significant05 = r.pValue < 0.05;
    r.verdict = r.significant05 ? "audible-difference"
              : (correct * 2 > trials ? "inconclusive" : "chance");
    r.valid = true;
    return r;
}

} // namespace lumen::audio10
