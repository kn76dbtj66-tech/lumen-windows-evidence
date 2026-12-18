// LUMEN audio20 — recommender systems implementation.
#include "lumen/audio20/reco20.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <random>
#include <unordered_map>

namespace lumen::audio20 {
namespace {
bool solveLinear(std::vector<std::vector<double>> A, std::vector<double> b,
                 std::vector<double>& x) {
    const int n = int(b.size());
    if (n == 0) return false;
    for (int c = 0; c < n; ++c) {
        int piv = c;
        for (int r = c + 1; r < n; ++r)
            if (std::abs(A[r][c]) > std::abs(A[piv][c])) piv = r;
        if (std::abs(A[piv][c]) < 1e-14) return false;
        std::swap(A[piv], A[c]);
        std::swap(b[piv], b[c]);
        for (int r = c + 1; r < n; ++r) {
            double f = A[r][c] / A[c][c];
            for (int k = c; k < n; ++k) A[r][k] -= f * A[c][k];
            b[r] -= f * b[c];
        }
    }
    x.assign(n, 0.0);
    for (int r = n - 1; r >= 0; --r) {
        double s = b[r];
        for (int k = r + 1; k < n; ++k) s -= A[r][k] * x[k];
        x[r] = s / A[r][r];
    }
    return true;
}
std::vector<int> topN(const std::vector<double>& scores, int n,
                      const std::unordered_set<int>& exclude) {
    std::vector<int> idx;
    for (int i = 0; i < int(scores.size()); ++i)
        if (!exclude.count(i) && std::isfinite(scores[i])) idx.push_back(i);
    std::sort(idx.begin(), idx.end(), [&](int a, int b) {
        return scores[a] != scores[b] ? scores[a] > scores[b] : a < b;
    });
    if (n >= 0 && int(idx.size()) > n) idx.resize(n);
    return idx;
}
std::string fmt(const char* f, double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, v);
    return buf;
}
}  // namespace

// ---- ALS matrix factorisation --------------------------------------------
double MatrixFactorization20::predict(int user, int item) const {
    double p = mu;
    if (user >= 0 && user < users) p += userBias[user];
    if (item >= 0 && item < items) p += itemBias[item];
    if (user >= 0 && user < users && item >= 0 && item < items)
        for (int k = 0; k < factors; ++k) p += P[user][k] * Q[item][k];
    return p;
}
std::vector<int> MatrixFactorization20::recommend(
    int user, int n, const std::unordered_set<int>& seen) const {
    std::vector<double> s(items);
    for (int i = 0; i < items; ++i) s[i] = predict(user, i);
    return topN(s, n, seen);
}
double MatrixFactorization20::rmse(const std::vector<Rating20>& r) const {
    if (r.empty()) return std::numeric_limits<double>::quiet_NaN();
    double se = 0.0;
    for (auto& x : r) {
        double e = x.rating - predict(x.user, x.item);
        se += e * e;
    }
    return std::sqrt(se / r.size());
}
double MatrixFactorization20::mae(const std::vector<Rating20>& r) const {
    if (r.empty()) return std::numeric_limits<double>::quiet_NaN();
    double ae = 0.0;
    for (auto& x : r) ae += std::abs(x.rating - predict(x.user, x.item));
    return ae / r.size();
}

MatrixFactorization20 trainAls20(const std::vector<Rating20>& ratings,
                                 int users, int items, int factors,
                                 double lambda, int iterations,
                                 std::uint32_t seed) {
    MatrixFactorization20 m;
    if (ratings.empty() || users <= 0 || items <= 0 || factors <= 0) return m;
    std::vector<Rating20> R;
    for (auto& r : ratings)
        if (r.user >= 0 && r.user < users && r.item >= 0 && r.item < items &&
            std::isfinite(r.rating))
            R.push_back(r);
    if (R.empty()) return m;
    m.users = users; m.items = items; m.factors = factors;
    double sum = 0.0;
    for (auto& r : R) sum += r.rating;
    m.mu = sum / R.size();
    m.userBias.assign(users, 0.0);
    m.itemBias.assign(items, 0.0);
    std::mt19937 rng(seed);
    std::normal_distribution<double> nd(0.0, 0.1);
    m.P.assign(users, std::vector<double>(factors));
    m.Q.assign(items, std::vector<double>(factors));
    for (auto& row : m.P) for (double& v : row) v = nd(rng);
    for (auto& row : m.Q) for (double& v : row) v = nd(rng);
    std::vector<std::vector<int>> byUser(users), byItem(items);
    for (int i = 0; i < int(R.size()); ++i) {
        byUser[R[i].user].push_back(i);
        byItem[R[i].item].push_back(i);
    }
    const double lam = std::max(lambda, 1e-9);
    for (int it = 0; it < std::max(iterations, 1); ++it) {
        // Biases (shrunk means of residuals).
        for (int u = 0; u < users; ++u) {
            if (byUser[u].empty()) continue;
            double s = 0.0;
            for (int i : byUser[u]) {
                double dot = 0.0;
                for (int k = 0; k < factors; ++k)
                    dot += m.P[u][k] * m.Q[R[i].item][k];
                s += R[i].rating - m.mu - m.itemBias[R[i].item] - dot;
            }
            m.userBias[u] = s / (byUser[u].size() + 10.0 * lam);
        }
        for (int j = 0; j < items; ++j) {
            if (byItem[j].empty()) continue;
            double s = 0.0;
            for (int i : byItem[j]) {
                double dot = 0.0;
                for (int k = 0; k < factors; ++k)
                    dot += m.P[R[i].user][k] * m.Q[j][k];
                s += R[i].rating - m.mu - m.userBias[R[i].user] - dot;
            }
            m.itemBias[j] = s / (byItem[j].size() + 10.0 * lam);
        }
        // User factors: (sum q q^T + lam I) p = sum q * resid.
        for (int u = 0; u < users; ++u) {
            if (byUser[u].empty()) continue;
            std::vector<std::vector<double>> A(
                factors, std::vector<double>(factors, 0.0));
            std::vector<double> b(factors, 0.0);
            for (int k = 0; k < factors; ++k) A[k][k] = lam;
            for (int i : byUser[u]) {
                double resid = R[i].rating - m.mu - m.userBias[u] -
                               m.itemBias[R[i].item];
                for (int a = 0; a < factors; ++a) {
                    b[a] += m.Q[R[i].item][a] * resid;
                    for (int c = 0; c < factors; ++c)
                        A[a][c] += m.Q[R[i].item][a] * m.Q[R[i].item][c];
                }
            }
            std::vector<double> x;
            if (solveLinear(A, b, x)) m.P[u] = x;
        }
        for (int j = 0; j < items; ++j) {
            if (byItem[j].empty()) continue;
            std::vector<std::vector<double>> A(
                factors, std::vector<double>(factors, 0.0));
            std::vector<double> b(factors, 0.0);
            for (int k = 0; k < factors; ++k) A[k][k] = lam;
            for (int i : byItem[j]) {
                double resid = R[i].rating - m.mu - m.userBias[R[i].user] -
                               m.itemBias[j];
                for (int a = 0; a < factors; ++a) {
                    b[a] += m.P[R[i].user][a] * resid;
                    for (int c = 0; c < factors; ++c)
                        A[a][c] += m.P[R[i].user][a] * m.P[R[i].user][c];
                }
            }
            std::vector<double> x;
            if (solveLinear(A, b, x)) m.Q[j] = x;
        }
        m.trainRmseHistory.push_back(m.rmse(R));
    }
    m.valid = true;
    return m;
}

// ---- BPR -----------------------------------------------------------------
double Bpr20::score(int user, int item) const {
    if (user < 0 || user >= users || item < 0 || item >= items) return 0.0;
    double s = itemBias[item];
    for (int k = 0; k < factors; ++k) s += P[user][k] * Q[item][k];
    return s;
}
std::vector<int> Bpr20::recommend(int user, int n,
                                  const std::unordered_set<int>& seen) const {
    std::vector<double> s(items);
    for (int i = 0; i < items; ++i) s[i] = score(user, i);
    return topN(s, n, seen);
}
Bpr20 trainBpr20(const std::vector<Rating20>& positives, int users, int items,
                 int factors, double lr, double lambda, int epochs,
                 std::uint32_t seed) {
    Bpr20 m;
    if (positives.empty() || users <= 0 || items <= 1 || factors <= 0) return m;
    std::vector<std::unordered_set<int>> seen(users);
    std::vector<Rating20> R;
    for (auto& r : positives)
        if (r.user >= 0 && r.user < users && r.item >= 0 && r.item < items) {
            R.push_back(r);
            seen[r.user].insert(r.item);
        }
    if (R.empty()) return m;
    m.users = users; m.items = items; m.factors = factors;
    std::mt19937 rng(seed);
    std::normal_distribution<double> nd(0.0, 0.1);
    m.P.assign(users, std::vector<double>(factors));
    m.Q.assign(items, std::vector<double>(factors));
    for (auto& row : m.P) for (double& v : row) v = nd(rng);
    for (auto& row : m.Q) for (double& v : row) v = nd(rng);
    m.itemBias.assign(items, 0.0);
    std::uniform_int_distribution<int> itemDist(0, items - 1);
    std::vector<int> order(R.size());
    std::iota(order.begin(), order.end(), 0);
    for (int ep = 0; ep < std::max(epochs, 1); ++ep) {
        std::shuffle(order.begin(), order.end(), rng);
        for (int oi : order) {
            int u = R[oi].user, pos = R[oi].item, neg = itemDist(rng);
            for (int tries = 0; tries < 20 && seen[u].count(neg); ++tries)
                neg = itemDist(rng);
            if (seen[u].count(neg)) continue;
            double diff = m.score(u, pos) - m.score(u, neg);
            double g = 1.0 / (1.0 + std::exp(std::clamp(diff, -30.0, 30.0)));
            // d/dtheta log sigmoid(diff) = g * d diff/dtheta
            for (int k = 0; k < factors; ++k) {
                double pu = m.P[u][k], qp = m.Q[pos][k], qn = m.Q[neg][k];
                m.P[u][k] += lr * (g * (qp - qn) - lambda * pu);
                m.Q[pos][k] += lr * (g * pu - lambda * qp);
                m.Q[neg][k] += lr * (-g * pu - lambda * qn);
            }
            m.itemBias[pos] += lr * (g - lambda * m.itemBias[pos]);
            m.itemBias[neg] += lr * (-g - lambda * m.itemBias[neg]);
        }
    }
    // Pairwise AUC estimate with fresh sampled negatives.
    double wins = 0.0;
    int trials = 0;
    for (auto& r : R) {
        int neg = itemDist(rng);
        for (int tries = 0; tries < 20 && seen[r.user].count(neg); ++tries)
            neg = itemDist(rng);
        if (seen[r.user].count(neg)) continue;
        double d = m.score(r.user, r.item) - m.score(r.user, neg);
        wins += d > 0 ? 1.0 : (d == 0 ? 0.5 : 0.0);
        ++trials;
    }
    m.trainAuc = trials ? wins / trials : 0.5;
    m.valid = true;
    return m;
}

// ---- Item-item CF --------------------------------------------------------
double ItemItemCf20::predict(int user, int item) const {
    if (!valid || user < 0 || user >= users || item < 0 || item >= items)
        return std::numeric_limits<double>::quiet_NaN();
    double num = 0.0, den = 0.0;
    for (int j = 0; j < items; ++j) {
        if (j == item || std::isnan(byUser[user][j])) continue;
        double s = sim[item][j];
        if (s == 0.0) continue;
        num += s * (byUser[user][j] - itemMean[j]);
        den += std::abs(s);
    }
    if (den < 1e-12) return itemMean[item];
    return itemMean[item] + num / den;
}
std::vector<int> ItemItemCf20::recommend(int user, int n) const {
    std::vector<double> s(items, -std::numeric_limits<double>::infinity());
    std::unordered_set<int> seen;
    if (user >= 0 && user < users)
        for (int j = 0; j < items; ++j)
            if (!std::isnan(byUser[user][j])) seen.insert(j);
    for (int j = 0; j < items; ++j) s[j] = predict(user, j);
    return topN(s, n, seen);
}
std::vector<int> ItemItemCf20::similarItems(int item, int n) const {
    if (!valid || item < 0 || item >= items) return {};
    return topN(sim[item], n, {item});
}
ItemItemCf20 trainItemItem20(const std::vector<Rating20>& ratings, int users,
                             int items) {
    ItemItemCf20 m;
    if (ratings.empty() || users <= 0 || items <= 0) return m;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    m.users = users; m.items = items;
    m.byUser.assign(users, std::vector<double>(items, nan));
    double global = 0.0;
    int cnt = 0;
    for (auto& r : ratings)
        if (r.user >= 0 && r.user < users && r.item >= 0 && r.item < items &&
            std::isfinite(r.rating)) {
            m.byUser[r.user][r.item] = r.rating;
            global += r.rating;
            ++cnt;
        }
    if (cnt == 0) return m;
    global /= cnt;
    m.userMean.assign(users, global);
    m.itemMean.assign(items, global);
    for (int u = 0; u < users; ++u) {
        double s = 0.0; int c = 0;
        for (int j = 0; j < items; ++j)
            if (!std::isnan(m.byUser[u][j])) { s += m.byUser[u][j]; ++c; }
        if (c) m.userMean[u] = s / c;
    }
    for (int j = 0; j < items; ++j) {
        double s = 0.0; int c = 0;
        for (int u = 0; u < users; ++u)
            if (!std::isnan(m.byUser[u][j])) { s += m.byUser[u][j]; ++c; }
        if (c) m.itemMean[j] = s / c;
    }
    m.sim.assign(items, std::vector<double>(items, 0.0));
    for (int a = 0; a < items; ++a) {
        m.sim[a][a] = 1.0;
        for (int b = a + 1; b < items; ++b) {
            double num = 0.0, da = 0.0, db = 0.0;
            int co = 0;
            for (int u = 0; u < users; ++u) {
                double ra = m.byUser[u][a], rb = m.byUser[u][b];
                if (std::isnan(ra) || std::isnan(rb)) continue;
                double xa = ra - m.userMean[u], xb = rb - m.userMean[u];
                num += xa * xb; da += xa * xa; db += xb * xb; ++co;
            }
            double s = (co >= 2 && da > 0 && db > 0)
                           ? num / std::sqrt(da * db)
                           : 0.0;
            // Significance shrinkage for few co-ratings.
            s *= std::min(co, 25) / 25.0;
            m.sim[a][b] = m.sim[b][a] = s;
        }
    }
    m.valid = true;
    return m;
}

// ---- Popularity ----------------------------------------------------------
std::vector<int> Popularity20::recommend(
    int n, const std::unordered_set<int>& seen) const {
    return topN(score, n, seen);
}
Popularity20 trainPopularity20(const std::vector<Rating20>& ratings, int items,
                               double shrink) {
    Popularity20 p;
    if (items <= 0) return p;
    std::vector<double> sum(items, 0.0);
    p.count.assign(items, 0);
    double tot = 0.0;
    int cnt = 0;
    for (auto& r : ratings)
        if (r.item >= 0 && r.item < items && std::isfinite(r.rating)) {
            sum[r.item] += r.rating;
            ++p.count[r.item];
            tot += r.rating;
            ++cnt;
        }
    p.mu = cnt ? tot / cnt : 0.0;
    p.score.assign(items, p.mu);
    for (int j = 0; j < items; ++j)
        p.score[j] = (sum[j] + shrink * p.mu) / (p.count[j] + shrink);
    p.valid = cnt > 0;
    return p;
}

// ---- Ranking metrics -----------------------------------------------------
double precisionAtK20(const std::vector<int>& ranked,
                      const std::unordered_set<int>& relevant, int k) {
    if (k <= 0) return 0.0;
    int hits = 0, lim = std::min(k, int(ranked.size()));
    for (int i = 0; i < lim; ++i)
        if (relevant.count(ranked[i])) ++hits;
    return double(hits) / k;
}
double recallAtK20(const std::vector<int>& ranked,
                   const std::unordered_set<int>& relevant, int k) {
    if (k <= 0 || relevant.empty()) return 0.0;
    int hits = 0, lim = std::min(k, int(ranked.size()));
    for (int i = 0; i < lim; ++i)
        if (relevant.count(ranked[i])) ++hits;
    return double(hits) / relevant.size();
}
double hitRateAtK20(const std::vector<int>& ranked,
                    const std::unordered_set<int>& relevant, int k) {
    int lim = std::min(std::max(k, 0), int(ranked.size()));
    for (int i = 0; i < lim; ++i)
        if (relevant.count(ranked[i])) return 1.0;
    return 0.0;
}
double ndcgAtK20(const std::vector<int>& ranked,
                 const std::vector<double>& gains, int k) {
    if (k <= 0) return 0.0;
    auto gain = [&](int item) {
        return (item >= 0 && item < int(gains.size())) ? gains[item] : 0.0;
    };
    double dcg = 0.0;
    int lim = std::min(k, int(ranked.size()));
    for (int i = 0; i < lim; ++i)
        dcg += gain(ranked[i]) / std::log2(i + 2.0);
    std::vector<double> ideal = gains;
    std::sort(ideal.begin(), ideal.end(), std::greater<>());
    double idcg = 0.0;
    for (int i = 0; i < std::min(k, int(ideal.size())); ++i)
        if (ideal[i] > 0) idcg += ideal[i] / std::log2(i + 2.0);
    return idcg > 0 ? dcg / idcg : 0.0;
}
double averagePrecision20(const std::vector<int>& ranked,
                          const std::unordered_set<int>& relevant) {
    if (relevant.empty()) return 0.0;
    double sum = 0.0;
    int hits = 0;
    for (int i = 0; i < int(ranked.size()); ++i)
        if (relevant.count(ranked[i])) {
            ++hits;
            sum += double(hits) / (i + 1);
        }
    return sum / relevant.size();
}
double catalogueCoverage20(const std::vector<std::vector<int>>& lists,
                           int items) {
    if (items <= 0) return 0.0;
    std::unordered_set<int> seen;
    for (auto& l : lists)
        for (int i : l)
            if (i >= 0 && i < items) seen.insert(i);
    return double(seen.size()) / items;
}
double novelty20(const std::vector<int>& ranked,
                 const std::vector<double>& itemPopularity01) {
    if (ranked.empty()) return 0.0;
    double s = 0.0;
    for (int i : ranked) {
        double p = (i >= 0 && i < int(itemPopularity01.size()))
                       ? std::clamp(itemPopularity01[i], 1e-9, 1.0)
                       : 1e-9;
        s += -std::log2(p);
    }
    return s / ranked.size();
}

// ---- JSON / explain ------------------------------------------------------
std::string mfJson20(const MatrixFactorization20& m) {
    double last = m.trainRmseHistory.empty() ? 0.0 : m.trainRmseHistory.back();
    return "{\"valid\":" + std::string(m.valid ? "true" : "false") +
           ",\"users\":" + std::to_string(m.users) +
           ",\"items\":" + std::to_string(m.items) +
           ",\"factors\":" + std::to_string(m.factors) +
           ",\"mu\":" + fmt("%.6g", m.mu) +
           ",\"trainRmse\":" + fmt("%.6g", last) + "}";
}
std::string mfExplain20(const MatrixFactorization20& m) {
    if (!m.valid) return "ALS matrix factorisation: no usable ratings.";
    double last = m.trainRmseHistory.empty() ? 0.0 : m.trainRmseHistory.back();
    return "ALS factorisation (" + std::to_string(m.factors) +
           " factors) over " + std::to_string(m.users) + " users x " +
           std::to_string(m.items) + " items, train RMSE " +
           fmt("%.4g", last) + "; recommendations are preview suggestions.";
}
std::string bprJson20(const Bpr20& b) {
    return "{\"valid\":" + std::string(b.valid ? "true" : "false") +
           ",\"users\":" + std::to_string(b.users) +
           ",\"items\":" + std::to_string(b.items) +
           ",\"factors\":" + std::to_string(b.factors) +
           ",\"trainAuc\":" + fmt("%.6g", b.trainAuc) + "}";
}
std::string bprExplain20(const Bpr20& b) {
    if (!b.valid) return "BPR: no usable positives.";
    return "BPR implicit factorisation, pairwise train AUC " +
           fmt("%.4g", b.trainAuc) + " (preview suggestions only).";
}

}  // namespace lumen::audio20
