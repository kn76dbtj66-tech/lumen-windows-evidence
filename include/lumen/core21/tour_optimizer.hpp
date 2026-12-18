#pragma once
// LUMEN core21 — exact travelling-salesman tour (Held-Karp DP)
// over named stops with directed, possibly missing, leg costs.
// The substrate under "visit every truss position / fixture in
// the cheapest order and prove no cheaper order exists" —
// core17 cable routing is shortest paths and a spanning tree,
// neither of which orders a visit to every stop. Pure planning
// logic, no Qt, no I/O, **no physical output** (demo mode only):
// a tour is a proposal, costs are caller-supplied units.
//
// Honesty rules:
//  * EXACT or refused: Held-Karp is O(n^2 2^n), so solve() caps
//    at kMaxExactStops and THROWS past it — it never falls back
//    to a nearest-neighbour heuristic dressed as optimal.
//  * A missing leg is forbidden, not zero and not infinity-priced
//    into the answer: if no Hamiltonian path/cycle uses only
//    existing legs, solve() returns nullopt.
//  * Ties break to the lexicographically smallest stop-id order,
//    so the answer is deterministic and reproducible.
//  * Costs are non-negative bounded integers; totals are exact
//    int64. Negative/over-bound costs, self-legs, unknown or
//    duplicate stops and cap overflows throw atomically (only
//    stats().rejected changes). Removing a stop strips its legs,
//    stated openly. verifyResult() recomputes the optimum and
//    compares — a cheaper-looking tampered tour fails.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core21 {

struct TourStats {
    std::uint64_t stopsAdded = 0, stopsRemoved = 0;
    std::uint64_t legsSet = 0, legsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct TourResult {
    // Visit order starting at the start stop; the start is NOT
    // repeated at the end even when returnToStart is true (the
    // closing leg is included in totalCost).
    std::vector<std::string> order;
    std::int64_t totalCost = 0;
    bool returnToStart = true;
    // (subset,last) DP states that held a finite value — the
    // size of the exact search actually performed.
    std::uint64_t statesExplored = 0;
};

class TourOptimizer {
public:
    static constexpr std::size_t kMaxStops = 1000;
    static constexpr std::size_t kMaxExactStops = 18;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxLegCost = 1000000000000LL;  // 1e12

    void addStop(const std::string& id);
    void removeStop(const std::string& id);  // strips its legs
    [[nodiscard]] bool hasStop(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> stopIds() const;  // sorted
    [[nodiscard]] std::size_t stopCount() const { return stops_.size(); }

    // Directed leg; re-setting an existing leg replaces its cost.
    void setCost(const std::string& from, const std::string& to,
                 std::int64_t cost);
    void setSymmetricCost(const std::string& a, const std::string& b,
                          std::int64_t cost);
    void removeCost(const std::string& from, const std::string& to);
    [[nodiscard]] std::optional<std::int64_t> cost(
        const std::string& from, const std::string& to) const;
    // All legs sorted by (from, to).
    [[nodiscard]] std::vector<std::pair<std::pair<std::string, std::string>,
                                        std::int64_t>>
    legs() const;
    [[nodiscard]] std::size_t legCount() const { return legs_.size(); }

    // Cheapest Hamiltonian path from `start` visiting every stop
    // exactly once, plus the closing leg when returnToStart.
    // nullopt when no such tour uses only existing legs. Throws
    // past kMaxExactStops instead of approximating.
    [[nodiscard]] std::optional<TourResult> solve(
        const std::string& start, bool returnToStart) const;
    // Feasibility + exact cost of a claimed order (not optimality).
    [[nodiscard]] bool verifyTour(const std::string& start,
                                  const std::vector<std::string>& order,
                                  bool returnToStart,
                                  std::int64_t claimedCost) const;
    // Full check: feasible, exact cost, and no cheaper tour (and
    // no lexicographically smaller tour at the same cost).
    [[nodiscard]] bool verifyResult(const std::string& start,
                                    const TourResult& result) const;

    void clear();
    [[nodiscard]] TourStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static TourOptimizer fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireStop(const std::string& id) const;
    std::map<std::string, bool> stops_;  // sorted ids
    std::map<std::pair<std::string, std::string>, std::int64_t> legs_;
    mutable TourStats stats_;
};

}  // namespace lumen::core21
