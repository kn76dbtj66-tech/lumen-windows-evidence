#pragma once
// LUMEN fixture depth-7: attribute dependency / interlock analysis.
//
// A personality is not a bag of independent channels: the dimmer and
// shutter gate everything that emits, a pan/tilt speed channel modulates
// position, fine channels belong to their coarse channel, the functions
// inside one channel are mutually exclusive, and a fixture offering both
// additive colour and a colour wheel has two colour systems that can
// fight. This layer derives that graph from the definition, checks a
// value snapshot against it ("strobe selected but shutter closed"), and
// plans a safe order to apply a set of changes (close the shutter before
// swinging the gobo wheel; maintenance always last and alone).
// Demo mode only: analysis and plans are data, nothing emits DMX.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix7 {

using fixtures::FixtureDefinition;

enum class AttributeFamily {
    Intensity,   // Dimmer
    Shutter,     // Shutter, StrobeRate, StrobeDuration
    Position,    // Pan/Tilt (+rotate variants)
    PositionSpeed,
    AdditiveColor,    // ColorAdd_*
    SubtractiveColor, // ColorSub_*, CTO/CTC/CTB, ColorTemp
    ColorWheel,       // ColorWheel, ColorPreset
    Gobo,             // Gobo*, AnimationWheel, Prism*
    Beam,             // Zoom, Focus, Iris*, Frost*, BeamAngle, Blade*
    Effect,           // Effect*, Rotation, Speed, Time, Fog*
    Maintenance,      // Maintenance, NoFunction
    Generic,
};
[[nodiscard]] const char* toString(AttributeFamily family);
[[nodiscard]] AttributeFamily attributeFamily(const std::string& attribute);
// True for families whose light output the dimmer/shutter gate.
[[nodiscard]] bool isEmittingFamily(AttributeFamily family);

struct DependencyNode {
    int slot = 0; // 1-based within the mode
    std::string channelKey;
    std::string attribute;
    AttributeFamily family = AttributeFamily::Generic;
    bool fine = false;
    int coarseSlot = 0; // for fine nodes; 0 otherwise
};

enum class EdgeKind {
    Gates,          // from must be "open" for to to have visible effect
    Modulates,      // from changes how to behaves (speed -> position)
    FineOf,         // from is the fine part of to
    ColourConflict, // two colour systems present on one fixture
    Isolated,       // maintenance: must be applied alone, last
};
[[nodiscard]] const char* toString(EdgeKind kind);

struct DependencyEdge {
    int fromSlot = 0;
    int toSlot = 0;
    EdgeKind kind = EdgeKind::Gates;
    std::string reason;
};

// Functions sharing one channel: exactly one range can be selected at a
// time, so e.g. "shutter open" and "strobe" on one channel exclude each
// other even though a programmer might treat them as separate attributes.
struct ChannelExclusion {
    int slot = 0;
    std::string channelKey;
    std::vector<std::string> functionTypes; // distinct, declaration order
};

struct DependencyGraph {
    std::string modeName;
    int footprint = 0;
    std::vector<DependencyNode> nodes; // slot order, empty slots skipped
    std::vector<DependencyEdge> edges;
    std::vector<ChannelExclusion> exclusions;
    std::vector<std::string> warnings; // e.g. strobe rate without shutter
    [[nodiscard]] const DependencyNode* node(int slot) const;
    // Slots that gate `slot` (dimmer/shutter), gate-first order.
    [[nodiscard]] std::vector<int> gatingChain(int slot) const;
};

// nullopt for an out-of-range mode index.
[[nodiscard]] std::optional<DependencyGraph> dependencyGraph(
    const FixtureDefinition& def, std::size_t modeIndex);

struct Companion {
    int slot = 0;
    std::string attribute;
    std::string requirement; // e.g. "Dimmer > 0 for colour to be visible"
};

// What else must be true for the attribute at `slot` to do anything.
// Empty for unknown slots and for self-sufficient attributes (dimmer).
[[nodiscard]] std::vector<Companion> companionsFor(const FixtureDefinition& def,
                                                   std::size_t modeIndex, int slot);

enum class Severity { Info, Warning, Hazard };
[[nodiscard]] const char* toString(Severity severity);

struct SnapshotFinding {
    std::string code; // stable: dimmer-zero-emitting, shutter-closed-emitting,
                      // strobe-without-dimmer, maintenance-active,
                      // nofunction-selected, dual-colour-systems,
                      // dimmer-up-shutter-closed, speed-extreme, unknown-value
    Severity severity = Severity::Warning;
    int slot = 0; // primary slot concerned (0 = whole fixture)
    std::string message;
};

// Check one value snapshot (size must equal the footprint; nullopt =
// unknown, reported, never treated as 0). Findings are ordered hazard
// first, then warning, then info; slot order within a severity.
// Returns nullopt only for an out-of-range mode or wrong snapshot size.
[[nodiscard]] std::optional<std::vector<SnapshotFinding>> analyzeSnapshot(
    const FixtureDefinition& def, std::size_t modeIndex,
    const std::vector<std::optional<int>>& values);

struct ApplyStep {
    int slot = 0;
    std::string attribute;
    bool suggested = false; // companion step the caller did not ask for
    std::string reason;
};

// Safe application order for changing `changedSlots` (1-based): shutter
// first (close before wheel/gobo moves), then dimmer, position, wheels,
// colour, beam, effects, speed, and maintenance strictly last. A fine
// slot always travels immediately after its coarse slot (added as a
// suggested step when only the coarse slot was listed, and vice versa).
// When a wheel/gobo slot changes but the shutter is not in the set, a
// suggested shutter step is prepended. Unknown/empty slots are dropped
// and named in `dropped` when provided. nullopt for a bad mode index.
[[nodiscard]] std::optional<std::vector<ApplyStep>> applyOrder(
    const FixtureDefinition& def, std::size_t modeIndex,
    const std::vector<int>& changedSlots,
    std::vector<int>* dropped = nullptr);

} // namespace lumen::fix7
