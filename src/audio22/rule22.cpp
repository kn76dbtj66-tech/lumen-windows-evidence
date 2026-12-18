#include "lumen/audio22/rule22.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <random>
#include <set>
#include <sstream>

namespace lumen::audio22 {
namespace {
double clamp01(double v) { return std::min(1.0, std::max(0.0, v)); }
bool validMatrix(const Matrix22& x) {
    if (x.empty() || x[0].empty()) return false;
    for (auto& row : x) {
        if (row.size() != x[0].size()) return false;
        for (double v : row) if (!std::isfinite(v)) return false;
    }
    return true;
}
double euclid(const Vec22& a, const Vec22& b) {
    double s = 0;
    for (std::size_t i = 0; i < a.size(); ++i) { double d = a[i] - b[i]; s += d * d; }
    return std::sqrt(s);
}
}  // namespace

double fuzzyTri22(double x, double a, double b, double c) {
    if (!(a <= b && b <= c) || a == c) return 0.0;
    if (x <= a || x >= c) return x == b ? 1.0 : 0.0;
    if (x < b) return (x - a) / (b - a);
    if (x > b) return (c - x) / (c - b);
    return 1.0;
}
double fuzzyTrap22(double x, double a, double b, double c, double d) {
    if (!(a <= b && b <= c && c <= d) || a == d) return 0.0;
    if (x < a || x > d) return 0.0;
    if (x >= b && x <= c) return 1.0;
    if (x < b) return b > a ? (x - a) / (b - a) : 1.0;
    return d > c ? (d - x) / (d - c) : 1.0;
}
double fuzzyGauss22(double x, double centre, double sigma) {
    if (!(sigma > 0)) return 0.0;
    double z = (x - centre) / sigma;
    return std::exp(-0.5 * z * z);
}
double fuzzySigmoid22(double x, double centre, double slope) {
    double z = slope * (x - centre);
    if (z > 60) return 1.0;
    if (z < -60) return 0.0;
    return 1.0 / (1.0 + std::exp(-z));
}
double fuzzyAnd22(double a, double b) { return clamp01(std::min(a, b)); }
double fuzzyOr22(double a, double b) { return clamp01(std::max(a, b)); }
double fuzzyNot22(double a) { return clamp01(1.0 - a); }
double fuzzyProduct22(double a, double b) { return clamp01(a) * clamp01(b); }
double fuzzyProbSum22(double a, double b) {
    a = clamp01(a); b = clamp01(b);
    return a + b - a * b;
}

FuzzyResult22 fuzzyInfer22(const std::vector<FuzzyRule22>& rules,
                           const Vec22& inputs, double outLo, double outHi,
                           int grid) {
    FuzzyResult22 r;
    if (rules.empty() || inputs.empty() || !(outLo < outHi) || grid < 2) return r;
    for (double v : inputs) if (!std::isfinite(v)) return r;
    r.firing.assign(rules.size(), 0.0);
    double sugenoNum = 0, sugenoDen = 0;
    for (std::size_t i = 0; i < rules.size(); ++i) {
        const FuzzyRule22& rule = rules[i];
        if (rule.centres.size() != inputs.size() ||
            rule.widths.size() != inputs.size() ||
            !(rule.consequentWidth > 0) || !(rule.weight > 0))
            return FuzzyResult22{};
        double fire = 1.0;
        for (std::size_t j = 0; j < inputs.size(); ++j) {
            if (!(rule.widths[j] > 0)) return FuzzyResult22{};
            double mu = fuzzyTri22(inputs[j], rule.centres[j] - rule.widths[j],
                                   rule.centres[j],
                                   rule.centres[j] + rule.widths[j]);
            fire = std::min(fire, mu);
        }
        fire *= std::min(rule.weight, 1.0);
        r.firing[i] = fire;
        sugenoNum += fire * rule.sugenoValue;
        sugenoDen += fire;
    }
    r.valid = true;
    double nan = std::numeric_limits<double>::quiet_NaN();
    r.sugeno = sugenoDen > 0 ? sugenoNum / sugenoDen : nan;
    double num = 0, den = 0;
    for (int g = 0; g < grid; ++g) {
        double y = outLo + (outHi - outLo) * double(g) / double(grid - 1);
        double agg = 0;
        for (std::size_t i = 0; i < rules.size(); ++i) {
            if (r.firing[i] <= 0) continue;
            double mu = fuzzyTri22(y, rules[i].consequentCentre - rules[i].consequentWidth,
                                   rules[i].consequentCentre,
                                   rules[i].consequentCentre + rules[i].consequentWidth);
            agg = std::max(agg, std::min(r.firing[i], mu));
        }
        num += y * agg;
        den += agg;
    }
    r.mamdani = den > 0 ? num / den : nan;
    return r;
}

// ---- Apriori ---------------------------------------------------------------------
namespace {
std::vector<std::set<int>> txnSets(const std::vector<Transaction22>& txns) {
    std::vector<std::set<int>> out;
    for (auto& t : txns) out.emplace_back(t.begin(), t.end());
    return out;
}
int countSupport(const std::vector<std::set<int>>& sets,
                 const std::vector<int>& itemset) {
    int c = 0;
    for (auto& s : sets) {
        bool all = true;
        for (int item : itemset) if (!s.count(item)) { all = false; break; }
        if (all) ++c;
    }
    return c;
}
}  // namespace
std::vector<Itemset22> apriori22(const std::vector<Transaction22>& txns,
                                 double minSupport) {
    std::vector<Itemset22> out;
    if (txns.empty() || !(minSupport > 0) || minSupport > 1) return out;
    auto sets = txnSets(txns);
    int minCount = int(std::ceil(minSupport * double(txns.size()) - 1e-9));
    std::set<int> items;
    for (auto& s : sets) items.insert(s.begin(), s.end());
    std::vector<std::vector<int>> level;
    for (int item : items) level.push_back({item});
    while (!level.empty()) {
        std::vector<std::vector<int>> frequent;
        for (auto& cand : level) {
            int c = countSupport(sets, cand);
            if (c >= minCount) {
                frequent.push_back(cand);
                out.push_back({cand, double(c) / double(txns.size()), c});
            }
        }
        // Join frequent k-itemsets sharing a (k-1)-prefix, prune subsets.
        std::vector<std::vector<int>> next;
        std::set<std::vector<int>> freqSet(frequent.begin(), frequent.end());
        for (std::size_t i = 0; i < frequent.size(); ++i) {
            for (std::size_t j = i + 1; j < frequent.size(); ++j) {
                const auto& a = frequent[i];
                const auto& b = frequent[j];
                if (a.size() != b.size()) continue;
                bool share = true;
                for (std::size_t t = 0; t + 1 < a.size(); ++t)
                    if (a[t] != b[t]) share = false;
                if (!share || a.back() == b.back()) continue;
                std::vector<int> cand = a;
                cand.push_back(b.back());
                std::sort(cand.begin(), cand.end());
                bool pruned = false;
                for (std::size_t t = 0; t < cand.size() && !pruned; ++t) {
                    std::vector<int> sub = cand;
                    sub.erase(sub.begin() + int(t));
                    if (!freqSet.count(sub)) pruned = true;
                }
                if (!pruned &&
                    std::find(next.begin(), next.end(), cand) == next.end())
                    next.push_back(cand);
            }
        }
        level = std::move(next);
    }
    std::sort(out.begin(), out.end(), [](const Itemset22& a, const Itemset22& b) {
        if (a.items.size() != b.items.size()) return a.items.size() < b.items.size();
        return a.items < b.items;
    });
    return out;
}
std::vector<AssocRule22> associationRules22(
    const std::vector<Transaction22>& txns, double minSupport,
    double minConfidence) {
    std::vector<AssocRule22> out;
    if (txns.empty()) return out;
    auto frequent = apriori22(txns, minSupport);
    std::map<std::vector<int>, double> supportOf;
    for (auto& f : frequent) supportOf[f.items] = f.support;
    for (auto& f : frequent) {
        if (f.items.size() < 2) continue;
        int m = int(f.items.size());
        for (int mask = 1; mask < (1 << m) - 1; ++mask) {
            std::vector<int> ante, cons;
            for (int i = 0; i < m; ++i)
                (mask & (1 << i) ? ante : cons).push_back(f.items[i]);
            auto ia = supportOf.find(ante), ic = supportOf.find(cons);
            if (ia == supportOf.end() || ic == supportOf.end()) continue;
            double conf = f.support / ia->second;
            if (conf + 1e-12 < minConfidence) continue;
            out.push_back({ante, cons, f.support, conf,
                           ic->second > 0 ? conf / ic->second : 0.0});
        }
    }
    std::sort(out.begin(), out.end(), [](const AssocRule22& a, const AssocRule22& b) {
        if (a.confidence != b.confidence) return a.confidence > b.confidence;
        if (a.lift != b.lift) return a.lift > b.lift;
        return a.support > b.support;
    });
    return out;
}

// ---- Isolation forest ---------------------------------------------------------------
double isolationC22(int n) {
    if (n <= 1) return 0.0;
    if (n == 2) return 1.0;
    double h = std::log(double(n - 1)) + 0.5772156649015329;  // H(n-1) approx
    return 2 * h - 2.0 * double(n - 1) / double(n);
}
namespace {
struct IsoNode {
    int feature = -1;
    double split = 0.0;
    int left = -1, right = -1;
    int size = 0;  // leaf sample count
};
int buildIso(std::vector<IsoNode>& nodes, const Matrix22& x,
             std::vector<int> idx, int depth, int maxDepth,
             std::mt19937_64& rng) {
    int nodeIdx = int(nodes.size());
    nodes.push_back({});
    nodes[nodeIdx].size = int(idx.size());
    if (idx.size() <= 1 || depth >= maxDepth) return nodeIdx;
    std::size_t dim = x[0].size();
    // Pick a feature with non-zero range (try a few).
    int feature = -1;
    double lo = 0, hi = 0;
    for (int attempt = 0; attempt < int(dim) * 2; ++attempt) {
        int f = int(rng() % dim);
        lo = hi = x[idx[0]][f];
        for (int i : idx) { lo = std::min(lo, x[i][f]); hi = std::max(hi, x[i][f]); }
        if (hi > lo) { feature = f; break; }
    }
    if (feature < 0) return nodeIdx;
    std::uniform_real_distribution<double> u(lo, hi);
    double split = u(rng);
    std::vector<int> left, right;
    for (int i : idx) (x[i][feature] < split ? left : right).push_back(i);
    if (left.empty() || right.empty()) return nodeIdx;
    nodes[nodeIdx].feature = feature;
    nodes[nodeIdx].split = split;
    int l = buildIso(nodes, x, left, depth + 1, maxDepth, rng);
    int r = buildIso(nodes, x, right, depth + 1, maxDepth, rng);
    nodes[nodeIdx].left = l;
    nodes[nodeIdx].right = r;
    return nodeIdx;
}
double isoPath(const std::vector<IsoNode>& nodes, int nodeIdx, const Vec22& x) {
    const IsoNode& node = nodes[nodeIdx];
    if (node.feature < 0) return isolationC22(node.size);
    int child = x[node.feature] < node.split ? node.left : node.right;
    return 1.0 + isoPath(nodes, child, x);
}
}  // namespace
Isolation22 isolationForest22(const Matrix22& x, int trees, int subsample,
                              std::uint64_t seed) {
    Isolation22 r;
    if (!validMatrix(x) || trees < 1) return r;
    int n = int(x.size());
    int psi = std::min(std::max(subsample, 2), n);
    int maxDepth = int(std::ceil(std::log2(double(std::max(psi, 2)))));
    std::mt19937_64 rng(seed);
    r.avgPath.assign(n, 0.0);
    std::vector<int> all(n);
    for (int i = 0; i < n; ++i) all[i] = i;
    for (int t = 0; t < trees; ++t) {
        std::shuffle(all.begin(), all.end(), rng);
        std::vector<int> sample(all.begin(), all.begin() + psi);
        std::vector<IsoNode> nodes;
        int root = buildIso(nodes, x, sample, 0, maxDepth, rng);
        for (int i = 0; i < n; ++i) r.avgPath[i] += isoPath(nodes, root, x[i]);
    }
    double c = isolationC22(psi);
    r.scores.assign(n, 0.5);
    for (int i = 0; i < n; ++i) {
        r.avgPath[i] /= trees;
        if (c > 0) r.scores[i] = std::pow(2.0, -r.avgPath[i] / c);
    }
    r.valid = true;
    return r;
}

// ---- LOF ------------------------------------------------------------------------------
Lof22 localOutlierFactor22(const Matrix22& x, int k) {
    Lof22 r;
    if (!validMatrix(x)) return r;
    int n = int(x.size());
    if (n < 3) return r;
    k = std::min(std::max(k, 1), n - 1);
    Matrix22 dist(n, Vec22(n, 0.0));
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j)
            dist[i][j] = dist[j][i] = euclid(x[i], x[j]);
    std::vector<std::vector<int>> neighbours(n);
    Vec22 kDist(n, 0.0);
    for (int i = 0; i < n; ++i) {
        std::vector<int> order;
        for (int j = 0; j < n; ++j) if (j != i) order.push_back(j);
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return dist[i][a] < dist[i][b]; });
        kDist[i] = dist[i][order[k - 1]];
        for (int j : order)
            if (dist[i][j] <= kDist[i] + 1e-12) neighbours[i].push_back(j);
    }
    Vec22 lrd(n, 0.0);
    for (int i = 0; i < n; ++i) {
        double sum = 0;
        for (int j : neighbours[i])
            sum += std::max(kDist[j], dist[i][j]);  // reachability distance
        double mean = neighbours[i].empty() ? 0.0 : sum / double(neighbours[i].size());
        lrd[i] = mean > 0 ? 1.0 / mean : 0.0;
    }
    r.scores.assign(n, 1.0);
    for (int i = 0; i < n; ++i) {
        if (lrd[i] <= 0 || neighbours[i].empty()) { r.scores[i] = 1.0; continue; }
        double sum = 0;
        for (int j : neighbours[i]) sum += lrd[j] / lrd[i];
        r.scores[i] = sum / double(neighbours[i].size());
    }
    r.valid = true;
    return r;
}

std::string ruleJson22(const FuzzyResult22& f, const Isolation22& iso) {
    std::ostringstream os;
    double maxScore = 0;
    for (double s : iso.scores) maxScore = std::max(maxScore, s);
    os << "{\"fuzzyValid\":" << (f.valid ? "true" : "false")
       << ",\"mamdani\":" << (std::isfinite(f.mamdani) ? std::to_string(f.mamdani) : "null")
       << ",\"sugeno\":" << (std::isfinite(f.sugeno) ? std::to_string(f.sugeno) : "null")
       << ",\"isolationValid\":" << (iso.valid ? "true" : "false")
       << ",\"maxIsolationScore\":" << maxScore << "}";
    return os.str();
}
std::string ruleExplain22() {
    return "Rule/anomaly preview: fuzzy Mamdani/Sugeno inference with "
           "hand-set triangular sets, Apriori association rules over "
           "caller transactions, isolation-forest and LOF anomaly scores. "
           "Scores are relative to the analysed sample only and rules "
           "describe co-occurrence, not causation.";
}

}  // namespace lumen::audio22
