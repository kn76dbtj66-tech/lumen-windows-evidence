#include "lumen/core17/cable_router.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <queue>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace lumen::core17 {
namespace {
namespace json = core::json;

void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject())
        throw std::invalid_argument(std::string(what) + ": not an object");
    std::set<std::string> seen;
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (!seen.insert(k).second)
            throw std::invalid_argument(std::string(what) +
                                        ": duplicate key '" + k + "'");
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known)
            throw std::invalid_argument(std::string(what) +
                                        ": unknown key '" + k + "'");
    }
}
std::uint64_t countField(const json::Value& v, const char* key,
                         const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
bool boolField(const json::Value& v, const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isBool())
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return f->asBool();
}
std::string stringField(const json::Value& v, const char* key,
                        const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isString())
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return f->asString();
}
json::Value num(std::uint64_t x) { return json::Value(static_cast<double>(x)); }
bool validId(const std::string& id) {
    return !id.empty() && id.size() <= CableRouter::kMaxIdLen;
}
bool validCost(double c) {
    return std::isfinite(c) && c > 0.0 && c <= CableRouter::kMaxCost;
}
}  // namespace

[[noreturn]] void CableRouter::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}

void CableRouter::requireNode(const std::string& id) const {
    if (!validId(id)) reject("CableRouter: invalid node id");
    if (nodes_.find(id) == nodes_.end())
        reject("CableRouter: unknown node '" + id + "'");
}

void CableRouter::addNode(const std::string& id) {
    if (!validId(id)) reject("CableRouter: invalid node id");
    if (nodes_.count(id)) reject("CableRouter: duplicate node '" + id + "'");
    if (nodes_.size() >= kMaxNodes) reject("CableRouter: node cap reached");
    nodes_.emplace(id, Node{});
    ++stats_.nodesAdded;
}

std::size_t CableRouter::removeNode(const std::string& id) {
    requireNode(id);
    std::size_t removed = 0;
    for (auto it = edges_.begin(); it != edges_.end();) {
        if (it->second.a == id || it->second.b == id) {
            it = edges_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    nodes_.erase(id);
    ++stats_.nodesRemoved;
    stats_.edgesRemoved += removed;
    return removed;
}

bool CableRouter::hasNode(const std::string& id) const {
    return validId(id) && nodes_.count(id) != 0;
}

std::vector<std::string> CableRouter::nodeIds() const {
    std::vector<std::string> out;
    out.reserve(nodes_.size());
    for (const auto& [id, node] : nodes_) {
        (void)node;
        out.push_back(id);
    }
    return out;
}

std::uint64_t CableRouter::addEdge(const std::string& a, const std::string& b,
                                   double cost, bool directed) {
    requireNode(a);
    requireNode(b);
    if (a == b) reject("CableRouter: self-loop edge");
    if (!validCost(cost))
        reject("CableRouter: cost must be finite, > 0, <= 1e9");
    if (edges_.size() >= kMaxEdges) reject("CableRouter: edge cap reached");
    const std::uint64_t id = nextEdgeId_++;
    edges_.emplace(id, Edge{a, b, cost, directed, false});
    ++stats_.edgesAdded;
    return id;
}

void CableRouter::removeEdge(std::uint64_t edgeId) {
    if (edges_.erase(edgeId) == 0)
        reject("CableRouter: unknown edge id");
    ++stats_.edgesRemoved;
}

void CableRouter::setNodeBlocked(const std::string& id, bool blocked) {
    requireNode(id);
    if (nodes_[id].blocked != blocked) {
        nodes_[id].blocked = blocked;
        ++stats_.blockChanges;
    }
}

void CableRouter::setEdgeBlocked(std::uint64_t edgeId, bool blocked) {
    auto it = edges_.find(edgeId);
    if (it == edges_.end()) reject("CableRouter: unknown edge id");
    if (it->second.blocked != blocked) {
        it->second.blocked = blocked;
        ++stats_.blockChanges;
    }
}

bool CableRouter::isNodeBlocked(const std::string& id) const {
    requireNode(id);
    return nodes_.at(id).blocked;
}

bool CableRouter::isEdgeBlocked(std::uint64_t edgeId) const {
    auto it = edges_.find(edgeId);
    if (it == edges_.end()) reject("CableRouter: unknown edge id");
    return it->second.blocked;
}

CableRouter::Graph CableRouter::buildGraph() const {
    Graph g;
    g.ids.reserve(nodes_.size());
    for (const auto& [id, node] : nodes_) {
        if (node.blocked) continue;
        g.index[id] = static_cast<int>(g.ids.size());
        g.ids.push_back(id);
    }
    g.adj.assign(g.ids.size(), {});
    for (const auto& [eid, e] : edges_) {
        if (e.blocked) continue;
        auto ia = g.index.find(e.a);
        auto ib = g.index.find(e.b);
        if (ia == g.index.end() || ib == g.index.end()) continue;
        g.adj[ia->second].push_back({ib->second, eid, e.cost});
        if (!e.directed) g.adj[ib->second].push_back({ia->second, eid, e.cost});
    }
    for (auto& list : g.adj)
        std::sort(list.begin(), list.end(), [](const Graph::Adj& x,
                                               const Graph::Adj& y) {
            if (x.to != y.to) return x.to < y.to;
            return x.edgeId < y.edgeId;
        });
    return g;
}

std::optional<Route> CableRouter::dijkstra(
    const Graph& g, int source, int target,
    const std::vector<int>& bannedNodes,
    const std::vector<std::uint64_t>& bannedEdges) const {
    const std::unordered_set<int> bannedN(bannedNodes.begin(),
                                          bannedNodes.end());
    const std::unordered_set<std::uint64_t> bannedE(bannedEdges.begin(),
                                                    bannedEdges.end());
    const int n = static_cast<int>(g.ids.size());
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<double> dist(n, inf);
    std::vector<int> prevNode(n, -1);
    std::vector<std::uint64_t> prevEdge(n, 0);
    using Item = std::pair<double, int>;  // (dist, node index): tie by id
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
    dist[source] = 0.0;
    pq.emplace(0.0, source);
    while (!pq.empty()) {
        const auto [d, u] = pq.top();
        pq.pop();
        if (d > dist[u]) continue;
        if (u == target) break;
        for (const auto& a : g.adj[u]) {
            if (bannedN.count(a.to) || bannedE.count(a.edgeId)) continue;
            const double nd = d + a.cost;
            if (nd < dist[a.to] - 1e-12) {
                dist[a.to] = nd;
                prevNode[a.to] = u;
                prevEdge[a.to] = a.edgeId;
                pq.emplace(nd, a.to);
            }
        }
    }
    if (dist[target] == inf) return std::nullopt;
    Route route;
    route.totalCost = dist[target];
    for (int cur = target; cur != source; cur = prevNode[cur]) {
        if (cur < 0) return std::nullopt;  // cannot happen
        route.nodes.push_back(g.ids[cur]);
        route.edgeIds.push_back(prevEdge[cur]);
    }
    route.nodes.push_back(g.ids[source]);
    std::reverse(route.nodes.begin(), route.nodes.end());
    std::reverse(route.edgeIds.begin(), route.edgeIds.end());
    return route;
}

std::optional<Route> CableRouter::shortestPath(
    const std::string& source, const std::string& target) const {
    requireNode(source);
    requireNode(target);
    ++stats_.queries;
    if (nodes_.at(source).blocked || nodes_.at(target).blocked)
        return std::nullopt;
    if (source == target) return Route{{source}, {}, 0.0};
    const Graph g = buildGraph();
    return dijkstra(g, g.index.at(source), g.index.at(target), {}, {});
}

std::vector<Route> CableRouter::kShortestPaths(const std::string& source,
                                               const std::string& target,
                                               std::size_t k) const {
    requireNode(source);
    requireNode(target);
    if (k == 0 || k > kMaxK) reject("CableRouter: k must be 1..32");
    ++stats_.queries;
    std::vector<Route> accepted;
    if (nodes_.at(source).blocked || nodes_.at(target).blocked)
        return accepted;
    if (source == target) {
        accepted.push_back(Route{{source}, {}, 0.0});
        return accepted;
    }
    const Graph g = buildGraph();
    const int src = g.index.at(source);
    const int dst = g.index.at(target);
    auto first = dijkstra(g, src, dst, {}, {});
    if (!first) return accepted;
    accepted.push_back(*first);
    // Yen's algorithm over node sequences. Banning a deviation
    // bans EVERY parallel edge for that hop, so a same-conduit
    // parallel run cannot resurface as a "different" route.
    auto routeLess = [](const Route& x, const Route& y) {
        if (x.totalCost != y.totalCost) return x.totalCost < y.totalCost;
        if (x.nodes != y.nodes) return x.nodes < y.nodes;
        return x.edgeIds < y.edgeIds;
    };
    std::set<Route, decltype(routeLess)> candidates(routeLess);
    std::set<std::vector<std::string>> seen;
    seen.insert(first->nodes);
    for (std::size_t kk = 1; kk < k; ++kk) {
        const Route& prevRoute = accepted.back();
        std::vector<double> prefix(prevRoute.nodes.size(), 0.0);
        for (std::size_t i = 0; i < prevRoute.edgeIds.size(); ++i)
            prefix[i + 1] = prefix[i] + edges_.at(prevRoute.edgeIds[i]).cost;
        for (std::size_t spur = 0; spur + 1 < prevRoute.nodes.size();
             ++spur) {
            const std::string& spurNode = prevRoute.nodes[spur];
            std::vector<int> bannedNodes;
            for (std::size_t i = 0; i < spur; ++i)
                bannedNodes.push_back(g.index.at(prevRoute.nodes[i]));
            std::vector<std::uint64_t> bannedEdges;
            for (const Route& r : accepted) {
                if (r.nodes.size() <= spur + 1 ||
                    !std::equal(prevRoute.nodes.begin(),
                                prevRoute.nodes.begin() + spur + 1,
                                r.nodes.begin()))
                    continue;
                const std::string& nextNode = r.nodes[spur + 1];
                for (const auto& [eid, e] : edges_) {
                    const bool forward = e.a == spurNode && e.b == nextNode;
                    const bool backward = !e.directed && e.b == spurNode &&
                                          e.a == nextNode;
                    if (forward || backward) bannedEdges.push_back(eid);
                }
            }
            auto spurRoute = dijkstra(g, g.index.at(spurNode), dst,
                                      bannedNodes, bannedEdges);
            if (!spurRoute) continue;
            Route total;
            total.nodes.assign(prevRoute.nodes.begin(),
                               prevRoute.nodes.begin() + spur + 1);
            total.nodes.insert(total.nodes.end(),
                               spurRoute->nodes.begin() + 1,
                               spurRoute->nodes.end());
            total.edgeIds.assign(prevRoute.edgeIds.begin(),
                                 prevRoute.edgeIds.begin() + spur);
            total.edgeIds.insert(total.edgeIds.end(),
                                 spurRoute->edgeIds.begin(),
                                 spurRoute->edgeIds.end());
            total.totalCost = prefix[spur] + spurRoute->totalCost;
            if (seen.insert(total.nodes).second)
                candidates.insert(std::move(total));
        }
        if (candidates.empty()) break;
        auto it = candidates.begin();
        accepted.push_back(*it);
        candidates.erase(it);
    }
    std::sort(accepted.begin(), accepted.end(), routeLess);
    return accepted;
}

std::vector<std::pair<std::string, std::optional<double>>>
CableRouter::distancesFrom(const std::string& source) const {
    requireNode(source);
    ++stats_.queries;
    std::vector<std::pair<std::string, std::optional<double>>> out;
    out.reserve(nodes_.size());
    if (nodes_.at(source).blocked) {
        for (const auto& [id, node] : nodes_) {
            (void)node;
            out.emplace_back(id, std::nullopt);
        }
        return out;
    }
    const Graph g = buildGraph();
    const int n = static_cast<int>(g.ids.size());
    const double inf = std::numeric_limits<double>::infinity();
    std::vector<double> dist(n, inf);
    using Item = std::pair<double, int>;
    std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
    const int src = g.index.at(source);
    dist[src] = 0.0;
    pq.emplace(0.0, src);
    while (!pq.empty()) {
        const auto [d, u] = pq.top();
        pq.pop();
        if (d > dist[u]) continue;
        for (const auto& a : g.adj[u]) {
            const double nd = d + a.cost;
            if (nd < dist[a.to] - 1e-12) {
                dist[a.to] = nd;
                pq.emplace(nd, a.to);
            }
        }
    }
    for (const auto& [id, node] : nodes_) {
        (void)node;
        auto it = g.index.find(id);
        if (it == g.index.end() || dist[it->second] == inf) {
            out.emplace_back(id, std::nullopt);
        } else {
            out.emplace_back(id, dist[it->second]);
        }
    }
    return out;
}

std::vector<std::string> CableRouter::reachableFrom(
    const std::string& source) const {
    std::vector<std::string> out;
    for (const auto& [id, d] : distancesFrom(source))
        if (d) out.push_back(id);
    return out;
}

SpanningForest CableRouter::minimumSpanningForest() const {
    ++stats_.queries;
    SpanningForest result;
    std::unordered_map<std::string, int> index;
    for (const auto& [id, node] : nodes_)
        if (!node.blocked) {
            index[id] = static_cast<int>(index.size());
            ++result.nodesCovered;
        }
    std::vector<int> parent(result.nodesCovered);
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int x) {
        int root = x;
        while (parent[root] != root) root = parent[root];
        while (parent[x] != root) {
            const int next = parent[x];
            parent[x] = root;
            x = next;
        }
        return root;
    };
    std::vector<std::pair<double, std::uint64_t>> order;
    for (const auto& [eid, e] : edges_) {
        if (e.directed) {
            ++result.directedExcluded;
            continue;
        }
        if (e.blocked) continue;
        if (nodes_.at(e.a).blocked || nodes_.at(e.b).blocked) continue;
        order.emplace_back(e.cost, eid);
    }
    std::sort(order.begin(), order.end());
    for (const auto& [cost, eid] : order) {
        const Edge& e = edges_.at(eid);
        const int ra = find(index.at(e.a));
        const int rb = find(index.at(e.b));
        if (ra == rb) continue;
        parent[ra] = rb;
        result.edgeIds.push_back(eid);
        result.totalCost += cost;
    }
    std::set<int> roots;
    for (std::size_t i = 0; i < parent.size(); ++i)
        roots.insert(find(static_cast<int>(i)));
    result.components = roots.size();
    return result;
}

bool CableRouter::verify() const {
    if (nodes_.size() > kMaxNodes || edges_.size() > kMaxEdges) return false;
    for (const auto& [id, node] : nodes_) {
        (void)node;
        if (!validId(id)) return false;
    }
    std::uint64_t prevId = 0;
    for (const auto& [eid, e] : edges_) {
        if (eid == 0 || eid <= prevId || eid >= nextEdgeId_) return false;
        prevId = eid;
        if (e.a == e.b || !validCost(e.cost)) return false;
        if (!nodes_.count(e.a) || !nodes_.count(e.b)) return false;
    }
    if (nextEdgeId_ == 0) return false;
    if (stats_.nodesRemoved > stats_.nodesAdded ||
        stats_.nodesAdded - stats_.nodesRemoved != nodes_.size())
        return false;
    if (stats_.edgesRemoved > stats_.edgesAdded ||
        stats_.edgesAdded - stats_.edgesRemoved != edges_.size())
        return false;
    return true;
}

std::string CableRouter::explain() const {
    return "CableRouter: exact Dijkstra/Yen/Kruskal over " +
           std::to_string(nodes_.size()) + " nodes / " +
           std::to_string(edges_.size()) +
           " edges with caller-supplied costs. Routes and trees are "
           "planning proposals only: they say nothing about voltage "
           "drop, cable rating, bend radius or code compliance, and "
           "nothing is transmitted or energised (demo mode). Blocked "
           "nodes/edges are excluded from every query; unreachable "
           "is reported as such, never as a zero-cost route.";
}

core::json::Value CableRouter::toJson() const {
    json::Value::Array nodes;
    for (const auto& [id, node] : nodes_) {
        json::Value::Object o;
        o.emplace_back("id", json::Value(id));
        o.emplace_back("blocked", json::Value(node.blocked));
        nodes.emplace_back(json::Value(std::move(o)));
    }
    json::Value::Array edges;
    for (const auto& [eid, e] : edges_) {
        json::Value::Object o;
        o.emplace_back("id", num(eid));
        o.emplace_back("a", json::Value(e.a));
        o.emplace_back("b", json::Value(e.b));
        o.emplace_back("cost", json::Value(e.cost));
        o.emplace_back("directed", json::Value(e.directed));
        o.emplace_back("blocked", json::Value(e.blocked));
        edges.emplace_back(json::Value(std::move(o)));
    }
    json::Value::Object stats;
    stats.emplace_back("nodesAdded", num(stats_.nodesAdded));
    stats.emplace_back("nodesRemoved", num(stats_.nodesRemoved));
    stats.emplace_back("edgesAdded", num(stats_.edgesAdded));
    stats.emplace_back("edgesRemoved", num(stats_.edgesRemoved));
    stats.emplace_back("blockChanges", num(stats_.blockChanges));
    stats.emplace_back("queries", num(stats_.queries));
    stats.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core17-router/1"));
    root.emplace_back("nodes", json::Value(std::move(nodes)));
    root.emplace_back("edges", json::Value(std::move(edges)));
    root.emplace_back("nextEdgeId", num(nextEdgeId_));
    root.emplace_back("stats", json::Value(std::move(stats)));
    return json::Value(std::move(root));
}

CableRouter CableRouter::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "nodes", "edges", "nextEdgeId", "stats"},
               "router");
    if (stringField(v, "format", "router") != "lumen-core17-router/1")
        throw std::invalid_argument("router: bad format");
    const auto* nodes = v.find("nodes");
    const auto* edges = v.find("edges");
    if (!nodes || !nodes->isArray() || !edges || !edges->isArray())
        throw std::invalid_argument("router: bad nodes/edges");
    if (nodes->asArray().size() > kMaxNodes ||
        edges->asArray().size() > kMaxEdges)
        throw std::invalid_argument("router: over cap");
    CableRouter r;
    std::string prevNode;
    for (const auto& nv : nodes->asArray()) {
        strictKeys(nv, {"id", "blocked"}, "router.node");
        const std::string id = stringField(nv, "id", "router.node");
        if (!validId(id) || (!prevNode.empty() && id <= prevNode))
            throw std::invalid_argument("router: nodes not strictly sorted");
        prevNode = id;
        r.nodes_[id] = Node{boolField(nv, "blocked", "router.node")};
    }
    std::uint64_t prevEdge = 0;
    for (const auto& ev : edges->asArray()) {
        strictKeys(ev, {"id", "a", "b", "cost", "directed", "blocked"},
                   "router.edge");
        const std::uint64_t eid = countField(ev, "id", "router.edge");
        if (eid == 0 || eid <= prevEdge)
            throw std::invalid_argument("router: edge ids not increasing");
        prevEdge = eid;
        Edge e;
        e.a = stringField(ev, "a", "router.edge");
        e.b = stringField(ev, "b", "router.edge");
        const auto* cost = ev.find("cost");
        if (!cost || !cost->isNumber() || !validCost(cost->asNumber()))
            throw std::invalid_argument("router: bad edge cost");
        e.cost = cost->asNumber();
        e.directed = boolField(ev, "directed", "router.edge");
        e.blocked = boolField(ev, "blocked", "router.edge");
        if (e.a == e.b || !r.nodes_.count(e.a) || !r.nodes_.count(e.b))
            throw std::invalid_argument("router: dangling/self edge");
        r.edges_[eid] = e;
    }
    r.nextEdgeId_ = countField(v, "nextEdgeId", "router");
    if (r.nextEdgeId_ == 0 || r.nextEdgeId_ <= prevEdge)
        throw std::invalid_argument("router: nextEdgeId not past edges");
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("router: missing stats");
    strictKeys(*st,
               {"nodesAdded", "nodesRemoved", "edgesAdded", "edgesRemoved",
                "blockChanges", "queries", "rejected"},
               "router.stats");
    r.stats_.nodesAdded = countField(*st, "nodesAdded", "router.stats");
    r.stats_.nodesRemoved = countField(*st, "nodesRemoved", "router.stats");
    r.stats_.edgesAdded = countField(*st, "edgesAdded", "router.stats");
    r.stats_.edgesRemoved = countField(*st, "edgesRemoved", "router.stats");
    r.stats_.blockChanges = countField(*st, "blockChanges", "router.stats");
    r.stats_.queries = countField(*st, "queries", "router.stats");
    r.stats_.rejected = countField(*st, "rejected", "router.stats");
    if (!r.verify())
        throw std::invalid_argument("router: stats identities broken");
    return r;
}

}  // namespace lumen::core17
