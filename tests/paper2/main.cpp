// LUMEN paper2 tests: tiny self-contained harness (no gtest).
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/core/fixture.cpp
//        src/core/console.cpp src/core/dmx_engine.cpp src/paperwork/*.cpp
//        src/paper2/*.cpp tests/paper2/main.cpp -o /tmp/paper2_tests
#include "lumen/paper2/paper2.hpp"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <string>

using namespace lumen::paper2;
using namespace lumen::core;
namespace pw = lumen::paperwork;

static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_CONTAINS(hay, needle) CHECK((hay).find(needle) != std::string::npos)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-9)

static PatchManager makePatch() {
    PatchManager patch;
    patch.addProfile(makeDimmerProfile());
    patch.addProfile(makeRgbwProfile());
    patch.addProfile(makeMovingHeadProfile());
    patch.patch({11, "Wash 1", "generic-rgbw", "5ch", 1, 101});
    patch.patch({1, "Front 1", "generic-dimmer", "1ch", 1, 1});
    patch.patch({2, "Front 2", "generic-dimmer", "1ch", 1, 2});
    patch.patch({21, "Spot 1", "generic-spot", "standard", 2, 1});  // 11 ch
    patch.createGroup(1, "Fronts", {1, 2});
    return patch;
}

static pw::FixtureMetaMap makeMeta() {
    pw::FixtureMetaMap meta;
    meta[1] = {"FOH", "1", "D1", "L201", "", "Front wash", "", 1000, 5.0};
    meta[2] = {"FOH", "2", "D2", "L201", "", "Front wash", "", 1000, 5.0};
    meta[11] = {"LX1", "1", "", "", "", "Colour wash", "check fan", 180, 7.5};
    meta[21] = {"LX2", "1", "", "", "dots", "Special", "", 350, 18.0};
    return meta;
}

static DocumentHeader makeHeader() {
    DocumentHeader h;
    h.showName = "Gala";
    h.venue = "Teatro";
    h.designer = "Antonio";
    h.date = "2026-12-17";
    h.revision = "B";
    h.sheetNumber = "LX-101";
    return h;
}

static void testCommon() {
    CHECK(sanitizeFilename("Gala Night! 2026") == "Gala-Night-2026");
    CHECK(sanitizeFilename("  --  ") == "document");
    CHECK(sanitizeFilename("LX/101 rev.B") == "LX-101-rev-B");
    CHECK(suggestedFilename(makeHeader(), "Patch Sheet", ExportFormat::Csv) ==
          "Gala_Patch-Sheet_Rev-B.csv");
    DocumentHeader bare;
    bare.revision.clear();
    CHECK(suggestedFilename(bare, "Cue Sheet", ExportFormat::Json) == "Cue-Sheet.json");
    CHECK(nextRevision("A") == "B");
    CHECK(nextRevision("Z") == "AA");
    CHECK(nextRevision("AZ") == "BA");
    CHECK(nextRevision("9") == "10");
    CHECK(nextRevision("") == "A");
    CHECK(formatNumber(3.50) == "3.5");
    CHECK(formatNumber(3.00) == "3");
    CHECK(formatNumber(-0.001) == "0");
    CHECK(formatNumber(1.367, 1) == "1.4");
    CHECK(formatCueNumber(5) == "5");
    CHECK(formatCueNumber(5.5) == "5.5");
    CHECK(formatCueNumber(5.25) == "5.25");
    CHECK(jsonEscape("a\"b\nc") == "\"a\\\"b\\nc\"");
    CHECK(containsIgnoreCase("Front Wash", "wash"));
    CHECK(!containsIgnoreCase("Front", "wash"));
    CHECK(checksumHex("abc") == checksumHex("abc"));
    CHECK(checksumHex("abc") != checksumHex("abd"));
    CHECK(checksumHex("abc").size() == 16);
    CHECK(std::string(fileExtension(ExportFormat::Svg)) == "svg");
    CHECK(std::string(mimeType(ExportFormat::Json)) == "application/json");
    const auto block = makeHeader().titleBlock();
    CHECK(block.size() == 6 && block[0].first == "Show" && block[0].second == "Gala");
}

static void testPlot() {
    auto patch = makePatch();
    auto meta = makeMeta();
    PlotOptions options;
    options.header = makeHeader();
    options.header.showName = "Gala & <Co>";
    const std::vector<Placement> placements = {
        {1, -2.0, 6.0, 7.0, 0.0, ""},
        {2, 2.0, 6.0, 7.0, 15.0, ""},
        {11, 0.0, 2.0, 6.0, 0.0, ""},
    };
    const std::vector<PlotPosition> positions = {
        {"FOH", -3, 6, 3, 6, 7.0},
        {"LX1", -4, 2, 4, 2, 6.0},
    };
    LightingPlot plot = buildPlot(patch, meta, placements, positions, options);
    CHECK(plot.placedCount == 3 && plot.unplacedCount == 1);
    CHECK(plot.fixtures.size() == 4);
    // Sorted by position/unit: FOH 1, FOH 2, LX1, LX2.
    CHECK(plot.fixtures[0].fixtureId == 1 && plot.fixtures[2].fixtureId == 11);
    CHECK(plot.fixtures[0].symbol == SymbolKind::Conventional);
    CHECK(plot.fixtures[2].symbol == SymbolKind::LedWash);
    CHECK(plot.fixtures[3].symbol == SymbolKind::MovingSpot);
    CHECK(plot.fixtures[0].callout(true, true) == "1.001 · L201");
    CHECK(plot.fixtures[2].callout(true, true) == "1.101");
    CHECK(hasCode(plot.issues, "plot.unplaced"));
    CHECK(hasCode(plot.issues, "plot.unknown-position"));  // LX2 not drawn
    CHECK(plot.legend.size() == 3);
    CHECK(plot.legend[0].count == 2 && plot.legend[0].placed == 2);
    CHECK_NEAR(plot.bounds.minX, -4.0);
    CHECK_NEAR(plot.bounds.maxX, 4.0);
    CHECK_NEAR(plot.bounds.minY, 2.0);
    CHECK_NEAR(plot.bounds.maxY, 6.0);
    CHECK_NEAR(positions[1].lengthM(), 8.0);

    const std::string svg = plot.toSvg();
    CHECK_CONTAINS(svg, "<svg");
    CHECK_CONTAINS(svg, "AUDIENCE");
    CHECK_CONTAINS(svg, "LEGEND");
    CHECK_CONTAINS(svg, "1.101");
    CHECK_CONTAINS(svg, "L201");
    CHECK_CONTAINS(svg, "Gala &amp; &lt;Co&gt;");  // escaped title
    CHECK_CONTAINS(svg, "Scale 1:");
    CHECK_CONTAINS(svg, "1 fixture(s) not placed");
    CHECK(svg == plot.toSvg());  // deterministic

    pw::Report report = plot.toReport();
    CHECK(report.title == "Lighting Plot");
    CHECK(report.tables.size() == 3);  // schedule, legend, positions
    CHECK(report.tables[0].rows.size() == 4);
    CHECK(report.tables[0].rows[3][9].empty());  // unplaced spot: no X

    // Duplicate / unknown placements and overlapping symbols.
    const std::vector<Placement> bad = {
        {1, 0.0, 0.0, 0, 0, ""}, {1, 1.0, 0.0, 0, 0, ""},
        {99, 0.0, 0.0, 0, 0, ""}, {2, 0.1, 0.0, 0, 0, ""},
    };
    LightingPlot badPlot = buildPlot(patch, meta, bad, {}, options);
    CHECK(hasCode(badPlot.issues, "plot.duplicate-placement"));
    CHECK(hasCode(badPlot.issues, "plot.unknown-fixture"));
    CHECK(hasCode(badPlot.issues, "plot.symbol-overlap"));
    CHECK(countSeverity(badPlot.issues, Severity::Error) == 2);

    // Symbol inference edge cases.
    CHECK(inferSymbol(nullptr, "") == SymbolKind::Other);
    FixtureProfile strobe{"strobe-x", "Acme", "Strobe 3000",
                          {{"2ch", {{"DIMMER", 8, 0}, {"STROBE", 8, 0}}}}};
    CHECK(inferSymbol(&strobe, "2ch") == SymbolKind::Strobe);
    FixtureProfile wash{"wash-x", "Acme", "Moving Wash",
                        {{"4ch", {{"PAN", 16, .5}, {"TILT", 16, .5}, {"RED", 8, 0}}}}};
    CHECK(inferSymbol(&wash, "4ch") == SymbolKind::MovingWash);

    // Empty rig still renders a sheet.
    PatchManager empty;
    LightingPlot emptyPlot = buildPlot(empty, {}, {}, {}, options);
    CHECK(emptyPlot.bounds.empty);
    CHECK_CONTAINS(emptyPlot.toSvg(), "</svg>");
}

static void testPatchSheet() {
    auto patch = makePatch();
    auto meta = makeMeta();
    PatchSheetOptions options;
    options.header = makeHeader();
    PatchSheetModel sheet = buildPatchSheet(patch, meta, options);
    CHECK(sheet.rows.size() == 4);
    CHECK(sheet.rows[0].fixtureId == 1 && sheet.rows[2].fixtureId == 11 &&
          sheet.rows[3].fixtureId == 21);  // address order
    CHECK(sheet.rows[2].endAddress == 105);
    CHECK(sheet.rows[2].cell(PatchColumn::Address) == "1.101");
    CHECK(sheet.rows[2].cell(PatchColumn::EndAddress) == "1.105");
    CHECK(sheet.rows[0].cell(PatchColumn::Groups) == "Fronts");
    CHECK(sheet.totalFixtures == 4 && sheet.totalSlots == 18);
    CHECK_NEAR(sheet.totalPowerW, 2530.0);
    CHECK_NEAR(sheet.totalWeightKg, 35.5);
    CHECK(sheet.issues.empty());
    CHECK(sheet.universes.size() == 2);
    const UniverseStat& u1 = sheet.universes[0];
    CHECK(u1.universe == 1 && u1.usedSlots == 7 && u1.freeSlots == 505);
    CHECK(u1.firstFree == 3 && u1.largestFreeGap == 407 && u1.gapCount == 2);
    CHECK(u1.lastUsed == 105);
    CHECK_NEAR(u1.occupancyPct, 700.0 / 512.0);
    const UniverseStat& u2 = sheet.universes[1];
    CHECK(u2.usedSlots == 11 && u2.firstFree == 12 && u2.largestFreeGap == 501);

    // Grouping with subtotals.
    PatchSheetOptions grouped = options;
    grouped.groupBy = PatchGroupBy::Position;
    PatchSheetModel byPos = buildPatchSheet(patch, meta, grouped);
    CHECK(byPos.groups.size() == 3);
    CHECK(byPos.groups[0].title == "FOH" && byPos.groups[0].fixtureCount == 2);
    CHECK(byPos.groups[0].totalSlots == 2);
    CHECK_NEAR(byPos.groups[0].powerW, 2000.0);
    pw::Report groupedReport = byPos.toReport();
    CHECK(groupedReport.tables.size() == 4);  // 3 groups + universe summary
    CHECK_CONTAINS(groupedReport.tables[0].footnote, "2000 W");

    // Filters.
    PatchSheetOptions filtered = options;
    filtered.filter.universes = {2};
    CHECK(buildPatchSheet(patch, meta, filtered).rows.size() == 1);
    filtered.filter = {};
    filtered.filter.positionContains = "lx";
    CHECK(buildPatchSheet(patch, meta, filtered).rows.size() == 2);
    filtered.filter = {};
    filtered.filter.typeContains = "wash";
    CHECK(buildPatchSheet(patch, meta, filtered).rows.size() == 1);
    filtered.filter = {};
    filtered.filter.minFootprint = 11;
    CHECK(buildPatchSheet(patch, meta, filtered).rows.size() == 1);

    // Custom column schema flows into the report.
    PatchSheetOptions cols = options;
    cols.columns = {PatchColumn::Fixture, PatchColumn::Address, PatchColumn::Circuit};
    cols.universeSummary = false;
    pw::Report colReport = buildPatchSheet(patch, meta, cols).toReport();
    CHECK(colReport.tables.size() == 1);
    CHECK(colReport.tables[0].columns.size() == 3);
    CHECK(colReport.tables[0].columns[2] == "Circuit");
    CHECK(colReport.tables[0].rows[0][2] == "D1");

    // JSON carries typed numbers.
    const std::string json = sheet.toJson();
    CHECK_CONTAINS(json, "\"document\": \"patch-sheet\"");
    CHECK_CONTAINS(json, "\"fixture\": 11");
    CHECK_CONTAINS(json, "\"usedSlots\": 7");
    CHECK_CONTAINS(json, "\"powerW\": 2530");

    // Required-meta warnings.
    PatchSheetOptions strict = options;
    strict.requirePosition = true;
    strict.requireCircuit = true;
    PatchSheetModel strictSheet = buildPatchSheet(patch, meta, strict);
    CHECK(hasCode(strictSheet.issues, "patch.missing-circuit"));  // 11 and 21
    CHECK(!hasCode(strictSheet.issues, "patch.missing-position"));

    // Raw imported patch with every classic defect.
    const std::vector<FixtureInstance> raw = {
        {1, "A", "generic-dimmer", "1ch", 1, 1},
        {1, "A again", "generic-dimmer", "1ch", 1, 1},       // dup id + overlap
        {2, "B", "no-such-profile", "1ch", 1, 10},            // unknown profile
        {3, "C", "generic-spot", "standard", 1, 510},         // spills past 512
        {4, "D", "generic-rgbw", "bogus-mode", 1, 50},        // unknown mode
        {5, "E", "generic-dimmer", "1ch", 0, 600},            // bad universe/address
    };
    PatchSheetModel broken = buildPatchSheet(raw, patch, meta, options);
    CHECK(hasCode(broken.issues, "patch.duplicate-id"));
    CHECK(hasCode(broken.issues, "patch.overlap"));
    CHECK(hasCode(broken.issues, "patch.unknown-profile"));
    CHECK(hasCode(broken.issues, "patch.unknown-mode"));
    CHECK(hasCode(broken.issues, "patch.spill"));
    CHECK(hasCode(broken.issues, "patch.bad-universe"));
    CHECK(hasCode(broken.issues, "patch.bad-address"));
    PatchSheetOptions onlyIssues = options;
    onlyIssues.filter.onlyWithIssues = true;
    CHECK(buildPatchSheet(raw, patch, meta, onlyIssues).rows.size() == 6);
}

static Sequence makeSequence() {
    Sequence seq;
    seq.id = 1;
    seq.name = "Main";
    seq.tracking = true;
    seq.addCue(Cue{1, "Preset", 3.0, 3.0, 0.0, false, 0.0,
                   {{1, {{"DIMMER", 0.5}}}, {2, {{"DIMMER", 0.5}}}}});
    seq.addCue(Cue{2, "Wash up", 0.0, 0.0, 0.0, true, 2.0,
                   {{11, {{"DIMMER", 1.0}, {"RED", 1.0}}}}});
    seq.addCue(Cue{3, "Same again", 2.0, 2.0, 0.0, false, 0.0,
                   {{1, {{"DIMMER", 0.5}}}}});
    seq.addCue(Cue{4, "Blackout", 1.0, 1.0, 0.0, false, 0.0,
                   {{1, {{"DIMMER", 0.0}}}, {2, {{"DIMMER", 0.0}}},
                    {11, {{"DIMMER", 0.0}}}}});
    return seq;
}

static void testCueSheet() {
    CueMetaMap meta;
    meta[1] = {std::nullopt, "", "Act 1", "Scene 1", "", ""};
    meta[2] = {std::nullopt, "", "Act 1", "Scene 1", "on the beat", ""};
    meta[3] = {std::nullopt, "", "Act 1", "Scene 2", "", "warn follow spot"};
    meta[4] = {std::nullopt, "", "Act 1", "Scene 2", "interval", ""};
    CueSheetOptions options;
    options.header = makeHeader();
    CueSheetModel sheet = buildCueSheet(makeSequence(), meta, options);
    CHECK(sheet.rows.size() == 4);
    CHECK(sheet.rows[0].changedFixtures == 2 && sheet.rows[0].changedAttributes == 2);
    CHECK(sheet.rows[1].isSnap && sheet.rows[1].trigger == CueTrigger::Follow);
    CHECK(sheet.rows[1].triggerLabel() == "Follow 2.0s");
    CHECK(sheet.rows[2].changedAttributes == 0);
    CHECK(sheet.rows[3].isBlackout);
    CHECK(sheet.snapCount == 1 && sheet.followCount == 1 && sheet.blackoutCount == 1);
    CHECK_NEAR(sheet.timedRuntimeSec, 8.0);  // 3 + (0+2) + 2 + 1
    CHECK_NEAR(sheet.longestFadeSec, 3.0);
    CHECK(sheet.groups.size() == 2);
    CHECK(sheet.groups[0].title == "Act 1 — Scene 1" && sheet.groups[0].cueCount == 2);
    CHECK_NEAR(sheet.groups[0].timedSeconds, 5.0);
    CHECK(hasCode(sheet.issues, "cue.no-change"));

    pw::Report report = sheet.toReport();
    CHECK(report.title == "Cue Sheet");
    CHECK(report.tables.size() == 2);
    CHECK(report.tables[1].rows[1][7].find("BLACKOUT") != std::string::npos);

    const std::string script = sheet.callerScript();
    CHECK_CONTAINS(script, "STANDBY LX 1 'Preset' (fade 3.0s)");
    CHECK_CONTAINS(script, "LX 1 GO");
    CHECK_CONTAINS(script, "LX 2 auto-follows after 2.0s — no GO");
    CHECK_CONTAINS(script, "BLACKOUT");
    CHECK_CONTAINS(script, "warn follow spot");
    CHECK_CONTAINS(script, "== Act 1 — Scene 2 ==");

    const std::string json = sheet.toJson();
    CHECK_CONTAINS(json, "\"trigger\": \"Follow\"");
    CHECK_CONTAINS(json, "\"blackout\": true");
    CHECK_CONTAINS(json, "\"timedRuntimeSec\": 8");

    // Cue-only (non-tracking): repeating a value counts as a change again.
    Sequence cueOnly = makeSequence();
    cueOnly.tracking = false;
    CueSheetModel co = buildCueSheet(cueOnly, {}, options);
    CHECK(co.rows[2].changedAttributes == 1);
    CHECK(co.groups.size() == 1);  // no meta -> single group

    // Raw defective cue list.
    const std::vector<Cue> raw = {
        Cue{5, "A", -1.0, 0, 0, false, 0, {{1, {{"DIMMER", 1.0}}}}},
        Cue{5, "dup", 1.0, 0, 0, false, 0, {}},
        Cue{3, "backwards", 1.0, 0, 0, true, 0.0, {{1, {{"DIMMER", 0.0}}}}},
    };
    CueMetaMap rawMeta;
    rawMeta[3] = {CueTrigger::Timecode, "", "", "", "", ""};
    CueSheetModel broken = buildCueSheet(raw, 7, "Raw", true, rawMeta, options);
    CHECK(hasCode(broken.issues, "cue.duplicate-number"));
    CHECK(hasCode(broken.issues, "cue.out-of-order"));
    CHECK(hasCode(broken.issues, "cue.negative-time"));
    CHECK(hasCode(broken.issues, "cue.empty"));
    CHECK(hasCode(broken.issues, "cue.follow-no-time"));
    CHECK(hasCode(broken.issues, "cue.follow-last"));
    CHECK(hasCode(broken.issues, "cue.timecode-missing"));
    CHECK(broken.rows[2].triggerLabel() == "Timecode");

    // Empty sequence.
    Sequence emptySeq;
    CueSheetModel empty = buildCueSheet(emptySeq, {}, options);
    CHECK(empty.rows.empty() && empty.groups.empty());
    CHECK_CONTAINS(empty.callerScript(), "(no cues)");
    CHECK(empty.toReport().tables.size() == 1);
}

static void testExportBundle() {
    auto patch = makePatch();
    auto meta = makeMeta();
    PlotOptions plotOptions;
    plotOptions.header = makeHeader();
    LightingPlot plot = buildPlot(patch, meta, {{1, -2, 6, 7, 0, ""}}, {}, plotOptions);
    PatchSheetOptions patchOptions;
    patchOptions.header = makeHeader();
    PatchSheetModel patchSheet = buildPatchSheet(patch, meta, patchOptions);
    CueSheetOptions cueOptions;
    cueOptions.header = makeHeader();
    CueSheetModel cueSheet = buildCueSheet(makeSequence(), {}, cueOptions);

    ExportBundle bundle = buildExportBundle(&plot, &patchSheet, {cueSheet});
    CHECK(bundle.documents.size() == 9);  // 2 plot + 3 patch + 4 cue
    std::set<std::string> names;
    for (const auto& d : bundle.documents) {
        CHECK(names.insert(d.filename).second);  // unique
        CHECK(d.bytes() == d.content.size() && d.bytes() > 0);
        CHECK(d.checksum() == checksumHex(d.content));
    }
    CHECK(bundle.find("Gala_Lighting-Plot_Rev-B.svg") != nullptr);
    CHECK(bundle.find("Gala_Patch-Sheet_Rev-B.json") != nullptr);
    CHECK(bundle.find("Gala_Cue-Sheet-Seq-1_Rev-B.txt") != nullptr);
    CHECK(bundle.find("nope.csv") == nullptr);
    const std::string manifest = bundle.manifestJson();
    CHECK_CONTAINS(manifest, "\"fnv1a64\"");
    CHECK_CONTAINS(manifest, "\"totalBytes\": " + std::to_string(bundle.totalBytes()));
    CHECK_CONTAINS(bundle.find("Gala_Cue-Sheet-Seq-1_Rev-B.txt")->content, "STANDBY LX");

    // Duplicate sequence ids de-duplicate filenames.
    ExportBundle dup = buildExportBundle(nullptr, nullptr, {cueSheet, cueSheet});
    CHECK(dup.documents.size() == 8);
    CHECK(dup.find("Gala_Cue-Sheet-Seq-1_Rev-B-2.csv") != nullptr);

    // Write to disk + manifest.
    const std::string dir = (std::filesystem::temp_directory_path() / "paper2-test-bundle").string();
    std::filesystem::remove_all(dir);
    std::string error;
    CHECK(writeExportBundle(dir, bundle, &error));
    CHECK(std::filesystem::exists(dir + "/manifest.json"));
    CHECK(std::filesystem::exists(dir + "/Gala_Patch-Sheet_Rev-B.csv"));
    std::ifstream in(dir + "/manifest.json");
    std::stringstream ss;
    ss << in.rdbuf();
    CHECK(ss.str() == manifest);
    std::filesystem::remove_all(dir);

    ExportBundle empty = buildExportBundle(nullptr, nullptr, {});
    CHECK(empty.documents.empty() && empty.totalBytes() == 0);
    CHECK_CONTAINS(empty.manifestJson(), "\"files\": []");
}

int main() {
    testCommon();
    testPlot();
    testPatchSheet();
    testCueSheet();
    testExportBundle();
    std::cout << "paper2 tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
