#pragma once
// LUMEN fixture depth-7: multi-source frame merge for one personality.
//
// Several sources (programmer, playback, director, backup desk) can all
// want a say in one fixture's values. The merge policy depends on what
// the channel *is*: intensity and additive colour merge highest-takes-
// precedence, position/beam latest-takes-precedence, stepped selections
// (wheels, gobos, shutter) go to the highest-priority source, and
// maintenance values are refused unless explicitly enabled -- a stray
// source must never reset a fixture. Every output slot carries its
// provenance (winning source + policy + reason); disagreements on
// stepped channels are reported as conflicts, not silently resolved.
// Grand master scales the dimmer only; blackout closes dimmer/shutter
// without moving the fixture; freeze holds the previous frame verbatim.
// Demo mode only: merged frames are data, nothing emits DMX.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix7 {

using fixtures::FixtureDefinition;

enum class MergePolicy {
    Htp,          // highest value wins (dimmer, additive colour)
    Ltp,          // latest timestamp wins, priority breaks ties
    Priority,     // highest-priority source wins (stepped selections)
    Guarded,      // maintenance/NoFunction: priority + explicit enable
    Held,         // frozen / parked: previous or declared-safe value
};
[[nodiscard]] const char* toString(MergePolicy policy);
// Policy for a canonical attribute name (see dependencies families).
[[nodiscard]] MergePolicy mergePolicyFor(const std::string& attribute);

struct MergeSource {
    std::string name;        // e.g. "programmer", "playback-3"
    int priority = 0;        // higher wins Priority/Guarded and LTP ties
    std::int64_t timestampMs = 0; // last-change time for LTP
    bool enabled = true;
    // One entry per mode slot; nullopt = this source has no opinion.
    std::vector<std::optional<int>> values;
};

struct MergeOptions {
    double grandMaster = 1.0; // 0..1, scales Dimmer slots only
    bool blackout = false;    // dimmer 0, shutter closed when declared
    bool freeze = false;      // hold `previous` verbatim (requires it)
    bool maintenanceEnabled = false; // allow Guarded slots to be driven
};

struct MergedSlot {
    int slot = 0; // 1-based
    std::string channelKey;
    std::string attribute;
    std::optional<int> value; // nullopt = nobody justified a value
    std::string source;       // winning source name, "" when none
    MergePolicy policy = MergePolicy::Ltp;
    std::string reason;
};

struct MergeConflict {
    int slot = 0;
    std::string attribute;
    std::string detail; // who disagreed, who won and why
};

struct MergeResult {
    std::string modeName;
    std::vector<MergedSlot> slots; // footprint order, empty slots included
    std::vector<MergeConflict> conflicts;
    std::vector<std::string> warnings;
    // Plain value frame (nullopt preserved) for downstream consumers.
    [[nodiscard]] std::vector<std::optional<int>> frame() const;
};

// Merge `sources` over one mode. `previous` (optional, footprint-sized)
// supplies Held values for guarded slots and is required for freeze.
// Returns nullopt for: bad mode index, grandMaster outside [0,1] or NaN,
// freeze without a previous frame, previous of the wrong size.
// A source of the wrong size is ignored with a warning; out-of-range
// values are clamped with a warning. Fine slots merge as one unit with
// their coarse slot: the winning source supplies both, and a missing
// fine value stays unknown rather than being borrowed from a loser.
[[nodiscard]] std::optional<MergeResult> mergeFrame(
    const FixtureDefinition& def, std::size_t modeIndex,
    const std::vector<MergeSource>& sources, const MergeOptions& options,
    const std::vector<std::optional<int>>* previous = nullptr);

} // namespace lumen::fix7
