// LUMEN paperwork tests: tiny self-contained harness (no gtest).
// Build: g++ -std=c++20 -Iinclude src/core/fixture.cpp src/core/console.cpp src/core/dmx_engine.cpp
//        src/paperwork/*.cpp tests/paperwork/main.cpp -o /tmp/paperwork_tests
#include "lumen/paperwork/export.hpp"
#include "lumen/paperwork/paperwork.hpp"
#include "lumen/paperwork/print_layout.hpp"

#include <cmath>
#include <filesystem>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>

using namespace lumen::paperwork;
using namespace lumen::core;

static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_CONTAINS(hay, needle) \
    CHECK((hay).find(needle) != std::string::npos)

static PatchManager makePatch() {
    PatchManager patch;
    patch.addProfile(makeDimmerProfile());
    patch.addProfile(makeRgbwProfile());
    patch.addProfile(makeMovingHeadProfile());
    // Deliberately patched out of address order.
    patch.patch({11, "Wash 1", "generic-rgbw", "5ch", 1, 101});
    patch.patch({1, "Front 1", "generic-dimmer", "1ch", 1, 1});
    patch.patch({2, "Front 2", "generic-dimmer", "1ch", 1, 2});
    patch.patch({21, "Spot 1", "generic-spot", "standard", 2, 1});  // 11 ch
    patch.createGroup(1, "Fronts", {1, 2});
    return patch;
}

static FixtureMetaMap makeMeta() {
    FixtureMetaMap meta;
    meta[1] = {"FOH", "1", "D1", "L201", "", "Front wash", "", 1000, 5.0};
    meta[2] = {"FOH", "2", "D2", "L201", "", "Front wash", "", 1000, 5.0};
    meta[11] = {"LX1", "1", "", "", "", "Colour wash", "check fan", 180, 7.5};
    meta[21] = {"LX2", "1", "", "", "dots", "Special", "", 350, 18.0};
    return meta;
}

static void testFormatting() {
    CHECK(formatAddress(2, 1) == "2.001");
    CHECK(formatAddress(1, 512) == "1.512");
    CHECK(formatSeconds(0, true) == "-");
    CHECK(formatSeconds(3.0) == "3.0s");
    CHECK(formatSeconds(65.0) == "1m 05.0s");
    CHECK(formatSeconds(600.0) == "10m 00.0s");
}

static void testPatchSheet() {
    auto patch = makePatch();
    auto meta = makeMeta();
    Report r = patchSheet(patch, meta, {"Gala"});
    CHECK(r.title == "Patch Sheet");
    CHECK(r.showName == "Gala");
    CHECK(r.tables.size() == 2);
    const Table& t = r.tables[0];
    CHECK(t.rows.size() == 4);
    // Address order: 1.001, 1.002, 1.101, 2.001
    CHECK(t.rows[0][0] == "1" && t.rows[0][4] == "1.001" && t.rows[0][5] == "1.001");
    CHECK(t.rows[2][0] == "11" && t.rows[2][4] == "1.101" && t.rows[2][5] == "1.105");
    CHECK(t.rows[3][0] == "21" && t.rows[3][4] == "2.001" && t.rows[3][5] == "2.011");
    CHECK(t.rows[3][6] == "11");                       // footprint
    CHECK(t.rows[0][2] == "Generic Dimmer");
    CHECK(t.rows[0][7] == "FOH" && t.rows[0][9] == "D1");
    CHECK(r.warnings.empty());
    // Universe summary: U1 used 1+1+5=7, U2 used 11.
    const Table& s = r.tables[1];
    CHECK(s.rows.size() == 2);
    CHECK(s.rows[0][0] == "1" && s.rows[0][1] == "3" && s.rows[0][2] == "7");
    CHECK(s.rows[0][3] == "505" && s.rows[0][5] == "105");
    CHECK(s.rows[1][2] == "11");

    // Fixture-id sort.
    PatchSheetOptions byId; byId.sort = PatchSort::FixtureId;
    byId.universeSummary = false;
    Report r2 = patchSheet(patch, meta, byId);
    CHECK(r2.tables.size() == 1);
    CHECK(r2.tables[0].rows[0][0] == "1" && r2.tables[0].rows[3][0] == "21");

    // Empty patch still yields a valid sheet.
    PatchManager empty;
    Report r3 = patchSheet(empty);
    CHECK(r3.tables[0].rows.empty());
    CHECK(!r3.tables[0].footnote.empty());
}

static void testAnalyzePatch() {
    auto patch = makePatch();
    std::vector<FixtureInstance> bad = {
        {1, "A", "generic-rgbw", "5ch", 1, 100},
        {2, "B", "generic-rgbw", "5ch", 1, 103},   // overlaps A
        {2, "dup", "generic-dimmer", "1ch", 1, 200}, // duplicate id
        {3, "C", "no-such", "x", 1, 300},           // unknown profile
        {4, "D", "generic-spot", "standard", 1, 505}, // spills past 512
        {5, "E", "generic-dimmer", "1ch", 0, 999},  // bad universe/address
    };
    auto warnings = analyzePatch(bad, patch);
    CHECK(warnings.size() >= 6);
    std::string all;
    for (auto& w : warnings) all += w + "\n";
    CHECK_CONTAINS(all, "overlaps");
    CHECK_CONTAINS(all, "duplicate");
    CHECK_CONTAINS(all, "unknown profile");
    CHECK_CONTAINS(all, "spills past channel 512");
    CHECK(analyzePatch(patch.fixtures(), patch).empty());
}

static void testChannelHookup() {
    auto patch = makePatch();
    Report r = channelHookup(patch, makeMeta(), {"Gala"});
    const Table& t = r.tables[0];
    // 1 + 1 + 5 + 11 = 18 slots.
    CHECK(t.rows.size() == 18);
    CHECK(t.rows[0][0] == "1.001" && t.rows[0][3] == "DIMMER");
    CHECK(t.rows[0][4] == "D1");                        // circuit from meta
    // Spot PAN/TILT are 16-bit: coarse/fine rows.
    bool sawCoarse = false, sawFine = false;
    for (auto& row : t.rows) {
        if (row[3] == "PAN (coarse)") { sawCoarse = true; CHECK(row[0] == "2.001"); }
        if (row[3] == "PAN (fine)") { sawFine = true; CHECK(row[0] == "2.002"); }
    }
    CHECK(sawCoarse && sawFine);
    // Free ranges: U1 gaps 3-100, 106-512; U2 gap 12-512.
    const Table& free_ = r.tables[1];
    CHECK(free_.rows.size() == 3);
    CHECK(free_.rows[0][1] == "3-100" && free_.rows[0][2] == "98");
    CHECK(free_.rows[1][1] == "106-512");
    CHECK(free_.rows[2][0] == "2" && free_.rows[2][1] == "12-512");
}

static void testMagicSheet() {
    auto patch = makePatch();
    MagicSheet sheet = magicSheet(patch, makeMeta(), 1, "Gala");
    CHECK(sheet.fixtureCount == 4);
    CHECK(sheet.groups.size() == 3);                    // FOH, LX1, LX2
    CHECK(sheet.groups[0].title == "FOH");
    CHECK(sheet.groups[0].cells.size() == 2);
    CHECK(sheet.groups[0].rows() == 2);                 // 1 column -> 2 rows
    CHECK(sheet.groups[0].cells[1].row == 1 && sheet.groups[0].cells[1].column == 0);
    CHECK(sheet.groups[0].cells[0].address == "1.001");
    CHECK(sheet.groups[0].cells[0].color == "L201");

    // No meta: falls back to group name, then Unassigned.
    MagicSheet bare = magicSheet(patch, {}, 6);
    bool sawFronts = false, sawUnassigned = false;
    for (auto& g : bare.groups) {
        if (g.title == "Fronts") sawFronts = true;
        if (g.title == "Unassigned") sawUnassigned = true;
    }
    CHECK(sawFronts && sawUnassigned);
    Report r = sheet.toReport();
    CHECK(r.totalRows() == 4);
}

static Sequence makeSequence(bool tracking) {
    Sequence seq;
    seq.id = 1; seq.name = "Main"; seq.tracking = tracking;
    Cue c1; c1.number = 1; c1.name = "House"; c1.fadeIn = 3;
    c1.values[1] = {{"DIMMER", 0.8}};
    c1.values[2] = {{"DIMMER", 0.8}};
    Cue c2; c2.number = 2; c2.name = "Opening"; c2.fadeIn = 2;
    c2.follow = true; c2.followTime = 4;
    c2.values[1] = {{"DIMMER", 0.8}};                   // unchanged (tracking)
    c2.values[11] = {{"DIMMER", 1.0}, {"RED", 1.0}};    // new
    Cue c3; c3.number = 3; c3.name = "Finale"; c3.fadeIn = 1; c3.delay = 0.5;
    c3.values[1] = {{"DIMMER", 1.0}};                   // changed
    seq.addCue(c1); seq.addCue(c2); seq.addCue(c3);
    return seq;
}

static void testCueList() {
    Report r = cueListReport(makeSequence(true), {"Gala"});
    const Table& t = r.tables[0];
    CHECK(t.rows.size() == 3);
    CHECK(t.rows[0][8] == "2");                         // changed in cue 1
    CHECK(t.rows[1][7] == "3" && t.rows[1][8] == "2");  // stored 3, changed 2
    CHECK(t.rows[2][8] == "1");
    CHECK(t.rows[1][5] == "4.0s");                      // follow
    CHECK(t.rows[0][5] == "-");
    CHECK(t.rows[2][4] == "0.5s");                      // delay
    // Runtime: (3) + (2+4) + (0.5+1) = 10.5s in meta.
    bool sawRuntime = false;
    for (auto& [k, v] : r.meta) if (v == "10.5s") sawRuntime = true;
    CHECK(sawRuntime);

    // Cue-only: everything stored counts as changed.
    Report r2 = cueListReport(makeSequence(false));
    CHECK(r2.tables[0].rows[1][8] == "3");

    Console console;
    console.sequences[1] = makeSequence(true);
    console.sequences[2] = makeSequence(true);
    console.sequences[2].id = 2;
    Report all = cueListReport(console);
    CHECK(all.tables.size() == 2);
    CHECK(all.totalRows() == 6);
}

static void testFixtureSchedule() {
    auto patch = makePatch();
    Report r = fixtureSchedule(patch, makeMeta(), {"Gala"});
    const Table& t = r.tables[0];
    CHECK(t.rows.size() == 4);                          // 3 types + TOTAL
    const auto& total = t.rows.back();
    CHECK(total[0] == "TOTAL" && total[2] == "4");
    CHECK(total[4] == "18");                            // channels
    CHECK(total[5] == "2530");                          // watts
    CHECK(total[6] == "35.5");                          // kg
    // Instrument schedule sorted by position: FOH, FOH, LX1, LX2.
    const Table& inst = r.tables[1];
    CHECK(inst.rows.size() == 4);
    CHECK(inst.rows[0][0] == "FOH" && inst.rows[3][0] == "LX2");
    CHECK(inst.rows[0][6] == "D1" && inst.rows[0][7] == "L201");
}

static void testCsv() {
    Table t;
    t.columns = {"Name", "Note"};
    t.rows = {{"Wash, left", "say \"hi\""}, {"=SUM(A1:A2)", "line1\nline2"},
              {"plain", "semi;colon"}};
    std::string csv = tableToCsv(t);
    CHECK_CONTAINS(csv, "\"Wash, left\",\"say \"\"hi\"\"\"\r\n");
    CHECK_CONTAINS(csv, "'=SUM(A1:A2)");                // formula guard
    CHECK_CONTAINS(csv, "\"line1\nline2\"");
    CHECK(csv.find("semi;colon") != std::string::npos); // ; not special for ,
    CsvOptions eu; eu.delimiter = ';'; eu.bom = true; eu.guardFormulas = false;
    std::string csv2 = tableToCsv(t, eu);
    CHECK(csv2.rfind("\xEF\xBB\xBF", 0) == 0);
    CHECK_CONTAINS(csv2, "\"semi;colon\"");
    CHECK_CONTAINS(csv2, "=SUM(A1:A2)");                // guard off

    Report r = patchSheet(makePatch(), makeMeta(), {"Gala"});
    std::string full = reportToCsv(r);
    CHECK_CONTAINS(full, "Patch Sheet");
    CHECK_CONTAINS(full, "Show,Gala");
    CHECK_CONTAINS(full, "Universe summary");
}

static void testHtml() {
    Report r;
    r.title = "Patch <Sheet> & Co";
    r.showName = "Gala \"2026\"";
    r.meta = {{"Show", "Gala"}};
    Table t; t.title = "Patch"; t.columns = {"Fixture", "Name"};
    t.rows = {{"1", "<script>alert(1)</script>"}};
    r.tables = {t, t};
    r.warnings = {"Fixture 1 overlaps fixture 2"};
    std::string html = reportToHtml(r);
    CHECK_CONTAINS(html, "<!DOCTYPE html>");
    CHECK_CONTAINS(html, "@page { size: A4;");
    CHECK_CONTAINS(html, "Patch &lt;Sheet&gt; &amp; Co");
    CHECK(html.find("<script>") == std::string::npos);  // escaped
    CHECK_CONTAINS(html, "&lt;script&gt;");
    CHECK_CONTAINS(html, "table-header-group");         // repeating header
    CHECK_CONTAINS(html, "page-break");                 // between tables
    CHECK_CONTAINS(html, "Warnings");
    CHECK(html.find("http://") == std::string::npos);   // self-contained
    CHECK(html.find("https://") == std::string::npos);

    HtmlOptions landscape;
    landscape.page.landscape = true;
    landscape.page.paper = Paper::Letter;
    CHECK_CONTAINS(reportToHtml(r, landscape), "size: Letter landscape");
}

static void testText() {
    Report r = patchSheet(makePatch(), makeMeta(), {"Gala"});
    std::string text = reportToText(r);
    CHECK_CONTAINS(text, "Patch Sheet");
    CHECK_CONTAINS(text, "Show: Gala");
    CHECK_CONTAINS(text, "1.101");
    CHECK_CONTAINS(text, "-+-");
    TextOptions narrow; narrow.maxColumnWidth = 6;
    std::string cut = reportToText(r, narrow);
    CHECK_CONTAINS(cut, "…");                           // truncation marker
}

static void testPrintLayout() {
    PageSetup a4;
    CHECK(a4.validate().empty());
    CHECK(std::abs(a4.printableWidthMm() - 186.0) < 0.01);
    PageSetup landscape; landscape.landscape = true;
    CHECK(landscape.printableWidthMm() > a4.printableWidthMm());
    CHECK_CONTAINS(cssPageRule(landscape), "A4 landscape");
    CHECK(std::string(paperName(Paper::Legal)) == "Legal");

    Table t;
    t.columns = {"A", "B"};
    t.columnWeights = {1, 3};
    for (int i = 0; i < 200; ++i) t.rows.push_back({std::to_string(i), "x"});
    TableLayout layout = layoutTable(t, a4);
    CHECK(layout.ok);
    CHECK(layout.rowsPerPage > 20 && layout.rowsPerPage < 80);
    CHECK(layout.pageCount > 1);
    CHECK(std::abs(layout.columnWidthsMm[0] + layout.columnWidthsMm[1] -
                   layout.printableWidthMm) < 0.01);
    CHECK(layout.columnWidthsMm[1] > layout.columnWidthsMm[0] * 2.9);
    // Ranges cover every row exactly once, in order.
    std::size_t covered = 0;
    for (auto& [b, e] : layout.pageRowRanges) { CHECK(b == covered); covered = e; }
    CHECK(covered == 200);

    // Empty table = one page, zero rows.
    Table empty; empty.columns = {"A"};
    TableLayout el = layoutTable(empty, a4);
    CHECK(el.ok && el.pageCount == 1 && el.pageRowRanges[0].second == 0);

    // Invalid setup is reported, not crashed on.
    PageSetup bad; bad.marginLeftMm = 150; bad.marginRightMm = 150;
    CHECK(!bad.validate().empty());
    CHECK(!layoutTable(t, bad).ok);
    PageSetup badFont; badFont.fontPt = 100;
    CHECK(!badFont.validate().empty());

    Report r = patchSheet(makePatch(), makeMeta());
    PaginatedReport paged = paginateReport(r, a4);
    CHECK(paged.ok);
    CHECK(paged.totalPages() == 2);                     // one page per table
    CHECK(paged.pages[0].pageNumber == 1 && paged.pages[1].pageNumber == 2);
    CHECK(paged.pages[1].tableIndex == 1 && paged.pages[1].firstPageOfTable);
    CHECK(!paginateReport(r, bad).ok);
}

static void testWriteFile() {
    const std::string path = (std::filesystem::temp_directory_path() / "lumen_paperwork_test.csv").string();
    std::string error;
    CHECK(writeTextFile(path, "a,b\r\n", &error));
    std::ifstream in(path);
    std::string content((std::istreambuf_iterator<char>(in)),
                        std::istreambuf_iterator<char>());
    CHECK(content == "a,b\r\n");
    std::remove(path.c_str());
    CHECK(!writeTextFile("/nonexistent-dir-xyz/f.csv", "x", &error));
    CHECK(!error.empty());
}

int main() {
    testFormatting();
    testPatchSheet();
    testAnalyzePatch();
    testChannelHookup();
    testMagicSheet();
    testCueList();
    testFixtureSchedule();
    testCsv();
    testHtml();
    testText();
    testPrintLayout();
    testWriteFile();
    std::cout << "paperwork: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
