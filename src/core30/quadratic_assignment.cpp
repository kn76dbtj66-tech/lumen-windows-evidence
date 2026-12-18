// LUMEN core30 — exact quadratic assignment (see header).
#include "lumen/core30/quadratic_assignment.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core30 {
namespace {
constexpr const char* kMod = "core30.quadratic_assignment";
constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;

// Minimum-cost perfect matching in a square cost matrix
// (Hungarian algorithm, O(k^3)); costs are non-negative.
std::int64_t lapOptimum(
    const std::vector<std::vector<std::int64_t>>& a) {
    const int k = static_cast<int>(a.size());
    if (k == 0) return 0;
    std::vector<std::int64_t> u(k + 1, 0), v(k + 1, 0);
    std::vector<int> p(k + 1, 0), way(k + 1, 0);
    for (int i = 1; i <= k; ++i) {
        p[0] = i;
        int j0 = 0;
        std::vector<std::int64_t> minv(k + 1, kInf);
        std::vector<char> used(k + 1, 0);
        do {
            used[j0] = 1;
            const int i0 = p[j0];
            std::int64_t delta = kInf;
            int j1 = -1;
            for (int j = 1; j <= k; ++j) {
                if (used[j]) continue;
                const std::int64_t cur =
                    a[i0 - 1][j - 1] - u[i0] - v[j];
                if (cur < minv[j]) {
                    minv[j] = cur;
                    way[j] = j0;
                }
                if (minv[j] < delta) {
                    delta = minv[j];
                    j1 = j;
                }
            }
            for (int j = 0; j <= k; ++j) {
                if (used[j]) {
                    u[p[j]] += delta;
                    v[j] -= delta;
                } else {
                    minv[j] -= delta;
                }
            }
            j0 = j1;
        } while (p[j0] != 0);
        do {
            const int j1 = way[j0];
            p[j0] = p[j1];
            j0 = j1;
        } while (j0 != 0);
    }
    return -v[0];
}

struct Solver {
    int n = 0;
    std::vector<std::vector<std::int64_t>> flow, dist;
    std::uint64_t* nodes = nullptr;  // shared across completions
    std::int64_t best = kInf;

    std::int64_t totalCost(const std::vector<int>& p) const {
        std::int64_t total = 0;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                if (i != j) total += flow[i][j] * dist[p[i]][p[j]];
        return total;
    }
    // Gilmore-Lawler bound for a partial assignment p (-1 =
    // unassigned): exact assigned-pair cost plus a linear
    // assignment relaxation over the rest. For unassigned
    // facility u at free location l, c(u,l) counts both
    // directions against assigned facilities exactly, plus
    // outgoing flow to unassigned facilities bounded below by
    // pairing largest flows with smallest distances; incoming
    // flow from unassigned facilities is counted in their own
    // rows, so nothing is double-counted.
    std::int64_t lowerBound(const std::vector<int>& p) const {
        std::int64_t partial = 0;
        std::vector<int> unassigned, freeLocs;
        std::vector<char> locUsed(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i)
            if (p[i] >= 0) locUsed[static_cast<std::size_t>(p[i])] = 1;
        for (int i = 0; i < n; ++i) {
            if (p[i] < 0) unassigned.push_back(i);
            if (!locUsed[static_cast<std::size_t>(i)])
                freeLocs.push_back(i);
            for (int j = 0; j < n; ++j)
                if (i != j && p[i] >= 0 && p[j] >= 0)
                    partial += flow[i][j] * dist[p[i]][p[j]];
        }
        const std::size_t k = unassigned.size();
        if (k == 0) return partial;
        std::vector<std::vector<std::int64_t>> c(
            k, std::vector<std::int64_t>(k, 0));
        for (std::size_t ui = 0; ui < k; ++ui) {
            const int u = unassigned[ui];
            std::vector<std::int64_t> flows;
            for (int j : unassigned)
                if (j != u) flows.push_back(flow[u][j]);
            std::sort(flows.begin(), flows.end(),
                      std::greater<>());
            for (std::size_t li = 0; li < k; ++li) {
                const int l = freeLocs[li];
                std::int64_t cell = 0;
                for (int j = 0; j < n; ++j)
                    if (p[j] >= 0)
                        cell += flow[u][j] * dist[l][p[j]] +
                                flow[j][u] * dist[p[j]][l];
                std::vector<std::int64_t> dists;
                for (int b : freeLocs)
                    if (b != l) dists.push_back(dist[l][b]);
                std::sort(dists.begin(), dists.end());
                for (std::size_t t = 0; t < flows.size(); ++t)
                    cell += flows[t] * dists[t];
                c[ui][li] = cell;
            }
        }
        return partial + lapOptimum(c);
    }
    // Greedy completion + pairwise-swap local search; only an
    // internal incumbent, never the reported answer by itself.
    void incumbent(std::vector<int> p) {
        std::vector<char> locUsed(static_cast<std::size_t>(n), 0);
        std::vector<char> fixed(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i)
            if (p[i] >= 0) {
                locUsed[static_cast<std::size_t>(p[i])] = 1;
                fixed[static_cast<std::size_t>(i)] = 1;
            }
        for (int i = 0; i < n; ++i) {
            if (p[i] >= 0) continue;
            int bestLoc = -1;
            std::int64_t bestInc = kInf;
            for (int l = 0; l < n; ++l) {
                if (locUsed[static_cast<std::size_t>(l)]) continue;
                std::int64_t inc = 0;
                for (int j = 0; j < n; ++j)
                    if (p[j] >= 0)
                        inc += flow[i][j] * dist[l][p[j]] +
                               flow[j][i] * dist[p[j]][l];
                if (inc < bestInc) {
                    bestInc = inc;
                    bestLoc = l;
                }
            }
            p[i] = bestLoc;
            locUsed[static_cast<std::size_t>(bestLoc)] = 1;
        }
        std::int64_t cost = totalCost(p);
        bool improved = true;
        while (improved) {
            improved = false;
            for (int i = 0; i < n && !improved; ++i) {
                if (fixed[static_cast<std::size_t>(i)]) continue;
                for (int j = i + 1; j < n; ++j) {
                    if (fixed[static_cast<std::size_t>(j)]) continue;
                    std::swap(p[i], p[j]);
                    const std::int64_t cand = totalCost(p);
                    if (cand < cost) {
                        cost = cand;
                        improved = true;
                        break;
                    }
                    std::swap(p[i], p[j]);
                }
            }
        }
        best = std::min(best, cost);
    }
    void dfs(std::vector<int>& p, int assigned) {
        if (++*nodes > QuadraticAssignment::kMaxSearchNodes)
            throw std::invalid_argument(
                std::string(kMod) +
                ": search-node cap exceeded; refusing to "
                "approximate");
        if (lowerBound(p) >= best) return;
        if (assigned == n) {
            best = std::min(best, totalCost(p));
            return;
        }
        // Branch on the unassigned facility with the largest
        // total flow to other unassigned facilities.
        int branch = -1;
        std::int64_t branchScore = -1;
        std::vector<char> locUsed(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i)
            if (p[i] >= 0) locUsed[static_cast<std::size_t>(p[i])] = 1;
        for (int i = 0; i < n; ++i) {
            if (p[i] >= 0) continue;
            std::int64_t score = 0;
            for (int j = 0; j < n; ++j)
                if (j != i && p[j] < 0)
                    score += flow[i][j] + flow[j][i];
            if (score > branchScore) {
                branchScore = score;
                branch = i;
            }
        }
        std::vector<std::pair<std::int64_t, int>> options;
        for (int l = 0; l < n; ++l) {
            if (locUsed[static_cast<std::size_t>(l)]) continue;
            std::int64_t inc = 0;
            for (int j = 0; j < n; ++j)
                if (p[j] >= 0)
                    inc += flow[branch][j] * dist[l][p[j]] +
                           flow[j][branch] * dist[p[j]][l];
            options.push_back({inc, l});
        }
        std::sort(options.begin(), options.end());
        for (const auto& [inc, l] : options) {
            (void)inc;
            p[branch] = l;
            dfs(p, assigned + 1);
            p[branch] = -1;
        }
    }
    // Exact optimum over completions of the fixed entries of p.
    std::int64_t optimum(const std::vector<int>& fixedP) {
        best = kInf;
        incumbent(fixedP);
        std::vector<int> p = fixedP;
        int assigned = 0;
        for (int v : p)
            if (v >= 0) ++assigned;
        dfs(p, assigned);
        return best;
    }
};
}  // namespace

[[noreturn]] void QuadraticAssignment::reject(
    const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void QuadraticAssignment::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
void QuadraticAssignment::requireValue(std::int64_t v,
                                       const char* what) const {
    if (v < 0 || v > kMaxValue)
        reject(std::string(what) + " out of bounds");
}
QuadraticFacility& QuadraticAssignment::findFacility(
    const std::string& id) {
    for (auto& f : facilities_)
        if (f.id == id) return f;
    reject("unknown facility '" + id + "'");
}
const QuadraticFacility& QuadraticAssignment::findFacility(
    const std::string& id) const {
    for (const auto& f : facilities_)
        if (f.id == id) return f;
    reject("unknown facility '" + id + "'");
}
QuadraticLocation& QuadraticAssignment::findLocation(
    const std::string& id) {
    for (auto& l : locations_)
        if (l.id == id) return l;
    reject("unknown location '" + id + "'");
}
const QuadraticLocation& QuadraticAssignment::findLocation(
    const std::string& id) const {
    for (const auto& l : locations_)
        if (l.id == id) return l;
    reject("unknown location '" + id + "'");
}
bool QuadraticAssignment::hasFacility(const std::string& id) const {
    return std::any_of(facilities_.begin(), facilities_.end(),
                       [&](const QuadraticFacility& f) {
                           return f.id == id;
                       });
}
bool QuadraticAssignment::hasLocation(const std::string& id) const {
    return std::any_of(locations_.begin(), locations_.end(),
                       [&](const QuadraticLocation& l) {
                           return l.id == id;
                       });
}
void QuadraticAssignment::addFacility(const std::string& id) {
    requireId(id);
    if (hasFacility(id)) reject("duplicate facility '" + id + "'");
    if (facilities_.size() >= kMaxFacilities)
        reject("facility cap exceeded");
    QuadraticFacility f;
    f.id = id;
    facilities_.insert(
        std::lower_bound(facilities_.begin(), facilities_.end(), id,
                         [](const QuadraticFacility& x,
                            const std::string& v) { return x.id < v; }),
        std::move(f));
    ++stats_.facilitiesAdded;
}
void QuadraticAssignment::removeFacility(const std::string& id) {
    (void)findFacility(id);
    flows_.erase(std::remove_if(flows_.begin(), flows_.end(),
                                [&](const QuadraticFlow& f) {
                                    return f.from == id || f.to == id;
                                }),
                 flows_.end());
    facilities_.erase(
        std::remove_if(facilities_.begin(), facilities_.end(),
                       [&](const QuadraticFacility& f) {
                           return f.id == id;
                       }),
        facilities_.end());
    ++stats_.facilitiesRemoved;
}
void QuadraticAssignment::setFacilityBlocked(const std::string& id,
                                             bool blocked) {
    QuadraticFacility& f = findFacility(id);
    if (blocked && !f.pinnedLocation.empty())
        reject("facility '" + id + "' is pinned; unpin first");
    f.blocked = blocked;
}
void QuadraticAssignment::setPinned(const std::string& facilityId,
                                    const std::string& locationId) {
    QuadraticFacility& f = findFacility(facilityId);
    if (!locationId.empty()) {
        const QuadraticLocation& l = findLocation(locationId);
        if (f.blocked)
            reject("facility '" + facilityId + "' is blocked");
        if (l.blocked)
            reject("location '" + locationId + "' is blocked");
        for (const auto& other : facilities_)
            if (other.id != facilityId &&
                other.pinnedLocation == locationId)
                reject("location '" + locationId +
                       "' already pinned by '" + other.id + "'");
    }
    f.pinnedLocation = locationId;
}
void QuadraticAssignment::addLocation(const std::string& id) {
    requireId(id);
    if (hasLocation(id)) reject("duplicate location '" + id + "'");
    if (locations_.size() >= kMaxLocations)
        reject("location cap exceeded");
    QuadraticLocation l;
    l.id = id;
    locations_.insert(
        std::lower_bound(locations_.begin(), locations_.end(), id,
                         [](const QuadraticLocation& x,
                            const std::string& v) { return x.id < v; }),
        std::move(l));
    ++stats_.locationsAdded;
}
void QuadraticAssignment::removeLocation(const std::string& id) {
    (void)findLocation(id);
    distances_.erase(
        std::remove_if(distances_.begin(), distances_.end(),
                       [&](const QuadraticDistance& d) {
                           return d.from == id || d.to == id;
                       }),
        distances_.end());
    for (auto& f : facilities_)
        if (f.pinnedLocation == id) f.pinnedLocation.clear();
    locations_.erase(
        std::remove_if(locations_.begin(), locations_.end(),
                       [&](const QuadraticLocation& l) {
                           return l.id == id;
                       }),
        locations_.end());
    ++stats_.locationsRemoved;
}
void QuadraticAssignment::setLocationBlocked(const std::string& id,
                                             bool blocked) {
    QuadraticLocation& l = findLocation(id);
    if (blocked)
        for (const auto& f : facilities_)
            if (f.pinnedLocation == id)
                reject("location '" + id + "' is pinned by '" +
                       f.id + "'; unpin first");
    l.blocked = blocked;
}
void QuadraticAssignment::setFlow(const std::string& from,
                                  const std::string& to,
                                  std::int64_t value) {
    requireValue(value, "flow");
    if (from == to) reject("self flow on '" + from + "'");
    (void)findFacility(from);
    (void)findFacility(to);
    for (auto& f : flows_)
        if (f.from == from && f.to == to) {
            f.value = value;
            return;
        }
    QuadraticFlow f;
    f.from = from;
    f.to = to;
    f.value = value;
    flows_.insert(std::lower_bound(flows_.begin(), flows_.end(), f,
                                   [](const QuadraticFlow& x,
                                      const QuadraticFlow& y) {
                                       return std::tie(x.from, x.to) <
                                              std::tie(y.from, y.to);
                                   }),
                  std::move(f));
}
void QuadraticAssignment::removeFlow(const std::string& from,
                                     const std::string& to) {
    const std::size_t before = flows_.size();
    flows_.erase(std::remove_if(flows_.begin(), flows_.end(),
                                [&](const QuadraticFlow& f) {
                                    return f.from == from && f.to == to;
                                }),
                 flows_.end());
    if (flows_.size() == before)
        reject("unknown flow '" + from + "'->'" + to + "'");
}
std::int64_t QuadraticAssignment::flow(const std::string& from,
                                       const std::string& to) const {
    (void)findFacility(from);
    (void)findFacility(to);
    for (const auto& f : flows_)
        if (f.from == from && f.to == to) return f.value;
    return 0;
}
void QuadraticAssignment::setDistance(const std::string& from,
                                      const std::string& to,
                                      std::int64_t value) {
    requireValue(value, "distance");
    if (from == to) reject("self distance on '" + from + "'");
    (void)findLocation(from);
    (void)findLocation(to);
    for (auto& d : distances_)
        if (d.from == from && d.to == to) {
            d.value = value;
            return;
        }
    QuadraticDistance d;
    d.from = from;
    d.to = to;
    d.value = value;
    distances_.insert(
        std::lower_bound(distances_.begin(), distances_.end(), d,
                         [](const QuadraticDistance& x,
                            const QuadraticDistance& y) {
                             return std::tie(x.from, x.to) <
                                    std::tie(y.from, y.to);
                         }),
        std::move(d));
}
void QuadraticAssignment::removeDistance(const std::string& from,
                                         const std::string& to) {
    const std::size_t before = distances_.size();
    distances_.erase(
        std::remove_if(distances_.begin(), distances_.end(),
                       [&](const QuadraticDistance& d) {
                           return d.from == from && d.to == to;
                       }),
        distances_.end());
    if (distances_.size() == before)
        reject("unknown distance '" + from + "'->'" + to + "'");
}
std::int64_t QuadraticAssignment::distance(
    const std::string& from, const std::string& to) const {
    (void)findLocation(from);
    (void)findLocation(to);
    for (const auto& d : distances_)
        if (d.from == from && d.to == to) return d.value;
    return 0;
}
void QuadraticAssignment::clear() {
    stats_.facilitiesRemoved += facilities_.size();
    stats_.locationsRemoved += locations_.size();
    facilities_.clear();
    locations_.clear();
    flows_.clear();
    distances_.clear();
}

QuadraticAssignmentResult QuadraticAssignment::solve() const {
    ++stats_.queries;
    QuadraticAssignmentResult r;
    std::vector<const QuadraticFacility*> facs;
    std::vector<const QuadraticLocation*> locs;
    std::map<std::string, int> facIdx, locIdx;
    for (const auto& f : facilities_) {
        if (f.blocked) {
            r.blockedFacilities.push_back(f.id);
        } else {
            facIdx[f.id] = static_cast<int>(facs.size());
            facs.push_back(&f);
            if (!f.pinnedLocation.empty())
                r.pinnedFacilities.push_back(f.id);
        }
    }
    for (const auto& l : locations_) {
        if (l.blocked) {
            r.blockedLocations.push_back(l.id);
        } else {
            locIdx[l.id] = static_cast<int>(locs.size());
            locs.push_back(&l);
        }
    }
    r.facilityCount = facs.size();
    r.locationCount = locs.size();
    if (facs.size() != locs.size()) {
        r.feasible = false;
        return r;
    }
    const int n = static_cast<int>(facs.size());
    if (static_cast<std::size_t>(n) > kMaxExactSize)
        throw std::invalid_argument(
            std::string(kMod) +
            ": exact-size cap exceeded; refusing to approximate");
    r.feasible = true;
    if (n == 0) return r;
    Solver solver;
    solver.n = n;
    solver.flow.assign(static_cast<std::size_t>(n),
                       std::vector<std::int64_t>(
                           static_cast<std::size_t>(n), 0));
    solver.dist = solver.flow;
    for (const auto& f : flows_) {
        auto a = facIdx.find(f.from), b = facIdx.find(f.to);
        if (a != facIdx.end() && b != facIdx.end())
            solver.flow[a->second][b->second] = f.value;
    }
    for (const auto& d : distances_) {
        auto a = locIdx.find(d.from), b = locIdx.find(d.to);
        if (a != locIdx.end() && b != locIdx.end())
            solver.dist[a->second][b->second] = d.value;
    }
    std::uint64_t nodes = 0;
    solver.nodes = &nodes;
    std::vector<int> p(static_cast<std::size_t>(n), -1);
    for (int i = 0; i < n; ++i)
        if (!facs[static_cast<std::size_t>(i)]->pinnedLocation.empty())
            p[static_cast<std::size_t>(i)] =
                locIdx[facs[static_cast<std::size_t>(i)]
                           ->pinnedLocation];
    r.lowerBound = solver.lowerBound(p);
    const std::int64_t opt = solver.optimum(p);
    r.totalCost = opt;
    r.gap = opt - r.lowerBound;
    // Lex smallest location vector in facility-id order: fix
    // each free facility to the smallest location that still
    // admits an optimal completion (certified by exact solve).
    std::vector<char> locUsed(static_cast<std::size_t>(n), 0);
    for (int v : p)
        if (v >= 0) locUsed[static_cast<std::size_t>(v)] = 1;
    for (int i = 0; i < n; ++i) {
        if (p[static_cast<std::size_t>(i)] >= 0) continue;
        bool placed = false;
        for (int l = 0; l < n && !placed; ++l) {
            if (locUsed[static_cast<std::size_t>(l)]) continue;
            p[static_cast<std::size_t>(i)] = l;
            if (solver.optimum(p) == opt) {
                locUsed[static_cast<std::size_t>(l)] = 1;
                placed = true;
            } else {
                p[static_cast<std::size_t>(i)] = -1;
            }
        }
        if (!placed)
            throw std::logic_error(std::string(kMod) +
                                   ": internal reconstruction failure");
    }
    r.searchNodes = nodes;
    for (int i = 0; i < n; ++i)
        r.assignment.push_back(
            {facs[static_cast<std::size_t>(i)]->id,
             locs[static_cast<std::size_t>(
                      p[static_cast<std::size_t>(i)])]
                 ->id});
    return r;
}

bool QuadraticAssignment::verifyAssignment(
    const std::vector<std::pair<std::string, std::string>>& assignment,
    std::int64_t claimedCost) const {
    std::map<std::string, std::string> place;
    std::set<std::string> usedLocs;
    for (const auto& [fac, loc] : assignment) {
        if (!hasFacility(fac) || !hasLocation(loc)) return false;
        if (findFacility(fac).blocked || findLocation(loc).blocked)
            return false;
        if (!place.emplace(fac, loc).second) return false;
        if (!usedLocs.insert(loc).second) return false;
    }
    for (const auto& f : facilities_) {
        if (f.blocked) continue;
        auto it = place.find(f.id);
        if (it == place.end()) return false;
        if (!f.pinnedLocation.empty() &&
            it->second != f.pinnedLocation)
            return false;
    }
    std::int64_t total = 0;
    for (const auto& fl : flows_) {
        auto a = place.find(fl.from), b = place.find(fl.to);
        if (a == place.end() || b == place.end()) continue;
        total += fl.value * distance(a->second, b->second);
    }
    return total == claimedCost;
}
bool QuadraticAssignment::verifyResult(
    const QuadraticAssignmentResult& r) const {
    return solve() == r;
}
std::string QuadraticAssignment::explain() const {
    return "Exact quadratic assignment: place active facilities "
           "on distinct active locations (pins honoured, blocked "
           "excluded, unset flows/distances are 0) minimising "
           "the provable sum of flow x distance over all pairs. "
           "Ties take the lexicographically smallest location "
           "vector in facility-id order. lowerBound is the "
           "Gilmore-Lawler floor; gap=0 certifies optimality "
           "from the bound alone. Unequal active counts are "
           "infeasible, named as such. Past the size/search "
           "caps solve() throws instead of approximating. "
           "Planning only: nothing is patched or transmitted.";
}

core::json::Value QuadraticAssignment::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core30-qap/1"));
    json::Value fs(json::Value::Array{});
    for (const auto& f : facilities_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(f.id));
        o.set("blocked", json::Value(f.blocked));
        o.set("pinned", json::Value(f.pinnedLocation));
        fs.push(std::move(o));
    }
    root.set("facilities", std::move(fs));
    json::Value ls(json::Value::Array{});
    for (const auto& l : locations_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(l.id));
        o.set("blocked", json::Value(l.blocked));
        ls.push(std::move(o));
    }
    root.set("locations", std::move(ls));
    json::Value fl(json::Value::Array{});
    for (const auto& f : flows_) {
        json::Value o(json::Value::Object{});
        o.set("from", json::Value(f.from));
        o.set("to", json::Value(f.to));
        o.set("value", detail::num(f.value));
        fl.push(std::move(o));
    }
    root.set("flows", std::move(fl));
    json::Value ds(json::Value::Array{});
    for (const auto& d : distances_) {
        json::Value o(json::Value::Object{});
        o.set("from", json::Value(d.from));
        o.set("to", json::Value(d.to));
        o.set("value", detail::num(d.value));
        ds.push(std::move(o));
    }
    root.set("distances", std::move(ds));
    json::Value st(json::Value::Object{});
    st.set("facilitiesAdded", detail::num(stats_.facilitiesAdded));
    st.set("facilitiesRemoved",
           detail::num(stats_.facilitiesRemoved));
    st.set("locationsAdded", detail::num(stats_.locationsAdded));
    st.set("locationsRemoved", detail::num(stats_.locationsRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
QuadraticAssignment QuadraticAssignment::fromJson(
    const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "facilities", "locations", "flows",
                        "distances", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core30-qap/1")
        detail::fail(kMod, "bad format");
    QuadraticAssignment out;
    const auto* fs = v.find("facilities");
    if (!fs->isArray()) detail::fail(kMod, "facilities not array");
    std::vector<std::pair<std::string, std::string>> pins;
    std::string prev;
    for (const auto& fv : fs->asArray()) {
        detail::strictKeys(kMod, fv, {"id", "blocked", "pinned"},
                           "facility");
        const std::string id =
            detail::stringField(kMod, fv, "id", "facility");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "facilities not strictly sorted");
        prev = id;
        out.addFacility(id);
        if (detail::boolField(kMod, fv, "blocked", "facility"))
            out.setFacilityBlocked(id, true);
        pins.push_back(
            {id, detail::stringField(kMod, fv, "pinned", "facility")});
    }
    const auto* ls = v.find("locations");
    if (!ls->isArray()) detail::fail(kMod, "locations not array");
    prev.clear();
    for (const auto& lv : ls->asArray()) {
        detail::strictKeys(kMod, lv, {"id", "blocked"}, "location");
        const std::string id =
            detail::stringField(kMod, lv, "id", "location");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "locations not strictly sorted");
        prev = id;
        out.addLocation(id);
        if (detail::boolField(kMod, lv, "blocked", "location"))
            out.setLocationBlocked(id, true);
    }
    for (const auto& [fac, loc] : pins)
        if (!loc.empty()) out.setPinned(fac, loc);
    const auto* fl = v.find("flows");
    if (!fl->isArray()) detail::fail(kMod, "flows not array");
    std::pair<std::string, std::string> prevPair;
    bool firstPair = true;
    for (const auto& fv : fl->asArray()) {
        detail::strictKeys(kMod, fv, {"from", "to", "value"}, "flow");
        const std::string from =
            detail::stringField(kMod, fv, "from", "flow");
        const std::string to =
            detail::stringField(kMod, fv, "to", "flow");
        if (!firstPair && !(prevPair < std::make_pair(from, to)))
            detail::fail(kMod, "flows not strictly sorted");
        firstPair = false;
        prevPair = {from, to};
        out.setFlow(from, to,
                    detail::intField(kMod, fv, "value", "flow"));
    }
    const auto* ds = v.find("distances");
    if (!ds->isArray()) detail::fail(kMod, "distances not array");
    firstPair = true;
    for (const auto& dv : ds->asArray()) {
        detail::strictKeys(kMod, dv, {"from", "to", "value"},
                           "distance");
        const std::string from =
            detail::stringField(kMod, dv, "from", "distance");
        const std::string to =
            detail::stringField(kMod, dv, "to", "distance");
        if (!firstPair && !(prevPair < std::make_pair(from, to)))
            detail::fail(kMod, "distances not strictly sorted");
        firstPair = false;
        prevPair = {from, to};
        out.setDistance(from, to,
                        detail::intField(kMod, dv, "value", "distance"));
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"facilitiesAdded", "facilitiesRemoved",
                        "locationsAdded", "locationsRemoved", "queries",
                        "rejected"},
                       "stats");
    QuadraticAssignmentStats s;
    s.facilitiesAdded =
        detail::countField(kMod, *st, "facilitiesAdded", "stats");
    s.facilitiesRemoved =
        detail::countField(kMod, *st, "facilitiesRemoved", "stats");
    s.locationsAdded =
        detail::countField(kMod, *st, "locationsAdded", "stats");
    s.locationsRemoved =
        detail::countField(kMod, *st, "locationsRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.facilitiesAdded - s.facilitiesRemoved !=
            out.facilities_.size() ||
        s.locationsAdded - s.locationsRemoved != out.locations_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core30
