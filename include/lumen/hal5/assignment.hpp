#pragma once
// LUMEN hal5 -- capability-aware port-to-universe assignment solver.
//
// hal2::RoutingMatrix validates/plans routes the operator already chose;
// this module answers the prior question: given what a show *requires*
// (universes, roles, RDM, refresh, slots, latency, pinned/preferred
// adapters) and what the rig *offers* (one entry per usable output slot),
// which slot should carry which universe? The solver is optimal (min-cost
// max-flow), not greedy: it first maximises priority-weighted coverage,
// then assignment quality, and explains every unassigned requirement
// (no eligible slot vs. eligible slots taken by higher-priority work).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): planning only. An assignment is a
// proposal for hal2 routes; it never registers an adapter, opens a device
// or socket, sends a frame, or enables output. A slot whose adapter output
// is OFF stays OFF -- the assignment flags it `awaitingEnable` instead.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"
#include "lumen/hal2/routing.hpp"

namespace lumen::hal5 {

// One usable output slot offered by the rig. For serial kinds a slot is a
// physical port (`address` = port index); for Art-Net/sACN a slot is one
// network stream the node/console is willing to originate, and `address`
// may be left unset to let the solver derive it from the logical universe.
struct PortOffer {
    std::string adapterId;
    hal::AdapterKind kind = hal::AdapterKind::VirtualDemo;
    std::string slotId;                    // unique within adapterId, e.g. "port0"
    std::optional<int> fixedAddress;       // port index / Port-Address / sACN universe
    int universeCount = 1;                 // physical ports (serial range check)
    bool connected = true;
    bool outputEnabled = false;            // informational; never flipped here
    bool supportsRdm = false;
    double maxRefreshHz = 44.0;
    int maxSlots = 512;
    double latencyMs = 0.0;                // estimated added latency of this path
    double reliability = 100.0;            // 0..100, e.g. hal4 health score
    bool reserved = false;                 // held back by the operator: never assigned
    std::vector<int> onlyUniverses;        // empty = any logical universe
    bool operator==(const PortOffer&) const = default;
};

// What one logical universe needs from whichever slot carries it.
struct UniverseRequirement {
    int logicalUniverse = 1;               // >= 1
    hal2::RouteRole role = hal2::RouteRole::Primary;
    int priority = 1;                      // coverage weight, 1..1000 (higher first)
    bool requiresRdm = false;
    double minRefreshHz = 0.0;             // 0 = no floor
    int slots = 512;                       // DMX slots actually used, 1..512
    std::optional<double> maxLatencyMs;    // unset = no ceiling
    std::vector<hal::AdapterKind> allowedKinds;  // empty = any kind
    bool allowVirtual = true;              // false: a real output is required
    std::string pinnedAdapterId;           // non-empty: only this adapter may carry it
    std::string preferredAdapterId;        // soft preference (quality bonus)
    std::string label;
    bool operator==(const UniverseRequirement&) const = default;
};

// Why a (requirement, offer) pair can or cannot be matched. `code` is the
// stable machine-readable reason ("ok" when eligible).
struct Eligibility {
    bool eligible = false;
    std::string code;
    std::string message;
    double quality = 0.0;  // 0..1000-ish score when eligible; higher is better
};

[[nodiscard]] std::vector<hal2::Issue> validateOffers(const std::vector<PortOffer>& offers);
[[nodiscard]] std::vector<hal2::Issue> validateRequirements(
    const std::vector<UniverseRequirement>& reqs);
// Pure pair check + quality score. Quality rewards reliability, refresh and
// slot headroom, low latency, the preferred adapter, and a slot already
// enabled (no operator step left); it penalises virtual slots slightly so
// real hardware wins ties. It never rewards enabling anything.
[[nodiscard]] Eligibility checkEligibility(const UniverseRequirement& req,
                                           const PortOffer& offer);
// Address the assignment would use: the fixed address when set, else the
// natural derivation (serial: none -- fixed required; Art-Net: logical-1 as
// Port-Address; sACN: logical universe; virtual: logical-1 slot).
[[nodiscard]] std::optional<int> derivedAddress(const UniverseRequirement& req,
                                                const PortOffer& offer);

struct Assignment {
    UniverseRequirement requirement;
    std::string adapterId;
    std::string slotId;
    hal::AdapterKind kind = hal::AdapterKind::VirtualDemo;
    int address = 0;
    double quality = 0.0;
    bool awaitingEnable = false;  // adapter output OFF: operator step remains
    std::string reason;           // human-readable "why this slot"
};

struct Unassigned {
    UniverseRequirement requirement;
    std::string code;     // "no-eligible-slot" | "contention" | "invalid"
    std::string message;
    // Adapters that were eligible but ended up carrying other work
    // (contention), so the UI can show what to free up or duplicate.
    std::vector<std::string> contendedAdapters;
};

struct AssignmentPlan {
    std::vector<Assignment> assignments;   // sorted by universe, then role
    std::vector<Unassigned> unassigned;    // same order
    std::vector<hal2::Issue> issues;       // validation findings (inputs)
    std::int64_t weightedCoverage = 0;     // sum of priorities assigned
    std::int64_t weightedDemand = 0;       // sum of priorities requested
    double totalQuality = 0.0;
    [[nodiscard]] bool fullyAssigned() const { return unassigned.empty(); }
    [[nodiscard]] double coverageRatio() const {
        return weightedDemand > 0
                   ? static_cast<double>(weightedCoverage) / static_cast<double>(weightedDemand)
                   : 1.0;
    }
    [[nodiscard]] std::size_t awaitingEnableCount() const;
    // Advisory hal2 routes for the assignments (enabled=true is the
    // route-level switch, NOT output enable; the registry gate applies).
    [[nodiscard]] std::vector<hal2::Route> toRoutes() const;
};

// Optimal assignment. Deterministic: inputs are sorted internally, ties
// break toward earlier adapter/slot ids, so the same inputs always produce
// the same plan (important for undo/diff in the UI). Invalid inputs are
// reported in `issues` and excluded rather than silently matched.
[[nodiscard]] AssignmentPlan solveAssignment(std::vector<UniverseRequirement> reqs,
                                             std::vector<PortOffer> offers);

[[nodiscard]] std::string exportAssignmentText(const AssignmentPlan& plan);
[[nodiscard]] std::string exportAssignmentCsv(const AssignmentPlan& plan);

}  // namespace lumen::hal5
