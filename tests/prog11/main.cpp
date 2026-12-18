// LUMEN prog11 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        tests/prog11/main.cpp -o /tmp/prog11_tests && /tmp/prog11_tests
#include "lumen/prog11/prog11.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::prog11;
namespace prog2 = lumen::prog2;
namespace prog10 = lumen::prog10;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) <= 1e-9)

static double entryVal(const EntryMap& entries, FixtureId id,
                       const std::string& attr) {
    auto fi = entries.find(id);
    if (fi == entries.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second.value;
}
static prog2::ProgrammerDesk& deskOf(Prog11Desk& desk) {
    return desk.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
static prog2::AttrEntry entry(double value, double fade = 0.0,
                              double delay = 0.0, bool active = true) {
    prog2::AttrEntry e;
    e.value = value;
    e.fade = fade;
    e.delay = delay;
    e.active = active;
    return e;
}

// ------------------------------------------------------------ home values
static void testHomes() {
    HomeBook book;
    CHECK(book.set("Pan", 0.5));
    CHECK(book.set("pan", 0.25, 7));            // fixture-specific
    CHECK(book.setFeatureHome(FeatureGroup::Color, 1.0));
    CHECK(!book.set("", 0.5));
    CHECK(!book.set("pan", std::numeric_limits<double>::quiet_NaN()));
    CHECK(!book.set("pan", 0.5, -1));
    CHECK_NEAR(book.homeFor(1, "pan").value_or(-1), 0.5);
    CHECK_NEAR(book.homeFor(7, "pan").value_or(-1), 0.25);  // fixture wins
    CHECK_NEAR(book.homeFor(1, "red").value_or(-1), 1.0);   // feature home
    CHECK(!book.homeFor(1, "gobo"));                        // no home
    CHECK(!book.homeFor(1, "dimmer"));  // convention off by default
    book.useConvention = true;
    CHECK_NEAR(book.homeFor(1, "dimmer").value_or(-1), 0.0);
    CHECK_NEAR(book.homeFor(1, "tilt").value_or(-1), 0.5);
    CHECK(!book.homeFor(1, "gobo"));  // no convention for beam
    CHECK_NEAR(conventionHome("intensity").value_or(-1), 0.0);
    CHECK(!conventionHome("shutter"));
    // Explicit home beats convention.
    CHECK(book.set("dimmer", 0.1));
    CHECK_NEAR(book.homeFor(1, "dimmer").value_or(-1), 0.1);
    CHECK(book.remove("dimmer"));
    CHECK(!book.remove("dimmer"));
    CHECK(book.search("pan").size() == 2);
    CHECK(book.attributes() == std::set<std::string>{"pan"});
    CHECK(book.validate().empty());

    // Capture: global mean vs per-fixture, active-only.
    EntryMap entries{{1, {{"pan", entry(0.2)}, {"dimmer", entry(1.0)}}},
                     {2, {{"pan", entry(0.4)},
                          {"dimmer", entry(0.0, 0, 0, false)}}}};
    HomeBook captured;
    CHECK(captured.capture(entries) == 2);
    CHECK_NEAR(captured.homeFor(9, "pan").value_or(-1), 0.3);   // mean
    CHECK_NEAR(captured.homeFor(9, "dimmer").value_or(-1), 1.0);
    HomeBook perFixture;
    CHECK(perFixture.capture(entries, true) == 3);  // inactive skipped
    CHECK_NEAR(perFixture.homeFor(2, "pan").value_or(-1), 0.4);
    CHECK(!perFixture.homeFor(2, "dimmer"));

    // Diff from home.
    HomeBook diffBook;
    diffBook.set("dimmer", 0.0);
    diffBook.set("pan", 0.5);
    ValueMap values{{1, {{"dimmer", 0.8}, {"pan", 0.5}, {"gobo", 0.3}}},
                    {2, {{"pan", 0.25}}}};
    auto diff = diffFromHome(values, diffBook);
    CHECK(diff.size() == 2);  // gobo ungoverned, pan@1 at home
    CHECK(diff[0].fixture == 1 && diff[0].attribute == "dimmer");
    CHECK_NEAR(diff[0].delta, 0.8);
    CHECK(diff[1].fixture == 2);
    CHECK_NEAR(diff[1].delta, -0.25);
    auto counts = atHomeCount(values, diffBook);
    CHECK(counts.first == 1 && counts.second == 3);
}

// ----------------------------------------------------- operator value entry
static void testValueEntry() {
    // Auto-detect.
    CHECK_NEAR(parseValue("75%").value_or(-1), 0.75);
    CHECK_NEAR(parseValue(" 75.5 % ").value_or(-1), 0.755);
    CHECK_NEAR(parseValue("191").value_or(-1), 191.0 / 255.0);
    CHECK_NEAR(parseValue("0.75").value_or(-1), 0.75);
    CHECK_NEAR(parseValue("75.5").value_or(-1), 0.755);
    CHECK_NEAR(parseValue("1").value_or(-1), 1.0);
    CHECK_NEAR(parseValue("0").value_or(-1), 0.0);
    CHECK_NEAR(parseValue("0xBF").value_or(-1), 191.0 / 255.0);
    CHECK_NEAR(parseValue("#ff").value_or(-1), 1.0);
    CHECK_NEAR(parseValue("150%").value_or(-1), 1.0);  // clamped
    CHECK(!parseValue(""));
    CHECK(!parseValue("abc"));
    CHECK(!parseValue("75abc"));
    CHECK(!parseValue("nan"));
    CHECK(!parseValue("inf"));
    CHECK(!parseValue("-5"));       // absolute entry is unsigned
    CHECK(!parseValue("300"));      // ambiguous bare integer
    CHECK(!parseValue("0x"));
    CHECK(!parseValue("0xZZ"));
    // Explicit formats.
    CHECK_NEAR(parseValue("75", ValueFormat::Percent).value_or(-1), 0.75);
    CHECK_NEAR(parseValue("75", ValueFormat::Dmx8).value_or(-1), 75.0 / 255.0);
    CHECK_NEAR(parseValue("32768", ValueFormat::Dmx16).value_or(-1),
               32768.0 / 65535.0);
    CHECK_NEAR(parseValue("BF", ValueFormat::Hex).value_or(-1), 191.0 / 255.0);
    CHECK_NEAR(parseValue("0.25", ValueFormat::Decimal).value_or(-1), 0.25);
    // Unit markers beat the explicit format.
    CHECK_NEAR(parseValue("50%", ValueFormat::Dmx8).value_or(-1), 0.5);
    CHECK_NEAR(parseValue("0xFF", ValueFormat::Percent).value_or(-1), 1.0);
    // Relative entry.
    CHECK_NEAR(parseRelativeValue("+10%", 0.5).value_or(-1), 0.6);
    CHECK_NEAR(parseRelativeValue("-5", 0.5).value_or(-1), 0.45);
    CHECK_NEAR(parseRelativeValue("+0.1", 0.5).value_or(-1), 0.6);
    CHECK_NEAR(parseRelativeValue("+10", 0.95).value_or(-1), 1.0);  // clamp
    CHECK_NEAR(parseRelativeValue("-10%", 0.05).value_or(-1), 0.0);
    CHECK_NEAR(parseRelativeValue("75%", 0.5).value_or(-1), 0.75);  // absolute
    CHECK_NEAR(parseRelativeValue("+10", 0.5, ValueFormat::Dmx8).value_or(-1),
               0.5 + 10.0 / 255.0);
    CHECK(!parseRelativeValue("+", 0.5));
    CHECK(!parseRelativeValue("+abc", 0.5));
    // Ranges.
    auto range = parseValueRange("10..90%");
    CHECK(range.has_value());
    CHECK_NEAR(range->first, 0.1);
    CHECK_NEAR(range->second, 0.9);
    auto flipped = parseValueRange("0.9-0.1");
    CHECK(flipped.has_value());
    CHECK_NEAR(flipped->first, 0.1);
    CHECK_NEAR(flipped->second, 0.9);
    CHECK(!parseValueRange("10"));
    CHECK(!parseValueRange("10..abc"));
    // Formatting + round-trips.
    CHECK(formatValue(0.75, ValueFormat::Percent) == "75%");
    CHECK(formatValue(0.755, ValueFormat::Percent, 1) == "75.5%");
    CHECK(formatValue(191.0 / 255.0, ValueFormat::Dmx8) == "191");
    CHECK(formatValue(0.5, ValueFormat::Dmx16) == "32768");
    CHECK(formatValue(191.0 / 255.0, ValueFormat::Hex) == "0xBF");
    CHECK(formatValue(0.75, ValueFormat::Decimal) == "0.75");
    for (ValueFormat f : {ValueFormat::Percent, ValueFormat::Dmx8,
                          ValueFormat::Dmx16, ValueFormat::Hex,
                          ValueFormat::Decimal}) {
        auto parsed = parseValue(formatValue(0.42, f), f);
        CHECK(parsed.has_value());
        CHECK(std::abs(*parsed - 0.42) < 0.01);
        CHECK(valueFormatFromName(valueFormatName(f)) == f);
    }
    CHECK(valueFormatFromName("%") == ValueFormat::Percent);
    CHECK(valueFormatFromName("dmx") == ValueFormat::Dmx8);
    CHECK(!valueFormatFromName("bogus"));
    // Encoder stepping.
    CHECK_NEAR(stepValue(0.5, 1, ValueFormat::Percent), 0.51);
    CHECK_NEAR(stepValue(0.5, 1, ValueFormat::Percent, true), 0.6);
    CHECK_NEAR(stepValue(0.5, -3, ValueFormat::Dmx8), 0.5 - 3.0 / 255.0);
    CHECK_NEAR(stepValue(0.99, 5, ValueFormat::Percent), 1.0);
    CHECK_NEAR(stepValue(0.0, -1, ValueFormat::Hex, true), 0.0);
}

// ---------------------------------------------------- snapshots and diff
static void testSnapshots() {
    SnapshotBook book;
    EntryMap a{{1, {{"dimmer", entry(0.5, 2.0)}, {"pan", entry(0.5)}}},
               {2, {{"dimmer", entry(1.0)}}}};
    CHECK(book.capture(1, "Look A", a, {1, 2, 2, -3}));
    CHECK(book.find(1)->selection == std::vector<FixtureId>({1, 2}));
    CHECK(book.find(1)->keyCount() == 3);
    CHECK(!book.capture(1, "Again", a));          // id taken
    CHECK(!book.capture(2, "look a", a));         // name taken (case)
    CHECK(book.capture(1, "Look A2", a, {}, true));  // replace
    CHECK(book.rename(1, "Look A"));
    CHECK(!book.rename(1, ""));
    CHECK(book.duplicate(1, 2, "Look B"));
    CHECK(!book.duplicate(1, 2, "Look C"));
    CHECK(book.nextFreeId().value_or(0) == 3);
    CHECK(book.search("look").size() == 2);
    CHECK(book.setLocked(2, true));
    CHECK(!book.remove(2));                 // locked
    CHECK(!book.rename(2, "Nope"));         // locked
    CHECK(book.remove(2, true));            // force
    CHECK(book.validate().empty());

    // Diff: added / removed / changed / timing-only / active flip.
    EntryMap before{{1, {{"dimmer", entry(0.5, 2.0)}, {"pan", entry(0.5)},
                         {"red", entry(1.0)}, {"gobo", entry(0.25)}}}};
    EntryMap after{{1, {{"dimmer", entry(0.8, 2.0)}, {"pan", entry(0.5, 3.0)},
                        {"red", entry(1.0, 0, 0, false)},
                        {"zoom", entry(0.5)}}}};
    auto diff = diffEntries(before, after);
    auto stats = diffStats(diff);
    CHECK(stats.changed == 2);        // dimmer value, red active flip
    CHECK(stats.timingChanged == 1);  // pan fade only
    CHECK(stats.added == 1);          // zoom
    CHECK(stats.removed == 1);        // gobo
    CHECK(stats.fixturesTouched == 1);
    CHECK_NEAR(stats.maxAbsDelta, 0.5);  // the added zoom key
    CHECK(diffEntries(before, before).empty());
    CHECK(diffStats(diffEntries(before, after, 1e-9, false))
              .timingChanged == 0);
    for (const DiffEntry& d : diff)
        if (d.attribute == "dimmer") {
            CHECK(d.kind == DiffKind::Changed);
            CHECK_NEAR(d.delta, 0.3);
        }
    // Restore scope.
    RestoreOptions options;
    options.attributes = {"Dimmer"};
    CHECK(restoreInScope(options, 1, "dimmer"));
    CHECK(!restoreInScope(options, 1, "pan"));
    options = RestoreOptions{};
    options.features = {FeatureGroup::Color};
    CHECK(restoreInScope(options, 1, "red"));
    CHECK(!restoreInScope(options, 1, "pan"));
    options.fixtures = {2};
    CHECK(!restoreInScope(options, 1, "red"));
}

// ----------------------------------------------- clone / move / swap / shift
static void testCloneSwapShift() {
    EntryMap entries{{1, {{"dimmer", entry(0.8)}, {"pan", entry(0.25)},
                          {"red", entry(1.0, 0, 0, false)}}},
                     {2, {{"dimmer", entry(0.1)}}}};
    auto plan = planClone(entries, 1, {2, 3, 3, 1, -1});
    CHECK(plan.size() == 2);  // source + invalid dropped, dup collapsed
    CHECK_NEAR(entryVal(plan, 3, "pan"), 0.25);
    CloneOptions activeOnly;
    activeOnly.activeOnly = true;
    CHECK(planClone(entries, 1, {2}, activeOnly).at(2).count("red") == 0);
    CloneOptions renamed;
    renamed.rename = {{"pan", "tilt"}};
    auto renamedPlan = planClone(entries, 1, {2}, renamed);
    CHECK(renamedPlan.at(2).count("tilt") == 1);
    CHECK(renamedPlan.at(2).count("pan") == 0);
    CloneOptions colourOnly;
    colourOnly.features = {FeatureGroup::Color};
    auto colourPlan = planClone(entries, 1, {2}, colourOnly);
    CHECK(colourPlan.at(2).size() == 1 && colourPlan.at(2).count("red"));
    CHECK(planClone(entries, 99, {2}).empty());
    CHECK(cloneModeFromName("overwrite") == CloneMode::OverwriteFixture);
    CHECK(cloneModeName(CloneMode::Merge) == "merge");

    EntryMap swapped = entries;
    CHECK(swapEntries(swapped, 1, 2));
    CHECK_NEAR(entryVal(swapped, 1, "dimmer"), 0.1);
    CHECK_NEAR(entryVal(swapped, 2, "pan"), 0.25);
    CHECK(swapEntries(swapped, 1, 9));  // absent side: entries move
    CHECK(swapped.count(1) == 0);
    CHECK_NEAR(entryVal(swapped, 9, "dimmer"), 0.1);
    CHECK(!swapEntries(swapped, 1, 1));
    CHECK(!swapEntries(swapped, 0, 2));

    // Shift: picture moves forward, holes move too, wraps.
    EntryMap ring{{1, {{"dimmer", entry(0.1)}}},
                  {2, {{"dimmer", entry(0.2)}}},
                  {4, {{"dimmer", entry(0.4)}}}};
    CHECK(shiftEntries(ring, {1, 2, 3, 4}, "dimmer", 1) == 4);
    CHECK_NEAR(entryVal(ring, 1, "dimmer"), 0.4);   // wrapped from 4
    CHECK_NEAR(entryVal(ring, 2, "dimmer"), 0.1);
    CHECK_NEAR(entryVal(ring, 3, "dimmer"), 0.2);
    CHECK(entryVal(ring, 4, "dimmer") == -1.0);     // hole arrived
    CHECK(shiftEntries(ring, {1, 2, 3, 4}, "dimmer", -1) == 4);
    CHECK_NEAR(entryVal(ring, 4, "dimmer"), 0.4);   // back where it was
    CHECK(shiftEntries(ring, {1, 2, 3, 4}, "dimmer", 4) == 0);  // full turn
    CHECK(shiftEntries(ring, {1}, "dimmer", 1) == 0);
    // All-attribute shift.
    EntryMap all{{1, {{"dimmer", entry(0.1)}, {"pan", entry(0.5)}}},
                 {2, {{"dimmer", entry(0.9)}}}};
    CHECK(shiftEntries(all, {1, 2}, "", 1) == 4);  // dimmer x2 + pan hole/value
    CHECK_NEAR(entryVal(all, 2, "pan"), 0.5);
    CHECK(entryVal(all, 1, "pan") == -1.0);
}

// ------------------------------------------------------ programmer query
static void testQuery() {
    EntryMap entries{{1, {{"dimmer", entry(0.8)}, {"red", entry(1.0)}}},
                     {2, {{"dimmer", entry(0.2)}, {"red", entry(0.0)}}},
                     {3, {{"dimmer", entry(0.9, 0, 0, false)}}},
                     {4, {{"pan", entry(0.5)}}}};
    auto query = [](std::vector<QueryCondition> conditions) {
        ProgrammerQuery q;
        q.conditions = std::move(conditions);
        return q;
    };
    QueryCondition bright;
    bright.attribute = "dimmer";
    bright.op = QueryOp::Greater;
    bright.value = 0.5;
    CHECK(evaluateQuery(entries, query({bright})) ==
          std::vector<FixtureId>({1, 3}));  // inactive still matches value
    QueryCondition active;
    active.attribute = "dimmer";
    active.op = QueryOp::Active;
    CHECK(evaluateQuery(entries, query({bright, active})) ==
          std::vector<FixtureId>({1}));
    QueryCondition between;
    between.attribute = "dimmer";
    between.op = QueryOp::Between;
    between.value = 0.85;
    between.value2 = 0.15;  // order-insensitive
    CHECK(evaluateQuery(entries, query({between})) ==
          std::vector<FixtureId>({1, 2}));  // 0.8 and 0.2 inside, 0.9 out
    QueryCondition absent;
    absent.attribute = "dimmer";
    absent.op = QueryOp::Absent;
    CHECK(evaluateQuery(entries, query({absent})) ==
          std::vector<FixtureId>({4}));
    ProgrammerQuery scoped = query({absent});
    scoped.fixtures = {4, 5, 6};  // absent fixtures enter via scope
    CHECK(evaluateQuery(entries, scoped) == std::vector<FixtureId>({4, 5, 6}));
    QueryCondition equal;
    equal.attribute = "red";
    equal.op = QueryOp::Equal;
    equal.value = 1.0;
    CHECK(evaluateQuery(entries, query({equal})) == std::vector<FixtureId>({1}));
    CHECK(evaluateQuery(entries, ProgrammerQuery{}) ==
          std::vector<FixtureId>({1, 2, 3, 4}));  // empty = universe
    auto keys = matchingKeys(entries, query({bright}));
    CHECK(keys.size() == 2);
    CHECK(keys.count({1, "dimmer"}) == 1);
    CHECK(queryOpFromName(">=") == QueryOp::GreaterEqual);
    CHECK(queryOpName(QueryOp::Between) == "between");
    CHECK(!queryOpFromName("bogus"));
    QueryCondition bad;
    CHECK(!bad.validate().empty());
    CHECK(query({bright}).validate().empty());
}

// ------------------------------------------------------------------- facade
static void testFacade() {
    Prog11Desk desk;
    deskOf(desk).live.select({1, 2, 3});
    CHECK(desk.setAttribute("dimmer", 0.8).applied == 3);
    CHECK(desk.setAttribute("pan", 0.25).applied == 3);

    // Home: capture, move away, diff, go home.
    CHECK(desk.captureHomes() == 2);
    CHECK_NEAR(desk.homes.homeFor(1, "dimmer").value_or(-1), 0.8);
    desk.setAttribute("dimmer", 0.2);
    CHECK(desk.homeDiff().size() == 3);
    auto homeReport = desk.goHome("dimmer");
    CHECK(homeReport.applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.8);
    CHECK(desk.homeDiff().empty());
    // No home defined: counted, untouched.
    auto noHome = desk.goHome("gobo");
    CHECK(noHome.applied == 0 && noHome.skippedOther == 3);
    // goHome("") homes existing entries only.
    desk.setAttribute("pan", 0.9);
    CHECK(desk.goHome("").applied == 6);  // dimmer + pan on 3 fixtures
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "pan"), 0.25);

    // Operator entry: absolute, relative, stepping, junk.
    CHECK(desk.applyText("dimmer", "50%").applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.5);
    CHECK(desk.applyText("dimmer", "+10%", std::nullopt, true).applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.6);
    CHECK(desk.applyText("dimmer", "191").applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"),
               191.0 / 255.0);
    auto junk = desk.applyText("dimmer", "banana");
    CHECK(junk.applied == 0 && junk.skippedOther == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"),
               191.0 / 255.0);  // unchanged
    desk.setAttribute("dimmer", 0.5);
    CHECK(desk.stepSelectionValue("dimmer", 2, ValueFormat::Percent)
              .applied == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.52);
    CHECK(desk.stepSelectionValue("dimmer", 0).skippedOther == 1);

    // Snapshots: capture, change, compare, restore (merge + replace).
    CHECK(desk.captureSnapshot(1, "Before"));
    desk.setAttribute("dimmer", 0.1);
    desk.setAttribute("zoom", 0.7);
    auto diff = desk.compareSnapshot(1);
    CHECK(diffStats(diff).changed == 3);
    CHECK(diffStats(diff).added == 3);  // zoom
    RestoreOptions merge;
    CHECK(desk.restoreSnapshot(1, merge).applied == 6);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.52);
    CHECK(entryVal(deskOf(desk).live.entries(), 1, "zoom") == 0.7);
    RestoreOptions replace;
    replace.merge = false;
    auto replaced = desk.restoreSnapshot(1, replace);
    CHECK(replaced.removed == 3);  // zoom dropped
    CHECK(entryVal(deskOf(desk).live.entries(), 1, "zoom") == -1.0);
    CHECK(desk.compareSnapshot(1).empty());
    CHECK(desk.restoreSnapshot(99).skippedOther == 1);
    // Selective restore by attribute + selection restore.
    desk.setAttribute("dimmer", 0.3);
    deskOf(desk).live.select({3});
    RestoreOptions selective;
    selective.attributes = {"pan"};
    selective.restoreSelection = true;
    desk.restoreSnapshot(1, selective);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.3);
    CHECK(deskOf(desk).live.selection().ids() ==
          std::vector<FixtureId>({1, 2, 3}));

    // Clone / move / swap / shift through the facade.
    Prog11Desk cloneDesk;
    cloneDesk.applyValues({{1, {{"dimmer", 0.8}, {"pan", 0.25}}},
                           {2, {{"dimmer", 0.1}, {"gobo", 0.5}}}});
    auto cloned = cloneDesk.cloneFixture(1, {2, 3});
    CHECK(cloned.applied == 4);
    CHECK_NEAR(entryVal(deskOf(cloneDesk).live.entries(), 3, "pan"), 0.25);
    CHECK_NEAR(entryVal(deskOf(cloneDesk).live.entries(), 2, "gobo"), 0.5);
    auto overwritten =
        cloneDesk.cloneFixture(1, {2}, {}, CloneMode::OverwriteFixture);
    CHECK(overwritten.removed == 1);  // gobo dropped
    CHECK(entryVal(deskOf(cloneDesk).live.entries(), 2, "gobo") == -1.0);
    auto moved = cloneDesk.moveFixture(3, 4);
    CHECK(moved.applied == 2 && moved.removed == 2);
    CHECK(deskOf(cloneDesk).live.entries().count(3) == 0);
    CHECK_NEAR(entryVal(deskOf(cloneDesk).live.entries(), 4, "dimmer"), 0.8);
    auto swapped = cloneDesk.swapFixtures(1, 4);
    CHECK(swapped.applied == 4);
    // Shift along selection order.
    cloneDesk.applyValues({{1, {{"dimmer", 0.1}}},
                           {2, {{"dimmer", 0.2}}},
                           {4, {{"dimmer", 0.4}}}});
    deskOf(cloneDesk).live.select({1, 2, 4});
    auto shifted = cloneDesk.shiftSelection("dimmer", 1);
    CHECK(shifted.applied == 3);
    CHECK_NEAR(entryVal(deskOf(cloneDesk).live.entries(), 1, "dimmer"), 0.4);
    CHECK_NEAR(entryVal(deskOf(cloneDesk).live.entries(), 2, "dimmer"), 0.1);
    CHECK_NEAR(entryVal(deskOf(cloneDesk).live.entries(), 4, "dimmer"), 0.2);

    // Guards: park + lock + profile, and all-or-nothing swap/shift.
    Prog11Desk guarded;
    guarded.applyValues({{1, {{"dimmer", 0.8}}}, {2, {{"dimmer", 0.2}}}});
    deskOf(guarded).park.parkAttribute(1, "dimmer", 0.8);
    auto refusedSwap = guarded.swapFixtures(1, 2);
    CHECK(refusedSwap.applied == 0 && refusedSwap.skippedParked == 1);
    CHECK_NEAR(entryVal(deskOf(guarded).live.entries(), 1, "dimmer"), 0.8);
    deskOf(guarded).live.select({1, 2});
    auto refusedShift = guarded.shiftSelection("dimmer", 1);
    CHECK(refusedShift.applied == 0 && refusedShift.skippedParked >= 1);
    CHECK_NEAR(entryVal(deskOf(guarded).live.entries(), 2, "dimmer"), 0.2);
    guarded.homes.set("dimmer", 0.0);
    auto homeGuarded = guarded.goHome("dimmer");
    CHECK(homeGuarded.applied == 1 && homeGuarded.skippedParked == 1);
    deskOf(guarded).park.unparkAttribute(1, "dimmer");
    guarded.prog10.prog9.locks.lock(2, "dimmer", "anto");
    auto lockGuarded = guarded.applyText("dimmer", "75%");
    CHECK(lockGuarded.applied == 1 && lockGuarded.skippedLocked == 1);
    prog10::OperatorProfile viewer =
        prog10::makeProfile(1, "Guest", prog10::OperatorRole::Viewer);
    CHECK(guarded.prog10.operators.add(viewer));
    CHECK(guarded.prog10.setActiveOperator(1));
    auto denied = guarded.setAttribute("pan", 0.5);
    CHECK(denied.applied == 0 && denied.skippedDenied == 2);
    CHECK(guarded.prog10.setActiveOperator(0));

    // Query through the facade: select, replace, remove.
    Prog11Desk queryDesk;
    queryDesk.applyValues({{1, {{"dimmer", 0.9}}},
                           {2, {{"dimmer", 0.2}}},
                           {3, {{"dimmer", 0.8}}}});
    ProgrammerQuery bright;
    QueryCondition condition;
    condition.attribute = "dimmer";
    condition.op = QueryOp::Greater;
    condition.value = 0.5;
    bright.conditions = {condition};
    CHECK(queryDesk.queryFixtures(bright) == std::vector<FixtureId>({1, 3}));
    CHECK(queryDesk.selectQuery(bright) == std::vector<FixtureId>({1, 3}));
    CHECK(deskOf(queryDesk).live.selection().ids() ==
          std::vector<FixtureId>({1, 3}));
    auto replacedQuery = queryDesk.replaceQuery(bright, 0.5);
    CHECK(replacedQuery.applied == 2);
    CHECK_NEAR(entryVal(deskOf(queryDesk).live.entries(), 1, "dimmer"), 0.5);
    CHECK_NEAR(entryVal(deskOf(queryDesk).live.entries(), 2, "dimmer"), 0.2);
    ProgrammerQuery dim;
    QueryCondition dimCondition;
    dimCondition.attribute = "dimmer";
    dimCondition.op = QueryOp::Less;
    dimCondition.value = 0.3;
    dim.conditions = {dimCondition};
    auto removedQuery = queryDesk.removeQuery(dim);
    CHECK(removedQuery.removed == 1);
    CHECK(deskOf(queryDesk).live.entries().count(2) == 0);
    auto deactivated = queryDesk.removeQuery(bright, true);
    // dimmer is now 0.5, no longer > 0.5: nothing matches.
    CHECK(deactivated.applied == 0);

    CHECK(desk.validateAll().empty());
    CHECK(cloneDesk.validateAll().empty());
    // Resolution still delegates (park wins, values flow through).
    ValueMap out = queryDesk.outputValues();
    CHECK_NEAR(out[1]["dimmer"], 0.5);
}

// -------------------------------------------------------------- persistence
static void testPersistence() {
    Prog11Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.75, 2.0, 0.5);
    desk.homes.useConvention = true;
    desk.homes.set("pan", 0.5);
    desk.homes.set("dimmer", 0.1, 2, "house light");
    desk.homes.setFeatureHome(FeatureGroup::Color, 1.0);
    CHECK(desk.captureSnapshot(3, "Saved \"look\""));
    desk.snapshots.setLocked(3, true);

    std::string json = desk.toJson();
    Prog11Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.homes.useConvention);
    CHECK_NEAR(restored.homes.homeFor(2, "dimmer").value_or(-1), 0.1);
    CHECK_NEAR(restored.homes.homeFor(1, "red").value_or(-1), 1.0);
    CHECK(restored.snapshots.find(3) != nullptr);
    CHECK(restored.snapshots.find(3)->locked);
    CHECK(restored.snapshots.find(3)->name == "Saved \"look\"");
    CHECK(restored.snapshots.find(3)->selection ==
          std::vector<FixtureId>({1, 2}));
    CHECK_NEAR(entryVal(restored.snapshots.find(3)->entries, 1, "dimmer"),
               0.75);
    CHECK_NEAR(restored.outputValues()[1]["dimmer"], 0.75);
    CHECK(restored.toJson() == json);  // stable round-trip

    // Malformed input mutates nothing, nested document included.
    Prog11Desk victim;
    victim.homes.set("pan", 0.25);
    std::string before = victim.toJson();
    CHECK(!victim.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(victim.toJson() == before);
    CHECK(!victim.fromJson("{\"version\":11}", &error));  // no prog10 doc
    CHECK(victim.toJson() == before);
    CHECK(!victim.fromJson(
        "{\"version\":11,\"prog10\":\"{broken\"}", &error));
    CHECK(victim.toJson() == before);
    CHECK_NEAR(victim.homes.homeFor(1, "pan").value_or(-1), 0.25);
}

int main() {
    testHomes();
    testValueEntry();
    testSnapshots();
    testCloneSwapShift();
    testQuery();
    testFacade();
    testPersistence();
    std::cout << "prog11: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
