#pragma once
// LUMEN core30 — exact orienteering (prize-collecting route).
// Substrate under "one operator/crew has a fixed time budget
// before doors; which focus positions / checks can they visit,
// in what order, collecting the most total importance, and
// which must be skipped" (core21 tour visits *every* stop at
// minimum cost, core29 route inspection traverses every edge,
// core22 knapsack selects under budgets but orders nothing;
// none chooses an ordered subset under a travel-time budget).
// Exact Held-Karp style subset DP over completion times; the
// lexicographically smallest optimal route is then built stop
// by stop, each choice certified against the DP table. Pure
// logic, no Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * Criteria, in order: maximum collected prize within the
//    budget, then minimum travel time, then the
//    lexicographically smallest route (stop-id sequence; a
//    route that is a prefix of another is smaller).
//  * Legs are directed; a missing leg is forbidden, not zero
//    and not infinity-priced into the answer. The route starts
//    at startId and ends at endId: "" anywhere, startId back
//    at the start (empty route costs 0), or a stop, which is
//    then visited last and collects its prize. Blocked stops
//    cannot be visited and are listed; forced stops must be
//    visited. Force/block/end conflicts throw atomically.
//  * If the forced stops (plus a stop end) cannot be covered
//    within budget the result is infeasible with a witness:
//    the exact minimum covering time, or -1 when no covering
//    route exists at any time (missing legs).
//  * `upperBound` is the total active prize — a ceiling, not
//    the optimum; `gap` is the uncollected prize. gap=0
//    certifies every active stop can be visited in budget.
//  * Past the active-stop cap solve() throws rather than
//    returning a greedy route dressed as exact.
//  * Negative/over-bound prizes, leg costs or budget, self
//    legs, duplicate/unknown ids and cap overflows throw
//    atomically (stats().rejected only). Removing a stop
//    strips its legs and clears it as end, stated openly.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core30 {

struct OrienteeringStats {
    std::uint64_t stopsAdded = 0, stopsRemoved = 0;
    std::uint64_t legsAdded = 0, legsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct OrienteeringStop {
    std::string id;
    std::int64_t prize = 1;  // >= 0 importance collected on visit
    bool blocked = false;
    bool forced = false;  // must be visited
    bool operator==(const OrienteeringStop&) const = default;
};

struct OrienteeringLeg {
    std::string from, to;      // startId or stop ids, from != to
    std::int64_t cost = 1;     // >= 0 travel time, directed
    bool operator==(const OrienteeringLeg&) const = default;
};

struct OrienteeringResult {
    bool feasible = false;
    std::int64_t prize = 0;
    std::int64_t travelTime = 0;   // includes the end leg
    std::int64_t budget = 0;
    std::int64_t upperBound = 0;   // total active prize
    std::int64_t gap = 0;          // upperBound - prize
    std::size_t stopCount = 0;     // active stops
    std::string startId;
    std::string endId;             // "" = finish anywhere
    // Visited stops in visit order (a stop end is last).
    std::vector<std::string> route;
    std::vector<std::string> unvisitedStops;  // active, sorted
    std::vector<std::string> blockedStops;    // sorted
    std::vector<std::string> forcedStops;     // sorted, active
    // Infeasible only: stops that had to be covered, and the
    // exact minimum covering time (-1 = unreachable at all).
    std::vector<std::string> witnessStops;    // sorted
    std::int64_t witnessTime = 0;
    bool operator==(const OrienteeringResult&) const = default;
};

class Orienteering {
public:
    static constexpr std::size_t kMaxStops = 64;
    static constexpr std::size_t kMaxLegs = 8192;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxPrize = 1000000LL;
    static constexpr std::int64_t kMaxLegCost = 1000000000LL;
    static constexpr std::int64_t kMaxBudget = 1000000000000LL;
    // Exact subset DP is O(m^2 2^m); past this many active
    // stops (excluding a stop end) solve() throws.
    static constexpr std::size_t kMaxExactStops = 16;

    Orienteering() = default;
    // Start must be set before stops/legs use it as an endpoint
    // distinct from stops; changing it once legs exist throws.
    void setStart(const std::string& id);
    [[nodiscard]] std::string startId() const { return startId_; }
    // "" finish anywhere, startId return, or an active stop.
    void setEnd(const std::string& id);
    [[nodiscard]] std::string endId() const { return endId_; }
    void setBudget(std::int64_t budget);
    [[nodiscard]] std::int64_t budget() const { return budget_; }

    void addStop(const std::string& id, std::int64_t prize);
    // Strips incident legs; clears end if this stop was the end.
    void removeStop(const std::string& id);
    void setPrize(const std::string& id, std::int64_t prize);
    void setBlocked(const std::string& id, bool blocked);
    void setForced(const std::string& id, bool forced);
    [[nodiscard]] bool hasStop(const std::string& id) const;
    [[nodiscard]] std::vector<OrienteeringStop> stops() const {
        return stops_;
    }

    void addLeg(const std::string& from, const std::string& to,
                std::int64_t cost);
    void removeLeg(const std::string& from, const std::string& to);
    void setLegCost(const std::string& from, const std::string& to,
                    std::int64_t cost);
    [[nodiscard]] bool hasLeg(const std::string& from,
                              const std::string& to) const;
    [[nodiscard]] std::vector<OrienteeringLeg> legs() const {
        return legs_;
    }

    [[nodiscard]] OrienteeringResult solve() const;
    // Is `route` a legal visit order (legs exist, end rule,
    // forced covered, no blocked/duplicate stop) within budget
    // collecting `claimedPrize` in `claimedTime`? No optimality
    // claim.
    [[nodiscard]] bool verifyRoute(
        const std::vector<std::string>& route,
        std::int64_t claimedPrize, std::int64_t claimedTime) const;
    [[nodiscard]] bool verifyResult(
        const OrienteeringResult& r) const;

    void clear();  // stops, legs, start/end, budget
    [[nodiscard]] OrienteeringStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static Orienteering fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireEndpoint(const std::string& id) const;
    OrienteeringStop& findStop(const std::string& id);
    const OrienteeringStop& findStop(const std::string& id) const;
    OrienteeringLeg& findLeg(const std::string& from,
                             const std::string& to);
    const OrienteeringLeg& findLeg(const std::string& from,
                                   const std::string& to) const;
    std::string startId_;
    std::string endId_;
    std::int64_t budget_ = 0;
    std::vector<OrienteeringStop> stops_;  // sorted by id
    std::vector<OrienteeringLeg> legs_;    // sorted by (from, to)
    mutable OrienteeringStats stats_;
};

}  // namespace lumen::core30
