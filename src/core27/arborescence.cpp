#include "lumen/core27/arborescence.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core27 {
namespace {
constexpr const char* kMod = "arborescence";

struct DEdge {
    int u, v;           // component ids at this recursion level
    std::int64_t w;
    int orig;           // index into the caller's edge list
};

// Chu-Liu/Edmonds. `comps[c]` = original node ids inside
// component c (for expansion bookkeeping); origU/origV give the
// original endpoints of each caller edge. Returns chosen orig
// indices, or nullopt if some component has no incoming edge.
// In-edge ties break by orig index, which the caller assigns in
// (cost, from, to) order — deterministic, not lex-minimal.
std::optional<std::vector<int>> edmonds(
    int root, const std::vector<std::vector<int>>& comps,
    const std::vector<DEdge>& edges, const std::vector<int>& origU,
    const std::vector<int>& origV) {
    const int n = static_cast<int>(comps.size());
    std::vector<int> inEdge(n, -1);
    for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
        const DEdge& e = edges[i];
        if (e.u == e.v || e.v == root) continue;
        int cur = inEdge[e.v];
        if (cur < 0 || e.w < edges[cur].w ||
            (e.w == edges[cur].w && e.orig < edges[cur].orig))
            inEdge[e.v] = i;
    }
    for (int v = 0; v < n; ++v)
        if (v != root && inEdge[v] < 0) return std::nullopt;
    // Find a directed cycle among chosen in-edges.
    std::vector<int> state(n, 0), cycle;
    for (int s = 0; s < n && cycle.empty(); ++s) {
        if (s == root || state[s]) continue;
        std::vector<int> path;
        int v = s;
        while (v != root && state[v] == 0) {
            state[v] = s + 1;
            path.push_back(v);
            v = edges[inEdge[v]].u;
        }
        if (v != root && state[v] == s + 1) {
            auto it = std::find(path.begin(), path.end(), v);
            cycle.assign(it, path.end());
        }
    }
    if (cycle.empty()) {
        std::vector<int> out;
        for (int v = 0; v < n; ++v)
            if (v != root) out.push_back(edges[inEdge[v]].orig);
        return out;
    }
    std::vector<bool> inCycle(n, false);
    for (int c : cycle) inCycle[c] = true;
    // Contract the cycle into one component (id remapped last).
    std::vector<int> remap(n, -1);
    std::vector<std::vector<int>> newComps;
    for (int c = 0; c < n; ++c) {
        if (inCycle[c]) continue;
        remap[c] = static_cast<int>(newComps.size());
        newComps.push_back(comps[c]);
    }
    const int super = static_cast<int>(newComps.size());
    std::vector<int> merged;
    for (int c : cycle) {
        remap[c] = super;
        merged.insert(merged.end(), comps[c].begin(), comps[c].end());
    }
    newComps.push_back(merged);
    std::vector<DEdge> newEdges;
    for (const DEdge& e : edges) {
        int u = remap[e.u], v = remap[e.v];
        if (u == v) continue;
        std::int64_t w = e.w;
        if (inCycle[e.v]) w -= edges[inEdge[e.v]].w;
        newEdges.push_back({u, v, w, e.orig});
    }
    auto sub = edmonds(remap[root], newComps, newEdges, origU, origV);
    if (!sub) return std::nullopt;
    // Expand: drop the cycle in-edge of the component the chosen
    // external edge enters, keep the other cycle in-edges.
    std::set<int> mergedSet(merged.begin(), merged.end());
    int entryComp = -1;
    for (int oi : *sub) {
        if (mergedSet.count(origV[oi]) && !mergedSet.count(origU[oi])) {
            for (int c : cycle)
                if (std::find(comps[c].begin(), comps[c].end(),
                              origV[oi]) != comps[c].end())
                    entryComp = c;
        }
    }
    for (int c : cycle)
        if (c != entryComp) sub->push_back(edges[inEdge[c]].orig);
    return sub;
}
}  // namespace

void Arborescence::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void Arborescence::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id '" + id + "'");
}
void Arborescence::requireCost(std::int64_t c) const {
    if (c < 0 || c > kMaxCost) reject("cost out of range");
}
ArbNode& Arborescence::findNode(const std::string& id) {
    for (auto& nd : nodes_)
        if (nd.id == id) return nd;
    reject("unknown node '" + id + "'");
}
const ArbNode& Arborescence::findNode(const std::string& id) const {
    for (const auto& nd : nodes_)
        if (nd.id == id) return nd;
    reject("unknown node '" + id + "'");
}
ArbEdge& Arborescence::findEdge(const std::string& from,
                                const std::string& to) {
    for (auto& e : edges_)
        if (e.from == from && e.to == to) return e;
    reject("unknown edge '" + from + "'->'" + to + "'");
}
const ArbEdge& Arborescence::findEdge(const std::string& from,
                                      const std::string& to) const {
    for (const auto& e : edges_)
        if (e.from == from && e.to == to) return e;
    reject("unknown edge '" + from + "'->'" + to + "'");
}
bool Arborescence::hasNode(const std::string& id) const {
    return std::any_of(nodes_.begin(), nodes_.end(),
                       [&](const ArbNode& nd) { return nd.id == id; });
}
bool Arborescence::hasEdge(const std::string& from,
                           const std::string& to) const {
    return std::any_of(edges_.begin(), edges_.end(), [&](const ArbEdge& e) {
        return e.from == from && e.to == to;
    });
}
void Arborescence::addNode(const std::string& id) {
    requireId(id);
    if (hasNode(id)) reject("duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes) reject("node cap");
    ArbNode nd;
    nd.id = id;
    nodes_.insert(std::lower_bound(nodes_.begin(), nodes_.end(), id,
                                   [](const ArbNode& a,
                                      const std::string& v) {
                                       return a.id < v;
                                   }),
                  nd);
    ++stats_.nodesAdded;
}
void Arborescence::removeNode(const std::string& id) {
    requireId(id);
    if (!hasNode(id)) reject("unknown node '" + id + "'");
    for (const auto& e : edges_)
        if (e.from == id || e.to == id)
            reject("node '" + id + "' still has incident edges");
    nodes_.erase(std::find_if(nodes_.begin(), nodes_.end(),
                              [&](const ArbNode& nd) {
                                  return nd.id == id;
                              }));
    if (root_ && *root_ == id) root_.reset();
    ++stats_.nodesRemoved;
}
void Arborescence::setBlocked(const std::string& id, bool blocked) {
    requireId(id);
    ArbNode& nd = findNode(id);
    if (blocked && root_ && *root_ == id)
        reject("cannot block the root '" + id + "'");
    if (blocked)
        for (const auto& e : edges_)
            if (e.forced && (e.from == id || e.to == id))
                reject("node '" + id +
                       "' has a forced incident edge; unforce first");
    nd.blocked = blocked;
}
void Arborescence::addEdge(const std::string& from, const std::string& to,
                           std::int64_t cost) {
    requireId(from);
    requireId(to);
    requireCost(cost);
    if (from == to) reject("self-loop '" + from + "'");
    if (!hasNode(from)) reject("unknown node '" + from + "'");
    if (!hasNode(to)) reject("unknown node '" + to + "'");
    if (hasEdge(from, to))
        reject("duplicate edge '" + from + "'->'" + to +
               "' (parallel edges are not merged)");
    if (edges_.size() >= kMaxEdges) reject("edge cap");
    ArbEdge e;
    e.from = from;
    e.to = to;
    e.cost = cost;
    edges_.insert(
        std::lower_bound(edges_.begin(), edges_.end(), e,
                         [](const ArbEdge& a, const ArbEdge& b) {
                             return std::tie(a.from, a.to) <
                                    std::tie(b.from, b.to);
                         }),
        e);
    ++stats_.edgesAdded;
}
void Arborescence::removeEdge(const std::string& from,
                              const std::string& to) {
    requireId(from);
    requireId(to);
    auto it = std::find_if(edges_.begin(), edges_.end(),
                           [&](const ArbEdge& e) {
                               return e.from == from && e.to == to;
                           });
    if (it == edges_.end())
        reject("unknown edge '" + from + "'->'" + to + "'");
    edges_.erase(it);
    ++stats_.edgesRemoved;
}
void Arborescence::setEdgeCost(const std::string& from,
                               const std::string& to, std::int64_t cost) {
    requireId(from);
    requireId(to);
    requireCost(cost);
    findEdge(from, to).cost = cost;
}
void Arborescence::setEdgeBlocked(const std::string& from,
                                  const std::string& to, bool blocked) {
    requireId(from);
    requireId(to);
    ArbEdge& e = findEdge(from, to);
    if (blocked && e.forced)
        reject("edge '" + from + "'->'" + to +
               "' is forced; unforce before blocking");
    e.blocked = blocked;
}
void Arborescence::setEdgeForced(const std::string& from,
                                 const std::string& to, bool forced) {
    requireId(from);
    requireId(to);
    ArbEdge& e = findEdge(from, to);
    if (!forced) {
        e.forced = false;
        return;
    }
    if (e.blocked)
        reject("edge '" + from + "'->'" + to + "' is blocked");
    if (findNode(from).blocked || findNode(to).blocked)
        reject("edge '" + from + "'->'" + to + "' touches a blocked node");
    if (root_ && *root_ == to)
        reject("cannot force an edge into the root");
    // Indegree and cycle checks over the forced set plus this edge.
    std::map<std::string, std::string> parent;  // to -> from
    for (const auto& o : edges_)
        if (o.forced) parent[o.to] = o.from;
    if (parent.count(to) && parent[to] != from)
        reject("forced indegree of '" + to + "' would exceed 1");
    parent[to] = from;
    std::string v = from;
    std::set<std::string> seen;
    while (parent.count(v)) {
        if (!seen.insert(v).second || v == to)
            reject("forced edges would form a directed cycle");
        v = parent[v];
    }
    e.forced = true;
}
void Arborescence::setRoot(std::optional<std::string> id) {
    if (id) {
        requireId(*id);
        if (!hasNode(*id)) reject("unknown node '" + *id + "'");
        if (findNode(*id).blocked)
            reject("root '" + *id + "' is blocked");
        for (const auto& e : edges_)
            if (e.forced && e.to == *id)
                reject("forced edge into proposed root '" + *id + "'");
    }
    root_ = id;
}
void Arborescence::clear() {
    stats_.nodesRemoved += nodes_.size();
    stats_.edgesRemoved += edges_.size();
    nodes_.clear();
    edges_.clear();
    root_.reset();
}

ArborescenceResult Arborescence::solve() const {
    ++stats_.queries;
    ArborescenceResult r;
    r.root = root_;
    std::map<std::string, int> idx;
    std::vector<std::string> activeIds;
    for (const auto& nd : nodes_) {
        if (nd.blocked) {
            r.blockedNodes.push_back(nd.id);
        } else {
            idx[nd.id] = static_cast<int>(activeIds.size());
            activeIds.push_back(nd.id);
        }
    }
    for (const auto& e : edges_)
        if (e.forced) r.forcedEdges.push_back(e);
    std::sort(r.forcedEdges.begin(), r.forcedEdges.end(),
              [](const ArbEdge& a, const ArbEdge& b) {
                  return std::tie(a.to, a.from) < std::tie(b.to, b.from);
              });
    if (!root_) {
        r.feasible = false;
        r.infeasibleReason = "no root set";
        return r;
    }
    // Available edges in (cost, from, to) order = orig order.
    std::vector<const ArbEdge*> avail;
    for (const auto& e : edges_)
        if (!e.blocked && idx.count(e.from) && idx.count(e.to))
            avail.push_back(&e);
    std::sort(avail.begin(), avail.end(),
              [](const ArbEdge* a, const ArbEdge* b) {
                  return std::tie(a->cost, a->from, a->to) <
                         std::tie(b->cost, b->from, b->to);
              });
    const int n = static_cast<int>(activeIds.size());
    const int rootIdx = idx[*root_];
    std::vector<std::vector<int>> adj(n);
    for (const ArbEdge* e : avail) adj[idx[e->from]].push_back(idx[e->to]);
    std::vector<bool> seen(n, false);
    std::queue<int> q;
    seen[rootIdx] = true;
    q.push(rootIdx);
    while (!q.empty()) {
        int v = q.front();
        q.pop();
        for (int to : adj[v])
            if (!seen[to]) {
                seen[to] = true;
                q.push(to);
            }
    }
    for (int i = 0; i < n; ++i)
        if (!seen[i]) r.unreachable.push_back(activeIds[i]);
    if (!r.unreachable.empty()) {
        r.feasible = false;
        r.infeasibleReason = "unreachable nodes";
        return r;
    }
    auto runEdmonds = [&](bool honourForced)
        -> std::optional<std::pair<std::vector<int>, std::int64_t>> {
        std::set<std::string> forcedTargets;
        if (honourForced)
            for (const auto& e : r.forcedEdges) forcedTargets.insert(e.to);
        std::vector<DEdge> de;
        std::vector<int> origU, origV;
        for (int i = 0; i < static_cast<int>(avail.size()); ++i) {
            const ArbEdge* e = avail[i];
            if (honourForced && !e->forced && forcedTargets.count(e->to))
                continue;  // forced edge is the only way in
            de.push_back({idx[e->from], idx[e->to], e->cost, i});
            origU.push_back(idx[e->from]);
            origV.push_back(idx[e->to]);
        }
        // orig in DEdge indexes avail; origU/origV must align, so
        // rebuild them over the full avail list.
        origU.assign(avail.size(), 0);
        origV.assign(avail.size(), 0);
        for (int i = 0; i < static_cast<int>(avail.size()); ++i) {
            origU[i] = idx[avail[i]->from];
            origV[i] = idx[avail[i]->to];
        }
        std::vector<std::vector<int>> comps(n);
        for (int i = 0; i < n; ++i) comps[i] = {i};
        auto chosen = edmonds(rootIdx, comps, de, origU, origV);
        if (!chosen) return std::nullopt;
        std::int64_t cost = 0;
        for (int oi : *chosen) cost += avail[oi]->cost;
        return std::make_pair(*chosen, cost);
    };
    auto unforced = runEdmonds(false);
    if (unforced) r.unforcedCost = unforced->second;
    auto finalRun = r.forcedEdges.empty() ? unforced : runEdmonds(true);
    if (!finalRun) {
        r.feasible = false;
        r.infeasibleReason = "forced edges cannot be extended";
        return r;
    }
    r.feasible = true;
    r.totalCost = finalRun->second;
    r.forcedPenalty = r.unforcedCost ? r.totalCost - *r.unforcedCost : 0;
    std::map<std::string, std::string> parent;
    for (int oi : finalRun->first) {
        r.chosen.push_back(*avail[oi]);
        parent[avail[oi]->to] = avail[oi]->from;
    }
    std::sort(r.chosen.begin(), r.chosen.end(),
              [](const ArbEdge& a, const ArbEdge& b) {
                  return std::tie(a.to, a.from) < std::tie(b.to, b.from);
              });
    for (const auto& id : activeIds) {
        ArbTreeNode tn;
        tn.id = id;
        if (id != *root_) tn.parent = parent[id];
        int depth = 0;
        std::string v = id;
        while (v != *root_) {
            v = parent[v];
            ++depth;
        }
        tn.depth = depth;
        r.nodes.push_back(tn);
    }
    return r;
}

bool Arborescence::verifyArborescence(
    const std::vector<std::pair<std::string, std::string>>& chosen,
    std::int64_t claimedCost) const {
    ++stats_.queries;
    if (!root_) return false;
    std::set<std::string> active;
    for (const auto& nd : nodes_)
        if (!nd.blocked) active.insert(nd.id);
    if (chosen.size() + 1 != active.size()) return false;
    std::set<std::pair<std::string, std::string>> seenPairs;
    std::map<std::string, int> indeg;
    std::map<std::string, std::vector<std::string>> adj;
    std::int64_t cost = 0;
    for (const auto& [f, t] : chosen) {
        if (!seenPairs.insert({f, t}).second) return false;
        if (!hasEdge(f, t)) return false;
        const ArbEdge& e = findEdge(f, t);
        if (e.blocked || !active.count(f) || !active.count(t))
            return false;
        if (++indeg[t] > 1 || t == *root_) return false;
        adj[f].push_back(t);
        cost += e.cost;
    }
    for (const auto& e : edges_)
        if (e.forced && !seenPairs.count({e.from, e.to})) return false;
    if (cost != claimedCost) return false;
    std::set<std::string> reached{*root_};
    std::queue<std::string> q;
    q.push(*root_);
    while (!q.empty()) {
        std::string v = q.front();
        q.pop();
        for (const auto& to : adj[v])
            if (reached.insert(to).second) q.push(to);
    }
    return reached == active;
}
bool Arborescence::verifyResult(const ArborescenceResult& r) const {
    if (!r.feasible) return !r.infeasibleReason.empty();
    std::vector<std::pair<std::string, std::string>> pairs;
    for (const auto& e : r.chosen) pairs.push_back({e.from, e.to});
    return verifyArborescence(pairs, r.totalCost) &&
           r.forcedPenalty >= 0;
}
std::string Arborescence::explain() const {
    return "Exact minimum spanning arborescence (Edmonds): "
           "cheapest directed tree rooted at the root reaching "
           "every active node. Unreachable nodes are named, never "
           "dropped. Forced edges are a what-if carried with the "
           "unforced optimum and penalty. Ties are deterministic "
           "by (cost, from, to) at each selection, but the tree "
           "is not claimed to be the lexicographically smallest "
           "optimum. Parallel edges throw instead of being "
           "merged. Nodes: " +
           std::to_string(nodes_.size()) +
           ", edges: " + std::to_string(edges_.size()) + ".";
}

core::json::Value Arborescence::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core27-arborescence/1"));
    json::Value arr(json::Value::Array{});
    for (const auto& nd : nodes_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(nd.id));
        o.set("blocked", json::Value(nd.blocked));
        arr.push(std::move(o));
    }
    root.set("nodes", std::move(arr));
    json::Value ea(json::Value::Array{});
    for (const auto& e : edges_) {
        json::Value o(json::Value::Object{});
        o.set("from", json::Value(e.from));
        o.set("to", json::Value(e.to));
        o.set("cost", detail::num(e.cost));
        o.set("blocked", json::Value(e.blocked));
        o.set("forced", json::Value(e.forced));
        ea.push(std::move(o));
    }
    root.set("edges", std::move(ea));
    root.set("root", root_ ? json::Value(*root_) : json::Value(nullptr));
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
Arborescence Arborescence::fromJson(const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "nodes", "edges", "root", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core27-arborescence/1")
        detail::fail(kMod, "bad format");
    Arborescence out;
    const auto* nodes = v.find("nodes");
    if (!nodes->isArray()) detail::fail(kMod, "nodes not array");
    std::string prev;
    for (const auto& nv : nodes->asArray()) {
        detail::strictKeys(kMod, nv, {"id", "blocked"}, "node");
        const std::string id = detail::stringField(kMod, nv, "id", "node");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "nodes not strictly sorted");
        prev = id;
        out.addNode(id);
        if (detail::boolField(kMod, nv, "blocked", "node"))
            out.setBlocked(id, true);
    }
    const auto* edges = v.find("edges");
    if (!edges->isArray()) detail::fail(kMod, "edges not array");
    std::pair<std::string, std::string> pe;
    bool first = true;
    struct Flags {
        std::string from, to;
        bool blocked, forced;
    };
    std::vector<Flags> flags;
    for (const auto& ev : edges->asArray()) {
        detail::strictKeys(kMod, ev,
                           {"from", "to", "cost", "blocked", "forced"},
                           "edge");
        auto e = std::make_pair(
            detail::stringField(kMod, ev, "from", "edge"),
            detail::stringField(kMod, ev, "to", "edge"));
        if (!first && !(pe < e))
            detail::fail(kMod, "edges not strictly sorted");
        first = false;
        pe = e;
        out.addEdge(e.first, e.second,
                    detail::intField(kMod, ev, "cost", "edge"));
        flags.push_back({e.first, e.second,
                         detail::boolField(kMod, ev, "blocked", "edge"),
                         detail::boolField(kMod, ev, "forced", "edge")});
    }
    const auto* rootV = v.find("root");
    if (rootV->isString()) {
        out.setRoot(rootV->asString());
    } else if (!rootV->isNull()) {
        detail::fail(kMod, "root not string/null");
    }
    for (const auto& fl : flags) {
        if (fl.blocked) out.setEdgeBlocked(fl.from, fl.to, true);
        if (fl.forced) out.setEdgeForced(fl.from, fl.to, true);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"nodesAdded", "nodesRemoved", "edgesAdded",
                        "edgesRemoved", "queries", "rejected"},
                       "stats");
    ArborescenceStats s;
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
