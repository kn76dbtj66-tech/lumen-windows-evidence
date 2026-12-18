#pragma once
// LUMEN core31 — exact uncapacitated facility location (UFL).
// Substrate under "which depots / satellite stores / crew
// bases do we open for this leg of the tour, paying each
// opening cost once, and which open base serves each venue,
// at minimum opening + service cost" (core25 k-median opens
// exactly k sites with no opening cost, core30 quadratic
// assignment permutes facilities onto locations, core22
// budget selection has no assignment; none trades a fixed
// opening cost against per-client service cost while choosing
// how many to open). Exact enumeration of open subsets with
// per-client cheapest-service assignment; ties are resolved
// by the lexicographically smallest open set. Pure logic, no
// Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * Criteria, in order: minimum total cost (opening +
//    demand-weighted service), then the lexicographically
//    smallest open-facility id vector, then per client (in
//    client-id order) the smallest facility id among its
//    cheapest servers. A pinned client is served by its pin
//    even when a cheaper server exists, stated openly.
//  * A missing service link means that facility cannot serve
//    that client — forbidden, not zero-priced. Blocked
//    facilities never open and blocked clients need no
//    service; both are listed. Forced facilities always
//    open; pinning a client forces its facility open.
//    Force/block/pin conflicts throw atomically.
//  * If some active client has no server at all (or its pin
//    is its only option and that is fine — pins always open)
//    the result is infeasible with those clients as witness.
//  * `lowerBound` is forced/pinned opening cost plus, per
//    client, its cheapest conceivable service (pin cost for
//    pinned clients) — a floor, not the optimum; `gap` is
//    cost - lowerBound. gap=0 certifies optimality from the
//    bound alone.
//  * Past the active-facility cap solve() throws rather than
//    returning a greedy opening dressed as exact.
//  * Negative/over-bound opening costs, service costs or
//    demands, duplicate/unknown ids and cap overflows throw
//    atomically (stats().rejected only). Removing a facility
//    strips its service links and any pin naming it;
//    removing a client strips its links and pin.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core31 {

struct FacilityLocationStats {
    std::uint64_t facilitiesAdded = 0, facilitiesRemoved = 0;
    std::uint64_t clientsAdded = 0, clientsRemoved = 0;
    std::uint64_t linksAdded = 0, linksRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct FacilityLocationFacility {
    std::string id;
    std::int64_t openingCost = 0;  // >= 0, paid once if open
    bool blocked = false;          // never opens
    bool forced = false;           // always opens
    bool operator==(const FacilityLocationFacility&) const =
        default;
};

struct FacilityLocationClient {
    std::string id;
    std::int64_t demand = 1;  // >= 0 weight on service cost
    bool blocked = false;     // needs no service
    std::string pinnedFacility;  // "" = free choice
    bool operator==(const FacilityLocationClient&) const = default;
};

struct FacilityLocationLink {
    std::string facilityId, clientId;
    std::int64_t cost = 1;  // >= 0 per unit demand
    bool operator==(const FacilityLocationLink&) const = default;
};

struct FacilityLocationResult {
    bool feasible = false;
    std::int64_t cost = 0;         // opening + service
    std::int64_t openingCost = 0;
    std::int64_t serviceCost = 0;  // demand-weighted
    std::int64_t lowerBound = 0;
    std::int64_t gap = 0;          // cost - lowerBound
    std::size_t facilityCount = 0;  // active facilities
    std::size_t clientCount = 0;    // active clients
    std::vector<std::string> openFacilities;  // sorted
    // (clientId, facilityId) per active client, client order.
    std::vector<std::pair<std::string, std::string>> assignment;
    std::vector<std::string> blockedFacilities;  // sorted
    std::vector<std::string> blockedClients;     // sorted
    std::vector<std::string> forcedFacilities;   // sorted, active
    // Infeasible only: active clients with no possible server.
    std::vector<std::string> witnessClients;  // sorted
    bool operator==(const FacilityLocationResult&) const = default;
};

class FacilityLocation {
public:
    static constexpr std::size_t kMaxFacilities = 64;
    static constexpr std::size_t kMaxClients = 256;
    static constexpr std::size_t kMaxLinks = 16384;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxOpeningCost =
        1000000000LL;
    static constexpr std::int64_t kMaxServiceCost =
        1000000000LL;
    static constexpr std::int64_t kMaxDemand = 1000000LL;
    // Exact subset enumeration is O(2^f * clients); past this
    // many active facilities solve() throws.
    static constexpr std::size_t kMaxExactFacilities = 18;

    FacilityLocation() = default;
    void addFacility(const std::string& id,
                    std::int64_t openingCost);
    // Strips its links and any pin naming it.
    void removeFacility(const std::string& id);
    void setOpeningCost(const std::string& id,
                        std::int64_t openingCost);
    void setFacilityBlocked(const std::string& id, bool blocked);
    void setFacilityForced(const std::string& id, bool forced);
    [[nodiscard]] bool hasFacility(const std::string& id) const;
    [[nodiscard]] std::vector<FacilityLocationFacility>
    facilities() const {
        return facilities_;
    }

    void addClient(const std::string& id, std::int64_t demand);
    void removeClient(const std::string& id);  // strips links
    void setDemand(const std::string& id, std::int64_t demand);
    void setClientBlocked(const std::string& id, bool blocked);
    // "" clears the pin. Pinning requires an existing service
    // link and an unblocked facility and client.
    void setPinned(const std::string& clientId,
                   const std::string& facilityId);
    [[nodiscard]] bool hasClient(const std::string& id) const;
    [[nodiscard]] std::vector<FacilityLocationClient> clients()
        const {
        return clients_;
    }

    void addLink(const std::string& facilityId,
                 const std::string& clientId, std::int64_t cost);
    void removeLink(const std::string& facilityId,
                    const std::string& clientId);
    void setLinkCost(const std::string& facilityId,
                     const std::string& clientId,
                     std::int64_t cost);
    [[nodiscard]] bool hasLink(const std::string& facilityId,
                               const std::string& clientId) const;
    [[nodiscard]] std::vector<FacilityLocationLink> links() const {
        return links_;
    }

    [[nodiscard]] FacilityLocationResult solve() const;
    // Does `open` + `assignment` serve every active client
    // (pins and forced respected, links exist) for
    // `claimedCost` in total? No optimality claim.
    [[nodiscard]] bool verifyAssignment(
        const std::vector<std::string>& open,
        const std::vector<std::pair<std::string, std::string>>&
            assignment,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(
        const FacilityLocationResult& r) const;

    void clear();
    [[nodiscard]] FacilityLocationStats stats() const {
        return stats_;
    }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static FacilityLocation fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    FacilityLocationFacility& findFacility(const std::string& id);
    const FacilityLocationFacility& findFacility(
        const std::string& id) const;
    FacilityLocationClient& findClient(const std::string& id);
    const FacilityLocationClient& findClient(
        const std::string& id) const;
    FacilityLocationLink& findLink(const std::string& facilityId,
                                   const std::string& clientId);
    const FacilityLocationLink& findLink(
        const std::string& facilityId,
        const std::string& clientId) const;
    // sorted by id
    std::vector<FacilityLocationFacility> facilities_;
    std::vector<FacilityLocationClient> clients_;  // sorted by id
    // sorted by (facilityId, clientId)
    std::vector<FacilityLocationLink> links_;
    mutable FacilityLocationStats stats_;
};

}  // namespace lumen::core31
