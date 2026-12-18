#pragma once
// LUMEN core27 — exact weighted minimum feedback vertex set.
// Substrate under "fewest/cheapest cues to bypass so the
// dependency graph has no directed cycle left" (core6 dag
// assumes acyclicity; core23/24/25 choose vertices for
// colouring/domination/independence, none breaks cycles).
// Exact DP over vertex subsets: a kept set is acyclic iff it
// can be peeled sink by sink. Pure logic, no Qt, no I/O, **no
// physical output** (demo only).
//
// Honesty rules:
//  * A self-loop is a cycle of length one: its vertex must be
//    removed, or the result is infeasible if it is pinned
//    must-keep. Self-loops are accepted by addEdge precisely
//    because they mean something here.
//  * must-keep pins are operator assertions. If the pinned
//    vertices alone contain a directed cycle the result is
//    feasible=false with a concrete witness cycle, never a
//    removal set that quietly drops a pin.
//  * `lowerBound` sums, over a greedy packing of vertex-
//    disjoint directed cycles, the cheapest vertex in each —
//    a floor, not the optimum; `gap` states the distance.
//  * Ties take the lexicographically smallest sorted removal
//    list. Blocked vertices (and incident edges) are excluded
//    and listed. Past 22 active vertices solve() throws
//    rather than approximating.
//  * Duplicate edges, unknown endpoints, removing a vertex
//    with incident edges, pinning+blocking conflicts and cap
//    overflows throw atomically.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core27 {

struct FeedbackStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct FeedbackNode {
    std::string id;
    std::int64_t weight = 1;  // removal cost, 1..cap
    bool blocked = false;
    bool mustKeep = false;
    bool operator==(const FeedbackNode&) const = default;
};

struct FeedbackResult {
    bool feasible = false;
    std::vector<std::string> removal;  // sorted
    std::int64_t removalWeight = 0;
    std::vector<std::string> kept;     // sorted, active only
    std::int64_t keptWeight = 0;
    std::int64_t lowerBound = 0;       // disjoint-cycle floor
    std::int64_t gap = 0;              // removalWeight - bound
    bool alreadyAcyclic = false;       // removal empty & feasible
    std::vector<std::string> blockedNodes;  // sorted
    std::vector<std::string> mustKeepNodes; // sorted
    // Infeasible only: a directed cycle using must-keep
    // vertices only, in edge order (last links back to first;
    // a self-loop is a single-element cycle).
    std::vector<std::string> witnessCycle;
    bool operator==(const FeedbackResult&) const = default;
};

class FeedbackVertexSet {
public:
    static constexpr std::size_t kMaxNodes = 64;
    static constexpr std::size_t kMaxEdges = 4096;
    static constexpr std::size_t kMaxActive = 22;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxWeight = 1000000LL;

    void addNode(const std::string& id, std::int64_t weight = 1);
    // Throws while incident edges exist.
    void removeNode(const std::string& id);
    void setWeight(const std::string& id, std::int64_t weight);
    void setBlocked(const std::string& id, bool blocked);
    void setMustKeep(const std::string& id, bool mustKeep);
    void addEdge(const std::string& from, const std::string& to);
    void removeEdge(const std::string& from, const std::string& to);
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] bool hasEdge(const std::string& from,
                               const std::string& to) const;
    [[nodiscard]] std::vector<FeedbackNode> nodes() const {
        return nodes_;
    }
    [[nodiscard]] std::vector<std::pair<std::string, std::string>>
    edges() const {
        return edges_;
    }

    // Exact minimum-weight removal set (must-keep honoured,
    // blocked excluded).
    [[nodiscard]] FeedbackResult solve() const;
    // Does removing exactly `removal` (distinct active,
    // non-pinned vertices) leave an acyclic graph, with weights
    // summing to `claimedWeight`? No optimality claim.
    [[nodiscard]] bool verifyRemoval(
        const std::vector<std::string>& removal,
        std::int64_t claimedWeight) const;
    [[nodiscard]] bool verifyResult(const FeedbackResult& r) const;

    void clear();
    [[nodiscard]] FeedbackStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static FeedbackVertexSet fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireWeight(std::int64_t w) const;
    FeedbackNode& findNode(const std::string& id);
    const FeedbackNode& findNode(const std::string& id) const;
    std::vector<FeedbackNode> nodes_;  // sorted by id
    // Sorted (from,to) pairs; self-loops allowed.
    std::vector<std::pair<std::string, std::string>> edges_;
    mutable FeedbackStats stats_;
};

}  // namespace lumen::core27
