#pragma once
// Personality (mode) depth (lumen::fix3): per-personality validation beyond
// fix2's slot checks (attribute completeness, fine adjacency, name/footprint
// agreement, duplicate attributes), cross-personality coverage matrix and
// comparison, and derived personalities (coarse-only, compact, canonical
// order, no-maintenance). A personality is fixtures::Mode.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix3 {

using fixtures::FixtureDefinition;
using fixtures::Mode;

[[nodiscard]] fix2::Issues validatePersonality(const FixtureDefinition& def,
                                               std::size_t modeIndex);
// All personalities + cross checks (identical slot sequences, duplicate
// names/short names, one personality a strict subset of another).
[[nodiscard]] fix2::Issues validatePersonalities(const FixtureDefinition& def);

struct PersonalityCoverage {
    std::string name;
    int footprint = 0;
    std::vector<std::string> attributes;       // distinct, sorted
    std::vector<std::string> missingVsUnion;   // attributes other modes have
    double percentOfUnion = 0.0;
    bool hasFineChannels = false;
    int emptySlots = 0;
};
[[nodiscard]] std::vector<PersonalityCoverage> personalityCoverage(
    const FixtureDefinition& def);

struct PersonalityComparison {
    int footprintDelta = 0;                    // b - a
    std::vector<std::string> onlyInA, onlyInB; // channel keys
    std::vector<std::string> moved;            // present in both, different slot
    int sameSlotCount = 0;
    bool identicalSlots = false;
    bool sameChannelSet = false;
};
[[nodiscard]] std::optional<PersonalityComparison> comparePersonalities(
    const FixtureDefinition& def, std::size_t a, std::size_t b);

enum class DeriveKind {
    CoarseOnly,     // drop fine channels (8-bit personality)
    Compact,        // drop empty slots
    CanonicalOrder, // dimmer, shutter, colour, position, beam, ... fine follows coarse
    NoMaintenance,  // drop Maintenance/NoFunction-primary channels + empty slots
};
// Derived mode with a unique generated name; nullopt for a bad index or a
// derivation that would leave zero channels. Does not mutate the definition.
[[nodiscard]] std::optional<Mode> derivePersonality(const FixtureDefinition& def,
                                                    std::size_t modeIndex,
                                                    DeriveKind kind);
// "16ch", "16ch 16bit", "1ch" from footprint + fine presence.
[[nodiscard]] std::string suggestPersonalityName(const FixtureDefinition& def,
                                                 const Mode& mode);
// Canonical attribute ordering rank (lower = earlier); unknown = 900.
[[nodiscard]] int canonicalAttributeRank(const std::string& attribute);

} // namespace lumen::fix3
