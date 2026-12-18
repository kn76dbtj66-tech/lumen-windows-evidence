// LUMEN prog12 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp tests/prog12/main.cpp -o /tmp/prog12_tests
//        && /tmp/prog12_tests
#include "lumen/prog12/prog12.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::prog12;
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
static prog2::ProgrammerDesk& deskOf(Prog12Desk& desk) {
    return desk.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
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
static std::vector<FixtureId> parse(const std::string& text,
                                    std::vector<FixtureId> universe = {}) {
    auto parsed = parseSelectionExpression(text, universe);
    return parsed ? parsed->fixtures : std::vector<FixtureId>{-999};
}

// --------------------------------------------------- selection expressions
static void testExpressions() {
    CHECK(parse("1") == std::vector<FixtureId>({1}));
    CHECK(parse("1 thru 5") == std::vector<FixtureId>({1, 2, 3, 4, 5}));
    CHECK(parse("5 thru 1") == std::vector<FixtureId>({5, 4, 3, 2, 1}));
    CHECK(parse("1..4") == std::vector<FixtureId>({1, 2, 3, 4}));
    CHECK(parse("1 THROUGH 3") == std::vector<FixtureId>({1, 2, 3}));
    CHECK(parse("1 thru 10 step 2") ==
          std::vector<FixtureId>({1, 3, 5, 7, 9}));
    CHECK(parse("1 thru 10 odd") == std::vector<FixtureId>({1, 3, 5, 7, 9}));
    CHECK(parse("1 thru 10 even") ==
          std::vector<FixtureId>({2, 4, 6, 8, 10}));
    // Positional parity: range starting at 2, odd positions are 2,4,6.
    CHECK(parse("2 thru 7 odd") == std::vector<FixtureId>({2, 4, 6}));
    // Step first, then positional parity of what step left.
    CHECK(parse("1 thru 12 step 2 odd") ==
          std::vector<FixtureId>({1, 5, 9}));
    CHECK(parse("1 thru 12 odd step 2") ==
          std::vector<FixtureId>({1, 5, 9}));
    CHECK(parse("1 thru 5 + 9 - 3") ==
          std::vector<FixtureId>({1, 2, 4, 5, 9}));
    CHECK(parse("1, 3, 5") == std::vector<FixtureId>({1, 3, 5}));
    // Duplicates keep first occurrence; order is the expression's.
    CHECK(parse("9 + 1 thru 3 + 9 + 2") ==
          std::vector<FixtureId>({9, 1, 2, 3}));
    CHECK(parse("1 - 1").empty());
    CHECK(parse("  3 thru 3 ") == std::vector<FixtureId>({3}));
    // Universe terms.
    std::vector<FixtureId> universe{2, 3, 4, 5, 6};
    CHECK(parse("all", universe) == universe);
    CHECK(parse("odd", universe) == std::vector<FixtureId>({3, 5}));
    CHECK(parse("even", universe) == std::vector<FixtureId>({2, 4, 6}));
    CHECK(parse("all - 4", universe) ==
          std::vector<FixtureId>({2, 3, 5, 6}));
    CHECK(parse("all step 2", universe) == std::vector<FixtureId>({2, 4, 6}));
    CHECK(parse("all odd", universe) == std::vector<FixtureId>({2, 4, 6}));
    auto noUniverse = parseSelectionExpression("all - 1");
    CHECK(noUniverse && noUniverse->fixtures.empty() &&
          noUniverse->usesUniverse);
    CHECK(!parseSelectionExpression("1 thru 3")->usesUniverse);
    // Refusals.
    for (const char* bad :
         {"", " ", "0", "1 thru", "thru 5", "1 +", "+ 1", "- 1", "1 2",
          "1 thru 5 step 0", "1 thru 5 step", "1 thru 5 odd even",
          "1 thru 5 step 2 step 3", "abc", "1 thru x", "1.5", "1 thru 0",
          "1 ++ 2", "all all", "1 thru 200000"})
        CHECK(!parseSelectionExpression(bad, universe));

    // Canonical formatting + round-trip.
    CHECK(formatSelectionExpression({1, 2, 3, 4, 7}) == "1 thru 4 + 7");
    CHECK(formatSelectionExpression({4, 3, 2, 1}) == "4 thru 1");
    CHECK(formatSelectionExpression({1, 2}) == "1 + 2");
    CHECK(formatSelectionExpression({5}) == "5");
    CHECK(formatSelectionExpression({}).empty());
    CHECK(formatSelectionExpression({1, 2, 3, 3, 0, 9, 8, 7}) ==
          "1 thru 3 + 9 thru 7");
    for (std::vector<FixtureId> ids :
         {std::vector<FixtureId>{1, 2, 3, 4, 7},
          std::vector<FixtureId>{9, 8, 7, 2},
          std::vector<FixtureId>{3, 1, 4}})
        CHECK(parse(formatSelectionExpression(ids)) == ids);

    // Named expression book.
    ExpressionBook book;
    NamedExpression front;
    front.id = 1;
    front.name = "Front";
    front.text = "1 thru 6 odd";
    CHECK(book.add(front));
    CHECK(!book.add(front));  // duplicate id
    NamedExpression clash = front;
    clash.id = 2;
    clash.name = "front";
    CHECK(!book.add(clash));  // duplicate name, case-insensitive
    NamedExpression broken;
    broken.id = 3;
    broken.name = "Broken";
    broken.text = "1 thru";
    CHECK(!book.add(broken));
    CHECK(book.findByName("FRONT") != nullptr);
    CHECK(book.evaluate(1).value_or(std::vector<FixtureId>{}) ==
          std::vector<FixtureId>({1, 3, 5}));
    CHECK(!book.evaluate(99));
    CHECK(book.duplicate(1, 2, "Front copy"));
    CHECK(book.setLocked(1, true));
    CHECK(!book.remove(1));
    CHECK(book.remove(1, true));
    CHECK(book.rename(2, "Back"));
    CHECK(book.search("thru").size() == 1);
    CHECK(book.nextFreeId().value_or(0) == 1);
    CHECK(book.validate().empty());
}

// ---------------------------------------------------------- value shaping
static void testShaping() {
    ShapingRule limit;
    limit.attribute = "dimmer";
    limit.maxValue = 0.8;
    CHECK_NEAR(shapeValue(1.0, limit), 0.8);
    CHECK_NEAR(shapeValue(0.5, limit), 0.5);
    ShapingRule grid;
    grid.attribute = "pan";
    grid.quantizeStep = 0.1;
    CHECK_NEAR(shapeValue(0.74, grid), 0.7);
    CHECK_NEAR(shapeValue(0.75, grid), 0.8);  // round half away
    grid.quantizeMode = QuantizeMode::Floor;
    CHECK_NEAR(shapeValue(0.79, grid), 0.7);
    grid.quantizeMode = QuantizeMode::Ceil;
    CHECK_NEAR(shapeValue(0.71, grid), 0.8);
    grid.quantizeOffset = 0.05;
    grid.quantizeMode = QuantizeMode::Nearest;
    CHECK_NEAR(shapeValue(0.72, grid), 0.75);
    // Limits win over the grid: ceil to 0.9, clamped back to max.
    ShapingRule both;
    both.attribute = "dimmer";
    both.maxValue = 0.85;
    both.quantizeStep = 0.1;
    both.quantizeMode = QuantizeMode::Ceil;
    CHECK_NEAR(shapeValue(0.82, both), 0.85);
    both.enabled = false;
    CHECK_NEAR(shapeValue(0.82, both), 0.82);
    CHECK(quantizeModeFromName("round") == QuantizeMode::Nearest);
    CHECK(!quantizeModeFromName("sideways"));

    ShapingBook book;
    ShapingRule global;
    global.attribute = "Dimmer";
    global.maxValue = 0.8;
    CHECK(book.set(global));
    ShapingRule fixtureRule;
    fixtureRule.fixture = 7;
    fixtureRule.attribute = "dimmer";
    fixtureRule.maxValue = 0.5;
    CHECK(book.set(fixtureRule));
    ShapingRule colorRule;
    colorRule.maxValue = 0.9;
    CHECK(book.setFeatureRule(FeatureGroup::Color, colorRule));
    ShapingRule empty;
    empty.attribute = "pan";
    CHECK(!book.set(empty));  // constrains nothing
    ShapingRule inverted;
    inverted.attribute = "pan";
    inverted.minValue = 0.9;
    inverted.maxValue = 0.1;
    CHECK(!book.set(inverted));
    CHECK_NEAR(book.shape(1, "dimmer", 1.0), 0.8);   // global
    CHECK_NEAR(book.shape(7, "dimmer", 1.0), 0.5);   // fixture wins
    CHECK_NEAR(book.shape(1, "red", 1.0), 0.9);      // feature
    CHECK_NEAR(book.shape(1, "gobo", 1.0), 1.0);     // unruled
    // A disabled fixture rule switches shaping off for that fixture.
    fixtureRule.enabled = false;
    CHECK(book.set(fixtureRule));
    CHECK_NEAR(book.shape(7, "dimmer", 1.0), 1.0);
    CHECK(book.remove("dimmer", 7));
    CHECK_NEAR(book.shape(7, "dimmer", 1.0), 0.8);
    CHECK(book.size() == 2);
    CHECK(book.search("dimm").size() == 1);
    CHECK(book.validate().empty());

    ValueMap values{{1, {{"dimmer", 1.0}, {"gobo", 0.3}}},
                    {2, {{"dimmer", 0.5}, {"red", 1.0}}}};
    ShapingReport report = shapeValues(values, book);
    CHECK(report.shaped == 2 && report.unchanged == 1 &&
          report.unruled == 1);
    CHECK_NEAR(report.values[1]["dimmer"], 0.8);
    auto violations = shapingViolations(values, book);
    CHECK(violations.size() == 2);
    CHECK(violations[0].fixture == 1 && violations[0].attribute == "dimmer");
    CHECK_NEAR(violations[0].shaped, 0.8);
    CHECK(violations[1].attribute == "red");
}

// ----------------------------------------------------- timing distribution
static void testDistribution() {
    std::vector<FixtureId> order{1, 2, 3, 4, 5};
    CHECK(distributionRanks(order, DistributionPattern::Forward) ==
          std::vector<std::size_t>({0, 1, 2, 3, 4}));
    CHECK(distributionRanks(order, DistributionPattern::Reverse) ==
          std::vector<std::size_t>({4, 3, 2, 1, 0}));
    // Centre (3) first, then 2,4,1,5.
    CHECK(distributionRanks(order, DistributionPattern::CentreOut) ==
          std::vector<std::size_t>({3, 1, 0, 2, 4}));
    CHECK(distributionRanks(order, DistributionPattern::EdgesIn) ==
          std::vector<std::size_t>({0, 2, 4, 3, 1}));
    CHECK(distributionRanks(order, DistributionPattern::OddEven) ==
          std::vector<std::size_t>({0, 3, 1, 4, 2}));
    CHECK(distributionRanks(order, DistributionPattern::EvenOdd) ==
          std::vector<std::size_t>({2, 0, 3, 1, 4}));
    auto shuffled = distributionRanks(order, DistributionPattern::SeededShuffle, 42);
    auto shuffledAgain =
        distributionRanks(order, DistributionPattern::SeededShuffle, 42);
    CHECK(shuffled == shuffledAgain);  // deterministic
    std::vector<std::size_t> sorted = shuffled;
    std::sort(sorted.begin(), sorted.end());
    CHECK(sorted == std::vector<std::size_t>({0, 1, 2, 3, 4}));
    CHECK(distributionPatternFromName("centre-out") ==
          DistributionPattern::CentreOut);
    CHECK(distributionPatternFromName("center-out") ==
          DistributionPattern::CentreOut);
    CHECK(!distributionPatternFromName("spiral"));

    DistributionOptions span;
    span.span = 2.0;
    auto plan = planDistribution(order, span);
    CHECK_NEAR(plan[1], 0.0);
    CHECK_NEAR(plan[3], 1.0);
    CHECK_NEAR(plan[5], 2.0);  // last rank lands on the span
    DistributionOptions perStep;
    perStep.useSpan = false;
    perStep.perStep = 0.25;
    perStep.baseDelay = 1.0;
    perStep.pattern = DistributionPattern::Reverse;
    auto stepped = planDistribution(order, perStep);
    CHECK_NEAR(stepped[5], 1.0);
    CHECK_NEAR(stepped[1], 2.0);
    CHECK(planDistribution({7}, span)[7] == 0.0);
    CHECK(planDistribution({}, span).empty());
    // Duplicates/invalid ids dropped before ranking.
    auto deduped = planDistribution({1, 1, 0, 2}, span);
    CHECK(deduped.size() == 2);
    CHECK_NEAR(deduped[2], 2.0);
    DistributionOptions bad;
    bad.span = -1.0;
    CHECK(!bad.validate().empty());
}

// ------------------------------------------------------------ statistics
static void testStats() {
    EntryMap entries{
        {1, {{"dimmer", entry(0.2, 1.0, 0.0)}, {"pan", entry(0.5)}}},
        {2, {{"dimmer", entry(0.4, 2.0, 0.5)}, {"pan", entry(0.5)}}},
        {3, {{"dimmer", entry(0.2, 1.0, 0.0)}, {"pan", entry(0.5)}}},
        {4, {{"dimmer", entry(1.0, 0.0, 0.0, false)}}}};
    ProgrammerStats stats = computeStats(entries, {1, 2, 3, 4, 5});
    CHECK(stats.fixtureCount == 4 && stats.keyCount == 7);
    CHECK(stats.activeKeyCount == 6);
    CHECK(stats.attributeCount == 2);
    CHECK(stats.universeCount == 5 && stats.coveredCount == 4);
    CHECK_NEAR(stats.coverage(), 0.8);
    CHECK_NEAR(stats.maxFade, 2.0);
    CHECK_NEAR(stats.maxDelay, 0.5);
    const AttributeStats& dimmer = stats.perAttribute[0];
    CHECK(dimmer.attribute == "dimmer" && dimmer.count == 4);
    CHECK(dimmer.activeCount == 3 && dimmer.fixtureCount == 4);
    CHECK_NEAR(dimmer.min, 0.2);
    CHECK_NEAR(dimmer.max, 1.0);
    CHECK_NEAR(dimmer.mean, 0.45);
    CHECK_NEAR(dimmer.median, 0.3);
    CHECK(dimmer.stddev > 0.3 && dimmer.stddev < 0.35);
    // Fixtures 1 and 3 hold identical pictures.
    CHECK(stats.identicalGroups.size() == 1);
    CHECK(stats.identicalGroups[0] == std::vector<FixtureId>({1, 3}));
    // Active-only drops fixture 4's dimmer from the picture.
    ProgrammerStats active = computeStats(entries, {}, 2.0, true);
    CHECK(active.keyCount == 6 && active.fixtureCount == 3);

    // Outliers: nine fixtures at 0.5, one at 1.0.
    EntryMap crowd;
    for (FixtureId id = 1; id <= 9; ++id)
        crowd[id]["dimmer"] = entry(0.5);
    crowd[10]["dimmer"] = entry(1.0);
    ProgrammerStats crowdStats = computeStats(crowd);
    CHECK(crowdStats.outliers.size() == 1);
    CHECK(crowdStats.outliers[0].fixture == 10);
    CHECK(crowdStats.outliers[0].zScore > 2.0);
    CHECK(computeStats(crowd, {}, 0.0).outliers.empty());  // disabled
    CHECK(computeStats({}).keyCount == 0);
    std::string text = formatStats(stats);
    CHECK(text.find("dimmer") != std::string::npos);
    CHECK(text.find("identical: 1 3") != std::string::npos);
    CHECK(text.find("coverage 4/5") != std::string::npos);
}

// ------------------------------------------------------------------- tags
static void testTags() {
    CHECK(normalizeTag(" Front  Wash ") == "front-wash");
    CHECK(normalizeTag("").empty());
    TagBook book;
    CHECK(book.add(1, "Front Wash"));
    CHECK(!book.add(1, "front-wash"));  // already held
    CHECK(book.addMany({1, 2, 3, 3, 0}, "front") == 3);
    CHECK(book.add(2, "warm"));
    CHECK(book.add(3, "warm"));
    CHECK(!book.add(0, "front"));
    CHECK(!book.add(4, "  "));
    CHECK(book.tagsOf(2) == std::set<std::string>({"front", "warm"}));
    CHECK(book.fixturesWith("FRONT") == std::vector<FixtureId>({1, 2, 3}));
    CHECK(book.tagCounts()["warm"] == 2);
    CHECK(book.select({"front", "warm"}, TagMatch::All) ==
          std::vector<FixtureId>({2, 3}));
    CHECK(book.select({"front-wash", "warm"}, TagMatch::Any) ==
          std::vector<FixtureId>({1, 2, 3}));
    CHECK(book.select({"warm"}, TagMatch::None, {1, 2, 3, 4}) ==
          std::vector<FixtureId>({1, 4}));
    CHECK(book.select({}, TagMatch::All).empty());
    CHECK(book.select({}, TagMatch::None, {5, 6}) ==
          std::vector<FixtureId>({5, 6}));
    CHECK(tagMatchFromName("and") == TagMatch::All);
    // Rename merges onto an existing tag.
    CHECK(book.renameTag("front-wash", "warm"));
    CHECK(book.tagsOf(1) == std::set<std::string>({"front", "warm"}));
    CHECK(!book.renameTag("warm", "warm"));
    CHECK(!book.renameTag("nope", "warm"));
    CHECK(book.search("wa").size() == 1);
    CHECK(book.remove(1, "warm"));
    CHECK(book.clearTag("front") == 3);
    CHECK(book.clearFixture(2) == 1);
    CHECK(book.validate().empty());
}

// ----------------------------------------------------------------- facade
static void testFacade() {
    Prog12Desk desk;
    deskOf(desk).live.select({1, 2, 3});
    ShapingRule cap;
    cap.attribute = "dimmer";
    cap.maxValue = 0.8;
    CHECK(desk.shaping.set(cap));
    ShapingRule fixtureCap;
    fixtureCap.fixture = 2;
    fixtureCap.attribute = "dimmer";
    fixtureCap.maxValue = 0.5;
    CHECK(desk.shaping.set(fixtureCap));
    auto set = desk.setAttribute("dimmer", 1.0, 2.0, 0.0);
    CHECK(set.applied == 3 && set.shaped == 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.8);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.5);
    // Recents record the shaped value actually written.
    CHECK(desk.prog11.prog10.recents.lastValue("dimmer").has_value());
    // One undo step for the whole edit.
    CHECK(deskOf(desk).live.undo());
    CHECK(deskOf(desk).live.entries().empty());
    CHECK(deskOf(desk).live.redo());

    // applyValues shapes per fixture and keeps timing on merge.
    auto applied = desk.applyValues({{1, {{"dimmer", 1.0}, {"pan", 0.25}}}});
    CHECK(applied.applied == 2 && applied.shaped == 1);
    CHECK_NEAR(deskOf(desk).live.entries().at(1).at("dimmer").fade, 2.0);
    // Replace keeps guarded entries.
    deskOf(desk).park.parkAttribute(3, "dimmer", 0.8);
    auto replaced = desk.applyValues({{9, {{"pan", 0.5}}}}, false);
    CHECK(replaced.applied == 1 && replaced.removed >= 3);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 0.8);
    deskOf(desk).park.unparkAttribute(3, "dimmer");

    // Violations + applyShaping over existing entries.
    Prog12Desk shapingDesk;
    shapingDesk.applyValues({{1, {{"dimmer", 1.0}}},
                             {2, {{"dimmer", 0.4}}},
                             {3, {{"dimmer", 0.9}}}});
    ShapingRule rule;
    rule.attribute = "dimmer";
    rule.maxValue = 0.8;
    shapingDesk.shaping.set(rule);
    deskOf(shapingDesk).live.select({1, 2, 3});
    CHECK(shapingDesk.shapingViolations().size() == 2);
    deskOf(shapingDesk).park.parkAttribute(3, "dimmer", 0.9);
    auto shaped = shapingDesk.applyShaping();
    CHECK(shaped.applied == 1 && shaped.skippedParked == 1);
    CHECK_NEAR(entryVal(deskOf(shapingDesk).live.entries(), 1, "dimmer"),
               0.8);
    CHECK_NEAR(entryVal(deskOf(shapingDesk).live.entries(), 3, "dimmer"),
               0.9);  // parked: violation stays, reported not forced
    CHECK(shapingDesk.shapingViolations().size() == 1);

    // Selection expressions through the facade.
    Prog12Desk selectDesk;
    selectDesk.applyValues({{1, {{"dimmer", 0.5}}},
                            {2, {{"dimmer", 0.5}}},
                            {3, {{"dimmer", 0.5}}},
                            {4, {{"dimmer", 0.5}}}});
    auto named = selectDesk.selectExpression("1 thru 4 odd");
    CHECK(named && *named == std::vector<FixtureId>({1, 3}));
    CHECK(deskOf(selectDesk).live.selection().ids() ==
          std::vector<FixtureId>({1, 3}));
    auto added = selectDesk.selectExpression("2", prog2::RecallMode::Add);
    CHECK(added && deskOf(selectDesk).live.selection().ids() ==
                       std::vector<FixtureId>({1, 3, 2}));
    // Universe defaults to known fixtures (touched here).
    auto all = selectDesk.selectExpression("all - 2");
    CHECK(all && *all == std::vector<FixtureId>({1, 3, 4}));
    CHECK(!selectDesk.selectExpression("1 thru"));
    CHECK(deskOf(selectDesk).live.selection().ids() ==
          std::vector<FixtureId>({1, 3, 4}));  // untouched on failure
    NamedExpression stored;
    stored.id = 1;
    stored.name = "Odds";
    stored.text = "odd";
    CHECK(selectDesk.expressions.add(stored));
    auto recalled = selectDesk.recallExpression(1);
    CHECK(recalled && *recalled == std::vector<FixtureId>({1, 3}));
    CHECK(!selectDesk.recallExpression(99));

    // Timing distribution into existing entries.
    Prog12Desk timingDesk;
    timingDesk.applyValues({{1, {{"dimmer", 0.5}, {"pan", 0.5}}},
                            {2, {{"dimmer", 0.5}}},
                            {3, {{"dimmer", 0.5}}},
                            {4, {{"dimmer", 0.5}}}});
    deskOf(timingDesk).live.select({1, 2, 3, 4, 5});  // 5 has no entry
    DistributionOptions options;
    options.pattern = DistributionPattern::CentreOut;
    options.span = 3.0;
    auto distributed = timingDesk.distributeTiming(options, "dimmer");
    CHECK(distributed.applied == 4 && distributed.skippedOther == 1);
    const EntryMap& timed = deskOf(timingDesk).live.entries();
    // Ranks along 1..5: centre 3 first ... but 5 holds no entry, its
    // rank still counts in the plan (selection order drives it).
    CHECK_NEAR(timed.at(3).at("dimmer").delay, 0.0);
    CHECK_NEAR(timed.at(2).at("dimmer").delay, 0.75);
    CHECK_NEAR(timed.at(4).at("dimmer").delay, 1.5);
    CHECK_NEAR(timed.at(1).at("dimmer").delay, 2.25);
    CHECK_NEAR(timed.at(1).at("pan").delay, 0.0);  // other attr untouched
    // Add-to-existing, feature-scoped.
    DistributionOptions add;
    add.useSpan = false;
    add.perStep = 0.1;
    add.addToExisting = true;
    auto addedTiming = timingDesk.distributeTiming(
        add, "", FeatureGroup::Dimmer);
    CHECK(addedTiming.applied == 4);
    CHECK_NEAR(deskOf(timingDesk).live.entries().at(1).at("dimmer").delay,
               2.25);
    CHECK_NEAR(deskOf(timingDesk).live.entries().at(2).at("dimmer").delay,
               0.85);
    DistributionOptions invalid;
    invalid.span = std::numeric_limits<double>::quiet_NaN();
    CHECK(timingDesk.distributeTiming(invalid).skippedOther == 1);

    // Tags through the facade.
    Prog12Desk tagDesk;
    deskOf(tagDesk).live.select({1, 2, 3});
    CHECK(tagDesk.tagSelection("Front Wash") == 3);
    CHECK(tagDesk.tagSelection("front-wash") == 0);
    deskOf(tagDesk).live.select({2, 3});
    CHECK(tagDesk.tagSelection("warm") == 2);
    auto byTag = tagDesk.selectByTag({"front-wash", "warm"}, TagMatch::All);
    CHECK(byTag == std::vector<FixtureId>({2, 3}));
    CHECK(deskOf(tagDesk).live.selection().ids() ==
          std::vector<FixtureId>({2, 3}));
    CHECK(tagDesk.untagSelection("warm") == 2);
    CHECK(tagDesk.selectByTag({"warm"}, TagMatch::Any).empty());
    CHECK(deskOf(tagDesk).live.selection().ids().empty());

    // Guards: park + lock + profile on shaped edits.
    Prog12Desk guarded;
    guarded.applyValues({{1, {{"dimmer", 0.8}}}, {2, {{"dimmer", 0.2}}}});
    deskOf(guarded).live.select({1, 2});
    deskOf(guarded).park.parkAttribute(1, "dimmer", 0.8);
    auto parkGuarded = guarded.setAttribute("dimmer", 0.5);
    CHECK(parkGuarded.applied == 1 && parkGuarded.skippedParked == 1);
    deskOf(guarded).park.unparkAttribute(1, "dimmer");
    guarded.prog11.prog10.prog9.locks.lock(2, "dimmer", "anto");
    auto lockGuarded = guarded.setAttribute("dimmer", 0.5);
    CHECK(lockGuarded.applied == 1 && lockGuarded.skippedLocked == 1);
    prog10::OperatorProfile viewer =
        prog10::makeProfile(1, "Guest", prog10::OperatorRole::Viewer);
    CHECK(guarded.prog11.prog10.operators.add(viewer));
    CHECK(guarded.prog11.prog10.setActiveOperator(1));
    auto denied = guarded.setAttribute("pan", 0.5);
    CHECK(denied.applied == 0 && denied.skippedDenied == 2);
    CHECK(guarded.prog11.prog10.setActiveOperator(0));

    // Stats + validate + resolution delegation.
    ProgrammerStats deskStats = timingDesk.stats();
    CHECK(deskStats.fixtureCount == 4);
    CHECK(desk.validateAll().empty());
    CHECK(selectDesk.validateAll().empty());
    ValueMap out = shapingDesk.outputValues();
    CHECK_NEAR(out[1]["dimmer"], 0.8);
}

// -------------------------------------------------------------- persistence
static void testPersistence() {
    Prog12Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.75, 2.0, 0.5);
    NamedExpression e;
    e.id = 1;
    e.name = "Front \"odd\"";
    e.text = "1 thru 6 odd";
    e.locked = true;
    e.notes = "house";
    CHECK(desk.expressions.add(e));
    ShapingRule cap;
    cap.attribute = "dimmer";
    cap.maxValue = 0.8;
    cap.quantizeStep = 0.05;
    cap.quantizeMode = QuantizeMode::Floor;
    cap.notes = "house cap";
    CHECK(desk.shaping.set(cap));
    ShapingRule color;
    color.minValue = 0.1;
    CHECK(desk.shaping.setFeatureRule(FeatureGroup::Color, color));
    desk.tags.add(1, "front-wash");
    desk.tags.add(1, "warm");
    desk.tags.add(2, "front-wash");

    std::string json = desk.toJson();
    Prog12Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(restored.expressions.size() == 1);
    CHECK(restored.expressions.find(1)->locked);
    CHECK(restored.expressions.find(1)->name == "Front \"odd\"");
    CHECK_NEAR(restored.shaping.shape(1, "dimmer", 1.0), 0.8);
    CHECK_NEAR(restored.shaping.shape(1, "red", 0.0), 0.1);
    CHECK(restored.tags.fixturesWith("front-wash") ==
          std::vector<FixtureId>({1, 2}));
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"), 0.75);
    CHECK(restored.toJson() == json);  // stable round-trip

    // Malformed input mutates nothing.
    Prog12Desk untouched;
    untouched.tags.add(9, "keep");
    CHECK(!untouched.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(untouched.tags.fixturesWith("keep") ==
          std::vector<FixtureId>({9}));
    CHECK(!untouched.fromJson("{\"version\":12}", &error));
    CHECK(!untouched.fromJson(
        "{\"version\":12,\"prog11\":\"{broken\"}", &error));
    CHECK(untouched.tags.fixturesWith("keep") ==
          std::vector<FixtureId>({9}));
}

int main() {
    testExpressions();
    testShaping();
    testDistribution();
    testStats();
    testTags();
    testFacade();
    testPersistence();
    std::cout << "prog12: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
