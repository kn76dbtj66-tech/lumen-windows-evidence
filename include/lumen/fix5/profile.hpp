#pragma once
// Operational profile depth (lumen::fix5): what a fixture type *does* at the
// console, derived from its definition -- colour/gobo wheel inventories with
// missing-slot detection, home / blackout / highlight value plans per
// personality, and maintenance-command discovery (reset, lamp, fan...) with
// safety classification. Plans are data for preview/validation; demo mode
// only, nothing here emits DMX or enables physical output. A value the
// definition does not justify is marked known=false, never invented.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix5 {

using fixtures::FixtureDefinition;

struct WheelSlot {
    std::string wheel;
    int slotNumber = 0;
    int rangeLo = 0, rangeHi = 0; // inclusive DMX range selecting the slot
    std::string color;            // declared colour name, "" when unknown
    std::string comment;
    bool isOpen = false; // open/white slot (comment or colour says so)
    [[nodiscard]] int midValue() const { return (rangeLo + rangeHi) / 2; }
};

struct WheelInventory {
    std::string wheel;
    std::vector<WheelSlot> slots;       // by slot number, de-duplicated
    std::vector<int> missingSlotNumbers; // gaps inside [min,max] slot numbers
    bool hasOpenSlot = false;
};

// Every wheel declared by any channel function (wheel name + slot number),
// across all channels. Duplicate declarations of one slot keep the widest
// range. Sorted by wheel name.
[[nodiscard]] std::vector<WheelInventory> wheelInventory(const FixtureDefinition& def);

// Exact (case-insensitive) colour match on one wheel; nullopt when the wheel
// or colour is not declared -- no nearest-colour guessing.
[[nodiscard]] std::optional<WheelSlot> wheelSlotForColor(const FixtureDefinition& def,
                                                         const std::string& wheel,
                                                         const std::string& color);

enum class PresetKind { Home, Blackout, Highlight };
[[nodiscard]] const char* toString(PresetKind kind);

struct SlotValue {
    int slot = 0; // 1-based DMX slot within the mode
    std::string channelKey;
    std::string attribute;
    int value = 0;      // coarse-domain 0..255 (fine slots included)
    bool known = true;  // false: no definition evidence, value is a safe
                        // placeholder and must be flagged in the UI
    std::string reason; // why this value (default, shutter-open range, ...)
};

struct ValuePlan {
    PresetKind kind = PresetKind::Home;
    std::string modeName;
    std::vector<SlotValue> values; // non-empty slots, in slot order
    std::vector<std::string> cautions;
};

// Home: declared defaults win; otherwise dimmer 0, shutter open, pan/tilt
// centred (fine = 0 so the 16-bit pair is exactly centre), colour/beam at 0,
// maintenance/NoFunction parked in their own range when declared.
// Blackout: dimmer 0 and shutter closed (when a closed range is declared);
// everything else as home -- blackout must not move the fixture.
// Highlight: dimmer full, shutter open, pan/tilt centred, additive colour
// full; everything else as home.
// nullopt for an out-of-range mode index.
[[nodiscard]] std::optional<ValuePlan> valuePlan(const FixtureDefinition& def,
                                                 std::size_t modeIndex, PresetKind kind);

enum class CommandSafety { Safe, Caution, Hazardous };
[[nodiscard]] const char* toString(CommandSafety safety);

struct MaintenanceCommand {
    std::string channelKey;
    std::string label; // comment when declared, else the function type
    int rangeLo = 0, rangeHi = 0;
    int midValue = 0;  // centre of the range: safest point to hold
    CommandSafety safety = CommandSafety::Caution;
    // Heuristic hold time for a timed-command plan (reset/lamp strikes need
    // seconds on real fixtures); a planning hint, labelled as such, never a
    // claim about a specific device.
    int suggestedHoldMs = 1000;
    std::string caution;
};

// Maintenance-type channel functions (and functions whose comment names a
// reset/lamp/fan command), safety-classified: lamp off/strike = Hazardous,
// reset = Caution, fan/display = Safe. NoFunction ranges are excluded --
// they are explicitly not commands. Sorted by channel key, then range.
[[nodiscard]] std::vector<MaintenanceCommand> maintenanceCommands(
    const FixtureDefinition& def);

struct OperationalProfile {
    std::string displayName;
    std::vector<std::string> distinctAttributes; // sorted
    std::vector<WheelInventory> wheels;
    std::vector<MaintenanceCommand> commands;
    bool hasDimmer = false, hasShutter = false, hasPanTilt = false;
    bool hasAdditiveColor = false, hasColorWheel = false;
    int modeCount = 0, minFootprint = 0, maxFootprint = 0;
    std::vector<std::string> cautions; // e.g. shutter without closed range
};
[[nodiscard]] OperationalProfile operationalProfile(const FixtureDefinition& def);

} // namespace lumen::fix5
