#include "lumen/core27/feedback_vertex.hpp"
#include <bit>

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core27 {
namespace {
constexpr const char* kMod = "feedback_vertex";

// One directed cycle in the subgraph induced by `alive`
// (adjacency as out-neighbour index lists, ascending), in edge
// order; empty if acyclic. Deterministic DFS by index.
std::vector<int> findCycle(const std::vector<std::vector<int>>& adj,
                           const std::vector<bool>& alive) {
    const int n = static_cast<int>(adj.size());
    std::vector<int> color(n, 0);  // 0 white 1 gray 2 black
    std::vector<int> stack;
    std::vector<int> cycle;
    std::function<bool(int)> dfs = [&](int v) {
        color[v] = 1;
        stack.push_back(v);
        for (int to : adj[v]) {
            if (!alive[to]) continue;
            if (color[to] == 1) {
                auto it = std::find(stack.begin(), stack.end(), to);
                cycle.assign(it, stack.end());
                return true;
            }
            if (color[to] == 0 && dfs(to)) return true;
        }
        stack.pop_back();
        color[v] = 2;
        return false;
    };
    for (int v = 0; v < n; ++v)
        if (alive[v] && color[v] == 0 && dfs(v)) return cycle;
    return {};
}
}  // namespace

void FeedbackVertexSet::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void FeedbackVertexSet::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id '" + id + "'");
}
void FeedbackVertexSet::requireWeight(std::int64_t w) const {
    if (w < 1 || w > kMaxWeight) reject("weight out of range");
}
FeedbackNode& FeedbackVertexSet::findNode(const std::string& id) {
    for (auto& nd : nodes_)
        if (nd.id == id) return nd;
    reject("unknown node '" + id + "'");
}
const FeedbackNode& FeedbackVertexSet::findNode(
    const std::string& id) const {
    for (const auto& nd : nodes_)
        if (nd.id == id) return nd;
    reject("unknown node '" + id + "'");
}
bool FeedbackVertexSet::hasNode(const std::string& id) const {
    return std::any_of(nodes_.begin(), nodes_.end(),
                       [&](const FeedbackNode& nd) { return nd.id == id; });
}
bool FeedbackVertexSet::hasEdge(const std::string& from,
                                const std::string& to) const {
    return std::binary_search(edges_.begin(), edges_.end(),
                              std::make_pair(from, to));
}
void FeedbackVertexSet::addNode(const std::string& id,
                                std::int64_t weight) {
    requireId(id);
    requireWeight(weight);
    if (hasNode(id)) reject("duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes) reject("node cap");
    FeedbackNode nd;
    nd.id = id;
    nd.weight = weight;
    nodes_.insert(std::lower_bound(nodes_.begin(), nodes_.end(), id,
                                   [](const FeedbackNode& a,
                                      const std::string& v) {
                                       return a.id < v;
                                   }),
                  nd);
    ++stats_.nodesAdded;
}
void FeedbackVertexSet::removeNode(const std::string& id) {
    requireId(id);
    if (!hasNode(id)) reject("unknown node '" + id + "'");
    for (const auto& [f, t] : edges_)
        if (f == id || t == id)
            reject("node '" + id + "' still has incident edges");
    nodes_.erase(std::find_if(nodes_.begin(), nodes_.end(),
                              [&](const FeedbackNode& nd) {
                                  return nd.id == id;
                              }));
    ++stats_.nodesRemoved;
}
void FeedbackVertexSet::setWeight(const std::string& id,
                                  std::int64_t weight) {
    requireId(id);
    requireWeight(weight);
    findNode(id).weight = weight;
}
void FeedbackVertexSet::setBlocked(const std::string& id, bool blocked) {
    requireId(id);
    FeedbackNode& nd = findNode(id);
    if (blocked && nd.mustKeep)
        reject("node '" + id + "' is must-keep; unpin before blocking");
    nd.blocked = blocked;
}
void FeedbackVertexSet::setMustKeep(const std::string& id, bool mustKeep) {
    requireId(id);
    FeedbackNode& nd = findNode(id);
    if (mustKeep && nd.blocked)
        reject("node '" + id + "' is blocked; unblock before pinning");
    nd.mustKeep = mustKeep;
}
void FeedbackVertexSet::addEdge(const std::string& from,
                                const std::string& to) {
    requireId(from);
    requireId(to);
    if (!hasNode(from)) reject("unknown node '" + from + "'");
    if (!hasNode(to)) reject("unknown node '" + to + "'");
    if (hasEdge(from, to))
        reject("duplicate edge '" + from + "'->'" + to + "'");
    if (edges_.size() >= kMaxEdges) reject("edge cap");
    auto e = std::make_pair(from, to);
    edges_.insert(std::lower_bound(edges_.begin(), edges_.end(), e), e);
    ++stats_.edgesAdded;
}
void FeedbackVertexSet::removeEdge(const std::string& from,
                                   const std::string& to) {
    requireId(from);
    requireId(to);
    auto e = std::make_pair(from, to);
    auto it = std::lower_bound(edges_.begin(), edges_.end(), e);
    if (it == edges_.end() || *it != e)
        reject("unknown edge '" + from + "'->'" + to + "'");
    edges_.erase(it);
    ++stats_.edgesRemoved;
}
void FeedbackVertexSet::clear() {
    stats_.nodesRemoved += nodes_.size();
    stats_.edgesRemoved += edges_.size();
    nodes_.clear();
    edges_.clear();
}

FeedbackResult FeedbackVertexSet::solve() const {
    ++stats_.queries;
    FeedbackResult r;
    std::vector<const FeedbackNode*> active;
    std::map<std::string, int> idx;
    for (const auto& nd : nodes_) {
        if (nd.blocked) {
            r.blockedNodes.push_back(nd.id);
        } else {
            idx[nd.id] = static_cast<int>(active.size());
            active.push_back(&nd);
            if (nd.mustKeep) r.mustKeepNodes.push_back(nd.id);
        }
    }
    const int m = static_cast<int>(active.size());
    if (static_cast<std::size_t>(m) > kMaxActive)
        reject("active node cap for exact subset DP exceeded; "
               "refusing to approximate");
    std::vector<std::vector<int>> adj(m);
    std::vector<std::uint32_t> outMask(m, 0);
    for (const auto& [f, t] : edges_) {
        auto fi = idx.find(f), ti = idx.find(t);
        if (fi == idx.end() || ti == idx.end()) continue;
        adj[fi->second].push_back(ti->second);
        outMask[fi->second] |= 1u << ti->second;
    }
    for (auto& a : adj) std::sort(a.begin(), a.end());
    std::uint32_t mustMask = 0;
    for (int i = 0; i < m; ++i)
        if (active[i]->mustKeep) mustMask |= 1u << i;

    // f[mask] = kept weight if induced subgraph is acyclic, -1
    // otherwise. Acyclic iff some sink peels to an acyclic rest.
    const std::uint32_t total = 1u << m;
    std::vector<std::int64_t> weight(total, 0), f(total, -1);
    for (std::uint32_t mask = 1; mask < total; ++mask) {
        const int b = std::countr_zero(mask);
        weight[mask] = weight[mask & (mask - 1)] + active[b]->weight;
    }
    f[0] = 0;
    for (std::uint32_t mask = 1; mask < total; ++mask) {
        for (int v = 0; v < m; ++v) {
            if (!(mask & (1u << v))) continue;
            if (outMask[v] & mask) continue;  // v not a sink
            if (f[mask & ~(1u << v)] >= 0) {
                f[mask] = weight[mask];
                break;
            }
        }
    }
    if (f[mustMask] < 0) {
        r.feasible = false;
        std::vector<bool> alive(m, false);
        for (int i = 0; i < m; ++i)
            if (mustMask & (1u << i)) alive[i] = true;
        for (int v : findCycle(adj, alive))
            r.witnessCycle.push_back(active[v]->id);
        return r;
    }
    // Best kept superset of mustMask; tie: lex smallest removal.
    auto removalLess = [&](std::uint32_t a, std::uint32_t b) {
        // a, b are removal masks; compare sorted id lists.
        int i = 0, j = 0;
        while (true) {
            while (i < m && !(a & (1u << i))) ++i;
            while (j < m && !(b & (1u << j))) ++j;
            if (i >= m || j >= m) return i >= m && j < m;
            if (i != j) return i < j;
            ++i;
            ++j;
        }
    };
    const std::uint32_t full = total - 1;
    std::uint32_t bestKept = mustMask;
    for (std::uint32_t mask = 0; mask < total; ++mask) {
        if ((mask & mustMask) != mustMask || f[mask] < 0) continue;
        if (f[mask] > f[bestKept] ||
            (f[mask] == f[bestKept] &&
             removalLess(full & ~mask, full & ~bestKept)))
            bestKept = mask;
    }
    r.feasible = true;
    for (int i = 0; i < m; ++i) {
        if (bestKept & (1u << i)) {
            r.kept.push_back(active[i]->id);
            r.keptWeight += active[i]->weight;
        } else {
            r.removal.push_back(active[i]->id);
            r.removalWeight += active[i]->weight;
        }
    }
    r.alreadyAcyclic = r.removal.empty();
    // Packing lower bound: vertex-disjoint directed cycles each
    // force removal of a non-pinned vertex inside them.
    std::vector<bool> alive(m, true);
    std::int64_t bound = 0;
    while (true) {
        std::vector<int> cyc = findCycle(adj, alive);
        if (cyc.empty()) break;
        std::int64_t cheapest = -1;
        for (int v : cyc) {
            alive[v] = false;
            if (!active[v]->mustKeep &&
                (cheapest < 0 || active[v]->weight < cheapest))
                cheapest = active[v]->weight;
        }
        if (cheapest > 0) bound += cheapest;
    }
    r.lowerBound = bound;
    r.gap = r.removalWeight - bound;
    return r;
}

bool FeedbackVertexSet::verifyRemoval(
    const std::vector<std::string>& removal,
    std::int64_t claimedWeight) const {
    ++stats_.queries;
    std::set<std::string> rem;
    std::int64_t w = 0;
    for (const auto& id : removal) {
        if (!rem.insert(id).second || !hasNode(id)) return false;
        const FeedbackNode& nd = findNode(id);
        if (nd.blocked || nd.mustKeep) return false;
        w += nd.weight;
    }
    if (w != claimedWeight) return false;
    std::map<std::string, int> idx;
    std::vector<std::vector<int>> adj;
    std::vector<bool> alive;
    for (const auto& nd : nodes_) {
        if (nd.blocked || rem.count(nd.id)) continue;
        idx[nd.id] = static_cast<int>(adj.size());
        adj.emplace_back();
        alive.push_back(true);
    }
    for (const auto& [f, t] : edges_) {
        auto fi = idx.find(f), ti = idx.find(t);
        if (fi != idx.end() && ti != idx.end())
            adj[fi->second].push_back(ti->second);
    }
    return findCycle(adj, alive).empty();
}
bool FeedbackVertexSet::verifyResult(const FeedbackResult& r) const {
    if (!r.feasible) return !r.witnessCycle.empty();
    return verifyRemoval(r.removal, r.removalWeight) && r.gap >= 0 &&
           r.lowerBound <= r.removalWeight;
}
std::string FeedbackVertexSet::explain() const {
    return "Exact weighted feedback vertex set by subset DP: the "
           "cheapest vertices whose removal leaves the directed "
           "graph acyclic (a self-loop forces its vertex out). "
           "lowerBound packs vertex-disjoint cycles and is a "
           "floor, not the optimum; gap is the distance. "
           "Must-keep pins are honoured or infeasibility is "
           "proven with a witness cycle among the pins. Ties: "
           "lexicographically smallest removal list. Past 22 "
           "active vertices solve() throws instead of "
           "approximating. Nodes: " +
           std::to_string(nodes_.size()) +
           ", edges: " + std::to_string(edges_.size()) + ".";
}

core::json::Value FeedbackVertexSet::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core27-feedback/1"));
    json::Value arr(json::Value::Array{});
    for (const auto& nd : nodes_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(nd.id));
        o.set("weight", detail::num(nd.weight));
        o.set("blocked", json::Value(nd.blocked));
        o.set("mustKeep", json::Value(nd.mustKeep));
        arr.push(std::move(o));
    }
    root.set("nodes", std::move(arr));
    json::Value ea(json::Value::Array{});
    for (const auto& [f, t] : edges_) {
        json::Value o(json::Value::Object{});
        o.set("from", json::Value(f));
        o.set("to", json::Value(t));
        ea.push(std::move(o));
    }
    root.set("edges", std::move(ea));
    json::Value st(json::Value::Object{});
    st.set("nodesAdded", detail::num(stats_.nodesAdded));
    st.set("nodesRemoved", detail::num(stats_.nodesRemoved));
    st.set("edgesAdded", detail::num(stats_.edgesAdded));
    st.set("edgesRemoved", detail::num(stats_.edgesRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
FeedbackVertexSet FeedbackVertexSet::fromJson(
    const core::json::Value& v) {
    detail::strictKeys(kMod, v, {"format", "nodes", "edges", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core27-feedback/1")
        detail::fail(kMod, "bad format");
    FeedbackVertexSet out;
    const auto* nodes = v.find("nodes");
    if (!nodes->isArray()) detail::fail(kMod, "nodes not array");
    std::string prev;
    for (const auto& nv : nodes->asArray()) {
        detail::strictKeys(kMod, nv,
                           {"id", "weight", "blocked", "mustKeep"}, "node");
        const std::string id = detail::stringField(kMod, nv, "id", "node");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "nodes not strictly sorted");
        prev = id;
        out.addNode(id, detail::intField(kMod, nv, "weight", "node"));
        if (detail::boolField(kMod, nv, "blocked", "node"))
            out.setBlocked(id, true);
        if (detail::boolField(kMod, nv, "mustKeep", "node"))
            out.setMustKeep(id, true);
    }
    const auto* edges = v.find("edges");
    if (!edges->isArray()) detail::fail(kMod, "edges not array");
    std::pair<std::string, std::string> pe;
    bool first = true;
    for (const auto& ev : edges->asArray()) {
        detail::strictKeys(kMod, ev, {"from", "to"}, "edge");
        auto e = std::make_pair(
            detail::stringField(kMod, ev, "from", "edge"),
            detail::stringField(kMod, ev, "to", "edge"));
        if (!first && !(pe < e))
            detail::fail(kMod, "edges not strictly sorted");
        first = false;
        pe = e;
        out.addEdge(e.first, e.second);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"nodesAdded", "nodesRemoved", "edgesAdded",
                        "edgesRemoved", "queries", "rejected"},
                       "stats");
    FeedbackStats s;
    s.nodesAdded = detail::countField(kMod, *st, "nodesAdded", "stats");
    s.nodesRemoved = detail::countField(kMod, *st, "nodesRemoved", "stats");
    s.edgesAdded = detail::countField(kMod, *st, "edgesAdded", "stats");
    s.edgesRemoved = detail::countField(kMod, *st, "edgesRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.nodesAdded - s.nodesRemoved != out.nodes_.size() ||
        s.edgesAdded - s.edgesRemoved != out.edges_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core27
