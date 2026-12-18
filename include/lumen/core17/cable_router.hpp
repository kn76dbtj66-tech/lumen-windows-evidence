#pragma once
// LUMEN core17 — exact cable-run routing over a named graph.
// The planning substrate under "how do I get DMX/power/fibre from
// FOH to that truss, what is the backup route, and what is the
// cheapest tree that reaches everything": Dijkstra shortest path,
// Yen K shortest loopless paths, single-source distances and a
// Kruskal minimum spanning forest. Pure logic, no Qt, no I/O, no
// physical output (demo mode only).
//
// Honesty rules:
//  * Costs are caller-supplied lengths/weights. A route is a
//    planning proposal only: it says nothing about voltage drop,
//    cable rating, bend radius or code compliance, and explain()
//    states that. Nothing is transmitted or energised.
//  * Answers are EXACT for the graph as given (positive costs,
//    Dijkstra/Yen/Kruskal), not heuristic: kShortestPaths returns
//    the true K cheapest loopless routes in nondecreasing cost
//    order, and the spanning forest is a true minimum. When fewer
//    than K routes exist, fewer are returned — never padded with
//    repeats or cyclic walks.
//  * Unreachable is nullopt / an empty list, never a fabricated
//    zero-cost route. A blocked node/edge is excluded from every
//    query (what-if planning); blocking the source or target makes
//    the query unreachable, it does not silently unblock.
//  * Unknown ids, duplicate nodes, self-loops, non-positive or
//    non-finite costs and cap overflows throw atomically; a
//    throwing call changes nothing except stats().rejected.
//  * Directed edges are honoured by routing queries but EXCLUDED
//    from the spanning forest (a tree needs undirected runs); the
//    exclusion count is reported in the result, not hidden.
#include <cstddef>
#include <map>
#include <unordered_map>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core17 {

struct RouterStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t blockChanges = 0, queries = 0, rejected = 0;
};

struct Route {
    std::vector<std::string> nodes;       // source .. target inclusive
    std::vector<std::uint64_t> edgeIds;   // nodes.size()-1 entries
    double totalCost = 0.0;
    [[nodiscard]] std::size_t hops() const { return edgeIds.size(); }
};

struct SpanningForest {
    std::vector<std::uint64_t> edgeIds;   // sorted by (cost, id) pick order
    double totalCost = 0.0;
    std::size_t components = 0;           // among unblocked nodes
    std::size_t nodesCovered = 0;         // unblocked nodes
    std::size_t directedExcluded = 0;     // directed edges not considered
};

class CableRouter {
public:
    static constexpr std::size_t kMaxNodes = 100000;
    static constexpr std::size_t kMaxEdges = 500000;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr double kMaxCost = 1e9;
    static constexpr std::size_t kMaxK = 32;

    CableRouter() = default;

    void addNode(const std::string& id);
    // Removes the node and every incident edge; returns how many
    // edges went with it. Throws on unknown id.
    std::size_t removeNode(const std::string& id);
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] std::size_t nodeCount() const { return nodes_.size(); }
    [[nodiscard]] std::size_t edgeCount() const { return edges_.size(); }
    [[nodiscard]] std::vector<std::string> nodeIds() const;  // sorted

    // Parallel edges between the same pair are allowed (two runs
    // in one conduit are still two runs); ids are monotonic from 1
    // and never reused. Returns the new edge id.
    std::uint64_t addEdge(const std::string& a, const std::string& b,
                          double cost, bool directed = false);
    void removeEdge(std::uint64_t edgeId);  // throws on unknown id

    void setNodeBlocked(const std::string& id, bool blocked);
    void setEdgeBlocked(std::uint64_t edgeId, bool blocked);
    [[nodiscard]] bool isNodeBlocked(const std::string& id) const;
    [[nodiscard]] bool isEdgeBlocked(std::uint64_t edgeId) const;

    // Exact cheapest route; nullopt when unreachable or an endpoint
    // is blocked. source==target is the zero-cost single-node route
    // (unless blocked). Throws on unknown endpoint.
    [[nodiscard]] std::optional<Route> shortestPath(
        const std::string& source, const std::string& target) const;
    // Up to k (1..kMaxK) cheapest loopless routes, nondecreasing
    // cost, ties broken by node sequence so results are
    // reproducible. Routes are distinct by NODE sequence: a
    // parallel run in the same conduit is not a diverse backup
    // route, so each hop uses its cheapest parallel edge.
    // Fewer than k when fewer exist.
    [[nodiscard]] std::vector<Route> kShortestPaths(
        const std::string& source, const std::string& target,
        std::size_t k) const;
    // (node, exact distance or nullopt) for every node, sorted by
    // id. Blocked nodes report nullopt; a blocked source reaches
    // nothing, not even itself.
    [[nodiscard]] std::vector<std::pair<std::string, std::optional<double>>>
    distancesFrom(const std::string& source) const;
    [[nodiscard]] std::vector<std::string> reachableFrom(
        const std::string& source) const;  // sorted, includes source

    [[nodiscard]] SpanningForest minimumSpanningForest() const;

    // Internal consistency (endpoints exist, ids monotonic, stats
    // identities). True for any router built through this API.
    [[nodiscard]] bool verify() const;
    [[nodiscard]] const RouterStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core17-router/1. Strict: unknown/duplicate keys,
    // unsorted or duplicate node ids, non-increasing edge ids,
    // dangling endpoints, self-loops, bad costs, nextEdgeId not
    // past every edge id, and broken stats identities all throw.
    [[nodiscard]] core::json::Value toJson() const;
    static CableRouter fromJson(const core::json::Value& v);

private:
    struct Node {
        bool blocked = false;
    };
    struct Edge {
        std::string a, b;
        double cost = 0.0;
        bool directed = false;
        bool blocked = false;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void requireNode(const std::string& id) const;
    // Indexed snapshot of the unblocked graph, built once per
    // query (Yen runs many spur searches over the same graph).
    struct Graph {
        std::vector<std::string> ids;  // index -> node id, sorted
        std::unordered_map<std::string, int> index;
        struct Adj {
            int to;
            std::uint64_t edgeId;
            double cost;
        };
        std::vector<std::vector<Adj>> adj;
    };
    Graph buildGraph() const;
    // Dijkstra over a snapshot with extra banned node indices /
    // edge ids (Yen spur searches). Endpoints must be in-graph.
    std::optional<Route> dijkstra(
        const Graph& g, int source, int target,
        const std::vector<int>& bannedNodes,
        const std::vector<std::uint64_t>& bannedEdges) const;

    std::map<std::string, Node> nodes_;
    std::map<std::uint64_t, Edge> edges_;
    std::uint64_t nextEdgeId_ = 1;
    mutable RouterStats stats_;
};

}  // namespace lumen::core17
