#pragma once
// LUMEN core30 — exact maximum-weight matching, general graph.
// Substrate under "pair fixtures/cues into stereo pairs, mirrored
// looks or shared circuits so the total pairing benefit is as
// large as provably possible, leaving a fixture unpaired when
// every pairing would hurt" (core19 bipartite matching is
// unweighted and two-sided, core25 independent set picks vertices,
// core29 max cut bipartitions; none pairs up vertices of one
// general graph by weight, and odd cycles make this genuinely
// non-bipartite). Exact subset DP over the free active nodes;
// the lexicographically smallest optimal partner vector is then
// built node by node, each choice certified by the DP table.
// Pure logic, no Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * Ties: maximum total weight, then the lexicographically
//    smallest partner vector in node-id order, where "" (left
//    unmatched) sorts before any partner id — ties prefer
//    leaving the earliest node unpaired. Stated, not hidden.
//  * Negative-weight edges are never chosen freely; a forced
//    pair is always taken, even at negative weight. Blocked
//    nodes are excluded (incident edges vanish) and listed.
//    Force/block conflicts throw atomically.
//  * `upperBound` is forced weight plus half the sum of each
//    free node's best positive incident weight, floored — a
//    ceiling, not the optimum; `gap` states the distance.
//    gap=0 certifies optimality from the bound alone.
//  * Past the free-node cap solve() throws rather than
//    returning a greedy pairing dressed as exact.
//  * Self-loops, duplicate edges/nodes, unknown ids, removing
//    a node with incident edges, over-bound weights and cap
//    overflows throw atomically (stats().rejected only).
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core30 {

struct WeightedMatchingStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct WeightedMatchingNode {
    std::string id;
    bool blocked = false;
    bool operator==(const WeightedMatchingNode&) const = default;
};

struct WeightedMatchingEdge {
    std::string a, b;  // a < b
    std::int64_t weight = 1;  // may be negative (avoid pairing)
    bool forced = false;      // must be in the matching
    bool operator==(const WeightedMatchingEdge&) const = default;
};

struct WeightedMatchingResult {
    bool feasible = false;  // always true for a valid model
    std::int64_t totalWeight = 0;
    std::int64_t upperBound = 0;  // see header; a ceiling
    std::int64_t gap = 0;         // upperBound - totalWeight
    std::size_t nodeCount = 0;    // active nodes
    std::size_t edgeCount = 0;    // active edges
    struct Pair {
        std::string a, b;  // a < b
        std::int64_t weight = 0;
        bool forced = false;
        bool operator==(const Pair&) const = default;
    };
    std::vector<Pair> pairs;               // sorted by (a, b)
    std::vector<std::string> unmatched;    // active, sorted
    std::vector<std::string> blockedNodes; // sorted
    std::vector<std::string> forcedNodes;  // sorted, active
    std::uint64_t searchNodes = 0;         // DP states evaluated
    bool operator==(const WeightedMatchingResult&) const = default;
};

class WeightedMatching {
public:
    static constexpr std::size_t kMaxNodes = 128;
    static constexpr std::size_t kMaxEdges = 8192;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxWeight = 1000000LL;
    // Exact subset DP is O(2^m); past this many free (active,
    // not forced-paired) nodes solve() throws.
    static constexpr std::size_t kMaxFreeNodes = 22;

    WeightedMatching() = default;
    void addNode(const std::string& id);
    // Throws if the node still has incident edges.
    void removeNode(const std::string& id);
    // Blocking a node in a forced pair throws.
    void setBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] std::vector<WeightedMatchingNode> nodes() const {
        return nodes_;
    }

    void addEdge(const std::string& a, const std::string& b,
                 std::int64_t weight);
    // Removing a forced edge also unforces it (stated openly).
    void removeEdge(const std::string& a, const std::string& b);
    void setWeight(const std::string& a, const std::string& b,
                   std::int64_t weight);
    // Forcing requires the edge to exist, both endpoints active
    // and neither already in another forced pair.
    void setForcedPair(const std::string& a, const std::string& b,
                       bool forced);
    [[nodiscard]] bool hasEdge(const std::string& a,
                               const std::string& b) const;
    [[nodiscard]] std::vector<WeightedMatchingEdge> edges() const {
        return edges_;
    }

    [[nodiscard]] WeightedMatchingResult solve() const;
    // Is `pairs` a matching over active nodes containing every
    // forced pair, using only existing edges, with total weight
    // `claimedWeight`? No optimality claim.
    [[nodiscard]] bool verifyMatching(
        const std::vector<std::pair<std::string, std::string>>& pairs,
        std::int64_t claimedWeight) const;
    [[nodiscard]] bool verifyResult(
        const WeightedMatchingResult& r) const;

    void clear();  // nodes and edges
    [[nodiscard]] WeightedMatchingStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static WeightedMatching fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireWeight(std::int64_t w) const;
    WeightedMatchingNode& findNode(const std::string& id);
    const WeightedMatchingNode& findNode(const std::string& id) const;
    WeightedMatchingEdge& findEdge(const std::string& a,
                                   const std::string& b);
    const WeightedMatchingEdge& findEdge(const std::string& a,
                                         const std::string& b) const;
    std::vector<WeightedMatchingNode> nodes_;  // sorted by id
    std::vector<WeightedMatchingEdge> edges_;  // sorted by (a, b)
    mutable WeightedMatchingStats stats_;
};

}  // namespace lumen::core30
