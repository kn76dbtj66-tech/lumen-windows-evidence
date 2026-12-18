// LUMEN audio16 — Markov chains and graph analysis.
#include "lumen/audio16/graph16.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>
#include <numeric>
#include <queue>

namespace lumen::audio16 {
namespace {
bool squareFinite(const Matrix16& m) {
    if (m.empty()) return false;
    for (const auto& row : m) {
        if (row.size() != m.size()) return false;
        for (double v : row)
            if (!std::isfinite(v)) return false;
    }
    return true;
}
// Gaussian elimination with partial pivoting; solves A x = b in place.
bool solveLinear(Matrix16 a, std::vector<double> b, std::vector<double>& x) {
    const std::size_t n = b.size();
    for (std::size_t col = 0; col < n; ++col) {
        std::size_t piv = col;
        for (std::size_t r = col + 1; r < n; ++r)
            if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        if (std::abs(a[piv][col]) < 1e-14) return false;
        std::swap(a[piv], a[col]);
        std::swap(b[piv], b[col]);
        for (std::size_t r = col + 1; r < n; ++r) {
            const double f = a[r][col] / a[col][col];
            for (std::size_t c = col; c < n; ++c) a[r][c] -= f * a[col][c];
            b[r] -= f * b[col];
        }
    }
    x.assign(n, 0.0);
    for (std::size_t i = n; i-- > 0;) {
        double s = b[i];
        for (std::size_t c = i + 1; c < n; ++c) s -= a[i][c] * x[c];
        x[i] = s / a[i][i];
    }
    return true;
}
MarkovResult16 finishMarkov(Matrix16 transition, Matrix16 counts) {
    MarkovResult16 r;
    const std::size_t n = transition.size();
    // Renormalise rows; zero/negative rows become uniform.
    for (std::size_t i = 0; i < n; ++i) {
        double s = 0.0;
        for (double& v : transition[i]) {
            v = std::max(v, 0.0);
            s += v;
        }
        if (s <= 0.0)
            std::fill(transition[i].begin(), transition[i].end(),
                      1.0 / double(n));
        else
            for (double& v : transition[i]) v /= s;
    }
    r.transition = transition;
    r.counts = counts;
    // Stationary: solve (P^T - I) pi = 0 with last row replaced by ones.
    Matrix16 a(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            a[i][j] = transition[j][i] - (i == j ? 1.0 : 0.0);
    std::fill(a[n - 1].begin(), a[n - 1].end(), 1.0);
    std::vector<double> b(n, 0.0);
    b[n - 1] = 1.0;
    std::vector<double> pi;
    if (!solveLinear(a, b, pi)) {
        // Reducible chain: fall back to power iteration from uniform
        // with a small teleport so a distribution still results.
        pi.assign(n, 1.0 / double(n));
        for (int it = 0; it < 10000; ++it) {
            std::vector<double> next(n, 0.0);
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t j = 0; j < n; ++j)
                    next[j] += pi[i] * (0.999 * transition[i][j] +
                                        0.001 / double(n));
            double diff = 0.0;
            for (std::size_t i = 0; i < n; ++i)
                diff = std::max(diff, std::abs(next[i] - pi[i]));
            pi = next;
            if (diff < 1e-14) break;
        }
    }
    double sum = 0.0;
    for (double& v : pi) {
        v = std::max(v, 0.0);
        sum += v;
    }
    if (sum > 0.0)
        for (double& v : pi) v /= sum;
    r.stationary = pi;
    r.meanReturn.assign(n, std::numeric_limits<double>::infinity());
    for (std::size_t i = 0; i < n; ++i)
        if (pi[i] > 0.0) r.meanReturn[i] = 1.0 / pi[i];
    double entropy = 0.0;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            const double p = transition[i][j];
            if (p > 0.0) entropy -= pi[i] * p * std::log2(p);
        }
    r.entropyRateBits = entropy;
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"states\":%zu,\"entropyRateBits\":%.6f,"
                  "\"stationary0\":%.6f}",
                  n, entropy, pi.empty() ? 0.0 : pi[0]);
    r.diagnosticsJson = buf;
    return r;
}
}  // namespace

MarkovResult16 markovFromSequence(std::span<const int> labels, int numStates,
                                  double alpha) {
    MarkovResult16 bad;
    bad.diagnosticsJson = "{\"valid\":false}";
    if (labels.size() < 2 || numStates < 1 || alpha < 0.0) return bad;
    for (int v : labels)
        if (v < 0 || v >= numStates) return bad;
    const std::size_t n = std::size_t(numStates);
    Matrix16 counts(n, std::vector<double>(n, 0.0));
    for (std::size_t t = 1; t < labels.size(); ++t)
        counts[std::size_t(labels[t - 1])][std::size_t(labels[t])] += 1.0;
    Matrix16 transition = counts;
    for (auto& row : transition)
        for (double& v : row) v += alpha;
    return finishMarkov(transition, counts);
}

MarkovResult16 markovAnalyze(const Matrix16& transition) {
    MarkovResult16 bad;
    bad.diagnosticsJson = "{\"valid\":false}";
    if (!squareFinite(transition)) return bad;
    return finishMarkov(transition, {});
}

PageRankResult16 pageRank(const Matrix16& weights, double damping) {
    PageRankResult16 r;
    if (!squareFinite(weights) || damping <= 0.0 || damping >= 1.0) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = weights.size();
    std::vector<double> out(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            out[i] += std::max(weights[i][j], 0.0);
    std::vector<double> rank(n, 1.0 / double(n));
    int iter = 0;
    for (; iter < 10000; ++iter) {
        double dangling = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            if (out[i] <= 0.0) dangling += rank[i];
        std::vector<double> next(
            n, (1.0 - damping) / double(n) + damping * dangling / double(n));
        for (std::size_t i = 0; i < n; ++i) {
            if (out[i] <= 0.0) continue;
            for (std::size_t j = 0; j < n; ++j)
                next[j] += damping * rank[i] *
                           std::max(weights[i][j], 0.0) / out[i];
        }
        double diff = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            diff = std::max(diff, std::abs(next[i] - rank[i]));
        rank = next;
        if (diff < 1e-13) break;
    }
    r.rank = rank;
    r.iterations = iter + 1;
    r.valid = true;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"nodes\":%zu,\"iterations\":%d,"
                  "\"maxRank\":%.6f}",
                  n, r.iterations,
                  *std::max_element(rank.begin(), rank.end()));
    r.diagnosticsJson = buf;
    return r;
}

DijkstraResult16 dijkstra(const Matrix16& weights, int source) {
    DijkstraResult16 r;
    if (!squareFinite(weights) || source < 0 ||
        std::size_t(source) >= weights.size()) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = weights.size();
    const double inf = std::numeric_limits<double>::infinity();
    r.distance.assign(n, inf);
    r.previous.assign(n, -1);
    r.source = source;
    using Node = std::pair<double, std::size_t>;
    std::priority_queue<Node, std::vector<Node>, std::greater<Node>> pq;
    r.distance[std::size_t(source)] = 0.0;
    pq.emplace(0.0, std::size_t(source));
    while (!pq.empty()) {
        const auto [d, u] = pq.top();
        pq.pop();
        if (d > r.distance[u]) continue;
        for (std::size_t v = 0; v < n; ++v) {
            if (v == u) continue;
            const double w = weights[u][v];
            if (!(w > 0.0) || !std::isfinite(w)) continue;
            if (d + w < r.distance[v]) {
                r.distance[v] = d + w;
                r.previous[v] = int(u);
                pq.emplace(r.distance[v], v);
            }
        }
    }
    r.valid = true;
    std::size_t reached = 0;
    for (double d : r.distance)
        if (std::isfinite(d)) ++reached;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"nodes\":%zu,\"source\":%d,"
                  "\"reached\":%zu}",
                  n, source, reached);
    r.diagnosticsJson = buf;
    return r;
}

std::vector<int> dijkstraPath(const DijkstraResult16& r, int target) {
    if (!r.valid || target < 0 || std::size_t(target) >= r.distance.size() ||
        !std::isfinite(r.distance[std::size_t(target)]))
        return {};
    std::vector<int> path;
    for (int cur = target; cur != -1; cur = r.previous[std::size_t(cur)]) {
        path.push_back(cur);
        if (cur == r.source) break;
    }
    std::reverse(path.begin(), path.end());
    if (path.empty() || path.front() != r.source) return {};
    return path;
}

MstResult16 kruskalMst(const Matrix16& weights) {
    MstResult16 r;
    if (!squareFinite(weights)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = weights.size();
    std::vector<MstEdge16> all;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j) {
            const double w = std::max(weights[i][j], weights[j][i]);
            if (w > 0.0 && std::isfinite(w))
                all.push_back({int(i), int(j), w});
        }
    std::sort(all.begin(), all.end(),
              [](const MstEdge16& a, const MstEdge16& b) {
                  return a.weight < b.weight;
              });
    std::vector<std::size_t> parent(n);
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    std::function<std::size_t(std::size_t)> find =
        [&](std::size_t a) {
            while (parent[a] != a) {
                parent[a] = parent[parent[a]];
                a = parent[a];
            }
            return a;
        };
    for (const MstEdge16& e : all) {
        const std::size_t ru = find(std::size_t(e.u));
        const std::size_t rv = find(std::size_t(e.v));
        if (ru != rv) {
            parent[ru] = rv;
            r.edges.push_back(e);
            r.totalWeight += e.weight;
        }
    }
    r.components = int(n - r.edges.size());
    r.valid = true;
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"nodes\":%zu,\"edges\":%zu,"
                  "\"totalWeight\":%.8g,\"components\":%d}",
                  n, r.edges.size(), r.totalWeight, r.components);
    r.diagnosticsJson = buf;
    return r;
}

LaplacianResult16 graphLaplacian(const Matrix16& weights) {
    LaplacianResult16 r;
    if (!squareFinite(weights)) {
        r.diagnosticsJson = "{\"valid\":false}";
        return r;
    }
    const std::size_t n = weights.size();
    Matrix16 a(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            if (i == j) continue;
            const double w = 0.5 * (std::max(weights[i][j], 0.0) +
                                    std::max(weights[j][i], 0.0));
            a[i][j] = -w;
            a[i][i] += w;
        }
    Matrix16 vec(n, std::vector<double>(n, 0.0));
    for (std::size_t i = 0; i < n; ++i) vec[i][i] = 1.0;
    // Cyclic Jacobi rotations.
    for (int sweep = 0; sweep < 100; ++sweep) {
        double off = 0.0;
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j)
                off += a[i][j] * a[i][j];
        if (off < 1e-26) break;
        for (std::size_t p = 0; p < n; ++p)
            for (std::size_t q = p + 1; q < n; ++q) {
                if (std::abs(a[p][q]) < 1e-15) continue;
                const double theta =
                    0.5 * std::atan2(2.0 * a[p][q], a[q][q] - a[p][p]);
                const double c = std::cos(theta), s = std::sin(theta);
                for (std::size_t k = 0; k < n; ++k) {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (std::size_t k = 0; k < n; ++k) {
                    const double vkp = vec[k][p], vkq = vec[k][q];
                    vec[k][p] = c * vkp - s * vkq;
                    vec[k][q] = s * vkp + c * vkq;
                }
            }
    }
    std::vector<std::size_t> order(n);
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(),
              [&](std::size_t i, std::size_t j) { return a[i][i] < a[j][j]; });
    r.eigenvalues.resize(n);
    for (std::size_t i = 0; i < n; ++i)
        r.eigenvalues[i] = std::max(a[order[i]][order[i]], 0.0);
    r.components = 0;
    for (double e : r.eigenvalues)
        if (e < 1e-9) ++r.components;
    if (n >= 2) {
        r.fiedlerValue = r.eigenvalues[1];
        r.fiedlerVector.resize(n);
        for (std::size_t i = 0; i < n; ++i)
            r.fiedlerVector[i] = vec[i][order[1]];
    }
    r.valid = true;
    char buf[320];
    std::snprintf(buf, sizeof buf,
                  "{\"valid\":true,\"nodes\":%zu,\"fiedler\":%.8g,"
                  "\"components\":%d,\"maxEigenvalue\":%.8g}",
                  n, r.fiedlerValue, r.components, r.eigenvalues.back());
    r.diagnosticsJson = buf;
    return r;
}

std::string explainMarkov(const MarkovResult16& r) {
    if (!r.valid) return "markov16: invalid input";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "markov16: %zu states, entropy rate %.3f bits/step, "
                  "stationary[0] %.3f",
                  r.stationary.size(), r.entropyRateBits,
                  r.stationary.empty() ? 0.0 : r.stationary[0]);
    return buf;
}

}  // namespace lumen::audio16
