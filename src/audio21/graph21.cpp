// LUMEN audio21 probabilistic graphical models. See graph21.hpp.
#include "lumen/audio21/graph21.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <set>

namespace lumen::audio21 {
namespace {

double nan21() { return std::numeric_limits<double>::quiet_NaN(); }
std::string num(double v) {
    char buf[64];
    if (!std::isfinite(v)) return "null";
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
struct Rng {
    std::uint64_t s;
    explicit Rng(std::uint64_t seed) : s(seed ? seed : 0x9e3779b97f4a7c15ULL) {}
    std::uint64_t next() {
        s += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uni() { return double(next() >> 11) / 9007199254740992.0; }
};

std::size_t tableSize(const std::vector<int>& cards) {
    std::size_t s = 1;
    for (int c : cards) s *= std::size_t(c);
    return s;
}
// Decode flat index into per-variable values (last variable fastest).
std::vector<int> decodeIdx(std::size_t idx, const std::vector<int>& cards) {
    std::vector<int> vals(cards.size(), 0);
    for (int i = int(cards.size()) - 1; i >= 0; --i) {
        vals[i] = int(idx % std::size_t(cards[i]));
        idx /= std::size_t(cards[i]);
    }
    return vals;
}
bool factorOk(const Factor21& f) {
    if (!f.valid || f.vars.size() != f.cards.size()) return false;
    std::set<int> seen;
    for (std::size_t i = 0; i < f.vars.size(); ++i) {
        if (f.vars[i] < 0 || f.cards[i] <= 0 || !seen.insert(f.vars[i]).second)
            return false;
    }
    if (f.table.size() != tableSize(f.cards)) return false;
    for (double v : f.table)
        if (!(v >= 0.0) || !std::isfinite(v)) return false;
    return true;
}
int varPos(const Factor21& f, int var) {
    for (std::size_t i = 0; i < f.vars.size(); ++i)
        if (f.vars[i] == var) return int(i);
    return -1;
}
double logSumExp(const std::vector<double>& v) {
    double mx = *std::max_element(v.begin(), v.end());
    if (!std::isfinite(mx)) return mx;
    double s = 0.0;
    for (double x : v) s += std::exp(x - mx);
    return mx + std::log(s);
}
bool modelOk(const GraphicalModel21& m) {
    if (!m.valid || m.cards.empty()) return false;
    for (int c : m.cards)
        if (c <= 0) return false;
    for (const auto& f : m.factors) {
        if (!factorOk(f)) return false;
        for (std::size_t i = 0; i < f.vars.size(); ++i)
            if (f.vars[i] >= int(m.cards.size()) ||
                f.cards[i] != m.cards[f.vars[i]])
                return false;
    }
    return true;
}
bool mrfOk(const PairwiseMrf21& m) {
    if (!m.valid || m.cards.empty() || m.logUnary.size() != m.cards.size())
        return false;
    for (std::size_t i = 0; i < m.cards.size(); ++i) {
        if (m.cards[i] <= 0 || int(m.logUnary[i].size()) != m.cards[i])
            return false;
        for (double v : m.logUnary[i])
            if (!std::isfinite(v)) return false;
    }
    for (const auto& e : m.edges) {
        if (e.i < 0 || e.j < 0 || e.i >= int(m.cards.size()) ||
            e.j >= int(m.cards.size()) || e.i == e.j ||
            int(e.logTable.size()) != m.cards[e.i] * m.cards[e.j])
            return false;
        for (double v : e.logTable)
            if (!std::isfinite(v)) return false;
    }
    return true;
}

}  // namespace

Factor21 makeFactor21(std::vector<int> vars, std::vector<int> cards,
                      std::vector<double> table) {
    Factor21 f;
    f.vars = std::move(vars);
    f.cards = std::move(cards);
    f.table = std::move(table);
    f.valid = true;
    if (!factorOk(f)) return Factor21{};
    return f;
}

double factorValue21(const Factor21& f, const std::vector<int>& assignment) {
    if (!factorOk(f)) return nan21();
    std::size_t idx = 0;
    for (std::size_t i = 0; i < f.vars.size(); ++i) {
        int var = f.vars[i];
        if (var >= int(assignment.size()) || assignment[var] < 0 ||
            assignment[var] >= f.cards[i])
            return nan21();
        idx = idx * std::size_t(f.cards[i]) + std::size_t(assignment[var]);
    }
    return f.table[idx];
}

Factor21 multiplyFactors21(const Factor21& a, const Factor21& b) {
    if (!factorOk(a) || !factorOk(b)) return {};
    Factor21 r;
    r.vars = a.vars;
    r.cards = a.cards;
    for (std::size_t i = 0; i < b.vars.size(); ++i) {
        int p = varPos(a, b.vars[i]);
        if (p >= 0) {
            if (a.cards[p] != b.cards[i]) return {};
        } else {
            r.vars.push_back(b.vars[i]);
            r.cards.push_back(b.cards[i]);
        }
    }
    r.table.assign(tableSize(r.cards), 0.0);
    r.valid = true;
    std::vector<int> assignment;
    int maxVar = r.vars.empty() ? -1 : *std::max_element(r.vars.begin(), r.vars.end());
    assignment.assign(maxVar + 1, 0);
    for (std::size_t idx = 0; idx < r.table.size(); ++idx) {
        auto vals = decodeIdx(idx, r.cards);
        for (std::size_t i = 0; i < r.vars.size(); ++i)
            assignment[r.vars[i]] = vals[i];
        r.table[idx] = factorValue21(a, assignment) *
                       factorValue21(b, assignment);
    }
    return r;
}

Factor21 marginalizeFactor21(const Factor21& f,
                             const std::vector<int>& keepVars) {
    if (!factorOk(f)) return {};
    Factor21 r;
    for (std::size_t i = 0; i < f.vars.size(); ++i)
        if (std::find(keepVars.begin(), keepVars.end(), f.vars[i]) !=
            keepVars.end()) {
            r.vars.push_back(f.vars[i]);
            r.cards.push_back(f.cards[i]);
        }
    r.table.assign(tableSize(r.cards), 0.0);
    r.valid = true;
    for (std::size_t idx = 0; idx < f.table.size(); ++idx) {
        auto vals = decodeIdx(idx, f.cards);
        std::size_t rIdx = 0;
        for (std::size_t i = 0; i < r.vars.size(); ++i) {
            int p = varPos(f, r.vars[i]);
            rIdx = rIdx * std::size_t(r.cards[i]) + std::size_t(vals[p]);
        }
        r.table[rIdx] += f.table[idx];
    }
    return r;
}

Factor21 reduceFactor21(const Factor21& f,
                        const std::map<int, int>& evidence) {
    if (!factorOk(f)) return {};
    for (auto& [var, val] : evidence) {
        int p = varPos(f, var);
        if (p >= 0 && (val < 0 || val >= f.cards[p])) return {};
    }
    Factor21 r;
    for (std::size_t i = 0; i < f.vars.size(); ++i)
        if (!evidence.count(f.vars[i])) {
            r.vars.push_back(f.vars[i]);
            r.cards.push_back(f.cards[i]);
        }
    r.table.assign(tableSize(r.cards), 0.0);
    r.valid = true;
    for (std::size_t idx = 0; idx < f.table.size(); ++idx) {
        auto vals = decodeIdx(idx, f.cards);
        bool match = true;
        for (std::size_t i = 0; i < f.vars.size(); ++i) {
            auto it = evidence.find(f.vars[i]);
            if (it != evidence.end() && it->second != vals[i]) match = false;
        }
        if (!match) continue;
        std::size_t rIdx = 0;
        for (std::size_t i = 0; i < r.vars.size(); ++i) {
            int p = varPos(f, r.vars[i]);
            rIdx = rIdx * std::size_t(r.cards[i]) + std::size_t(vals[p]);
        }
        r.table[rIdx] = f.table[idx];
    }
    return r;
}

double factorSum21(const Factor21& f) {
    if (!factorOk(f)) return nan21();
    return std::accumulate(f.table.begin(), f.table.end(), 0.0);
}

Factor21 normalizeFactor21(const Factor21& f) {
    double s = factorSum21(f);
    if (!(s > 0.0)) return {};
    Factor21 r = f;
    for (double& v : r.table) v /= s;
    return r;
}

GraphicalModel21 makeBayesianNetwork21(
    std::vector<int> cards, std::vector<std::vector<int>> parents,
    std::vector<std::vector<double>> cpts) {
    GraphicalModel21 m;
    const int n = int(cards.size());
    if (n == 0 || int(parents.size()) != n || int(cpts.size()) != n) return m;
    for (int c : cards)
        if (c <= 0) return m;
    m.cards = cards;
    for (int i = 0; i < n; ++i) {
        std::vector<int> vars = parents[i];
        vars.push_back(i);
        std::vector<int> fc;
        for (int v : vars) {
            if (v < 0 || v >= n) return GraphicalModel21{};
            fc.push_back(cards[v]);
        }
        if (cpts[i].size() != tableSize(fc)) return GraphicalModel21{};
        std::vector<double> table = cpts[i];
        // Renormalise each parent-configuration row defensively.
        int childCard = cards[i];
        for (std::size_t base = 0; base < table.size(); base += childCard) {
            double s = 0.0;
            for (int k = 0; k < childCard; ++k) {
                if (!(table[base + k] >= 0.0) ||
                    !std::isfinite(table[base + k]))
                    return GraphicalModel21{};
                s += table[base + k];
            }
            if (!(s > 0.0)) return GraphicalModel21{};
            for (int k = 0; k < childCard; ++k) table[base + k] /= s;
        }
        auto f = makeFactor21(vars, fc, table);
        if (!f.valid) return GraphicalModel21{};
        m.factors.push_back(f);
    }
    m.valid = true;
    return m;
}

Inference21 infer21(const GraphicalModel21& model,
                    const std::vector<int>& queryVars,
                    const std::map<int, int>& evidence) {
    Inference21 r;
    if (!modelOk(model)) return r;
    const int n = int(model.cards.size());
    std::set<int> querySet;
    for (int q : queryVars) {
        if (q < 0 || q >= n || evidence.count(q) ||
            !querySet.insert(q).second)
            return r;
    }
    for (auto& [var, val] : evidence)
        if (var < 0 || var >= n || val < 0 || val >= model.cards[var])
            return r;
    std::vector<Factor21> factors;
    for (const auto& f : model.factors) {
        auto red = reduceFactor21(f, evidence);
        if (!red.valid) return r;
        factors.push_back(red);
    }
    // Eliminate non-query variables, smallest resulting factor first.
    while (true) {
        std::set<int> present;
        for (const auto& f : factors)
            for (int v : f.vars)
                if (!querySet.count(v)) present.insert(v);
        if (present.empty()) break;
        int bestVar = -1;
        std::size_t bestSize = std::numeric_limits<std::size_t>::max();
        for (int var : present) {
            std::set<int> scope;
            for (const auto& f : factors)
                if (varPos(f, var) >= 0)
                    for (int v : f.vars) scope.insert(v);
            std::size_t size = 1;
            for (int v : scope)
                if (v != var) size *= std::size_t(model.cards[v]);
            if (size < bestSize) { bestSize = size; bestVar = var; }
        }
        Factor21 product;
        bool first = true;
        std::vector<Factor21> rest;
        for (const auto& f : factors) {
            if (varPos(f, bestVar) >= 0) {
                product = first ? f : multiplyFactors21(product, f);
                first = false;
                if (!product.valid) return r;
            } else {
                rest.push_back(f);
            }
        }
        std::vector<int> keep;
        for (int v : product.vars)
            if (v != bestVar) keep.push_back(v);
        auto summed = marginalizeFactor21(product, keep);
        if (!summed.valid) return r;
        rest.push_back(summed);
        factors = std::move(rest);
    }
    Factor21 joint;
    bool first = true;
    for (const auto& f : factors) {
        joint = first ? f : multiplyFactors21(joint, f);
        first = false;
        if (!joint.valid) return r;
    }
    if (first) {  // no factors at all: uniform over query
        joint.vars = queryVars;
        for (int q : queryVars) joint.cards.push_back(model.cards[q]);
        joint.table.assign(tableSize(joint.cards), 1.0);
        joint.valid = true;
    }
    double sum = factorSum21(joint);
    if (!(sum > 0.0)) return r;
    r.logPartition = std::log(sum);
    // Reorder scope to the requested query order.
    Factor21 ordered;
    ordered.vars = queryVars;
    for (int q : queryVars) ordered.cards.push_back(model.cards[q]);
    ordered.table.assign(tableSize(ordered.cards), 0.0);
    ordered.valid = true;
    std::vector<int> assignment(n, 0);
    for (std::size_t idx = 0; idx < ordered.table.size(); ++idx) {
        auto vals = decodeIdx(idx, ordered.cards);
        for (std::size_t i = 0; i < queryVars.size(); ++i)
            assignment[queryVars[i]] = vals[i];
        ordered.table[idx] = factorValue21(joint, assignment) / sum;
    }
    r.marginal = ordered;
    r.valid = true;
    return r;
}

MapResult21 mapInference21(const GraphicalModel21& model,
                           const std::map<int, int>& evidence) {
    MapResult21 r;
    if (!modelOk(model)) return r;
    const int n = int(model.cards.size());
    for (auto& [var, val] : evidence)
        if (var < 0 || var >= n || val < 0 || val >= model.cards[var])
            return r;
    std::size_t total = tableSize(model.cards);
    if (total > (std::size_t(1) << 20)) return r;  // honest cap
    double best = -std::numeric_limits<double>::infinity();
    std::vector<int> bestAssign;
    for (std::size_t idx = 0; idx < total; ++idx) {
        auto assign = decodeIdx(idx, model.cards);
        bool ok = true;
        for (auto& [var, val] : evidence)
            if (assign[var] != val) ok = false;
        if (!ok) continue;
        double logJoint = 0.0;
        for (const auto& f : model.factors) {
            double v = factorValue21(f, assign);
            if (!(v > 0.0)) { logJoint = -std::numeric_limits<double>::infinity(); break; }
            logJoint += std::log(v);
        }
        if (logJoint > best) { best = logJoint; bestAssign = assign; }
    }
    if (bestAssign.empty() || !std::isfinite(best)) return r;
    r.assignment = bestAssign;
    r.logJoint = best;
    r.valid = true;
    return r;
}

std::string inferenceJson21(const Inference21& r) {
    std::string vars = "[";
    for (std::size_t i = 0; i < r.marginal.vars.size(); ++i) {
        if (i) vars += ",";
        vars += std::to_string(r.marginal.vars[i]);
    }
    vars += "]";
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"queryVars\":" + vars +
           ",\"logPartition\":" + num(r.logPartition) + "}";
}
std::string inferenceExplain21(const Inference21& r) {
    if (!r.valid) return "Graphical-model inference: invalid.";
    return "Exact marginal by variable elimination (log partition " +
           num(r.logPartition) +
           "); exactness holds for the stated discrete model, whose CPTs "
           "are caller/heuristic estimates, not measured truth.";
}

// ---- MRF -----------------------------------------------------------------------
PairwiseMrf21 makeIsing21(int rows, int cols, double coupling, double field) {
    PairwiseMrf21 m;
    if (rows <= 0 || cols <= 0 || !std::isfinite(coupling) ||
        !std::isfinite(field))
        return m;
    int n = rows * cols;
    m.cards.assign(n, 2);
    m.logUnary.assign(n, {0.0, field});
    auto addEdge = [&](int i, int j) {
        MrfEdge21 e;
        e.i = i; e.j = j;
        e.logTable = {coupling, -coupling, -coupling, coupling};
        m.edges.push_back(e);
    };
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            int id = r * cols + c;
            if (c + 1 < cols) addEdge(id, id + 1);
            if (r + 1 < rows) addEdge(id, id + cols);
        }
    m.valid = true;
    return m;
}

BpResult21 beliefPropagation21(const PairwiseMrf21& mrf, int maxIter,
                               double damping, double tol) {
    BpResult21 r;
    if (!mrfOk(mrf) || maxIter <= 0 || damping < 0.0 || damping >= 1.0 ||
        !(tol > 0.0))
        return r;
    const int n = int(mrf.cards.size());
    const int eCount = int(mrf.edges.size());
    // msg[2*e] : i -> j (over cards[j]); msg[2*e+1] : j -> i.
    std::vector<std::vector<double>> msg(2 * eCount);
    for (int e = 0; e < eCount; ++e) {
        msg[2 * e].assign(mrf.cards[mrf.edges[e].j], 0.0);
        msg[2 * e + 1].assign(mrf.cards[mrf.edges[e].i], 0.0);
    }
    auto normalizeLog = [](std::vector<double>& v) {
        double lse = logSumExp(v);
        for (double& x : v) x -= lse;
    };
    for (int iter = 1; iter <= maxIter; ++iter) {
        std::vector<std::vector<double>> next = msg;
        double maxChange = 0.0;
        for (int e = 0; e < eCount; ++e) {
            const auto& edge = mrf.edges[e];
            for (int dir = 0; dir < 2; ++dir) {
                int from = dir == 0 ? edge.i : edge.j;
                int to = dir == 0 ? edge.j : edge.i;
                // Cavity belief at `from`: unary + all incoming except from `to`.
                std::vector<double> cavity = mrf.logUnary[from];
                for (int e2 = 0; e2 < eCount; ++e2) {
                    if (e2 == e) continue;
                    if (mrf.edges[e2].j == from)
                        for (int v = 0; v < mrf.cards[from]; ++v)
                            cavity[v] += msg[2 * e2][v];
                    if (mrf.edges[e2].i == from)
                        for (int v = 0; v < mrf.cards[from]; ++v)
                            cavity[v] += msg[2 * e2 + 1][v];
                }
                std::vector<double> computed(mrf.cards[to],
                                             -std::numeric_limits<double>::infinity());
                for (int tv = 0; tv < mrf.cards[to]; ++tv) {
                    std::vector<double> terms;
                    for (int fv = 0; fv < mrf.cards[from]; ++fv) {
                        double pair = dir == 0
                            ? edge.logTable[fv * mrf.cards[edge.j] + tv]
                            : edge.logTable[tv * mrf.cards[edge.j] + fv];
                        terms.push_back(cavity[fv] + pair);
                    }
                    computed[tv] = logSumExp(terms);
                }
                normalizeLog(computed);
                auto& slot = next[2 * e + dir];
                for (std::size_t v = 0; v < slot.size(); ++v) {
                    double damped = damping * msg[2 * e + dir][v] +
                                    (1.0 - damping) * computed[v];
                    maxChange = std::max(
                        maxChange, std::abs(damped - msg[2 * e + dir][v]));
                    slot[v] = damped;
                }
                normalizeLog(slot);
            }
        }
        msg = std::move(next);
        r.iterations = iter;
        r.maxChange = maxChange;
        if (maxChange < tol) { r.converged = true; break; }
    }
    r.beliefs.resize(n);
    for (int i = 0; i < n; ++i) {
        std::vector<double> logB = mrf.logUnary[i];
        for (int e = 0; e < eCount; ++e) {
            if (mrf.edges[e].j == i)
                for (int v = 0; v < mrf.cards[i]; ++v) logB[v] += msg[2 * e][v];
            if (mrf.edges[e].i == i)
                for (int v = 0; v < mrf.cards[i]; ++v) logB[v] += msg[2 * e + 1][v];
        }
        double lse = logSumExp(logB);
        r.beliefs[i].resize(mrf.cards[i]);
        for (int v = 0; v < mrf.cards[i]; ++v)
            r.beliefs[i][v] = std::exp(logB[v] - lse);
    }
    r.valid = true;
    return r;
}

GibbsResult21 gibbsSample21(const PairwiseMrf21& mrf, int sweeps, int burnIn,
                            std::uint64_t seed) {
    GibbsResult21 r;
    if (!mrfOk(mrf) || sweeps <= 0 || burnIn < 0) return r;
    const int n = int(mrf.cards.size());
    std::vector<int> assign(n, 0);
    std::vector<std::vector<double>> counts(n);
    for (int i = 0; i < n; ++i) counts[i].assign(mrf.cards[i], 0.0);
    Rng rng(seed);
    for (int sweep = 0; sweep < burnIn + sweeps; ++sweep) {
        for (int i = 0; i < n; ++i) {
            std::vector<double> logP = mrf.logUnary[i];
            for (const auto& e : mrf.edges) {
                if (e.i == i)
                    for (int v = 0; v < mrf.cards[i]; ++v)
                        logP[v] += e.logTable[v * mrf.cards[e.j] + assign[e.j]];
                if (e.j == i)
                    for (int v = 0; v < mrf.cards[i]; ++v)
                        logP[v] += e.logTable[assign[e.i] * mrf.cards[e.j] + v];
            }
            double lse = logSumExp(logP);
            double u = rng.uni(), acc = 0.0;
            int chosen = mrf.cards[i] - 1;
            for (int v = 0; v < mrf.cards[i]; ++v) {
                acc += std::exp(logP[v] - lse);
                if (u <= acc) { chosen = v; break; }
            }
            assign[i] = chosen;
        }
        if (sweep >= burnIn)
            for (int i = 0; i < n; ++i) counts[i][assign[i]] += 1.0;
    }
    r.marginals.resize(n);
    for (int i = 0; i < n; ++i) {
        r.marginals[i].resize(mrf.cards[i]);
        for (int v = 0; v < mrf.cards[i]; ++v)
            r.marginals[i][v] = counts[i][v] / sweeps;
    }
    r.lastAssignment = assign;
    r.sweeps = sweeps;
    r.valid = true;
    return r;
}

std::string bpJson21(const BpResult21& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"iterations\":" + std::to_string(r.iterations) +
           ",\"converged\":" + (r.converged ? "true" : "false") +
           ",\"maxChange\":" + num(r.maxChange) + "}";
}
std::string bpExplain21(const BpResult21& r) {
    if (!r.valid) return "Belief propagation: invalid.";
    return "Loopy BP beliefs after " + std::to_string(r.iterations) +
           " iterations (" + (r.converged ? "converged" : "not converged") +
           "); exact on trees, approximate on loopy graphs.";
}

// ---- Chow-Liu ------------------------------------------------------------------
ChowLiu21 chowLiu21(const std::vector<std::vector<int>>& data,
                    const std::vector<int>& cards) {
    ChowLiu21 r;
    const int n = int(cards.size());
    if (n == 0 || data.empty()) return r;
    for (int c : cards)
        if (c <= 0) return r;
    for (const auto& row : data) {
        if (int(row.size()) != n) return r;
        for (int j = 0; j < n; ++j)
            if (row[j] < 0 || row[j] >= cards[j]) return r;
    }
    const double total = double(data.size());
    r.mutualInfo.assign(n, Vec21(n, 0.0));
    for (int i = 0; i < n; ++i) {
        for (int j = i + 1; j < n; ++j) {
            std::vector<double> pi(cards[i], 0.0), pj(cards[j], 0.0);
            Matrix21 pij(cards[i], Vec21(cards[j], 0.0));
            for (const auto& row : data) {
                pi[row[i]]++; pj[row[j]]++; pij[row[i]][row[j]]++;
            }
            double mi = 0.0;
            for (int a = 0; a < cards[i]; ++a)
                for (int b = 0; b < cards[j]; ++b)
                    if (pij[a][b] > 0.0) {
                        double p = pij[a][b] / total;
                        mi += p * std::log(p / ((pi[a] / total) *
                                                (pj[b] / total)));
                    }
            r.mutualInfo[i][j] = r.mutualInfo[j][i] = std::max(mi, 0.0);
        }
    }
    // Prim maximum spanning tree.
    std::vector<bool> inTree(n, false);
    inTree[0] = true;
    for (int added = 1; added < n; ++added) {
        double best = -1.0;
        int bestI = -1, bestJ = -1;
        for (int i = 0; i < n; ++i)
            if (inTree[i])
                for (int j = 0; j < n; ++j)
                    if (!inTree[j] && r.mutualInfo[i][j] > best) {
                        best = r.mutualInfo[i][j];
                        bestI = i; bestJ = j;
                    }
        if (bestJ < 0) return ChowLiu21{};
        inTree[bestJ] = true;
        r.edges.push_back({bestI, bestJ});
        r.totalMutualInfo += best;
    }
    r.valid = true;
    return r;
}

std::string chowLiuJson21(const ChowLiu21& r) {
    return "{\"valid\":" + std::string(r.valid ? "true" : "false") +
           ",\"edges\":" + std::to_string(r.edges.size()) +
           ",\"totalMutualInfo\":" + num(r.totalMutualInfo) + "}";
}
std::string chowLiuExplain21(const ChowLiu21& r) {
    if (!r.valid) return "Chow-Liu: invalid.";
    return "Chow-Liu tree with " + std::to_string(r.edges.size()) +
           " edges; empirical mutual information without smoothing "
           "overfits small samples — structure is a preview hypothesis.";
}

}  // namespace lumen::audio21
