// LUMEN audio8 — feedback early warning. See feedback.hpp.
#include "lumen/audio8/feedback.hpp"
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>

namespace lumen::audio8 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }

bool fftInPlace(std::vector<std::complex<double>>& x) {
    const std::size_t n = x.size();
    if (n == 0 || (n & (n - 1)) != 0) return false;
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(x[i], x[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = -2.0 * kPi / double(len);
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
    return true;
}

std::string fmt(const char* f, double a) {
    char buf[128];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}
} // namespace

FeedbackReport analyzeFeedback(std::span<const float> mono, int sampleRate,
                               const FeedbackOptions& opts) {
    FeedbackReport rep;
    int fft = opts.fftSize;
    if (sampleRate <= 0 || fft < 256 || (fft & (fft - 1)) != 0 ||
        mono.size() < std::size_t(fft) || opts.hop <= 0)
        return rep;
    const int bins = fft / 2 + 1;
    const double binHz = double(sampleRate) / fft;
    const int loBin = std::max(2, int(std::ceil(opts.minHz / binHz)));
    const int hiBin = std::min(bins - 3, int(opts.maxHz / binHz));
    if (hiBin <= loBin) return rep;

    // Per-frame magnitude in dB (normalised so a full-scale sine ~ 0 dB).
    std::vector<std::vector<double>> frames;
    std::vector<std::complex<double>> buf;
    buf.resize(std::size_t(fft));
    for (std::size_t start = 0; start + std::size_t(fft) <= mono.size();
         start += std::size_t(opts.hop)) {
        for (int i = 0; i < fft; ++i) {
            double w = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (fft - 1));
            buf[std::size_t(i)] = double(mono[start + std::size_t(i)]) * w;
        }
        if (!fftInPlace(buf)) return rep;
        std::vector<double> mag;
        mag.resize(std::size_t(bins));
        for (int b = 0; b < bins; ++b) {
            double m = std::abs(buf[std::size_t(b)]) * 4.0 / fft;  // Hann gain
            mag[std::size_t(b)] = 20.0 * std::log10(m + 1e-12);
        }
        frames.push_back(std::move(mag));
    }
    if (frames.size() < 3) return rep;
    rep.valid = true;
    const double frameSec = double(opts.hop) / sampleRate;
    const double durSec = double(frames.size() - 1) * frameSec;

    // Local median over +-24 bins (~ +-260 Hz at 4096/44.1k) per frame is
    // O(frames*bins*window); instead use the per-frame global median in the
    // analysis band plus a neighbour-drop narrowness check. Broadband music
    // raises the median, so prominence stays honest.
    std::vector<double> frameMedian(frames.size());
    std::vector<double> scratch;
    for (std::size_t f = 0; f < frames.size(); ++f) {
        scratch.assign(frames[f].begin() + loBin, frames[f].begin() + hiBin + 1);
        auto mid = scratch.begin() + scratch.size() / 2;
        std::nth_element(scratch.begin(), mid, scratch.end());
        frameMedian[f] = *mid;
    }

    struct BinStat {
        int present = 0;
        double sumLevel = 0.0, sumProm = 0.0, sumDrop = 0.0;
        double sumT = 0.0, sumTT = 0.0, sumTL = 0.0;  // regression on level
        int nReg = 0;
    };
    std::vector<BinStat> stats;
    stats.resize(std::size_t(bins));
    for (std::size_t f = 0; f < frames.size(); ++f) {
        const auto& mag = frames[f];
        for (int b = loBin; b <= hiBin; ++b) {
            double level = mag[std::size_t(b)];
            if (level < mag[std::size_t(b - 1)] || level < mag[std::size_t(b + 1)])
                continue;  // not a local peak
            double prom = level - frameMedian[f];
            // Narrowness: drop 4 bins away on the shallower side.
            double drop = level - std::max(mag[std::size_t(std::max(0, b - 4))],
                                           mag[std::size_t(std::min(bins - 1, b + 4))]);
            if (prom < opts.prominenceDb || drop < 6.0) continue;
            auto& s = stats[std::size_t(b)];
            ++s.present;
            s.sumLevel += level;
            s.sumProm += prom;
            s.sumDrop += drop;
            double t = double(f) * frameSec;
            s.sumT += t; s.sumTT += t * t; s.sumTL += t * level; ++s.nReg;
        }
    }

    std::vector<FeedbackCandidate> cands;
    for (int b = loBin; b <= hiBin; ++b) {
        const auto& s = stats[std::size_t(b)];
        double persistence = double(s.present) / double(frames.size());
        if (s.present == 0 || persistence < opts.minPersistence01) continue;
        // Keep only the strongest bin of each adjacent cluster.
        if (b > loBin && stats[std::size_t(b - 1)].present > 0 &&
            stats[std::size_t(b - 1)].sumLevel / std::max(1, stats[std::size_t(b - 1)].present) >
                s.sumLevel / s.present &&
            double(stats[std::size_t(b - 1)].present) / double(frames.size()) >=
                opts.minPersistence01)
            continue;
        FeedbackCandidate c;
        c.hz = b * binHz;
        c.levelDb = s.sumLevel / s.present;
        c.prominenceDb = s.sumProm / s.present;
        c.persistence01 = persistence;
        double drop = s.sumDrop / s.present;
        // -6 dB bandwidth approx: 4 bins span `drop` dB -> width at -6 dB.
        double bwBins = std::clamp(4.0 * 6.0 / std::max(drop, 1.0), 0.5, 16.0);
        c.qEstimate = std::min(200.0, c.hz / (bwBins * binHz));
        if (s.nReg >= 3 && durSec > 0.05) {
            double denom = s.nReg * s.sumTT - s.sumT * s.sumT;
            if (denom > 1e-12) {
                double slope = (s.nReg * s.sumTL - s.sumT * (s.sumLevel)) / denom;
                // sumLevel only covers present frames; regression uses same set.
                c.growthDbPerSec = std::clamp(slope, -60.0, 60.0);
            }
        }
        // Risk: persistence + prominence set the base, growth is the alarm.
        double base = 0.35 * clamp01((c.prominenceDb - 8.0) / 24.0) +
                      0.25 * persistence +
                      0.10 * clamp01(c.qEstimate / 60.0);
        double growth = 0.45 * clamp01(c.growthDbPerSec / 12.0);
        double level = 0.15 * clamp01((c.levelDb + 40.0) / 40.0);
        c.risk01 = clamp01(base + growth + level - 0.10);
        if (c.growthDbPerSec > 3.0)
            c.reason = "narrow peak growing " + fmt("%.1f", c.growthDbPerSec) +
                       " dB/s: classic pre-howl";
        else if (persistence > 0.8)
            c.reason = "persistent narrow peak, not growing (sustained note or ring)";
        else
            c.reason = "intermittent narrow peak";
        cands.push_back(c);
    }
    std::sort(cands.begin(), cands.end(),
              [](const FeedbackCandidate& a, const FeedbackCandidate& b) {
                  return a.risk01 > b.risk01;
              });
    if (cands.size() > opts.maxCandidates) cands.resize(opts.maxCandidates);
    rep.candidates = cands;
    rep.risk01 = cands.empty() ? 0.0 : cands.front().risk01;
    rep.gainMarginDb = std::clamp(24.0 * (1.0 - rep.risk01), 0.0, 24.0);
    rep.verdict = rep.risk01 >= 0.75 ? "howling-risk"
                  : rep.risk01 >= 0.55 ? "warning"
                  : rep.risk01 >= 0.35 ? "watch" : "safe";
    return rep;
}

std::vector<NotchSuggestion> ringOutPlan(const FeedbackReport& report,
                                         std::size_t maxNotches, double minRisk01) {
    std::vector<NotchSuggestion> plan;
    for (const auto& c : report.candidates) {
        if (plan.size() >= maxNotches || c.risk01 < minRisk01) continue;
        NotchSuggestion n;
        n.hz = c.hz;
        n.q = std::clamp(c.qEstimate, 8.0, 48.0);
        n.depthDb = std::clamp(3.0 + 9.0 * c.risk01, 3.0, 12.0);
        n.order = int(plan.size());
        n.reason = "preview cut for " + fmt("%.0f", c.hz) + " Hz candidate (" +
                   c.reason + "); apply one at a time, re-measure";
        plan.push_back(n);
    }
    return plan;
}

std::string explainFeedback(const FeedbackReport& r) {
    if (!r.valid) return "feedback: no usable signal (too short or invalid)";
    char buf[512];
    if (r.candidates.empty()) {
        std::snprintf(buf, sizeof buf,
                      "feedback: %s, no persistent narrow peaks; heuristic gain "
                      "margin %.0f dB", r.verdict.c_str(), r.gainMarginDb);
        return buf;
    }
    const auto& c = r.candidates.front();
    std::snprintf(buf, sizeof buf,
                  "feedback: %s (risk %.2f); worst candidate %.0f Hz, prominence "
                  "%.1f dB, persistence %.0f%%, growth %.1f dB/s; heuristic gain "
                  "margin %.0f dB; %zu candidate(s) total",
                  r.verdict.c_str(), r.risk01, c.hz, c.prominenceDb,
                  c.persistence01 * 100.0, c.growthDbPerSec, r.gainMarginDb,
                  r.candidates.size());
    return buf;
}

std::string feedbackJson(const FeedbackReport& r) {
    std::string out = "{\"valid\":";
    out += r.valid ? "true" : "false";
    char buf[512];
    std::snprintf(buf, sizeof buf,
                  ",\"risk01\":%.3f,\"gainMarginDb\":%.1f,\"verdict\":\"%s\","
                  "\"candidates\":[",
                  r.risk01, r.gainMarginDb, r.verdict.c_str());
    out += buf;
    for (std::size_t i = 0; i < r.candidates.size(); ++i) {
        const auto& c = r.candidates[i];
        std::snprintf(buf, sizeof buf,
                      "%s{\"hz\":%.1f,\"levelDb\":%.1f,\"prominenceDb\":%.1f,"
                      "\"growthDbPerSec\":%.2f,\"persistence01\":%.3f,"
                      "\"qEstimate\":%.1f,\"risk01\":%.3f}",
                      i ? "," : "", c.hz, c.levelDb, c.prominenceDb,
                      c.growthDbPerSec, c.persistence01, c.qEstimate, c.risk01);
        out += buf;
    }
    out += "]}";
    return out;
}

} // namespace lumen::audio8
