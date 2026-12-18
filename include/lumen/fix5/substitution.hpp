#pragma once
// Fixture substitution depth (lumen::fix5): what actually happens when a
// patched fixture type is swapped for another one -- attribute-by-attribute
// mapping between two personalities, honest loss/gain accounting, resolution
// downgrades, patch-fit at a start address, value translation between
// channel functions, and candidate ranking. Distinct from fixtures::matching
// (finding a model from a request): here both types are known and the output
// is the migration plan for existing programming. Demo mode only: reports
// and plans are data; nothing here emits DMX or enables physical output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix5 {

using fixtures::FixtureDefinition;

enum class MapKind { Exact, Alias, Family, Unmapped };
[[nodiscard]] const char* toString(MapKind kind);

// Canonical form of an attribute name for alias comparison ("Intensity" ->
// "Dimmer", "ColorAdd_White" -> "ColorAdd_W", ...). Unknown names pass
// through unchanged; nothing is invented.
[[nodiscard]] std::string canonicalAttribute(const std::string& attribute);

struct AttributeMapping {
    std::string sourceAttribute;
    std::string targetAttribute; // "" when unmapped
    std::string sourceChannelKey;
    std::string targetChannelKey;
    int sourceSlot = 0; // 1-based DMX slot within the mode, 0 = none
    int targetSlot = 0;
    MapKind kind = MapKind::Unmapped;
    int sourceResolutionBits = 8;
    int targetResolutionBits = 8;
    bool resolutionDowngrade = false; // e.g. 16-bit pan -> 8-bit pan
    std::string note;
};

struct SubstitutionOptions {
    bool allowFamilyMapping = true; // ColorAdd_UV -> another ColorAdd_* slot
    // Attributes the show actually uses; any missing one is incompatible.
    std::vector<std::string> requiredAttributes;
    int startAddress = 1;   // 1-based DMX start address of the patch
    int universeSize = 512; // slots per universe
};

enum class SubstitutionVerdict { DropIn, CompatibleWithLoss, Risky, Incompatible };
[[nodiscard]] const char* toString(SubstitutionVerdict verdict);

struct SubstitutionReport {
    std::string sourceName, targetName;   // display names
    std::string sourceMode, targetMode;
    int sourceFootprint = 0, targetFootprint = 0, footprintDelta = 0;
    std::vector<AttributeMapping> mappings; // one per source coarse slot
    std::vector<std::string> lostAttributes;   // distinct, source order
    std::vector<std::string> gainedAttributes; // distinct, target order
    std::vector<std::string> missingRequired;
    double coveragePercent = 0.0; // mapped source coarse slots / all of them
    double exactPercent = 0.0;    // exact-mapped / all source coarse slots
    double score = 0.0;           // 0..100, see compareSubstitution
    SubstitutionVerdict verdict = SubstitutionVerdict::Incompatible;
    bool fitsAtStartAddress = false;
    int endAddress = 0; // startAddress + targetFootprint - 1
    std::vector<std::string> warnings;
    std::vector<std::string> migrationSteps;
};

// Compare one personality of `source` against one of `target`.
// Verdict rules (never optimistic):
//   Incompatible       a required attribute is missing, coverage < 50%, or
//                      the source had a Dimmer and the target has none.
//   DropIn             every source attribute maps exactly, no resolution
//                      downgrade, same footprint, fits at the start address.
//   CompatibleWithLoss coverage >= 85% and no required loss.
//   Risky              everything else that is not incompatible.
// Score = 0.70*coverage + 0.20*exact - 4 per resolution downgrade
//         - 2 per slot of |footprint delta| (capped at 10), clamped 0..100;
// an incompatible report is additionally capped at 49.
// nullopt when either mode index is out of range.
[[nodiscard]] std::optional<SubstitutionReport> compareSubstitution(
    const FixtureDefinition& source, std::size_t sourceModeIndex,
    const FixtureDefinition& target, std::size_t targetModeIndex,
    const SubstitutionOptions& options = {});

// Best personality of every library definition as a substitute for the
// source personality, best first (score desc, then smaller |footprint
// delta|, then name). The source definition itself (same manufacturer +
// model, case-insensitive) is excluded: a swap must change something.
// `limit` <= 0 means no limit.
[[nodiscard]] std::vector<SubstitutionReport> rankSubstitutes(
    const FixtureDefinition& source, std::size_t sourceModeIndex,
    const std::vector<FixtureDefinition>& library,
    const SubstitutionOptions& options = {}, int limit = 0);

struct ValueTranslation {
    std::optional<int> targetValue; // nullopt: cannot translate honestly
    bool exact = false;             // same meaning, not just same proportion
    std::string note;
};

// Translate one programmed value from a source channel to a target channel.
// Exact when both channels share a matching discrete function (same wheel +
// slot number, same shutter open/closed state, same type + colour): the
// value is re-centred in the target function's range, preserving the
// relative position inside the source range. Proportional (exact=false)
// when only the 0..255 proportion can be carried over. nullopt targetValue
// when a channel key is unknown or the source value lands in a
// maintenance/NoFunction range of the source channel -- those meanings must
// never be carried onto another fixture type silently.
[[nodiscard]] ValueTranslation translateValue(const FixtureDefinition& source,
                                              const std::string& sourceChannelKey,
                                              int sourceValue,
                                              const FixtureDefinition& target,
                                              const std::string& targetChannelKey);

} // namespace lumen::fix5
