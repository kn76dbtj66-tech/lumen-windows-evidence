#pragma once
// LUMEN core18 — exact max-flow / min-cut over a named graph.
// Capacity planning questions a shortest path cannot answer:
// "how much can actually get from FOH to the stage boxes through
// these links, and which links are the bottleneck?" Dinic's
// algorithm over integer capacities, with the min cut read off
// the residual graph. Pure logic, no Qt, no I/O, **no physical
// output**: a flow is a planning figure in caller-supplied units
// (Mbps, watts, channels), never a transmission (demo mode only).
//
// Honesty rules:
//  * Capacities are positive integers <= 1e12, at most 200k edges,
//    so every flow/cut figure is exact int64 — no floating point
//    anywhere in the answer.
//  * A limited run (maxFlow with a limit below the true maximum)
//    says so: complete=false and NO min cut is claimed, because
//    a partial flow proves no cut. An unlimited run always
//    returns a cut whose capacity equals the flow value, and
//    verifyCut() re-checks that certificate independently.
//  * Unreachable sink is a flow of exactly 0 with the reachable
//    side as cut — a real answer, not an error. Unknown nodes,
//    source == sink, self-loops, non-positive/oversize capacity
//    and cap overflows throw atomically (stats().rejected only).
//  * Parallel edges are distinct (two cables between the same
//    boxes); directed edges only carry flow their way. Blocked
//    edges/nodes are excluded from queries (what-if a link dies)
//    but stay in the graph and in JSON.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core18 {

struct FlowStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct FlowEdgeInfo {
    std::uint64_t id = 0;
    std::string from, to;
    std::int64_t capacity = 0;
    bool blocked = false;
};

struct FlowResult {
    std::int64_t value = 0;       // flow actually pushed
    bool complete = true;         // false: stopped at caller's limit
    // Per-edge flow, only edges carrying > 0, ascending id.
    std::vector<std::pair<std::uint64_t, std::int64_t>> edgeFlows;
    // Min-cut certificate, present iff complete: source side of
    // the cut (sorted, includes source, excludes sink), the
    // unblocked edges crossing it, and their total capacity,
    // which equals value. Blocked edges never appear in a cut:
    // they carry nothing and prove nothing about capacity.
    std::optional<std::vector<std::string>> cutSourceSide;
    std::vector<std::uint64_t> cutEdgeIds;
    std::optional<std::int64_t> cutCapacity;
    std::uint64_t phases = 0;  // Dinic blocking-flow phases run
};

class MaxFlow {
public:
    static constexpr std::size_t kMaxNodes = 100000;
    static constexpr std::size_t kMaxEdges = 200000;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxCapacity = 1000000000000LL;  // 1e12

    void addNode(const std::string& id);
    // Refuses while edges touch the node (remove them first) so
    // an edge can never dangle.
    void removeNode(const std::string& id);
    void setNodeBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] bool nodeBlocked(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> nodeIds() const;  // sorted
    [[nodiscard]] std::size_t nodeCount() const { return nodes_.size(); }

    // Returns the new edge id (monotonic, never reused).
    std::uint64_t addEdge(const std::string& from, const std::string& to,
                          std::int64_t capacity);
    void removeEdge(std::uint64_t id);
    void setEdgeBlocked(std::uint64_t id, bool blocked);
    [[nodiscard]] std::optional<FlowEdgeInfo> edge(std::uint64_t id) const;
    [[nodiscard]] std::vector<FlowEdgeInfo> edges() const;  // by id
    [[nodiscard]] std::size_t edgeCount() const { return edges_.size(); }
    void clear();

    // Exact maximum flow source -> sink. Blocked nodes/edges are
    // excluded; a blocked source/sink throws (asking flow through
    // a node you blocked is a caller bug, not a 0).
    [[nodiscard]] FlowResult maxFlow(const std::string& source,
                                     const std::string& sink) const;
    // Same, stopping once `limit` units flow (limit > 0). If the
    // true maximum is <= limit the result is complete with cut.
    [[nodiscard]] FlowResult maxFlowLimited(const std::string& source,
                                            const std::string& sink,
                                            std::int64_t limit) const;
    // Independent certificate check: edge flows respect capacity
    // and conservation at every node but source/sink, net outflow
    // equals value, and (when complete) the cut is a real
    // source/sink separation whose crossing capacity is value.
    [[nodiscard]] bool verifyResult(const std::string& source,
                                    const std::string& sink,
                                    const FlowResult& result) const;
    [[nodiscard]] const FlowStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core18-maxflow/1. Strict: sorted unique nodes, edge
    // ids strictly increasing and below nextEdgeId, no dangling
    // or self edges, capacities in range, stats identities
    // nodesAdded-nodesRemoved == nodeCount (likewise edges).
    [[nodiscard]] core::json::Value toJson() const;
    static MaxFlow fromJson(const core::json::Value& v);

private:
    struct Node {
        bool blocked = false;
    };
    struct Edge {
        std::string from, to;
        std::int64_t capacity = 0;
        bool blocked = false;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    [[nodiscard]] FlowResult run(const std::string& source,
                                 const std::string& sink,
                                 std::int64_t limit) const;

    std::map<std::string, Node> nodes_;
    std::map<std::uint64_t, Edge> edges_;
    std::uint64_t nextEdgeId_ = 1;
    mutable FlowStats stats_;
};

}  // namespace lumen::core18
