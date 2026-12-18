#pragma once
// LUMEN core26 — exact labelled graph isomorphism.
// Substrate under "is this rig the same structure as the template
// rig, and which fixture is which" (template-vs-venue patch
// comparison, duplicated truss/circuit topologies, symmetry
// counting of a rig). Earlier layers colour, dominate, cover and
// route graphs; none proves two labelled graphs identical up to
// renaming or proves that no renaming exists. Backtracking search
// pruned by joint Weisfeiler–Leman colour refinement; the first
// mapping found is the lexicographically smallest (A ids in
// order, smallest available B id first), so it is reproducible.
// Pure logic, no Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * feasible=false is a proof (exhausted search, or a named
//    structural mismatch: active counts, edge counts, label
//    multisets, a pinned pair whose labels differ) — never a
//    timeout dressed up. Past the search-node cap solve() and
//    countIsomorphisms() throw instead of guessing.
//  * Labels must match exactly; an empty label means unlabelled
//    and matches only empty. Edges are undirected; adjacency must
//    hold in both directions (non-edges map to non-edges).
//  * Pinned pairs are operator assertions the mapping must
//    honour; each node pins at most once. Blocked nodes are
//    what-if exclusions (edges incident to them are ignored,
//    listed in the result); pinning a blocked node or blocking
//    a pinned one throws.
//  * countIsomorphisms(limit) stops at the limit and says
//    truncated=true; the count is then a floor, not the total.
//  * Unknown/duplicate ids, self-loops, duplicate edges and cap
//    overflows throw atomically. Removing a node with incident
//    edges or a pin throws (detach it first).
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core26 {

enum class IsoSide { A, B };

struct IsoStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t pinsSet = 0, pinsCleared = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct IsoNode {
    std::string id;
    std::string label;   // exact-match label, empty = unlabelled
    bool blocked = false;
    bool operator==(const IsoNode&) const = default;
};

struct IsoResult {
    bool feasible = true;
    std::string infeasibleReason;  // empty when feasible
    // (A id, B id) pairs sorted by A id; empty when infeasible.
    std::vector<std::pair<std::string, std::string>> mapping;
    std::vector<std::string> blockedA;  // sorted
    std::vector<std::string> blockedB;  // sorted
    std::size_t activeA = 0, activeB = 0;
    std::size_t activeEdgesA = 0, activeEdgesB = 0;
    std::uint64_t searchNodes = 0;  // assignment attempts spent
    bool operator==(const IsoResult&) const = default;
};

struct IsoCount {
    std::uint64_t count = 0;     // mappings found (floor if truncated)
    bool truncated = false;      // stopped at the caller's limit
    std::uint64_t searchNodes = 0;
    bool operator==(const IsoCount&) const = default;
};

class GraphIsomorphism {
public:
    static constexpr std::size_t kMaxNodesPerSide = 128;
    static constexpr std::size_t kMaxEdgesPerSide = 4096;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::size_t kMaxLabelLen = 128;
    static constexpr std::uint64_t kMaxSearchNodes = 2000000;
    static constexpr std::uint64_t kMaxCountLimit = 1000000;

    void addNode(IsoSide side, const std::string& id,
                 const std::string& label = "", bool blocked = false);
    void removeNode(IsoSide side, const std::string& id);
    void setLabel(IsoSide side, const std::string& id,
                  const std::string& label);
    void setBlocked(IsoSide side, const std::string& id, bool on);
    [[nodiscard]] bool hasNode(IsoSide side, const std::string& id) const;
    [[nodiscard]] std::vector<IsoNode> nodes(IsoSide side) const;
    [[nodiscard]] std::size_t nodeCount(IsoSide side) const;

    void addEdge(IsoSide side, const std::string& a, const std::string& b);
    void removeEdge(IsoSide side, const std::string& a,
                    const std::string& b);
    [[nodiscard]] bool hasEdge(IsoSide side, const std::string& a,
                               const std::string& b) const;
    // Normalised (smaller id first), sorted.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> edges(
        IsoSide side) const;

    // Assert A node a must map to B node b.
    void pin(const std::string& a, const std::string& b);
    void unpin(const std::string& a);
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> pins()
        const;  // sorted by A id

    // Lexicographically smallest label/edge/pin-preserving
    // bijection between the active nodes, or a proven refusal.
    [[nodiscard]] IsoResult solve() const;
    // Count all such bijections, stopping at `limit`
    // (1..kMaxCountLimit) with truncated=true.
    [[nodiscard]] IsoCount countIsomorphisms(std::uint64_t limit) const;
    // Is `mapping` a bijection of the active nodes preserving
    // labels, adjacency both ways and pins? No optimality claim
    // (any valid mapping passes, not only the smallest).
    [[nodiscard]] bool verifyMapping(
        const std::vector<std::pair<std::string, std::string>>& mapping)
        const;
    [[nodiscard]] bool verifyResult(const IsoResult& r) const;

    void clear();
    [[nodiscard]] IsoStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static GraphIsomorphism fromJson(const core::json::Value& v);

private:
    struct SideData {
        std::vector<IsoNode> nodes;  // sorted by id
        std::vector<std::pair<std::string, std::string>> edges;  // sorted
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    SideData& sideRef(IsoSide side);
    const SideData& sideRef(IsoSide side) const;
    IsoNode& findNode(IsoSide side, const std::string& id);
    const IsoNode& findNode(IsoSide side, const std::string& id) const;
    SideData a_, b_;
    std::vector<std::pair<std::string, std::string>> pins_;  // by A id
    mutable IsoStats stats_;
};

}  // namespace lumen::core26
