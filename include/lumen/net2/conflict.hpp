#pragma once
// Universe-conflict model: given every claim on a universe (ours, planned, or
// discovered on the wire), decide what would fight, what would be shadowed,
// and what an operator should change. Advisory only — detection never alters
// output, and there is no output path in this module at all.
#include "lumen/net2/discovery.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lumen::net2 {

enum class MergeMode { Htp, Ltp, PriorityOnly };
const char* mergeModeName(MergeMode m);

// One source's claim to drive one universe.
//  - sACN: universe 1..63999, priority 0..200 (higher wins, E1.31).
//  - Art-Net: universe is the 15-bit Port-Address value (0..32767); Art-Net
//    has no priority, modelled as kSacnDefaultPriority for comparisons.
struct UniverseClaim {
    std::string claimantId;   // stable id (node key, console id, ...)
    std::string claimantName; // display name
    Protocol protocol = Protocol::Sacn;
    std::uint32_t universe = 1;
    std::uint8_t priority = kSacnDefaultPriority;
    MergeMode merge = MergeMode::PriorityOnly;
    bool enabled = true;
    bool isLocal = false; // this console's own (planned) claim
    Result validate() const;
};

enum class ConflictKind {
    DuplicateOutput,      // >=2 enabled claims tie at the winning priority
    PriorityShadowed,     // a claim can never win: higher priority present
    MergeModeMismatch,    // tied claimants expect different merge behaviour
    CrossProtocolOverlap, // same logical universe via Art-Net AND sACN
    InvalidClaim,         // claim fails validation (range/priority/id)
};
enum class Severity { Info, Warning, Critical };
const char* conflictKindName(ConflictKind k);
const char* severityName(Severity s);

struct UniverseConflict {
    ConflictKind kind;
    Severity severity;
    Protocol protocol;        // protocol of the contested universe
    std::uint32_t universe;   // as in UniverseClaim
    std::vector<std::string> claimantIds; // sorted
    std::string explanation;
    std::string suggestedAction; // advisory; operator decides
};

struct ConflictOptions {
    // When true, Art-Net Port-Address N and sACN universe N are treated as
    // the same logical universe (typical when nodes listen to both and the
    // patch numbers them identically) and overlaps are reported.
    bool treatProtocolsAsSameLogical = false;
    // Report PriorityShadowed (Info) findings; disable for a terse report.
    bool reportShadowed = true;
};

// Deterministic: output sorted by (severity desc, protocol, universe, kind).
std::vector<UniverseConflict> detectConflicts(
    const std::vector<UniverseClaim>& claims,
    const ConflictOptions& options = {});

// Build claims from what discovery saw: Art-Net output ports and sACN source
// universes. Preview-flagged sACN sources are skipped (they must not drive
// the rig, so they cannot conflict with it).
std::vector<UniverseClaim> claimsFromDiscovery(const DiscoveryRegistry& reg);

// Read-only AI/explain hook: plain-language summary for UI / copilot.
// Suggests, never applies.
std::string explainConflicts(const std::vector<UniverseConflict>& conflicts);

} // namespace lumen::net2
