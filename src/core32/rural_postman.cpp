// LUMEN core32 — exact rural postman (see header).
#include "lumen/core32/rural_postman.hpp"

#include <algorithm>
#include <limits>
#include <queue>
#include <set>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "json_util.hpp"

namespace lumen::core32 {
namespace {
constexpr const char* kMod = "core32.rural_postman";
constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;
}  // namespace

[[noreturn]] void RuralPostman::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void RuralPostman::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
RuralPostmanNode& RuralPostman::findNode(const std::string& id) {
    for (auto& n : nodes_)
        if (n.id == id) return n;
    reject("unknown node '" + id + "'");
}
const RuralPostmanNode& RuralPostman::findNode(
    const std::string& id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return n;
    reject("unknown node '" + id + "'");
}
RuralPostmanEdge& RuralPostman::findEdge(const std::string& id) {
    for (auto& e : edges_)
        if (e.id == id) return e;
    reject("unknown edge '" + id + "'");
}
const RuralPostmanEdge& RuralPostman::findEdge(
    const std::string& id) const {
    for (const auto& e : edges_)
        if (e.id == id) return e;
    reject("unknown edge '" + id + "'");
}
bool RuralPostman::hasNode(const std::string& id) const {
    return std::any_of(nodes_.begin(), nodes_.end(),
                       [&](const auto& n) { return n.id == id; });
}
bool RuralPostman::hasEdge(const std::string& id) const {
    return std::any_of(edges_.begin(), edges_.end(),
                       [&](const auto& e) { return e.id == id; });
}

void RuralPostman::addNode(const std::string& id) {
    requireId(id);
    if (hasNode(id)) reject("duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes) reject("node cap exceeded");
    RuralPostmanNode nd;
    nd.id = id;
    nodes_.insert(std::lower_bound(nodes_.begin(), nodes_.end(), id,
                                   [](const auto& a,
                                      const std::string& v) {
                                       return a.id < v;
                                   }),
                  std::move(nd));
    if (startId_.empty()) startId_ = id;
    ++stats_.nodesAdded;
}
void RuralPostman::removeNode(const std::string& id) {
    (void)findNode(id);
    if (id == startId_)
        reject("cannot remove the start node; choose another first");
    const std::size_t before = edges_.size();
    std::erase_if(edges_, [&](const auto& e) {
        return e.aId == id || e.bId == id;
    });
    stats_.edgesRemoved += before - edges_.size();
    std::erase_if(nodes_, [&](const auto& n) { return n.id == id; });
    ++stats_.nodesRemoved;
}
void RuralPostman::setNodeBlocked(const std::string& id, bool blocked) {
    auto& nd = findNode(id);
    if (blocked && id == startId_) reject("cannot block the start node");
    nd.blocked = blocked;
}
void RuralPostman::setStart(const std::string& id) {
    const auto& nd = findNode(id);
    if (nd.blocked) reject("start node is blocked");
    startId_ = id;
}
void RuralPostman::addEdge(const std::string& id, const std::string& aId,
                           const std::string& bId, std::int64_t cost,
                           bool required) {
    requireId(id);
    (void)findNode(aId);
    (void)findNode(bId);
    if (cost < 0 || cost > kMaxCost) reject("cost out of bounds");
    if (hasEdge(id)) reject("duplicate edge '" + id + "'");
    if (edges_.size() >= kMaxEdges) reject("edge cap exceeded");
    RuralPostmanEdge e;
    e.id = id;
    e.aId = aId;
    e.bId = bId;
    e.cost = cost;
    e.required = required;
    edges_.insert(std::lower_bound(edges_.begin(), edges_.end(), id,
                                   [](const auto& a,
                                      const std::string& v) {
                                       return a.id < v;
                                   }),
                  std::move(e));
    ++stats_.edgesAdded;
}
void RuralPostman::removeEdge(const std::string& id) {
    (void)findEdge(id);
    std::erase_if(edges_, [&](const auto& e) { return e.id == id; });
    ++stats_.edgesRemoved;
}
void RuralPostman::setEdgeCost(const std::string& id, std::int64_t cost) {
    if (cost < 0 || cost > kMaxCost) reject("cost out of bounds");
    findEdge(id).cost = cost;
}
void RuralPostman::setEdgeRequired(const std::string& id, bool required) {
    auto& e = findEdge(id);
    if (required && e.blocked)
        reject("cannot require a blocked edge");
    e.required = required;
}
void RuralPostman::setEdgeBlocked(const std::string& id, bool blocked) {
    auto& e = findEdge(id);
    if (blocked && e.required)
        reject("cannot block a required edge");
    e.blocked = blocked;
}

namespace {
bool usable(const RuralPostman& self, const RuralPostmanEdge& e) {
    if (e.blocked) return false;
    for (const auto& nd : self.nodes())
        if ((nd.id == e.aId || nd.id == e.bId) && nd.blocked)
            return false;
    return true;
}
}  // namespace

RuralPostmanResult RuralPostman::solve() const {
    ++stats_.queries;
    RuralPostmanResult r;
    r.startId = startId_;
    std::vector<const RuralPostmanEdge*> required;
    for (const auto& e : edges_) {
        if (e.blocked) r.blockedEdges.push_back(e.id);
        if (e.required) {
            required.push_back(&e);
            r.requiredCost += e.cost;
        }
    }
    for (const auto& nd : nodes_)
        if (nd.blocked) r.blockedNodes.push_back(nd.id);
    r.requiredCount = required.size();
    r.lowerBound = r.requiredCost;
    if (required.size() > kMaxExactRequired)
        reject("exact required-edge cap exceeded; refusing to "
               "approximate");
    if (startId_.empty()) {  // no nodes, hence no edges
        r.feasible = true;
        return r;
    }
    // Usable component of the start node (witness check).
    std::set<std::string> comp{startId_};
    bool grew = true;
    while (grew) {
        grew = false;
        for (const auto& e : edges_) {
            if (!usable(*this, e)) continue;
            if (comp.count(e.aId) && comp.insert(e.bId).second)
                grew = true;
            if (comp.count(e.bId) && comp.insert(e.aId).second)
                grew = true;
        }
    }
    for (const auto* e : required)
        if (!comp.count(e->aId) || !comp.count(e->bId))
            r.witnessEdges.push_back(e->id);
    if (!r.witnessEdges.empty()) return r;  // infeasible

    // Node indices (id-sorted) and required-edge bits.
    const std::size_t nn = nodes_.size();
    auto nodeIdx = [&](const std::string& id) {
        for (std::size_t i = 0; i < nn; ++i)
            if (nodes_[i].id == id) return i;
        return nn;
    };
    struct Step {
        const RuralPostmanEdge* e;
        std::size_t from, to;
        std::size_t bit;  // 0 for optional, else 1<<requiredIdx
    };
    std::vector<Step> steps;
    for (const auto& e : edges_) {
        if (!usable(*this, e)) continue;
        std::size_t bit = 0;
        for (std::size_t i = 0; i < required.size(); ++i)
            if (required[i] == &e) bit = std::size_t{1} << i;
        const std::size_t a = nodeIdx(e.aId), b = nodeIdx(e.bId);
        steps.push_back({&e, a, b, bit});
        if (a != b) steps.push_back({&e, b, a, bit});
    }
    const std::size_t masks = std::size_t{1} << required.size();
    const std::size_t full = masks - 1;
    const std::size_t start = nodeIdx(startId_);
    // dist[mask*nn+node] = (cost, edges) from that state to
    // the goal (full, start); Dijkstra on the reversed graph.
    std::vector<std::pair<std::int64_t, std::int64_t>> dist(
        masks * nn, {kInf, kInf});
    auto at = [&](std::size_t mask, std::size_t node)
        -> std::pair<std::int64_t, std::int64_t>& {
        return dist[mask * nn + node];
    };
    using Item = std::tuple<std::int64_t, std::int64_t, std::size_t,
                            std::size_t>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
    at(full, start) = {0, 0};
    pq.emplace(0, 0, full, start);
    while (!pq.empty()) {
        const auto [cost, cnt, mask, node] = pq.top();
        pq.pop();
        if (std::make_pair(cost, cnt) != at(mask, node)) continue;
        // Predecessors: a step u->node whose bit, added to the
        // predecessor mask, yields `mask`.
        for (const auto& s : steps) {
            if (s.to != node) continue;
            std::size_t predMasks[2];
            int predCount = 0;
            if (s.bit == 0) {
                predMasks[predCount++] = mask;
            } else if (mask & s.bit) {
                predMasks[predCount++] = mask;
                predMasks[predCount++] = mask & ~s.bit;
            }
            for (int i = 0; i < predCount; ++i) {
                const std::pair<std::int64_t, std::int64_t> cand{
                    cost + s.e->cost, cnt + 1};
                auto& slot = at(predMasks[i], s.from);
                if (cand < slot) {
                    slot = cand;
                    pq.emplace(cand.first, cand.second, predMasks[i],
                               s.from);
                }
            }
        }
    }
    if (at(0, start).first == kInf) return r;  // infeasible
    r.feasible = true;
    r.totalCost = at(0, start).first;
    r.gap = r.totalCost - r.lowerBound;
    // Lexicographic reconstruction: steps are generated in
    // edge-id order; take the first step that can still reach
    // the goal at the optimal (cost, edge-count). Edge count
    // strictly decreases, so zero-cost edges cannot loop.
    std::size_t mask = 0, node = start;
    r.tourNodes.push_back(startId_);
    while (!(mask == full && node == start)) {
        bool advanced = false;
        for (const auto& s : steps) {
            if (s.from != node) continue;
            const std::size_t nextMask = mask | s.bit;
            const auto& rest = at(nextMask, s.to);
            if (rest.first == kInf) continue;
            if (s.e->cost + rest.first == at(mask, node).first &&
                1 + rest.second == at(mask, node).second) {
                r.tourEdges.push_back(s.e->id);
                r.tourNodes.push_back(nodes_[s.to].id);
                mask = nextMask;
                node = s.to;
                advanced = true;
                break;
            }
        }
        if (!advanced) {  // cannot happen if dist is finite
            r.feasible = false;
            r.tourEdges.clear();
            r.tourNodes.clear();
            return r;
        }
    }
    return r;
}

bool RuralPostman::verifyTour(
    const std::vector<std::string>& tourEdges,
    std::int64_t claimedCost) const {
    if (startId_.empty()) return tourEdges.empty() && claimedCost == 0;
    std::string atNode = startId_;
    std::int64_t cost = 0;
    std::set<std::string> covered;
    for (const auto& id : tourEdges) {
        if (!hasEdge(id)) return false;
        const auto& e = findEdge(id);
        if (!usable(*this, e)) return false;
        if (e.aId == atNode)
            atNode = e.bId;
        else if (e.bId == atNode)
            atNode = e.aId;
        else
            return false;
        cost += e.cost;
        if (e.required) covered.insert(id);
    }
    if (atNode != startId_) return false;
    for (const auto& e : edges_)
        if (e.required && !covered.count(e.id)) return false;
    return cost == claimedCost;
}
bool RuralPostman::verifyResult(const RuralPostmanResult& r) const {
    return r == solve();
}
void RuralPostman::clear() {
    stats_.nodesRemoved += nodes_.size();
    stats_.edgesRemoved += edges_.size();
    nodes_.clear();
    edges_.clear();
    startId_.clear();
}
std::string RuralPostman::explain() const {
    return "Exact rural postman: cheapest closed walk from "
           "the start covering every required edge at least "
           "once, optional edges as connectors; ties take "
           "fewest edges, then the lexicographically smallest "
           "edge sequence. Required edges outside the start "
           "component are infeasible witnesses. lowerBound is "
           "the sum of required costs — a floor; gap=0 "
           "certifies optimality from the bound alone. Past "
           "the required-edge cap solve() throws instead of "
           "approximating. Planning only: nothing is walked.";
}

core::json::Value RuralPostman::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core32-rural-postman/1"));
    root.set("startId", json::Value(startId_));
    json::Value ns(json::Value::Array{});
    for (const auto& nd : nodes_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(nd.id));
        o.set("blocked", json::Value(nd.blocked));
        ns.push(std::move(o));
    }
    root.set("nodes", std::move(ns));
    json::Value es(json::Value::Array{});
    for (const auto& e : edges_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(e.id));
        o.set("aId", json::Value(e.aId));
        o.set("bId", json::Value(e.bId));
        o.set("cost", detail::num(e.cost));
        o.set("required", json::Value(e.required));
        o.set("blocked", json::Value(e.blocked));
        es.push(std::move(o));
    }
    root.set("edges", std::move(es));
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
RuralPostman RuralPostman::fromJson(const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "startId", "nodes", "edges", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core32-rural-postman/1")
        detail::fail(kMod, "bad format");
    RuralPostman out;
    const std::string startId =
        detail::stringField(kMod, v, "startId", "root");
    const auto* ns = v.find("nodes");
    if (!ns->isArray()) detail::fail(kMod, "nodes not array");
    std::string prev;
    for (const auto& nv : ns->asArray()) {
        detail::strictKeys(kMod, nv, {"id", "blocked"}, "node");
        const std::string id = detail::stringField(kMod, nv, "id", "node");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "nodes not strictly sorted");
        prev = id;
        out.addNode(id);
        // Direct flag: the public setter would reject blocking
        // the auto-start before the real start is applied; the
        // start check below validates the final combination.
        if (detail::boolField(kMod, nv, "blocked", "node"))
            for (auto& nd : out.nodes_)
                if (nd.id == id) nd.blocked = true;
    }
    if (startId.empty()) {
        if (!out.nodes_.empty())
            detail::fail(kMod, "startId empty but nodes present");
    } else {
        // Direct assignment: setStart would reject a blocked
        // start, which is exactly the validation we want, but
        // the auto-start may currently be a blocked node.
        out.startId_ = startId;
        const auto& nd = out.findNode(startId);
        if (nd.blocked) detail::fail(kMod, "start node is blocked");
    }
    const auto* es = v.find("edges");
    if (!es->isArray()) detail::fail(kMod, "edges not array");
    std::string prevEdge;
    for (const auto& ev : es->asArray()) {
        detail::strictKeys(kMod, ev,
                           {"id", "aId", "bId", "cost", "required",
                            "blocked"},
                           "edge");
        const std::string id = detail::stringField(kMod, ev, "id", "edge");
        if (!prevEdge.empty() && !(prevEdge < id))
            detail::fail(kMod, "edges not strictly sorted");
        prevEdge = id;
        out.addEdge(id, detail::stringField(kMod, ev, "aId", "edge"),
                    detail::stringField(kMod, ev, "bId", "edge"),
                    detail::intField(kMod, ev, "cost", "edge"),
                    detail::boolField(kMod, ev, "required", "edge"));
        if (detail::boolField(kMod, ev, "blocked", "edge"))
            out.setEdgeBlocked(id, true);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"nodesAdded", "nodesRemoved", "edgesAdded",
                        "edgesRemoved", "queries", "rejected"},
                       "stats");
    out.stats_.nodesAdded = detail::countField(kMod, *st, "nodesAdded", "stats");
    out.stats_.nodesRemoved = detail::countField(kMod, *st, "nodesRemoved", "stats");
    out.stats_.edgesAdded = detail::countField(kMod, *st, "edgesAdded", "stats");
    out.stats_.edgesRemoved = detail::countField(kMod, *st, "edgesRemoved", "stats");
    out.stats_.queries = detail::countField(kMod, *st, "queries", "stats");
    out.stats_.rejected = detail::countField(kMod, *st, "rejected", "stats");
    return out;
}

}  // namespace lumen::core32
