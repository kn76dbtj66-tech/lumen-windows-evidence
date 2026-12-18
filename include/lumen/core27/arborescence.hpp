#pragma once
// LUMEN core27 — exact minimum spanning arborescence (Edmonds).
// Substrate under "cheapest directed signal-distribution tree
// rooted at the console that reaches every fixture" (core17
// cable routing is the undirected spanning forest; direction
// and a root change the problem — cheapest incoming edge per
// node can form a cycle the root never reaches, which is
// exactly what Edmonds' contraction repairs; core24 Steiner
// tree is undirected with optional Steiner nodes). Polynomial
// exact algorithm, no subset cap. Pure logic, no Qt, no I/O,
// **no physical output** (demo only).
//
// Honesty rules:
//  * Infeasible means some active node is unreachable from the
//    root through available edges; those nodes are named,
//    never silently left out of the tree.
//  * Forced edges are a what-if: the result carries the
//    unforced optimum and the forced penalty beside the forced
//    cost. A forced set with indegree > 1, a directed cycle,
//    or an edge into the root throws when asserted.
//  * Ties are deterministic (edges ordered by cost, then
//    from-id, then to-id at every selection) but the tree is
//    NOT claimed to be the lexicographically smallest optimum;
//    explain() says so.
//  * Parallel edges throw: keep the cheapest run yourself
//    rather than letting the substrate guess which physical
//    cable an id-less pair means. Blocked nodes/edges are
//    excluded and listed; blocking the root throws.
//  * Duplicate/unknown ids, self-loops, negative or over-bound
//    costs, removing a node with incident edges and cap
//    overflows throw atomically.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core27 {

struct ArborescenceStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct ArbNode {
    std::string id;
    bool blocked = false;
    bool operator==(const ArbNode&) const = default;
};

struct ArbEdge {
    std::string from;
    std::string to;
    std::int64_t cost = 1;  // 0..cap
    bool blocked = false;
    bool forced = false;
    bool operator==(const ArbEdge&) const = default;
};

struct ArbTreeNode {
    std::string id;
    int depth = 0;  // root = 0
    std::optional<std::string> parent;
    bool operator==(const ArbTreeNode&) const = default;
};

struct ArborescenceResult {
    bool feasible = false;
    std::optional<std::string> root;
    std::vector<ArbEdge> chosen;      // sorted by (to, from)
    std::vector<ArbTreeNode> nodes;   // sorted by id, active only
    std::int64_t totalCost = 0;       // forced-respecting optimum
    // Optimum ignoring forced edges (blocked still honoured);
    // nullopt when even that is infeasible.
    std::optional<std::int64_t> unforcedCost;
    std::int64_t forcedPenalty = 0;   // totalCost - unforcedCost
    std::vector<std::string> blockedNodes;  // sorted
    std::vector<ArbEdge> forcedEdges;       // sorted by (to, from)
    // Active nodes unreachable from the root; non-empty exactly
    // when infeasible for reachability reasons.
    std::vector<std::string> unreachable;
    // Why infeasible, when it is: "no root set", "root blocked"
    // is impossible (throws), "unreachable nodes", or
    // "forced edges cannot be extended".
    std::string infeasibleReason;
    bool operator==(const ArborescenceResult&) const = default;
};

class Arborescence {
public:
    static constexpr std::size_t kMaxNodes = 256;
    static constexpr std::size_t kMaxEdges = 8192;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxCost = 1000000000LL;

    void addNode(const std::string& id);
    // Throws while incident edges exist; clears root if it was.
    void removeNode(const std::string& id);
    void setBlocked(const std::string& id, bool blocked);
    void addEdge(const std::string& from, const std::string& to,
                 std::int64_t cost);
    void removeEdge(const std::string& from, const std::string& to);
    void setEdgeCost(const std::string& from, const std::string& to,
                     std::int64_t cost);
    void setEdgeBlocked(const std::string& from, const std::string& to,
                        bool blocked);
    // Throws if the forced set would gain indegree > 1, a
    // directed cycle, an edge into the root, or a blocked edge.
    void setEdgeForced(const std::string& from, const std::string& to,
                       bool forced);
    void setRoot(std::optional<std::string> id);
    [[nodiscard]] std::optional<std::string> root() const {
        return root_;
    }
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] bool hasEdge(const std::string& from,
                               const std::string& to) const;
    [[nodiscard]] std::vector<ArbNode> nodes() const { return nodes_; }
    [[nodiscard]] std::vector<ArbEdge> edges() const { return edges_; }

    // Exact minimum arborescence (forced in, blocked out).
    [[nodiscard]] ArborescenceResult solve() const;
    // Is `chosen` (from,to pairs) an arborescence rooted at the
    // current root spanning exactly the active nodes, using
    // available edges, forced edges included, costing
    // `claimedCost`? No optimality claim.
    [[nodiscard]] bool verifyArborescence(
        const std::vector<std::pair<std::string, std::string>>& chosen,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(
        const ArborescenceResult& r) const;

    void clear();
    [[nodiscard]] ArborescenceStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static Arborescence fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireCost(std::int64_t c) const;
    ArbNode& findNode(const std::string& id);
    const ArbNode& findNode(const std::string& id) const;
    ArbEdge& findEdge(const std::string& from, const std::string& to);
    const ArbEdge& findEdge(const std::string& from,
                            const std::string& to) const;
    std::vector<ArbNode> nodes_;   // sorted by id
    std::vector<ArbEdge> edges_;   // sorted by (from, to)
    std::optional<std::string> root_;
    mutable ArborescenceStats stats_;
};

}  // namespace lumen::core27
