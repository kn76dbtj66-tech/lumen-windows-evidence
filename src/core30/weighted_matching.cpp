// LUMEN core30 — exact weighted matching (see header).
#include "lumen/core30/weighted_matching.hpp"

#include <algorithm>
#include <bit>
#include <map>
#include <set>
#include <stdexcept>

#include "json_util.hpp"

namespace lumen::core30 {
namespace {
constexpr const char* kMod = "core30.weighted_matching";
std::pair<std::string, std::string> ordered(const std::string& a,
                                            const std::string& b) {
    return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
}
}  // namespace

[[noreturn]] void WeightedMatching::reject(
    const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void WeightedMatching::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
void WeightedMatching::requireWeight(std::int64_t w) const {
    if (w < -kMaxWeight || w > kMaxWeight)
        reject("weight out of bounds");
}
WeightedMatchingNode& WeightedMatching::findNode(
    const std::string& id) {
    for (auto& n : nodes_)
        if (n.id == id) return n;
    reject("unknown node '" + id + "'");
}
const WeightedMatchingNode& WeightedMatching::findNode(
    const std::string& id) const {
    for (const auto& n : nodes_)
        if (n.id == id) return n;
    reject("unknown node '" + id + "'");
}
WeightedMatchingEdge& WeightedMatching::findEdge(
    const std::string& a, const std::string& b) {
    const auto key = ordered(a, b);
    for (auto& e : edges_)
        if (e.a == key.first && e.b == key.second) return e;
    reject("unknown edge '" + a + "'-'" + b + "'");
}
const WeightedMatchingEdge& WeightedMatching::findEdge(
    const std::string& a, const std::string& b) const {
    const auto key = ordered(a, b);
    for (const auto& e : edges_)
        if (e.a == key.first && e.b == key.second) return e;
    reject("unknown edge '" + a + "'-'" + b + "'");
}
bool WeightedMatching::hasNode(const std::string& id) const {
    return std::any_of(nodes_.begin(), nodes_.end(),
                       [&](const WeightedMatchingNode& n) {
                           return n.id == id;
                       });
}
bool WeightedMatching::hasEdge(const std::string& a,
                               const std::string& b) const {
    const auto key = ordered(a, b);
    return std::any_of(edges_.begin(), edges_.end(),
                       [&](const WeightedMatchingEdge& e) {
                           return e.a == key.first &&
                                  e.b == key.second;
                       });
}
void WeightedMatching::addNode(const std::string& id) {
    requireId(id);
    if (hasNode(id)) reject("duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes) reject("node cap exceeded");
    WeightedMatchingNode n;
    n.id = id;
    nodes_.insert(std::lower_bound(nodes_.begin(), nodes_.end(), id,
                                   [](const WeightedMatchingNode& x,
                                      const std::string& v) {
                                       return x.id < v;
                                   }),
                  std::move(n));
    ++stats_.nodesAdded;
}
void WeightedMatching::removeNode(const std::string& id) {
    (void)findNode(id);
    for (const auto& e : edges_)
        if (e.a == id || e.b == id)
            reject("node '" + id + "' still has incident edges");
    nodes_.erase(std::remove_if(nodes_.begin(), nodes_.end(),
                                [&](const WeightedMatchingNode& n) {
                                    return n.id == id;
                                }),
                 nodes_.end());
    ++stats_.nodesRemoved;
}
void WeightedMatching::setBlocked(const std::string& id, bool blocked) {
    WeightedMatchingNode& n = findNode(id);
    if (blocked)
        for (const auto& e : edges_)
            if (e.forced && (e.a == id || e.b == id))
                reject("node '" + id +
                       "' is in a forced pair; unforce first");
    n.blocked = blocked;
}
void WeightedMatching::addEdge(const std::string& a,
                               const std::string& b,
                               std::int64_t weight) {
    requireWeight(weight);
    if (a == b) reject("self-loop on '" + a + "'");
    (void)findNode(a);
    (void)findNode(b);
    if (hasEdge(a, b)) reject("duplicate edge '" + a + "'-'" + b + "'");
    if (edges_.size() >= kMaxEdges) reject("edge cap exceeded");
    WeightedMatchingEdge e;
    const auto key = ordered(a, b);
    e.a = key.first;
    e.b = key.second;
    e.weight = weight;
    edges_.insert(
        std::lower_bound(edges_.begin(), edges_.end(), e,
                         [](const WeightedMatchingEdge& x,
                            const WeightedMatchingEdge& y) {
                             return std::tie(x.a, x.b) <
                                    std::tie(y.a, y.b);
                         }),
        std::move(e));
    ++stats_.edgesAdded;
}
void WeightedMatching::removeEdge(const std::string& a,
                                  const std::string& b) {
    (void)findEdge(a, b);
    const auto key = ordered(a, b);
    edges_.erase(std::remove_if(edges_.begin(), edges_.end(),
                                [&](const WeightedMatchingEdge& e) {
                                    return e.a == key.first &&
                                           e.b == key.second;
                                }),
                 edges_.end());
    ++stats_.edgesRemoved;
}
void WeightedMatching::setWeight(const std::string& a,
                                 const std::string& b,
                                 std::int64_t weight) {
    requireWeight(weight);
    findEdge(a, b).weight = weight;
}
void WeightedMatching::setForcedPair(const std::string& a,
                                     const std::string& b,
                                     bool forced) {
    WeightedMatchingEdge& e = findEdge(a, b);
    if (forced && !e.forced) {
        if (findNode(e.a).blocked || findNode(e.b).blocked)
            reject("cannot force a pair with a blocked node");
        for (const auto& other : edges_)
            if (other.forced &&
                (other.a == e.a || other.b == e.a ||
                 other.a == e.b || other.b == e.b))
                reject("endpoint already in a forced pair");
    }
    e.forced = forced;
}
void WeightedMatching::clear() {
    stats_.nodesRemoved += nodes_.size();
    stats_.edgesRemoved += edges_.size();
    nodes_.clear();
    edges_.clear();
}

WeightedMatchingResult WeightedMatching::solve() const {
    ++stats_.queries;
    WeightedMatchingResult r;
    r.feasible = true;
    std::map<std::string, std::size_t> activeIdx;
    std::vector<std::string> active;
    for (const auto& n : nodes_) {
        if (n.blocked) {
            r.blockedNodes.push_back(n.id);
        } else {
            activeIdx[n.id] = active.size();
            active.push_back(n.id);
        }
    }
    r.nodeCount = active.size();
    std::set<std::string> forcedNodes;
    std::int64_t forcedWeight = 0;
    for (const auto& e : edges_) {
        if (!activeIdx.count(e.a) || !activeIdx.count(e.b)) continue;
        ++r.edgeCount;
        if (e.forced) {
            forcedNodes.insert(e.a);
            forcedNodes.insert(e.b);
            forcedWeight += e.weight;
            r.pairs.push_back({e.a, e.b, e.weight, true});
        }
    }
    r.forcedNodes.assign(forcedNodes.begin(), forcedNodes.end());
    // Free nodes: active and not forced-paired, in id order.
    std::vector<std::string> freeIds;
    std::map<std::string, std::size_t> freeIdx;
    for (const auto& id : active)
        if (!forcedNodes.count(id)) {
            freeIdx[id] = freeIds.size();
            freeIds.push_back(id);
        }
    const std::size_t m = freeIds.size();
    if (m > kMaxFreeNodes)
        throw std::invalid_argument(
            std::string(kMod) +
            ": free-node cap exceeded; refusing to approximate");
    // w[i][j] with a presence flag (weights may be negative).
    std::vector<std::vector<std::int64_t>> w(
        m, std::vector<std::int64_t>(m, 0));
    std::vector<std::vector<char>> has(m, std::vector<char>(m, 0));
    std::vector<std::int64_t> bestIncident(m, 0);
    for (const auto& e : edges_) {
        auto ia = freeIdx.find(e.a), ib = freeIdx.find(e.b);
        if (ia == freeIdx.end() || ib == freeIdx.end()) continue;
        w[ia->second][ib->second] = w[ib->second][ia->second] =
            e.weight;
        has[ia->second][ib->second] = has[ib->second][ia->second] = 1;
        bestIncident[ia->second] =
            std::max(bestIncident[ia->second], e.weight);
        bestIncident[ib->second] =
            std::max(bestIncident[ib->second], e.weight);
    }
    std::int64_t incidentSum = 0;
    for (auto v : bestIncident) incidentSum += std::max<std::int64_t>(v, 0);
    r.upperBound = forcedWeight + incidentSum / 2;
    // dp[mask] = optimum over exactly the free nodes in mask.
    // Always >= 0 (leave everyone unmatched), so -1 = uncomputed.
    const std::size_t states = std::size_t{1} << m;
    std::vector<std::int64_t> dp(states, 0);
    for (std::size_t mask = 1; mask < states; ++mask) {
        ++r.searchNodes;
        const std::size_t i = static_cast<std::size_t>(
            std::countr_zero(mask));
        const std::size_t rest = mask & ~(std::size_t{1} << i);
        std::int64_t best = dp[rest];  // i unmatched
        for (std::size_t j = 0; j < m; ++j) {
            if (!(rest & (std::size_t{1} << j)) || !has[i][j])
                continue;
            best = std::max(
                best, w[i][j] + dp[rest & ~(std::size_t{1} << j)]);
        }
        dp[mask] = best;
    }
    const std::size_t full = states - 1;
    const std::int64_t freeOpt = dp[full];
    r.totalWeight = forcedWeight + freeOpt;
    r.gap = r.upperBound - r.totalWeight;
    // Lex smallest partner vector: decide free nodes in id
    // order; "" (unmatched) first, then partners ascending.
    std::size_t remaining = full;
    std::vector<char> decided(m, 0);
    for (std::size_t i = 0; i < m; ++i) {
        if (decided[i]) continue;
        decided[i] = 1;
        const std::size_t rest = remaining & ~(std::size_t{1} << i);
        const std::int64_t target = dp[remaining];
        if (dp[rest] == target) {
            r.unmatched.push_back(freeIds[i]);
            remaining = rest;
            continue;
        }
        bool placed = false;
        for (std::size_t j = 0; j < m && !placed; ++j) {
            if (!(rest & (std::size_t{1} << j)) || !has[i][j])
                continue;
            const std::size_t rest2 = rest & ~(std::size_t{1} << j);
            if (w[i][j] + dp[rest2] == target) {
                decided[j] = 1;
                const auto key = ordered(freeIds[i], freeIds[j]);
                r.pairs.push_back({key.first, key.second, w[i][j],
                                   false});
                remaining = rest2;
                placed = true;
            }
        }
        if (!placed)
            throw std::logic_error(std::string(kMod) +
                                   ": internal reconstruction failure");
    }
    std::sort(r.pairs.begin(), r.pairs.end(),
              [](const WeightedMatchingResult::Pair& x,
                 const WeightedMatchingResult::Pair& y) {
                  return std::tie(x.a, x.b) < std::tie(y.a, y.b);
              });
    std::sort(r.unmatched.begin(), r.unmatched.end());
    return r;
}

bool WeightedMatching::verifyMatching(
    const std::vector<std::pair<std::string, std::string>>& pairs,
    std::int64_t claimedWeight) const {
    std::set<std::string> used;
    std::set<std::pair<std::string, std::string>> given;
    std::int64_t total = 0;
    for (const auto& [a, b] : pairs) {
        if (a == b || !hasNode(a) || !hasNode(b)) return false;
        if (findNode(a).blocked || findNode(b).blocked) return false;
        if (!used.insert(a).second || !used.insert(b).second)
            return false;
        if (!hasEdge(a, b)) return false;
        given.insert(ordered(a, b));
        total += findEdge(a, b).weight;
    }
    for (const auto& e : edges_)
        if (e.forced && !given.count({e.a, e.b})) return false;
    return total == claimedWeight;
}
bool WeightedMatching::verifyResult(
    const WeightedMatchingResult& r) const {
    return solve() == r;
}
std::string WeightedMatching::explain() const {
    return "Exact maximum-weight matching on a general graph: "
           "pair active nodes so total pairing weight is "
           "provably maximal (forced pairs always taken, blocked "
           "nodes excluded, negative edges avoided unless "
           "forced). Ties take the lexicographically smallest "
           "partner vector with unmatched sorting first. "
           "upperBound is forced weight plus half the summed "
           "best incident weights — a ceiling; gap=0 certifies "
           "optimality from the bound alone. Past the free-node "
           "cap solve() throws instead of approximating. "
           "Planning only: nothing is patched or transmitted.";
}

core::json::Value WeightedMatching::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core30-matching/1"));
    json::Value ns(json::Value::Array{});
    for (const auto& n : nodes_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(n.id));
        o.set("blocked", json::Value(n.blocked));
        ns.push(std::move(o));
    }
    root.set("nodes", std::move(ns));
    json::Value es(json::Value::Array{});
    for (const auto& e : edges_) {
        json::Value o(json::Value::Object{});
        o.set("a", json::Value(e.a));
        o.set("b", json::Value(e.b));
        o.set("weight", detail::num(e.weight));
        o.set("forced", json::Value(e.forced));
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
WeightedMatching WeightedMatching::fromJson(
    const core::json::Value& v) {
    detail::strictKeys(kMod, v, {"format", "nodes", "edges", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core30-matching/1")
        detail::fail(kMod, "bad format");
    WeightedMatching out;
    const auto* ns = v.find("nodes");
    if (!ns->isArray()) detail::fail(kMod, "nodes not array");
    std::string prev;
    for (const auto& nv : ns->asArray()) {
        detail::strictKeys(kMod, nv, {"id", "blocked"}, "node");
        const std::string id =
            detail::stringField(kMod, nv, "id", "node");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "nodes not strictly sorted");
        prev = id;
        out.addNode(id);
        if (detail::boolField(kMod, nv, "blocked", "node"))
            out.setBlocked(id, true);
    }
    const auto* es = v.find("edges");
    if (!es->isArray()) detail::fail(kMod, "edges not array");
    std::pair<std::string, std::string> prevEdge;
    bool firstEdge = true;
    for (const auto& ev : es->asArray()) {
        detail::strictKeys(kMod, ev, {"a", "b", "weight", "forced"},
                           "edge");
        const std::string a = detail::stringField(kMod, ev, "a", "edge");
        const std::string b = detail::stringField(kMod, ev, "b", "edge");
        if (!(a < b)) detail::fail(kMod, "edge endpoints not ordered");
        if (!firstEdge && !(prevEdge < std::make_pair(a, b)))
            detail::fail(kMod, "edges not strictly sorted");
        firstEdge = false;
        prevEdge = {a, b};
        out.addEdge(a, b, detail::intField(kMod, ev, "weight", "edge"));
        if (detail::boolField(kMod, ev, "forced", "edge"))
            out.setForcedPair(a, b, true);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"nodesAdded", "nodesRemoved", "edgesAdded",
                        "edgesRemoved", "queries", "rejected"},
                       "stats");
    WeightedMatchingStats s;
    s.nodesAdded = detail::countField(kMod, *st, "nodesAdded", "stats");
    s.nodesRemoved =
        detail::countField(kMod, *st, "nodesRemoved", "stats");
    s.edgesAdded = detail::countField(kMod, *st, "edgesAdded", "stats");
    s.edgesRemoved =
        detail::countField(kMod, *st, "edgesRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.nodesAdded - s.nodesRemoved != out.nodes_.size() ||
        s.edgesAdded - s.edgesRemoved != out.edges_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core30
