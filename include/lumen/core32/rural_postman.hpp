#pragma once
// LUMEN core32 — exact rural postman problem.
// Substrate under "the cable-check crew must physically walk
// these required runs (truss spans, FOH snake paths) at
// least once and return to base; other paths may be walked
// as connectors, so find the cheapest closed walk covering
// every required run" (core29 route inspection must traverse
// *every* edge, core24 Steiner tree connects terminals with
// a tree, core21 tour visits stops; none covers a required
// edge subset with a closed walk over optional connectors).
// Exact Dijkstra over (covered-required-mask, node) states
// on an undirected multigraph; pure logic, no Qt, no I/O,
// **no physical output** (demo only).
//
// Honesty rules:
//  * Criteria, in order: minimum total walk cost, then
//    fewest traversed edges, then the lexicographically
//    smallest edge-id sequence. The fewest-edges criterion
//    is what makes the tie-break well-defined when zero-cost
//    optional edges exist (no infinite zero loops).
//  * Parallel edges are distinct by id. A required
//    self-loop is covered by traversing it in place.
//    Optional edges may be traversed any number of times
//    or never; required edges at least once.
//  * Blocked edges/nodes are unusable and listed. A required
//    edge cannot be blocked, and the start node cannot be
//    blocked; those conflicts throw. If some required edge
//    lies outside the start node's usable component the
//    result is infeasible with those edges as witness.
//  * `lowerBound` is the sum of required-edge costs (each
//    traversed at least once) — a floor, not the optimum;
//    `gap` is totalCost - lowerBound. gap=0 certifies
//    optimality from the bound alone.
//  * Past the required-edge cap solve() throws rather than
//    returning a greedy walk dressed as exact.
//  * Negative/over-bound costs, duplicate/unknown ids and
//    cap overflows throw atomically (stats().rejected only).
//    Removing a node strips its incident edges; removing
//    the start node throws until another start is chosen.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core32 {

struct RuralPostmanStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};
struct RuralPostmanNode {
    std::string id;
    bool blocked = false;  // unusable
    bool operator==(const RuralPostmanNode&) const = default;
};
struct RuralPostmanEdge {
    std::string id;
    std::string aId, bId;      // undirected; aId==bId = loop
    std::int64_t cost = 1;     // >= 0
    bool required = false;     // must be traversed >= once
    bool blocked = false;      // unusable (never if required)
    bool operator==(const RuralPostmanEdge&) const = default;
};
struct RuralPostmanResult {
    bool feasible = false;
    std::string startId;
    std::int64_t totalCost = 0;
    std::int64_t requiredCost = 0;  // sum of required costs
    std::int64_t lowerBound = 0;    // == requiredCost
    std::int64_t gap = 0;           // totalCost - lowerBound
    std::size_t requiredCount = 0;
    std::vector<std::string> tourEdges;  // edge ids in walk order
    // Node ids visited: start, then after each edge; the
    // last entry is the start again (closed walk).
    std::vector<std::string> tourNodes;
    std::vector<std::string> blockedEdges;  // sorted
    std::vector<std::string> blockedNodes;  // sorted
    // Infeasible only: required edges outside the start
    // node's usable component.
    std::vector<std::string> witnessEdges;  // sorted
    bool operator==(const RuralPostmanResult&) const = default;
};

class RuralPostman {
public:
    static constexpr std::size_t kMaxNodes = 64;
    static constexpr std::size_t kMaxEdges = 256;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxCost = 1000000000LL;
    // State space is 2^required * nodes; past this many
    // required edges solve() throws instead of approximating.
    static constexpr std::size_t kMaxExactRequired = 16;

    RuralPostman() = default;
    void addNode(const std::string& id);
    // Strips incident edges. Removing the start node throws.
    void removeNode(const std::string& id);
    void setNodeBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] std::vector<RuralPostmanNode> nodes() const {
        return nodes_;
    }

    // The first node added becomes the start until changed.
    void setStart(const std::string& id);
    [[nodiscard]] std::string start() const { return startId_; }

    void addEdge(const std::string& id, const std::string& aId,
                 const std::string& bId, std::int64_t cost,
                 bool required);
    void removeEdge(const std::string& id);
    void setEdgeCost(const std::string& id, std::int64_t cost);
    void setEdgeRequired(const std::string& id, bool required);
    void setEdgeBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasEdge(const std::string& id) const;
    [[nodiscard]] std::vector<RuralPostmanEdge> edges() const {
        return edges_;
    }

    [[nodiscard]] RuralPostmanResult solve() const;
    // Does `tourEdges` form a closed walk from the start
    // over usable edges covering every required edge, for
    // `claimedCost`? No optimality claim.
    [[nodiscard]] bool verifyTour(
        const std::vector<std::string>& tourEdges,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(const RuralPostmanResult& r) const;

    void clear();
    [[nodiscard]] RuralPostmanStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static RuralPostman fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    RuralPostmanNode& findNode(const std::string& id);
    const RuralPostmanNode& findNode(const std::string& id) const;
    RuralPostmanEdge& findEdge(const std::string& id);
    const RuralPostmanEdge& findEdge(const std::string& id) const;
    std::string startId_;  // "" until first node
    std::vector<RuralPostmanNode> nodes_;  // sorted by id
    std::vector<RuralPostmanEdge> edges_;  // sorted by id
    mutable RuralPostmanStats stats_;
};

}  // namespace lumen::core32
