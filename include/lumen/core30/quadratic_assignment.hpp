#pragma once
// LUMEN core30 — exact quadratic assignment (QAP).
// Substrate under "assign fixtures/racks/dimmers to physical
// positions so strongly-interacting units (shared circuits,
// cable runs, cue groups) end up close: minimise the sum over
// pairs of flow x distance between their positions, provably"
// (core19 bipartite matching is unweighted feasibility, core20
// min-cost flow / linear assignment prices each placement
// independently, core25 k-median opens facilities; none prices
// the interaction between two placements). Exact
// branch-and-bound with a Gilmore-Lawler lower bound (linear
// assignment relaxation); the lexicographically smallest
// optimal assignment is then built facility by facility, each
// choice certified by an exact completion solve. Pure logic,
// no Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * Ties: minimum total cost, then the lexicographically
//    smallest location-id vector in facility-id order.
//  * Flows and distances are directed, non-negative, and
//    default to 0 when unset (stated openly: an unset pair is
//    free, not forbidden). Blocked facilities/locations are
//    excluded and listed; pinned facilities keep their
//    location. Pin/block conflicts throw atomically.
//  * If active facility and location counts differ the result
//    is infeasible naming both counts — never a partial
//    assignment dressed as complete.
//  * `lowerBound` is the Gilmore-Lawler bound at the root — a
//    floor, not the optimum; `gap` states the distance.
//    gap=0 certifies optimality from the bound alone.
//  * Past the size/search-node caps solve() throws rather
//    than returning a local-search assignment dressed as
//    exact. Local search is used only as an internal
//    incumbent.
//  * Self flows/distances, unknown/duplicate ids, negative or
//    over-bound values and cap overflows throw atomically
//    (stats().rejected only). Removing a facility/location
//    strips its flows/distances and any pin, stated openly.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core30 {

struct QuadraticAssignmentStats {
    std::uint64_t facilitiesAdded = 0, facilitiesRemoved = 0;
    std::uint64_t locationsAdded = 0, locationsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct QuadraticFacility {
    std::string id;
    bool blocked = false;
    std::string pinnedLocation;  // "" = free
    bool operator==(const QuadraticFacility&) const = default;
};

struct QuadraticLocation {
    std::string id;
    bool blocked = false;
    bool operator==(const QuadraticLocation&) const = default;
};

struct QuadraticFlow {
    std::string from, to;      // facility ids, from != to
    std::int64_t value = 0;    // >= 0 interaction strength
    bool operator==(const QuadraticFlow&) const = default;
};

struct QuadraticDistance {
    std::string from, to;      // location ids, from != to
    std::int64_t value = 0;    // >= 0 separation cost
    bool operator==(const QuadraticDistance&) const = default;
};

struct QuadraticAssignmentResult {
    bool feasible = false;
    std::int64_t totalCost = 0;
    std::int64_t lowerBound = 0;  // Gilmore-Lawler floor
    std::int64_t gap = 0;         // totalCost - lowerBound
    std::size_t facilityCount = 0;  // active
    std::size_t locationCount = 0;  // active
    // (facilityId, locationId) for every active facility,
    // sorted by facilityId; locations are a permutation.
    std::vector<std::pair<std::string, std::string>> assignment;
    std::vector<std::string> blockedFacilities;  // sorted
    std::vector<std::string> blockedLocations;   // sorted
    std::vector<std::string> pinnedFacilities;   // sorted, active
    std::uint64_t searchNodes = 0;
    bool operator==(const QuadraticAssignmentResult&) const = default;
};

class QuadraticAssignment {
public:
    static constexpr std::size_t kMaxFacilities = 64;
    static constexpr std::size_t kMaxLocations = 64;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxValue = 1000000LL;
    // Exact branch-and-bound; past these caps solve() throws.
    static constexpr std::size_t kMaxExactSize = 12;
    static constexpr std::uint64_t kMaxSearchNodes = 4000000ULL;

    QuadraticAssignment() = default;
    void addFacility(const std::string& id);
    // Strips flows and any pin naming this facility.
    void removeFacility(const std::string& id);
    void setFacilityBlocked(const std::string& id, bool blocked);
    // "" unpins. Pinning to a blocked/unknown location, pinning
    // a blocked facility, or pinning two facilities to one
    // location throws.
    void setPinned(const std::string& facilityId,
                   const std::string& locationId);
    [[nodiscard]] bool hasFacility(const std::string& id) const;
    [[nodiscard]] std::vector<QuadraticFacility> facilities() const {
        return facilities_;
    }

    void addLocation(const std::string& id);
    // Strips distances and any pin naming this location.
    void removeLocation(const std::string& id);
    void setLocationBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasLocation(const std::string& id) const;
    [[nodiscard]] std::vector<QuadraticLocation> locations() const {
        return locations_;
    }

    // Upsert: setting an existing pair replaces its value.
    void setFlow(const std::string& from, const std::string& to,
                 std::int64_t value);
    void removeFlow(const std::string& from, const std::string& to);
    [[nodiscard]] std::int64_t flow(const std::string& from,
                                    const std::string& to) const;
    [[nodiscard]] std::vector<QuadraticFlow> flows() const {
        return flows_;
    }
    void setDistance(const std::string& from, const std::string& to,
                     std::int64_t value);
    void removeDistance(const std::string& from,
                        const std::string& to);
    [[nodiscard]] std::int64_t distance(const std::string& from,
                                        const std::string& to) const;
    [[nodiscard]] std::vector<QuadraticDistance> distances() const {
        return distances_;
    }

    [[nodiscard]] QuadraticAssignmentResult solve() const;
    // Does `assignment` place every active facility exactly
    // once on distinct active locations, honour pins, and cost
    // `claimedCost`? No optimality claim.
    [[nodiscard]] bool verifyAssignment(
        const std::vector<std::pair<std::string, std::string>>&
            assignment,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(
        const QuadraticAssignmentResult& r) const;

    void clear();
    [[nodiscard]] QuadraticAssignmentStats stats() const {
        return stats_;
    }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static QuadraticAssignment fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireValue(std::int64_t v, const char* what) const;
    QuadraticFacility& findFacility(const std::string& id);
    const QuadraticFacility& findFacility(
        const std::string& id) const;
    QuadraticLocation& findLocation(const std::string& id);
    const QuadraticLocation& findLocation(
        const std::string& id) const;
    std::vector<QuadraticFacility> facilities_;  // sorted by id
    std::vector<QuadraticLocation> locations_;   // sorted by id
    std::vector<QuadraticFlow> flows_;           // sorted (from,to)
    std::vector<QuadraticDistance> distances_;   // sorted (from,to)
    mutable QuadraticAssignmentStats stats_;
};

}  // namespace lumen::core30
