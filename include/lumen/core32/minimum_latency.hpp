#pragma once
// LUMEN core32 — exact minimum-latency (travelling
// repairman / deliveryman) routing.
// Substrate under "one crew van leaves the depot and drops
// gear at every venue; minimise the weighted sum of arrival
// times so urgent venues are served early, not the total
// route length" (core21 tour minimises total tour length,
// core30 orienteering maximises prize under a budget, core31
// pickup-and-delivery pairs loads on one route and vehicle
// routing splits stops across capacitated vehicles; none
// prices *when* each stop is reached). Exact Held-Karp DP
// over subsets with directed, possibly missing, legs; pure
// logic, no Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * Criteria, in order: minimum sum of weight*arrivalTime
//    (no return to depot), then the lexicographically
//    smallest stop-id order. A stop pinned to a position
//    (0-based) is visited exactly there, stated openly.
//  * A missing leg is forbidden, not zero-priced. If no
//    order uses only existing legs (respecting pins) the
//    result is infeasible; active stops with no incoming
//    leg at all are listed as witness when they exist.
//  * Blocked stops need no visit and are listed; pinning a
//    blocked stop, or two stops to one position, throws.
//  * `lowerBound` is sum over stops of weight * cheapest
//    conceivable incoming leg — a floor, not the optimum;
//    `gap` is totalLatency - lowerBound. gap=0 certifies
//    optimality from the bound alone.
//  * Past the active-stop cap solve() throws rather than
//    returning a nearest-neighbour order dressed as exact.
//  * Negative/over-bound weights or leg costs, self-legs,
//    duplicate/unknown ids and cap overflows throw
//    atomically (stats().rejected only). Removing a stop
//    strips its legs; renaming the depot rewrites its legs.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core32 {

struct MinimumLatencyStats {
    std::uint64_t stopsAdded = 0, stopsRemoved = 0;
    std::uint64_t legsAdded = 0, legsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};
struct MinimumLatencyStop {
    std::string id;
    std::int64_t weight = 1;  // >= 0 urgency weight
    bool blocked = false;     // needs no visit
    std::int64_t pinnedPosition = -1;  // -1 = free, else 0-based
    bool operator==(const MinimumLatencyStop&) const = default;
};
struct MinimumLatencyLeg {
    std::string fromId, toId;  // depot or stop ids, directed
    std::int64_t cost = 1;     // >= 0 travel time
    bool operator==(const MinimumLatencyLeg&) const = default;
};
struct MinimumLatencyResult {
    bool feasible = false;
    std::string depotId;
    std::int64_t totalLatency = 0;  // sum weight*arrival
    std::int64_t travelTime = 0;    // arrival at last stop
    std::int64_t lowerBound = 0;
    std::int64_t gap = 0;  // totalLatency - lowerBound
    std::size_t stopCount = 0;  // active stops
    std::vector<std::string> order;  // visit order
    // (stopId, arrivalTime) in visit order.
    std::vector<std::pair<std::string, std::int64_t>> arrivals;
    std::vector<std::string> blockedStops;  // sorted
    // Infeasible only: active stops with no incoming leg.
    std::vector<std::string> witnessStops;  // sorted
    bool operator==(const MinimumLatencyResult&) const = default;
};

class MinimumLatency {
public:
    static constexpr std::size_t kMaxStops = 64;
    static constexpr std::size_t kMaxLegs = 4096;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxWeight = 1000000LL;
    static constexpr std::int64_t kMaxCost = 1000000000LL;
    // Held-Karp is O(n^2 2^n); past this many active stops
    // solve() throws instead of approximating.
    static constexpr std::size_t kMaxExactStops = 16;

    MinimumLatency() = default;
    explicit MinimumLatency(std::string depotId);
    // Renames the depot and rewrites legs naming it. The new
    // id must not collide with a stop id.
    void setDepot(const std::string& id);
    [[nodiscard]] std::string depot() const { return depotId_; }

    void addStop(const std::string& id, std::int64_t weight);
    void removeStop(const std::string& id);  // strips legs
    void setWeight(const std::string& id, std::int64_t weight);
    void setStopBlocked(const std::string& id, bool blocked);
    // position -1 clears the pin. Pinning requires an
    // unblocked stop and a position no other stop holds.
    void setPinnedPosition(const std::string& id,
                           std::int64_t position);
    [[nodiscard]] bool hasStop(const std::string& id) const;
    [[nodiscard]] std::vector<MinimumLatencyStop> stops() const {
        return stops_;
    }

    void addLeg(const std::string& fromId, const std::string& toId,
                std::int64_t cost);
    void removeLeg(const std::string& fromId,
                   const std::string& toId);
    void setLegCost(const std::string& fromId,
                    const std::string& toId, std::int64_t cost);
    [[nodiscard]] bool hasLeg(const std::string& fromId,
                              const std::string& toId) const;
    [[nodiscard]] std::vector<MinimumLatencyLeg> legs() const {
        return legs_;
    }

    [[nodiscard]] MinimumLatencyResult solve() const;
    // Does `order` visit every active stop exactly once
    // (pins respected, legs exist) for `claimedLatency`?
    // No optimality claim.
    [[nodiscard]] bool verifyOrder(
        const std::vector<std::string>& order,
        std::int64_t claimedLatency) const;
    [[nodiscard]] bool verifyResult(
        const MinimumLatencyResult& r) const;

    void clear();  // keeps depot
    [[nodiscard]] MinimumLatencyStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static MinimumLatency fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireNode(const std::string& id) const;
    MinimumLatencyStop& findStop(const std::string& id);
    const MinimumLatencyStop& findStop(const std::string& id) const;
    MinimumLatencyLeg& findLeg(const std::string& fromId,
                               const std::string& toId);
    const MinimumLatencyLeg& findLeg(const std::string& fromId,
                                     const std::string& toId) const;
    std::string depotId_ = "depot";
    std::vector<MinimumLatencyStop> stops_;  // sorted by id
    std::vector<MinimumLatencyLeg> legs_;    // sorted (from,to)
    mutable MinimumLatencyStats stats_;
};

}  // namespace lumen::core32
