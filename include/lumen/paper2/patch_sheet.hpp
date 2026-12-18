#pragma once
// Patch sheet export model: typed rows + configurable column schema,
// grouping with subtotals, filtering, per-universe occupancy/fragmentation
// and structured validation issues, renderable to a paperwork::Report
// (CSV/HTML/text/print) or JSON with real numbers.
//
// The raw-list overload accepts imported/hand-edited patch data that
// core::PatchManager would refuse (duplicate ids, overlaps, spill past
// channel 512) so it can be reported instead of silently dropped.
#include "lumen/core/fixture.hpp"
#include "lumen/paper2/common.hpp"
#include "lumen/paperwork/paperwork.hpp"
#include <set>
#include <string>
#include <vector>

namespace lumen::paper2 {

enum class PatchColumn {
    Fixture, Name, Type, Mode, Universe, Address, EndAddress, Footprint,
    Position, Unit, Circuit, Color, Gobo, Purpose, Power, Weight, Groups, Notes
};
[[nodiscard]] const char* columnTitle(PatchColumn c);
[[nodiscard]] double columnWeight(PatchColumn c);
[[nodiscard]] std::vector<PatchColumn> defaultPatchColumns();

struct PatchRow {
    int fixtureId = 0;
    std::string name;
    std::string type;
    std::string profileId;
    std::string mode;
    int universe = 1;
    int address = 1;
    int footprint = 0;        // 0 = unknown profile/mode
    int endAddress = 0;       // address + footprint - 1, 0 when footprint unknown
    std::string position, unit, circuit, color, gobo, purpose, notes;
    double powerW = 0.0;
    double weightKg = 0.0;
    std::vector<std::string> groups;
    bool hasIssue = false;
    [[nodiscard]] std::string cell(PatchColumn c) const;
};

struct PatchFilter {
    std::set<int> universes;          // empty = all
    std::string positionContains;     // case-insensitive substring
    std::string typeContains;
    bool onlyWithIssues = false;
    int minFootprint = 0;
    [[nodiscard]] bool accepts(const PatchRow& row) const;
};

enum class PatchGroupBy { None, Universe, Position, Type };

struct PatchSheetOptions {
    DocumentHeader header;
    std::vector<PatchColumn> columns = defaultPatchColumns();
    paperwork::PatchSort sort = paperwork::PatchSort::Address;
    PatchGroupBy groupBy = PatchGroupBy::None;
    PatchFilter filter;
    bool universeSummary = true;
    bool requirePosition = false;  // warn when meta position is blank
    bool requireCircuit = false;   // warn when meta circuit is blank
};

struct PatchGroup {
    std::string title;
    std::vector<std::size_t> rowIndices;  // into PatchSheetModel::rows
    int fixtureCount = 0;
    int totalSlots = 0;
    double powerW = 0.0;
    double weightKg = 0.0;
};

struct UniverseStat {
    int universe = 1;
    int fixtureCount = 0;
    int usedSlots = 0;          // slots covered (overlaps counted once)
    int freeSlots = 512;
    double occupancyPct = 0.0;
    int firstFree = 1;          // first free channel, 0 when full
    int largestFreeGap = 512;   // biggest contiguous free run
    int gapCount = 1;           // number of free runs
    int lastUsed = 0;           // highest used channel, 0 when empty
};

struct PatchSheetModel {
    DocumentHeader header;
    PatchSheetOptions options;
    std::vector<PatchRow> rows;           // filtered + sorted
    std::vector<PatchGroup> groups;       // empty when groupBy == None
    std::vector<UniverseStat> universes;  // over the included rows
    std::vector<Issue> issues;            // over the full (unfiltered) patch
    int totalFixtures = 0;                // included rows
    int totalSlots = 0;
    double totalPowerW = 0.0;
    double totalWeightKg = 0.0;

    [[nodiscard]] paperwork::Report toReport() const;
    [[nodiscard]] std::string toJson() const;
};

[[nodiscard]] PatchSheetModel buildPatchSheet(const core::PatchManager& patch,
                                              const paperwork::FixtureMetaMap& meta = {},
                                              PatchSheetOptions options = {});
// Raw imported data; `profiles` supplies profile/mode footprints and groups.
[[nodiscard]] PatchSheetModel buildPatchSheet(
    const std::vector<core::FixtureInstance>& fixtures,
    const core::PatchManager& profiles,
    const paperwork::FixtureMetaMap& meta = {}, PatchSheetOptions options = {});

} // namespace lumen::paper2
