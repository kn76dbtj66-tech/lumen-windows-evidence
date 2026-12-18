#pragma once
// LUMEN core31 — exact pickup-and-delivery routing (one vehicle).
// Substrate under "one van/crew member must collect each case /
// person at its pickup site and drop it at its delivery site,
// never carrying more than the vehicle capacity, in what order
// at minimum travel cost" (core21 tour visits stops once with
// no pairing or load, core30 orienteering may skip stops,
// core29 route inspection traverses edges; none enforces
// pickup-before-delivery precedence under a capacity limit).
// Exact subset DP over the 2m pickup/delivery events with
// precedence- and load-feasible masks only; the
// lexicographically smallest optimal event sequence is then
// built event by event, each choice certified against the DP
// table. Pure logic, no Qt, no I/O, **no physical output**
// (demo only).
//
// Honesty rules:
//  * Criteria, in order: minimum travel cost, then the
//    lexicographically smallest event sequence (request id,
//    then pickup before delivery).
//  * Legs are directed between sites; a missing leg is
//    forbidden, not zero and not infinity-priced into the
//    answer. Two consecutive events at the same site cost 0
//    with no leg needed, stated openly. The route starts at
//    startId; endId "" finishes anywhere, endId == startId
//    returns to base (empty route costs 0). Blocked requests
//    are excluded and listed; every active request is served.
//  * If some active load exceeds capacity, or no precedence-
//    and capacity-feasible route exists over the given legs,
//    the result is infeasible with a witness (the over-
//    capacity requests, or all active requests).
//  * `lowerBound` sums, per event, the cheapest possible
//    incoming leg (0 when another event or the start shares
//    its site) — a floor, not the optimum; `gap` is
//    cost - lowerBound. gap=0 certifies optimality from the
//    bound alone.
//  * Past the active-request cap solve() throws rather than
//    returning a greedy route dressed as exact.
//  * Negative/over-bound loads, leg costs or capacity, self
//    legs, duplicate/unknown ids and cap overflows throw
//    atomically (stats().rejected only). Removing a request
//    keeps its sites' legs (sites are shared geography).
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core31 {

struct PickupDeliveryStats {
    std::uint64_t requestsAdded = 0, requestsRemoved = 0;
    std::uint64_t legsAdded = 0, legsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct PickupDeliveryRequest {
    std::string id;
    std::string pickupSite;
    std::string deliverySite;  // may equal pickupSite
    std::int64_t load = 1;     // >= 0 carried between the events
    bool blocked = false;
    bool operator==(const PickupDeliveryRequest&) const = default;
};

struct PickupDeliveryLeg {
    std::string from, to;     // site ids or startId, from != to
    std::int64_t cost = 1;    // >= 0 travel cost, directed
    bool operator==(const PickupDeliveryLeg&) const = default;
};

enum class PickupDeliveryKind { Pickup, Delivery };

struct PickupDeliveryEvent {
    std::string requestId;
    PickupDeliveryKind kind = PickupDeliveryKind::Pickup;
    bool operator==(const PickupDeliveryEvent&) const = default;
    bool operator<(const PickupDeliveryEvent& o) const {
        if (requestId != o.requestId) return requestId < o.requestId;
        return kind < o.kind;
    }
};

struct PickupDeliveryResult {
    bool feasible = false;
    std::int64_t cost = 0;        // includes the return leg
    std::int64_t lowerBound = 0;  // per-event incoming floor
    std::int64_t gap = 0;         // cost - lowerBound
    std::int64_t capacity = 0;
    std::int64_t peakLoad = 0;    // max onboard load on route
    std::size_t requestCount = 0;  // active requests
    std::string startId;
    std::string endId;  // "" = finish anywhere
    std::vector<PickupDeliveryEvent> route;  // 2 per request
    std::vector<std::string> blockedRequests;  // sorted
    // Infeasible only: "capacity" (witness = over-capacity
    // requests) or "unreachable" (witness = all active).
    std::string witnessKind;
    std::vector<std::string> witnessRequests;  // sorted
    bool operator==(const PickupDeliveryResult&) const = default;
};

class PickupDelivery {
public:
    static constexpr std::size_t kMaxRequests = 32;
    static constexpr std::size_t kMaxLegs = 8192;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxLoad = 1000000LL;
    static constexpr std::int64_t kMaxLegCost = 1000000000LL;
    static constexpr std::int64_t kMaxCapacity = 1000000000LL;
    // Exact DP is O((2m)^2 2^(2m)); past this many active
    // requests solve() throws.
    static constexpr std::size_t kMaxExactRequests = 8;

    PickupDelivery() = default;
    // Start must be set before legs use it; changing it once
    // legs exist throws. A request site may equal startId.
    void setStart(const std::string& id);
    [[nodiscard]] std::string startId() const { return startId_; }
    // "" finish anywhere, or startId to return to base.
    void setEnd(const std::string& id);
    [[nodiscard]] std::string endId() const { return endId_; }
    void setCapacity(std::int64_t capacity);
    [[nodiscard]] std::int64_t capacity() const { return capacity_; }

    void addRequest(const std::string& id,
                    const std::string& pickupSite,
                    const std::string& deliverySite,
                    std::int64_t load);
    void removeRequest(const std::string& id);  // legs kept
    void setLoad(const std::string& id, std::int64_t load);
    void setBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasRequest(const std::string& id) const;
    [[nodiscard]] std::vector<PickupDeliveryRequest> requests()
        const {
        return requests_;
    }

    void addLeg(const std::string& from, const std::string& to,
                std::int64_t cost);
    void removeLeg(const std::string& from, const std::string& to);
    void setLegCost(const std::string& from, const std::string& to,
                    std::int64_t cost);
    [[nodiscard]] bool hasLeg(const std::string& from,
                              const std::string& to) const;
    [[nodiscard]] std::vector<PickupDeliveryLeg> legs() const {
        return legs_;
    }

    [[nodiscard]] PickupDeliveryResult solve() const;
    // Is `route` a legal event order (each active request
    // picked up then delivered, capacity respected, legs
    // exist, end rule) costing `claimedCost`? No optimality
    // claim.
    [[nodiscard]] bool verifyRoute(
        const std::vector<PickupDeliveryEvent>& route,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(
        const PickupDeliveryResult& r) const;

    void clear();  // requests, legs, start/end, capacity
    [[nodiscard]] PickupDeliveryStats stats() const {
        return stats_;
    }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static PickupDelivery fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    PickupDeliveryRequest& findRequest(const std::string& id);
    const PickupDeliveryRequest& findRequest(
        const std::string& id) const;
    PickupDeliveryLeg& findLeg(const std::string& from,
                               const std::string& to);
    const PickupDeliveryLeg& findLeg(const std::string& from,
                                     const std::string& to) const;
    std::string startId_;
    std::string endId_;
    std::int64_t capacity_ = 0;
    // sorted by id
    std::vector<PickupDeliveryRequest> requests_;
    std::vector<PickupDeliveryLeg> legs_;  // sorted by (from, to)
    mutable PickupDeliveryStats stats_;
};

}  // namespace lumen::core31
