// LUMEN audio16 — robust statistics / resampling inference.
#include "lumen/audio16/robust16.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>

namespace lumen::audio16 {
namespace {
struct Lcg {
    std::uint32_t s;
    explicit Lcg(std::uint32_t seed) : s(seed ? seed : 1u) {}
    std::uint32_t next() {
        s = s * 1664525u + 1013904223u;
        return s;
    }
    std::size_t below(std::size_t n) { return (next() >> 8) % n; }
    double uniform() { return double(next() >> 8) / 16777216.0; }
};
bool finiteSpan(std::span<const double> y) {
    for (double v : y)
        if (!std::isfinite(v)) return false;
    return true;
}
std::vector<double> sortedOf(std::span<const double> y) {
    std::vector<double> v(y.begin(), y.end());
    std::sort(v.begin(), v.end());
    return v;
}
double meanOf(std::span<const double> y) {
    if (y.empty()) return 0.0;
    return std::accumulate(y.begin(), y.end(), 0.0) / double(y.size());
}
RobustLine16 finishLine(double slope, double intercept,
                        std::span<const double> x, std::span<const double> y,
                        const char* method, std::size_t inliers) {
    RobustLine16 r;
    r.slope = slope;
    r.intercept = intercept;
    r.method = method;
    r.inliers = inliers;
    std::vector<double> resid(y.size());
    double ssRes = 0.0;
    const double ym = meanOf(y);
    double ssTot = 0.0;
    for (std::size_t i = 0; i < y.size(); ++i) {
        resid[i] = y[i] - (slope * x[i] + intercept);
        ssRes += resid[i] * resid[i];
        ssTot += (y[i] - ym) * (y[i] - ym);
    }
    r.residualMad = mad16(resid);
    r.r2 = ssTot > 0.0 ? 1.0 - ssRes / ssTot : 0.0;
    r.valid = true;
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"method\":\"%s\",\"slope\":%.8g,"
                  "\"intercept\":%.8g,\"residualMad\":%.6g,\"r2\":%.6f,"
                  "\"inliers\":%zu}",
                  method, slope, intercept, r.residualMad, r.r2, inliers);
    r.diagnosticsJson = buf;
    return r;
}
// Weighted least squares line; returns false when x has no spread.
bool wlsLine(std::span<const double> x, std::span<const double> y,
             const std::vector<double>& w, double& slope, double& intercept) {
    double sw = 0, sx = 0, sy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sw += w[i];
        sx += w[i] * x[i];
        sy += w[i] * y[i];
    }
    if (sw <= 0.0) return false;
    const double xm = sx / sw, ym = sy / sw;
    double sxx = 0, sxy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sxx += w[i] * (x[i] - xm) * (x[i] - xm);
        sxy += w[i] * (x[i] - xm) * (y[i] - ym);
    }
    if (sxx <= 1e-300) return false;
    slope = sxy / sxx;
    intercept = ym - slope * xm;
    return true;
}
std::vector<double> ranksOf(std::span<const double> v) {
    std::vector<std::size_t> idx(v.size());
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::sort(idx.begin(), idx.end(),
              [&](std::size_t a, std::size_t b) { return v[a] < v[b]; });
    std::vector<double> rank(v.size());
    for (std::size_t i = 0; i < idx.size();) {
        std::size_t j = i;
        while (j + 1 < idx.size() && v[idx[j + 1]] == v[idx[i]]) ++j;
        const double avg = 0.5 * double(i + j) + 1.0;  // 1-based average
        for (std::size_t k = i; k <= j; ++k) rank[idx[k]] = avg;
        i = j + 1;
    }
    return rank;
}
}  // namespace

double quantile16(std::span<const double> y, double p) {
    if (y.empty() || !std::isfinite(p)) return 0.0;
    p = std::clamp(p, 0.0, 1.0);
    const std::vector<double> v = sortedOf(y);
    const double h = p * double(v.size() - 1);
    const std::size_t lo = std::size_t(std::floor(h));
    const std::size_t hi = std::min(lo + 1, v.size() - 1);
    return v[lo] + (h - double(lo)) * (v[hi] - v[lo]);
}
double median16(std::span<const double> y) { return quantile16(y, 0.5); }
double mad16(std::span<const double> y) {
    if (y.empty()) return 0.0;
    const double med = median16(y);
    std::vector<double> dev(y.size());
    for (std::size_t i = 0; i < y.size(); ++i) dev[i] = std::abs(y[i] - med);
    return median16(dev);
}
double trimmedMean16(std::span<const double> y, double proportion) {
    if (y.empty()) return 0.0;
    proportion = std::clamp(proportion, 0.0, 0.49);
    const std::vector<double> v = sortedOf(y);
    const std::size_t k = std::size_t(proportion * double(v.size()));
    double s = 0.0;
    for (std::size_t i = k; i + k < v.size(); ++i) s += v[i];
    const std::size_t kept = v.size() - 2 * k;
    return kept ? s / double(kept) : median16(y);
}
double winsorizedMean16(std::span<const double> y, double proportion) {
    if (y.empty()) return 0.0;
    proportion = std::clamp(proportion, 0.0, 0.49);
    const double lo = quantile16(y, proportion);
    const double hi = quantile16(y, 1.0 - proportion);
    double s = 0.0;
    for (double v : y) s += std::clamp(v, lo, hi);
    return s / double(y.size());
}

RobustLine16 theilSen(std::span<const double> x, std::span<const double> y) {
    RobustLine16 bad;
    bad.diagnosticsJson = "{\"valid\":false}";
    if (x.size() != y.size() || x.size() < 2 || !finiteSpan(x) ||
        !finiteSpan(y))
        return bad;
    std::vector<double> slopes;
    slopes.reserve(x.size() * (x.size() - 1) / 2);
    for (std::size_t i = 0; i < x.size(); ++i)
        for (std::size_t j = i + 1; j < x.size(); ++j)
            if (x[j] != x[i])
                slopes.push_back((y[j] - y[i]) / (x[j] - x[i]));
    if (slopes.empty()) return bad;
    const double slope = median16(slopes);
    std::vector<double> intercepts(y.size());
    for (std::size_t i = 0; i < y.size(); ++i)
        intercepts[i] = y[i] - slope * x[i];
    return finishLine(slope, median16(intercepts), x, y, "theil-sen",
                      y.size());
}

RobustLine16 huberRegression(std::span<const double> x,
                             std::span<const double> y, double delta,
                             int iterations) {
    RobustLine16 bad;
    bad.diagnosticsJson = "{\"valid\":false}";
    if (x.size() != y.size() || x.size() < 3 || delta <= 0.0 ||
        iterations < 1 || !finiteSpan(x) || !finiteSpan(y))
        return bad;
    std::vector<double> w(y.size(), 1.0);
    double slope = 0, intercept = 0;
    if (!wlsLine(x, y, w, slope, intercept)) return bad;
    for (int it = 0; it < iterations; ++it) {
        std::vector<double> resid(y.size());
        for (std::size_t i = 0; i < y.size(); ++i)
            resid[i] = y[i] - (slope * x[i] + intercept);
        double scale = 1.4826 * mad16(resid);
        if (scale <= 1e-12) break;  // perfect fit
        const double c = delta * scale;
        for (std::size_t i = 0; i < y.size(); ++i) {
            const double a = std::abs(resid[i]);
            w[i] = a <= c ? 1.0 : c / a;
        }
        double ns = slope, ni = intercept;
        if (!wlsLine(x, y, w, ns, ni)) break;
        const double change =
            std::abs(ns - slope) + std::abs(ni - intercept);
        slope = ns;
        intercept = ni;
        if (change < 1e-12) break;
    }
    return finishLine(slope, intercept, x, y, "huber", y.size());
}

RobustLine16 ransacLine(std::span<const double> x, std::span<const double> y,
                        double threshold, int iterations,
                        std::uint32_t seed) {
    RobustLine16 bad;
    bad.diagnosticsJson = "{\"valid\":false}";
    if (x.size() != y.size() || x.size() < 2 || threshold < 0.0 ||
        iterations < 1 || !finiteSpan(x) || !finiteSpan(y))
        return bad;
    Lcg rng(seed);
    std::size_t bestInliers = 0;
    double bestSlope = 0, bestIntercept = 0;
    std::vector<char> bestMask(y.size(), 0);
    for (int it = 0; it < iterations; ++it) {
        const std::size_t i = rng.below(y.size());
        std::size_t j = rng.below(y.size());
        if (j == i) j = (j + 1) % y.size();
        if (x[j] == x[i]) continue;
        const double slope = (y[j] - y[i]) / (x[j] - x[i]);
        const double intercept = y[i] - slope * x[i];
        std::size_t count = 0;
        for (std::size_t k = 0; k < y.size(); ++k)
            if (std::abs(y[k] - (slope * x[k] + intercept)) <= threshold)
                ++count;
        if (count > bestInliers) {
            bestInliers = count;
            bestSlope = slope;
            bestIntercept = intercept;
            for (std::size_t k = 0; k < y.size(); ++k)
                bestMask[k] =
                    std::abs(y[k] - (slope * x[k] + intercept)) <= threshold;
            if (count == y.size()) break;
        }
    }
    if (bestInliers < 2) return bad;
    // Least-squares refit on inliers.
    std::vector<double> w(y.size(), 0.0);
    for (std::size_t k = 0; k < y.size(); ++k) w[k] = bestMask[k] ? 1.0 : 0.0;
    double slope = bestSlope, intercept = bestIntercept;
    wlsLine(x, y, w, slope, intercept);  // keep sampled line if degenerate
    return finishLine(slope, intercept, x, y, "ransac", bestInliers);
}

double pearson16(std::span<const double> x, std::span<const double> y) {
    if (x.size() != y.size() || x.size() < 2) return 0.0;
    const double xm = meanOf(x), ym = meanOf(y);
    double sxy = 0, sxx = 0, syy = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        sxy += (x[i] - xm) * (y[i] - ym);
        sxx += (x[i] - xm) * (x[i] - xm);
        syy += (y[i] - ym) * (y[i] - ym);
    }
    if (sxx <= 0.0 || syy <= 0.0) return 0.0;
    return std::clamp(sxy / std::sqrt(sxx * syy), -1.0, 1.0);
}
double spearman16(std::span<const double> x, std::span<const double> y) {
    if (x.size() != y.size() || x.size() < 2) return 0.0;
    return pearson16(ranksOf(x), ranksOf(y));
}
double kendallTauB16(std::span<const double> x, std::span<const double> y) {
    if (x.size() != y.size() || x.size() < 2) return 0.0;
    long long concordant = 0, discordant = 0, tiesX = 0, tiesY = 0;
    for (std::size_t i = 0; i < x.size(); ++i)
        for (std::size_t j = i + 1; j < x.size(); ++j) {
            const double dx = x[j] - x[i], dy = y[j] - y[i];
            if (dx == 0.0 && dy == 0.0) continue;
            if (dx == 0.0) { ++tiesX; continue; }
            if (dy == 0.0) { ++tiesY; continue; }
            if ((dx > 0) == (dy > 0)) ++concordant;
            else ++discordant;
        }
    const double denom = std::sqrt(double(concordant + discordant + tiesX) *
                                   double(concordant + discordant + tiesY));
    if (denom <= 0.0) return 0.0;
    return double(concordant - discordant) / denom;
}

BootstrapResult16 bootstrapMeanCi(std::span<const double> y, int resamples,
                                  std::uint32_t seed, double alpha) {
    BootstrapResult16 r;
    if (y.size() < 2 || resamples < 10 || alpha <= 0.0 || alpha >= 1.0 ||
        !finiteSpan(y)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    Lcg rng(seed);
    std::vector<double> means;
    means.reserve(std::size_t(resamples));
    for (int b = 0; b < resamples; ++b) {
        double s = 0.0;
        for (std::size_t i = 0; i < y.size(); ++i) s += y[rng.below(y.size())];
        means.push_back(s / double(y.size()));
    }
    r.mean = meanOf(y);
    const double bm = meanOf(means);
    double var = 0.0;
    for (double m : means) var += (m - bm) * (m - bm);
    r.standardError = std::sqrt(var / double(means.size()));
    r.ciLow = quantile16(means, alpha / 2.0);
    r.ciHigh = quantile16(means, 1.0 - alpha / 2.0);
    r.resamples = resamples;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"mean\":%.8g,\"se\":%.6g,\"ciLow\":%.8g,"
                  "\"ciHigh\":%.8g,\"resamples\":%d}",
                  r.mean, r.standardError, r.ciLow, r.ciHigh, resamples);
    r.diagnosticsJson = buf;
    return r;
}

PermutationResult16 permutationTest(std::span<const double> a,
                                    std::span<const double> b,
                                    int permutations, std::uint32_t seed) {
    PermutationResult16 r;
    if (a.empty() || b.empty() || permutations < 10 || !finiteSpan(a) ||
        !finiteSpan(b)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    r.observedDiff = meanOf(a) - meanOf(b);
    std::vector<double> pooled(a.begin(), a.end());
    pooled.insert(pooled.end(), b.begin(), b.end());
    const double total = std::accumulate(pooled.begin(), pooled.end(), 0.0);
    Lcg rng(seed);
    std::vector<double> work = pooled;
    int extreme = 0;
    for (int p = 0; p < permutations; ++p) {
        // Fisher-Yates shuffle, then split at |a|.
        for (std::size_t i = work.size() - 1; i > 0; --i) {
            const std::size_t j = rng.below(i + 1);
            std::swap(work[i], work[j]);
        }
        double sa = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) sa += work[i];
        const double diff = sa / double(a.size()) -
                            (total - sa) / double(b.size());
        if (std::abs(diff) >= std::abs(r.observedDiff)) ++extreme;
    }
    r.pValue = double(extreme + 1) / double(permutations + 1);
    r.permutations = permutations;
    r.valid = true;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"observedDiff\":%.8g,\"pValue\":%.6f,"
                  "\"permutations\":%d}",
                  r.observedDiff, r.pValue, permutations);
    r.diagnosticsJson = buf;
    return r;
}

std::string explainRobustLine(const RobustLine16& r) {
    if (!r.valid) return "robust16: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "robust16 (%s): y = %.4f x %+.4f, residual MAD %.4f, "
                  "R2 %.3f, inliers %zu",
                  r.method.c_str(), r.slope, r.intercept, r.residualMad,
                  r.r2, r.inliers);
    return buf;
}

}  // namespace lumen::audio16
