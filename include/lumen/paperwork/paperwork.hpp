#pragma once
// LUMEN paperwork / reports: patch sheet, channel hookup, magic sheet data,
// cue list report and fixture schedule, built from the core patch + console
// state. Pure C++20, no Qt, no I/O (export lives in export.hpp, pagination
// in print_layout.hpp). Everything is a plain data model so the UI, CSV,
// HTML and print paths all render the same numbers.
#include "lumen/core/console.hpp"
#include "lumen/core/fixture.hpp"
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace lumen::paperwork {

// ---------------------------------------------------------------------------
// Generic report model
// ---------------------------------------------------------------------------
struct Table {
    std::string title;
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> rows;   // each row: columns.size() cells
    std::vector<double> columnWeights;            // relative widths, may be empty
    std::string footnote;
};

struct Report {
    std::string title;
    std::string subtitle;
    std::string showName;
    std::vector<std::pair<std::string, std::string>> meta;  // label/value header block
    std::vector<Table> tables;
    std::vector<std::string> warnings;
    std::vector<std::string> notes;
    [[nodiscard]] std::size_t totalRows() const;
};

// Paperwork-only fixture data that the core patch does not carry (hang
// position, circuit/dimmer, gel, purpose, power...). Keyed by fixture id;
// fixtures without an entry simply print blanks.
struct FixtureMeta {
    std::string position;   // e.g. "FOH Truss", "LX1", "Floor SR"
    std::string unit;       // unit number within the position, e.g. "3"
    std::string circuit;    // dimmer / circuit / distro feed, e.g. "D12"
    std::string color;      // gel / colour, e.g. "L201"
    std::string gobo;
    std::string purpose;    // e.g. "Front wash", "Backlight"
    std::string notes;
    double powerW = 0.0;
    double weightKg = 0.0;
};
using FixtureMetaMap = std::map<int, FixtureMeta>;

struct ReportOptions {
    std::string showName;
    bool includeWarnings = true;
};

// "2.001" style universe.address label (address zero-padded to 3).
[[nodiscard]] std::string formatAddress(int universe, int address);
// Seconds as "3.0s" / "1m 05.0s"; "-" for exactly 0 when dashZero is set.
[[nodiscard]] std::string formatSeconds(double seconds, bool dashZero = false);

// Patch sanity checks over a raw fixture list (the PatchManager normally
// prevents these, but imported/hand-edited data is checked anyway):
// duplicate ids, unknown profile/mode, address out of range, footprint
// spilling past channel 512, and overlapping address ranges.
[[nodiscard]] std::vector<std::string> analyzePatch(
    const std::vector<core::FixtureInstance>& fixtures,
    const core::PatchManager& profiles);

// ---------------------------------------------------------------------------
// Patch sheet: one row per fixture + per-universe occupancy summary.
// ---------------------------------------------------------------------------
enum class PatchSort { Address, FixtureId, Position };

struct PatchSheetOptions : ReportOptions {
    PatchSheetOptions() = default;
    PatchSheetOptions(std::string show) { showName = std::move(show); }
    PatchSort sort = PatchSort::Address;
    bool universeSummary = true;
};

[[nodiscard]] Report patchSheet(const core::PatchManager& patch,
                                const FixtureMetaMap& meta = {},
                                PatchSheetOptions options = {});

// ---------------------------------------------------------------------------
// Channel hookup: one row per DMX slot (16-bit attributes expand to
// coarse/fine rows), in universe/channel order, plus free-range table.
// ---------------------------------------------------------------------------
struct HookupOptions : ReportOptions {
    HookupOptions() = default;
    HookupOptions(std::string show) { showName = std::move(show); }
    bool includeFreeRanges = true;
    bool onlyPatchedUniverses = true;   // false: also list empty universes 1..max
};

[[nodiscard]] Report channelHookup(const core::PatchManager& patch,
                                   const FixtureMetaMap& meta = {},
                                   HookupOptions options = {});

// ---------------------------------------------------------------------------
// Magic sheet data: fixtures grouped by position (falling back to their
// first group, then "Unassigned"), laid out in a grid for the UI/plot.
// ---------------------------------------------------------------------------
struct MagicCell {
    int fixtureId = 0;
    std::string name;
    std::string type;        // manufacturer + profile name
    std::string address;     // formatAddress()
    std::string unit;
    std::string color;
    std::string purpose;
    int column = 0;          // grid position within the group
    int row = 0;
};

struct MagicGroup {
    std::string title;
    std::vector<MagicCell> cells;
    int columns = 1;
    [[nodiscard]] int rows() const;
};

struct MagicSheet {
    std::string title = "Magic Sheet";
    std::string showName;
    std::vector<MagicGroup> groups;
    int fixtureCount = 0;
    [[nodiscard]] Table toTable() const;    // flat rendering for CSV/HTML/print
    [[nodiscard]] Report toReport() const;
};

[[nodiscard]] MagicSheet magicSheet(const core::PatchManager& patch,
                                    const FixtureMetaMap& meta = {},
                                    int columnsPerGroup = 6,
                                    std::string showName = {});

// ---------------------------------------------------------------------------
// Cue list report: per sequence, timings plus tracking-aware change counts
// (attributes whose stored value actually differs from the tracked state).
// ---------------------------------------------------------------------------
[[nodiscard]] Report cueListReport(const core::Sequence& sequence,
                                   ReportOptions options = {});
// All sequences in the console, one table each, sorted by sequence id.
[[nodiscard]] Report cueListReport(const core::Console& console,
                                   ReportOptions options = {});

// ---------------------------------------------------------------------------
// Fixture schedule: counts/power/weight by type+mode with grand totals,
// plus an instrument schedule sorted by position/unit.
// ---------------------------------------------------------------------------
[[nodiscard]] Report fixtureSchedule(const core::PatchManager& patch,
                                     const FixtureMetaMap& meta = {},
                                     ReportOptions options = {});

} // namespace lumen::paperwork
