#pragma once
// LUMEN core23 — exact graph colouring (chromatic number).
// Substrate under "assign the fewest groups (phases, circuits,
// time slots, RF channels) so conflicting fixtures never share
// one". core22 resilience names what breaks in a network and
// core19 matching pairs endpoints; neither assigns conflict-free
// groups or proves fewer groups impossible. Exact DSATUR
// branch-and-bound over k-colourability, k ascending from a
// clique lower bound. Pure logic, no Qt, no I/O, **no physical
// output** (demo mode only): colours are caller planning labels.
//
// Honesty rules:
//  * chromaticNumber is provably minimal for the active graph
//    (blocked nodes excluded and listed) under pinned colours:
//    every smaller k was searched and refuted, never estimated
//    by a greedy pass. Search past the node cap throws instead
//    of returning a heuristic colouring labelled optimal.
//  * cliqueLowerBound is the exact maximum-clique size — a valid
//    certificate that fewer colours cannot work, but it can be
//    strictly below the chromatic number (odd cycle: 2 vs 3);
//    explain() states that gap instead of hiding it.
//  * Pinned colours are honoured exactly; two adjacent nodes
//    pinned to the same colour make the result feasible=false
//    naming the conflicting edge — pins are never recoloured
//    silently. A pin may force chromaticNumber above the
//    unpinned optimum; that is reported, not "fixed".
//  * Self-loops and duplicate edges are refused (a self-loop is
//    uncolourable by definition; refusing it at insert keeps
//    every stored graph colourable-or-pin-conflicting only).
//    Unknown/duplicate ids and cap overflows throw atomically.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core23 {

struct ColoringStats {
    std::uint64_t nodesAdded = 0, nodesRemoved = 0;
    std::uint64_t edgesAdded = 0, edgesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct ColoringNode {
    std::string id;
    bool blocked = false;   // what-if exclusion from the analysis
    std::int64_t pinned = -1;  // -1 = unpinned, else colour index
};

struct ColoringResult {
    bool feasible = true;  // false only on a pin conflict
    // Minimum colours for the active graph; 0 when no active
    // nodes (or infeasible). Colours are 0..chromaticNumber-1,
    // except a pin may sit above that range only when it forces
    // chromaticNumber = pin+1, so colours are always < it.
    std::int64_t chromaticNumber = 0;
    std::int64_t cliqueLowerBound = 0;  // exact max clique, active graph
    // (node id, colour) for every active node, sorted by id.
    std::vector<std::pair<std::string, std::int64_t>> coloring;
    std::vector<std::string> blockedNodes;  // sorted
    // Sorted endpoint pair of one pin-conflicting edge, when
    // feasible=false; empty otherwise.
    std::vector<std::string> pinConflict;
    std::uint64_t nodesVisited = 0;
};

class GraphColoring {
public:
    static constexpr std::size_t kMaxNodes = 128;
    static constexpr std::size_t kMaxEdges = 4096;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxPinnedColor = 63;
    static constexpr std::uint64_t kMaxSearchNodes = 5000000;

    void addNode(const std::string& id, bool blocked = false,
                 std::int64_t pinned = -1);
    void removeNode(const std::string& id);  // drops incident edges
    void addEdge(const std::string& a, const std::string& b);
    void removeEdge(const std::string& a, const std::string& b);
    void setBlocked(const std::string& id, bool on);
    void setPinned(const std::string& id, std::int64_t color);  // -1 clears
    [[nodiscard]] bool hasNode(const std::string& id) const;
    [[nodiscard]] bool hasEdge(const std::string& a,
                               const std::string& b) const;
    [[nodiscard]] std::vector<ColoringNode> nodes() const;  // sorted
    // Sorted endpoint pairs, each pair sorted, list sorted.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> edges() const;
    [[nodiscard]] std::size_t nodeCount() const { return nodes_.size(); }
    [[nodiscard]] std::size_t edgeCount() const { return edges_.size(); }

    // Exact minimum colouring. Deterministic DSATUR order
    // (saturation desc, active degree desc, id asc; colours
    // tried ascending), so the returned colouring reproduces.
    [[nodiscard]] ColoringResult solve() const;
    // Is `coloring` a proper colouring of exactly the active
    // nodes honouring pins, colours in 0..kMaxPinnedColor?
    // Does not claim minimality.
    [[nodiscard]] bool verifyColoring(
        const std::vector<std::pair<std::string, std::int64_t>>& coloring) const;
    // Re-solve and compare every field.
    [[nodiscard]] bool verifyResult(const ColoringResult& r) const;

    void clear();
    [[nodiscard]] ColoringStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static GraphColoring fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    ColoringNode& findNode(const std::string& id);
    const ColoringNode& findNode(const std::string& id) const;
    std::vector<ColoringNode> nodes_;  // sorted by id
    std::vector<std::pair<std::string, std::string>> edges_;  // sorted
    mutable ColoringStats stats_;
};

}  // namespace lumen::core23
