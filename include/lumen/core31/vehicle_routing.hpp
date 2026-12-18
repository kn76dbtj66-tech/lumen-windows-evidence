#pragma once
// LUMEN core31 — exact capacitated vehicle routing (CVRP).
// Substrate under "split tonight's deliveries / focus calls
// between the available vans or crew, each route within its
// load capacity, every stop served exactly once, at minimum
// total travel cost" (core21 tour is a single uncapacitated
// route, core30 orienteering is one budgeted route that may
// skip stops, core31 pickup-delivery pairs events on one
// vehicle; none partitions stops over capacity-limited
// routes). Exact Held-Karp route costs per stop subset plus
// exact set-partition DP over subsets; routes are then built
// one by one in canonical order, each certified against the
// DP table. Pure logic, no Qt, no I/O, **no physical
// output** (demo only).
//
// Honesty rules:
//  * Criteria, in order: minimum total cost, then fewest
//    routes, then the lexicographically smallest canonical
//    route list (each route a stop-id sequence, routes
//    sorted lexicographically, lists compared elementwise).
//  * Legs are directed; a missing leg is forbidden, not
//    zero and not infinity-priced into the answer. Every
//    route starts at the depot (startId) and, unless
//    returnToDepot is off, ends back there. Blocked stops
//    are excluded and listed; every active stop is served
//    exactly once. maxRoutes 0 means unlimited.
//  * Infeasibility is witnessed, never hidden: stops whose
//    demand exceeds capacity ("capacity"), stops no route
//    can reach ("unreachable", witnessMinRoutes -1), or a
//    maxRoutes below the exact minimum route count
//    ("routes", witnessMinRoutes = that minimum).
//  * `lowerBound` sums, per stop, the cheapest incoming leg
//    from the depot or another stop — a floor, not the
//    optimum; `gap` is cost - lowerBound. gap=0 certifies
//    optimality from the bound alone.
//  * Past the active-stop cap solve() throws rather than
//    returning a greedy split dressed as exact.
//  * Negative/over-bound demands, leg costs, capacity or
//    maxRoutes, self legs, duplicate/unknown ids and cap
//    overflows throw atomically (stats().rejected only).
//    Removing a stop strips its legs, stated openly.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core31 {

struct VehicleRoutingStats {
    std::uint64_t stopsAdded = 0, stopsRemoved = 0;
    std::uint64_t legsAdded = 0, legsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct VehicleRoutingStop {
    std::string id;
    std::int64_t demand = 1;  // >= 0 load taken on its route
    bool blocked = false;
    bool operator==(const VehicleRoutingStop&) const = default;
};

struct VehicleRoutingLeg {
    std::string from, to;   // depot or stop ids, from != to
    std::int64_t cost = 1;  // >= 0 travel cost, directed
    bool operator==(const VehicleRoutingLeg&) const = default;
};

struct VehicleRoutingResult {
    bool feasible = false;
    std::int64_t cost = 0;        // all routes, incl. returns
    std::int64_t lowerBound = 0;  // per-stop incoming floor
    std::int64_t gap = 0;         // cost - lowerBound
    std::int64_t capacity = 0;
    std::size_t maxRoutes = 0;    // 0 = unlimited
    bool returnToDepot = true;
    std::size_t stopCount = 0;    // active stops
    std::string startId;
    // Canonical: routes sorted lexicographically.
    std::vector<std::vector<std::string>> routes;
    std::vector<std::int64_t> routeLoads;  // parallel to routes
    std::vector<std::string> blockedStops;  // sorted
    // Infeasible only: "capacity" / "unreachable" / "routes"
    // with the witness stops and, for "routes", the exact
    // minimum route count (-1 when unreachable at all).
    std::string witnessKind;
    std::vector<std::string> witnessStops;  // sorted
    std::int64_t witnessMinRoutes = 0;
    bool operator==(const VehicleRoutingResult&) const = default;
};

class VehicleRouting {
public:
    static constexpr std::size_t kMaxStops = 64;
    static constexpr std::size_t kMaxLegs = 8192;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxDemand = 1000000LL;
    static constexpr std::int64_t kMaxLegCost = 1000000000LL;
    static constexpr std::int64_t kMaxCapacity = 1000000000LL;
    static constexpr std::size_t kMaxRouteLimit = 64;
    // Exact subset DP is O(3^m)-ish; past this many active
    // stops solve() throws.
    static constexpr std::size_t kMaxExactStops = 12;

    VehicleRouting() = default;
    // Depot must be set before legs use it; changing it once
    // legs exist throws. A stop id may not equal the depot.
    void setStart(const std::string& id);
    [[nodiscard]] std::string startId() const { return startId_; }
    void setCapacity(std::int64_t capacity);
    [[nodiscard]] std::int64_t capacity() const { return capacity_; }
    void setMaxRoutes(std::size_t maxRoutes);  // 0 = unlimited
    [[nodiscard]] std::size_t maxRoutes() const {
        return maxRoutes_;
    }
    void setReturnToDepot(bool on);
    [[nodiscard]] bool returnToDepot() const {
        return returnToDepot_;
    }

    void addStop(const std::string& id, std::int64_t demand);
    void removeStop(const std::string& id);  // strips its legs
    void setDemand(const std::string& id, std::int64_t demand);
    void setBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasStop(const std::string& id) const;
    [[nodiscard]] std::vector<VehicleRoutingStop> stops() const {
        return stops_;
    }

    void addLeg(const std::string& from, const std::string& to,
                std::int64_t cost);
    void removeLeg(const std::string& from, const std::string& to);
    void setLegCost(const std::string& from, const std::string& to,
                    std::int64_t cost);
    [[nodiscard]] bool hasLeg(const std::string& from,
                              const std::string& to) const;
    [[nodiscard]] std::vector<VehicleRoutingLeg> legs() const {
        return legs_;
    }

    [[nodiscard]] VehicleRoutingResult solve() const;
    // Do `routes` serve every active stop exactly once,
    // within capacity and maxRoutes, over existing legs,
    // costing `claimedCost` in total? No optimality claim.
    [[nodiscard]] bool verifyRoutes(
        const std::vector<std::vector<std::string>>& routes,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(
        const VehicleRoutingResult& r) const;

    void clear();  // stops, legs, depot, capacity, limits
    [[nodiscard]] VehicleRoutingStats stats() const {
        return stats_;
    }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static VehicleRouting fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireEndpoint(const std::string& id) const;
    VehicleRoutingStop& findStop(const std::string& id);
    const VehicleRoutingStop& findStop(const std::string& id) const;
    VehicleRoutingLeg& findLeg(const std::string& from,
                               const std::string& to);
    const VehicleRoutingLeg& findLeg(const std::string& from,
                                     const std::string& to) const;
    std::string startId_;
    std::int64_t capacity_ = 0;
    std::size_t maxRoutes_ = 0;
    bool returnToDepot_ = true;
    std::vector<VehicleRoutingStop> stops_;  // sorted by id
    std::vector<VehicleRoutingLeg> legs_;    // sorted by (from, to)
    mutable VehicleRoutingStats stats_;
};

}  // namespace lumen::core31
