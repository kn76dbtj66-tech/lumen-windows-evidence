// LUMEN audio17 — information theory & causality implementation.
#include "lumen/audio17/info17.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::audio17 {
namespace {
std::vector<double> normalised(std::span<const double> p) {
    std::vector<double> out;
    double sum = 0.0;
    for (double v : p) {
        if (!std::isfinite(v) || v < 0.0) return {};
        sum += v;
    }
    if (sum <= 0.0 || p.empty()) return {};
    out.reserve(p.size());
    for (double v : p) out.push_back(v / sum);
    return out;
}

std::vector<int> binSeries(std::span<const double> x, int bins) {
    std::vector<int> out(x.size(), 0);
    if (x.empty()) return out;
    auto [lo, hi] = std::minmax_element(x.begin(), x.end());
    double range = *hi - *lo;
    if (range <= 0.0) return out;
    for (std::size_t i = 0; i < x.size(); ++i) {
        int b = int((x[i] - *lo) / range * bins);
        out[i] = std::clamp(b, 0, bins - 1);
    }
    return out;
}

double entropyOfCounts(const std::vector<double>& counts, double total) {
    double h = 0.0;
    for (double c : counts)
        if (c > 0) {
            double p = c / total;
            h -= p * std::log2(p);
        }
    return h;
}

// Solve A z = b (small dense) by Gaussian elimination with pivoting.
bool solve(std::vector<std::vector<double>> a, std::vector<double> b,
           std::vector<double>& z) {
    const int n = int(b.size());
    for (int col = 0; col < n; ++col) {
        int piv = col;
        for (int row = col + 1; row < n; ++row)
            if (std::abs(a[std::size_t(row)][std::size_t(col)]) >
                std::abs(a[std::size_t(piv)][std::size_t(col)]))
                piv = row;
        if (std::abs(a[std::size_t(piv)][std::size_t(col)]) < 1e-14)
            return false;
        std::swap(a[std::size_t(piv)], a[std::size_t(col)]);
        std::swap(b[std::size_t(piv)], b[std::size_t(col)]);
        for (int row = col + 1; row < n; ++row) {
            double f = a[std::size_t(row)][std::size_t(col)] /
                       a[std::size_t(col)][std::size_t(col)];
            for (int k = col; k < n; ++k)
                a[std::size_t(row)][std::size_t(k)] -=
                    f * a[std::size_t(col)][std::size_t(k)];
            b[std::size_t(row)] -= f * b[std::size_t(col)];
        }
    }
    z.assign(std::size_t(n), 0.0);
    for (int row = n - 1; row >= 0; --row) {
        double s = b[std::size_t(row)];
        for (int k = row + 1; k < n; ++k)
            s -= a[std::size_t(row)][std::size_t(k)] * z[std::size_t(k)];
        z[std::size_t(row)] = s / a[std::size_t(row)][std::size_t(row)];
    }
    return true;
}

// OLS RSS for design rows X and target y (ridge 1e-10 for stability).
double olsRss(const std::vector<std::vector<double>>& rows,
              const std::vector<double>& y) {
    const int k = int(rows[0].size());
    std::vector<std::vector<double>> ata(std::size_t(k),
                                         std::vector<double>(std::size_t(k), 0.0));
    std::vector<double> aty(std::size_t(k), 0.0);
    for (std::size_t i = 0; i < rows.size(); ++i)
        for (int a = 0; a < k; ++a) {
            aty[std::size_t(a)] += rows[i][std::size_t(a)] * y[i];
            for (int b = 0; b < k; ++b)
                ata[std::size_t(a)][std::size_t(b)] +=
                    rows[i][std::size_t(a)] * rows[i][std::size_t(b)];
        }
    for (int a = 0; a < k; ++a) ata[std::size_t(a)][std::size_t(a)] += 1e-10;
    std::vector<double> beta;
    if (!solve(ata, aty, beta)) return std::numeric_limits<double>::quiet_NaN();
    double rss = 0.0;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        double pred = 0.0;
        for (int a = 0; a < k; ++a)
            pred += rows[i][std::size_t(a)] * beta[std::size_t(a)];
        rss += (y[i] - pred) * (y[i] - pred);
    }
    return rss;
}
}  // namespace

double discreteEntropy17(std::span<const double> probs) {
    auto p = normalised(probs);
    if (p.empty()) return -1.0;
    double h = 0.0;
    for (double v : p)
        if (v > 0) h -= v * std::log2(v);
    return h;
}

double klDivergence17(std::span<const double> pIn, std::span<const double> qIn) {
    if (pIn.size() != qIn.size()) return -1.0;
    auto p = normalised(pIn);
    auto q = normalised(qIn);
    if (p.empty() || q.empty()) return -1.0;
    double kl = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (p[i] == 0.0) continue;
        if (q[i] == 0.0) return std::numeric_limits<double>::infinity();
        kl += p[i] * std::log2(p[i] / q[i]);
    }
    return kl;
}

double jsDivergence17(std::span<const double> pIn, std::span<const double> qIn) {
    if (pIn.size() != qIn.size()) return -1.0;
    auto p = normalised(pIn);
    auto q = normalised(qIn);
    if (p.empty() || q.empty()) return -1.0;
    std::vector<double> m(p.size());
    for (std::size_t i = 0; i < p.size(); ++i) m[i] = 0.5 * (p[i] + q[i]);
    return 0.5 * klDivergence17(p, m) + 0.5 * klDivergence17(q, m);
}

double crossEntropy17(std::span<const double> pIn, std::span<const double> qIn) {
    if (pIn.size() != qIn.size()) return -1.0;
    auto p = normalised(pIn);
    auto q = normalised(qIn);
    if (p.empty() || q.empty()) return -1.0;
    double h = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        if (p[i] == 0.0) continue;
        if (q[i] == 0.0) return std::numeric_limits<double>::infinity();
        h -= p[i] * std::log2(q[i]);
    }
    return h;
}

double perplexity17(std::span<const double> p, std::span<const double> q) {
    double h = crossEntropy17(p, q);
    if (h < 0.0) return -1.0;
    return std::pow(2.0, h);
}

MiResult17 mutualInformation17(std::span<const double> x,
                               std::span<const double> y, int bins) {
    MiResult17 r;
    if (x.size() != y.size() || x.size() < 8 || bins < 2 || bins > 256)
        return r;
    auto bx = binSeries(x, bins);
    auto by = binSeries(y, bins);
    std::vector<double> cx(std::size_t(bins), 0.0), cy(std::size_t(bins), 0.0);
    std::vector<double> joint(std::size_t(bins * bins), 0.0);
    for (std::size_t i = 0; i < x.size(); ++i) {
        cx[std::size_t(bx[i])] += 1.0;
        cy[std::size_t(by[i])] += 1.0;
        joint[std::size_t(bx[i] * bins + by[i])] += 1.0;
    }
    const double n = double(x.size());
    r.entropyXBits = entropyOfCounts(cx, n);
    r.entropyYBits = entropyOfCounts(cy, n);
    r.jointEntropyBits = entropyOfCounts(joint, n);
    r.miBits = std::max(0.0, r.entropyXBits + r.entropyYBits -
                                 r.jointEntropyBits);
    double denom = std::min(r.entropyXBits, r.entropyYBits);
    r.normalizedMi = denom > 0 ? std::clamp(r.miBits / denom, 0.0, 1.0) : 0.0;
    r.bins = bins;
    r.valid = true;
    return r;
}

std::string miJson17(const MiResult17& r) {
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"miBits\":%.4f,\"normalizedMi\":%.4f,"
                  "\"entropyX\":%.4f,\"entropyY\":%.4f,\"bins\":%d}",
                  r.valid ? "true" : "false", r.miBits, r.normalizedMi,
                  r.entropyXBits, r.entropyYBits, r.bins);
    return buf;
}
std::string miExplain17(const MiResult17& r) {
    if (!r.valid) return "Mutual information: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "MI %.3f bits (normalised %.3f) between the two series.",
                  r.miBits, r.normalizedMi);
    return buf;
}

TransferEntropyResult17 transferEntropy17(std::span<const double> source,
                                          std::span<const double> target,
                                          int lag, int bins) {
    TransferEntropyResult17 r;
    if (source.size() != target.size() || lag < 1 || bins < 2 || bins > 32 ||
        int(source.size()) < lag + 32)
        return r;
    auto bs = binSeries(source, bins);
    auto bt = binSeries(target, bins);
    // Counts over (t_t, t_{t-1}, s_{t-lag}).
    std::vector<double> c3(std::size_t(bins * bins * bins), 0.0);
    std::vector<double> cTPrevSrc(std::size_t(bins * bins), 0.0);
    std::vector<double> cTPrev(std::size_t(bins * bins), 0.0);
    std::vector<double> cPrev(std::size_t(bins), 0.0);
    int count = 0;
    for (std::size_t t = std::size_t(std::max(lag, 1)); t < target.size(); ++t) {
        int cur = bt[t], prev = bt[t - 1], src = bs[t - std::size_t(lag)];
        c3[std::size_t((cur * bins + prev) * bins + src)] += 1.0;
        cTPrevSrc[std::size_t(prev * bins + src)] += 1.0;
        cTPrev[std::size_t(cur * bins + prev)] += 1.0;
        cPrev[std::size_t(prev)] += 1.0;
        ++count;
    }
    // TE = H(t,prev) + H(prev,src) - H(prev) - H(t,prev,src)
    double te = entropyOfCounts(cTPrev, count) +
                entropyOfCounts(cTPrevSrc, count) -
                entropyOfCounts(cPrev, count) - entropyOfCounts(c3, count);
    r.teBits = std::max(0.0, te);
    r.lag = lag;
    r.bins = bins;
    r.samples = count;
    r.valid = true;
    return r;
}

std::string transferEntropyJson17(const TransferEntropyResult17& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"teBits\":%.4f,\"lag\":%d,\"bins\":%d,"
                  "\"samples\":%d}",
                  r.valid ? "true" : "false", r.teBits, r.lag, r.bins,
                  r.samples);
    return buf;
}
std::string transferEntropyExplain17(const TransferEntropyResult17& r) {
    if (!r.valid) return "Transfer entropy: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "Transfer entropy %.3f bits at lag %d (preview statistic, "
                  "histogram-biased).",
                  r.teBits, r.lag);
    return buf;
}

ModelSelection17 modelSelection17(double logLikelihood, int params,
                                  int samples) {
    ModelSelection17 r;
    if (!std::isfinite(logLikelihood) || params < 0 || samples < 1) return r;
    r.aic = 2.0 * params - 2.0 * logLikelihood;
    r.bic = std::log(double(samples)) * params - 2.0 * logLikelihood;
    r.aicc = r.aic;
    if (samples - params - 1 > 0)
        r.aicc += 2.0 * params * (params + 1) / double(samples - params - 1);
    r.params = params;
    r.samples = samples;
    r.valid = true;
    return r;
}

std::string modelSelectionJson17(const ModelSelection17& r) {
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"aic\":%.3f,\"aicc\":%.3f,\"bic\":%.3f}",
                  r.valid ? "true" : "false", r.aic, r.aicc, r.bic);
    return buf;
}
std::string modelSelectionExplain17(const ModelSelection17& r) {
    if (!r.valid) return "Model selection: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf, "AIC %.1f, AICc %.1f, BIC %.1f (lower wins).",
                  r.aic, r.aicc, r.bic);
    return buf;
}

GrangerResult17 grangerCausality17(std::span<const double> cause,
                                   std::span<const double> effect, int lag) {
    GrangerResult17 r;
    const int n = int(effect.size());
    if (int(cause.size()) != n || lag < 1 || lag > 16 || n < 4 * lag + 16)
        return r;
    std::vector<std::vector<double>> rowsR, rowsU;
    std::vector<double> y;
    for (int t = lag; t < n; ++t) {
        std::vector<double> rr{1.0}, ru{1.0};
        for (int l = 1; l <= lag; ++l) {
            rr.push_back(effect[std::size_t(t - l)]);
            ru.push_back(effect[std::size_t(t - l)]);
        }
        for (int l = 1; l <= lag; ++l)
            ru.push_back(cause[std::size_t(t - l)]);
        rowsR.push_back(rr);
        rowsU.push_back(ru);
        y.push_back(effect[std::size_t(t)]);
    }
    r.rssRestricted = olsRss(rowsR, y);
    r.rssUnrestricted = olsRss(rowsU, y);
    if (!std::isfinite(r.rssRestricted) || !std::isfinite(r.rssUnrestricted))
        return GrangerResult17{};
    const int m = int(y.size());
    const int kU = 1 + 2 * lag;
    double denom = r.rssUnrestricted / std::max(1, m - kU);
    r.fStatistic = denom > 0
                       ? ((r.rssRestricted - r.rssUnrestricted) / lag) / denom
                       : 0.0;
    r.fStatistic = std::max(0.0, r.fStatistic);
    r.improvement01 = r.rssRestricted > 0
                          ? std::clamp(1.0 - r.rssUnrestricted / r.rssRestricted,
                                       0.0, 1.0)
                          : 0.0;
    r.lag = lag;
    r.samples = m;
    r.valid = true;
    return r;
}

std::string grangerJson17(const GrangerResult17& r) {
    char buf[384];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":%s,\"f\":%.4f,\"improvement01\":%.4f,\"lag\":%d}",
                  r.valid ? "true" : "false", r.fStatistic, r.improvement01,
                  r.lag);
    return buf;
}
std::string grangerExplain17(const GrangerResult17& r) {
    if (!r.valid) return "Granger causality: invalid input.";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "Granger F=%.2f, RSS improvement %.1f%% at lag %d.",
                  r.fStatistic, 100.0 * r.improvement01, r.lag);
    return buf;
}

}  // namespace lumen::audio17
