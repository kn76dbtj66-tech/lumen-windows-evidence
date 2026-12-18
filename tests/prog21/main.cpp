// LUMEN prog21 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp src/prog13/prog13.cpp src/prog14/prog14.cpp
//        src/prog15/prog15.cpp src/prog16/prog16.cpp src/prog17/prog17.cpp
//        src/prog18/prog18.cpp src/prog19/prog19.cpp src/prog20/prog20.cpp
//        src/prog21/prog21.cpp
//        tests/prog21/main.cpp -o /tmp/prog21_tests && /tmp/prog21_tests
#include "lumen/prog21/prog21.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::prog21;
namespace prog2 = lumen::prog2;
namespace prog14 = lumen::prog14;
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
static prog2::ProgrammerDesk& deskOf(Prog21Desk& desk) {
    return desk.prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13
        .prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
static double planVal(const ValueMap& values, FixtureId id,
                      const std::string& attr = "dimmer") {
    auto fi = values.find(id);
    if (fi == values.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second;
}

// ----------------------------------------------------------------- bezier
static void testBezier() {
    BezierCurve linear{1, "Lin", 1.0 / 3.0, 1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0,
                       false, ""};
    CHECK_NEAR(linear.sample(0.0), 0.0);
    CHECK_NEAR(linear.sample(1.0), 1.0);
    CHECK_NEAR(linear.sample(0.37), 0.37);
    CHECK_NEAR(linear.derivative(0.37), 1.0);
    CHECK(linear.maxDeviation() < 1e-9);
    CHECK_NEAR(linear.pointAt(0.0).x, 0.0);
    CHECK_NEAR(linear.pointAt(1.0).y, 1.0);
    CHECK_NEAR(linear.sample(-1.0), 0.0);   // clamped input
    CHECK_NEAR(linear.sample(2.0), 1.0);
    CHECK_NEAR(linear.sample(std::numeric_limits<double>::quiet_NaN()), 0.0);

    BezierBook book;
    CHECK(book.useStarterCurves() == 6);
    CHECK(book.useStarterCurves() == 0);     // ids taken, no replace
    const BezierCurve* easeInOut = book.findByName("ease in out");
    CHECK(easeInOut != nullptr);
    CHECK_NEAR(easeInOut->sample(0.5), 0.5); // symmetric
    CHECK_NEAR(easeInOut->derivative(0.5), 1.5 / 0.87);
    CHECK(easeInOut->sample(0.25) < 0.25);   // slow start
    CHECK(easeInOut->sample(0.75) > 0.75);
    CHECK(easeInOut->maxDeviation() > 0.05);
    const BezierCurve* overshoot = book.findByName("Overshoot");
    CHECK(overshoot != nullptr && overshoot->sampleRaw(0.7) > 1.0);
    CHECK_NEAR(overshoot->sample(0.7), 1.0); // clamped
    const BezierCurve* anticipation = book.findByName("Anticipation");
    CHECK(anticipation != nullptr && anticipation->sampleRaw(0.5) < 0.0);
    CHECK_NEAR(anticipation->sample(0.5), 0.0);

    CHECK(!book.add({7, "linear", 0.1, 0.1, 0.9, 0.9, false, ""}));  // dup name
    CHECK(!book.add({0, "Bad", 0.1, 0.1, 0.9, 0.9, false, ""}));     // bad id
    CHECK(book.add({7, "  Custom ", 2.0, 9.0, -1.0, -9.0, false, "note"}));
    CHECK(book.find(7)->name == "Custom");   // trimmed
    CHECK_NEAR(book.find(7)->x1, 1.0);       // clamped
    CHECK_NEAR(book.find(7)->y1, 1.5);
    CHECK_NEAR(book.find(7)->x2, 0.0);
    CHECK_NEAR(book.find(7)->y2, -0.5);
    CHECK(book.search("cust").size() == 1);
    CHECK(book.search("NOTE").size() == 1);
    CHECK(book.nextFreeId() == std::optional<int>(8));
    CHECK(book.rename(7, "Renamed"));
    CHECK(!book.rename(7, "Linear"));        // name clash
    CHECK(book.duplicate(7, 8, "Copy"));
    CHECK(!book.duplicate(7, 8, "Copy2"));   // id taken
    CHECK(book.setLocked(7, true));
    CHECK(!book.remove(7));                  // locked
    CHECK(!book.setControl(7, 1, 0.2, 0.2));
    CHECK(book.setControl(7, 1, 0.2, 0.2, true));
    CHECK_NEAR(book.find(7)->x1, 0.2);
    CHECK(!book.setControl(7, 3, 0.2, 0.2, true));  // bad point
    CHECK(book.remove(7, true));
    CHECK(book.validate().empty());

    // Transform plan: present only, amount blends, clips counted.
    ValueMap current{{1, {{"dimmer", 0.25}}},
                     {2, {{"dimmer", 0.75}}},
                     {3, {{"pan", 0.5}}}};
    BezierSpec spec;
    BezierPlan plan = planBezier({1, 2, 3}, "dimmer", current, *easeInOut,
                                 spec);
    CHECK(plan.missing == std::vector<FixtureId>({3}));
    CHECK(planVal(plan.values, 1) < 0.25);
    CHECK(planVal(plan.values, 2) > 0.75);
    spec.amount = 0.0;
    BezierPlan identity = planBezier({1, 2}, "dimmer", current, *easeInOut,
                                     spec);
    CHECK_NEAR(planVal(identity.values, 1), 0.25);
    // Positional plan ignores current values; reverse flips it.
    spec.mode = BezierMode::Positional;
    spec.amount = 1.0;
    BezierPlan pos = planBezier({1, 2, 3}, "dimmer", {}, linear, spec);
    CHECK_NEAR(planVal(pos.values, 1), 0.0);
    CHECK_NEAR(planVal(pos.values, 2), 0.5);
    CHECK_NEAR(planVal(pos.values, 3), 1.0);
    spec.reverse = true;
    BezierPlan rev = planBezier({1, 2, 3}, "dimmer", {}, linear, spec);
    CHECK_NEAR(planVal(rev.values, 1), 1.0);
    CHECK_NEAR(planVal(rev.values, 3), 0.0);
    BezierPlan single = planBezier({5}, "dimmer", {}, linear, spec);
    CHECK_NEAR(planVal(single.values, 5), 0.5);
    BezierPlan clipped = planBezier({1, 2, 3, 4, 5}, "dimmer", {},
                                    *overshoot, spec);
    CHECK(clipped.clipped >= 1);
    CHECK(bezierModeFromName("positional") == BezierMode::Positional);
    CHECK(!bezierModeFromName("nope"));
    CHECK((!BezierSpec{BezierMode::Transform, 2.0, false}.validate().empty()));
}

// ----------------------------------------------------------------- euclid
static void testEuclid() {
    CHECK(euclideanString(euclideanPattern(8, 3)) == "x..x..x.");
    CHECK(euclideanString(euclideanPattern(8, 5)) == "x.x.xx.x");
    CHECK(euclideanString(euclideanPattern(4, 0)) == "....");
    CHECK(euclideanString(euclideanPattern(4, 4)) == "xxxx");
    CHECK(euclideanString(euclideanPattern(1, 1)) == "x");
    CHECK(euclideanPattern(0, 0).empty());
    CHECK(euclideanPattern(8, 9).empty());
    CHECK(euclideanString(euclideanPattern(8, 3, 1)) == ".x..x..x");
    CHECK(euclideanString(euclideanPattern(8, 3, -1)) == "..x..x.x");
    CHECK(euclideanString(euclideanPattern(8, 3, 8)) == "x..x..x.");
    CHECK(euclideanString(euclideanPattern(8, 3, 0, true)) == ".xx.xx.x");

    EuclidStats stats = euclideanStats(euclideanPattern(8, 3));
    CHECK(stats.steps == 8 && stats.pulses == 3);
    CHECK_NEAR(stats.density, 0.375);
    CHECK(stats.gaps == std::vector<int>({3, 3, 2}));
    CHECK(stats.minGap == 2 && stats.maxGap == 3);
    CHECK(stats.maximallyEven);
    // Every (steps, pulses) pair is maximally even by construction.
    for (int steps = 1; steps <= 32; ++steps)
        for (int pulses = 0; pulses <= steps; ++pulses)
            CHECK(euclideanStats(euclideanPattern(steps, pulses))
                      .maximallyEven);
    EuclidStats empty = euclideanStats({});
    CHECK(empty.steps == 0 && empty.maximallyEven);

    EuclidSpec spec;
    spec.onLevel = 0.9;
    spec.offLevel = 0.1;
    EuclidPlan plan = planEuclid({1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, "dimmer",
                                 spec);
    CHECK(plan.onCount == 4);   // steps 0,3,6 and repeat at 8
    CHECK(plan.offCount == 6);
    CHECK_NEAR(planVal(plan.values, 1), 0.9);
    CHECK_NEAR(planVal(plan.values, 2), 0.1);
    CHECK_NEAR(planVal(plan.values, 9), 0.9);
    CHECK((!EuclidSpec{8, 9, 0, false, 1.0, 0.0}.validate().empty()));
    CHECK(EuclidSpec{}.validate().empty());
}

// ---------------------------------------------------------------- hilbert
static void testHilbert() {
    CHECK(hilbertSide(1) == 2);
    CHECK(hilbertSide(10) == 1024);
    CHECK(hilbertSide(0) == 0);
    CHECK(hilbertSide(11) == 0);
    CHECK(hilbertIndex(0, 0, 1) == 0);
    CHECK(hilbertIndex(0, 1, 1) == 1);
    CHECK(hilbertIndex(1, 1, 1) == 2);
    CHECK(hilbertIndex(1, 0, 1) == 3);
    CHECK(hilbertIndex(2, 0, 1) == -1);
    CHECK(hilbertIndex(0, 0, 0) == -1);
    // Exact inverse + uniqueness + adjacency over a full order-3 grid.
    std::set<long long> seen;
    std::pair<int, int> previous{-1, -1};
    for (long long d = 0; d < 64; ++d) {
        std::pair<int, int> point = hilbertPoint(d, 3);
        CHECK(point.first >= 0 && point.first < 8);
        CHECK(hilbertIndex(point.first, point.second, 3) == d);
        CHECK(seen.insert(d).second);
        if (previous.first >= 0)
            CHECK(std::abs(point.first - previous.first) +
                      std::abs(point.second - previous.second) ==
                  1);  // curve steps to a neighbouring cell
        previous = point;
    }
    CHECK((hilbertPoint(64, 3) == std::pair<int, int>(-1, -1)));
    CHECK((hilbertPoint(-1, 3) == std::pair<int, int>(-1, -1)));

    HilbertSpec spec;
    spec.columns = 2;
    HilbertPlan plan = planHilbert({1, 2, 3, 4}, "dimmer", spec);
    CHECK(plan.feasible && plan.orderUsed == 1 && plan.side == 2);
    CHECK_NEAR(planVal(plan.values, 1), 0.0);
    CHECK_NEAR(planVal(plan.values, 2), 1.0);
    CHECK_NEAR(planVal(plan.values, 3), 1.0 / 3.0);
    CHECK_NEAR(planVal(plan.values, 4), 2.0 / 3.0);
    CHECK(plan.indices.at(2) == 3);
    CHECK(hilbertOrder({1, 2, 3, 4}, 2) ==
          std::vector<FixtureId>({1, 3, 4, 2}));
    spec.phase = 0.5;
    HilbertPlan phased = planHilbert({1, 2, 3, 4}, "dimmer", spec);
    CHECK_NEAR(planVal(phased.values, 1), 0.5);
    CHECK_NEAR(planVal(phased.values, 3), 5.0 / 6.0);
    spec.phase = 0.0;
    spec.reverse = true;
    spec.lo = 0.2;
    spec.hi = 0.8;
    HilbertPlan reversed = planHilbert({1, 2, 3, 4}, "dimmer", spec);
    CHECK_NEAR(planVal(reversed.values, 1), 0.8);
    CHECK_NEAR(planVal(reversed.values, 2), 0.2);
    // Explicit order too small for the grid: infeasible, empty.
    HilbertSpec tiny;
    tiny.columns = 4;
    tiny.order = 1;
    HilbertPlan bad = planHilbert({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13,
                                   14, 15, 16},
                                  "dimmer", tiny);
    CHECK(!bad.feasible && bad.values.empty());
    CHECK(hilbertOrder({1, 2, 3, 4, 5}, 4, 1).empty());
    // Auto order grows to cover a 5-wide selection.
    HilbertSpec wide;
    wide.columns = 5;
    HilbertPlan widePlan = planHilbert({1, 2, 3, 4, 5}, "dimmer", wide);
    CHECK(widePlan.feasible && widePlan.orderUsed == 3);
    CHECK((!HilbertSpec{0, 0, false, 0.0, 0.0, 1.0}.validate().empty()));
}

// ------------------------------------------------------------------- rank
static void testRank() {
    ValueMap clustered{{1, {{"dimmer", 0.10}}},
                       {2, {{"dimmer", 0.11}}},
                       {3, {{"dimmer", 0.12}}},
                       {4, {{"dimmer", 0.90}}}};
    RankPlan plan = planRankEqualise({1, 2, 3, 4, 5}, "dimmer", clustered);
    CHECK(plan.missing == std::vector<FixtureId>({5}));
    CHECK_NEAR(planVal(plan.values, 1), 0.0);
    CHECK_NEAR(planVal(plan.values, 2), 1.0 / 3.0);
    CHECK_NEAR(planVal(plan.values, 3), 2.0 / 3.0);
    CHECK_NEAR(planVal(plan.values, 4), 1.0);
    CHECK(plan.distinctValues == 4 && plan.tiedFixtures == 0);
    CHECK_NEAR(plan.meanAfter, 0.5);
    CHECK_NEAR(plan.meanBefore, (0.10 + 0.11 + 0.12 + 0.90) / 4.0);

    ValueMap tied{{1, {{"dimmer", 0.0}}},
                  {2, {{"dimmer", 0.0}}},
                  {3, {{"dimmer", 1.0}}},
                  {4, {{"dimmer", 1.0}}}};
    RankPlan average = planRankEqualise({1, 2, 3, 4}, "dimmer", tied);
    CHECK_NEAR(planVal(average.values, 1), 1.0 / 6.0);
    CHECK_NEAR(planVal(average.values, 2), 1.0 / 6.0);
    CHECK_NEAR(planVal(average.values, 3), 5.0 / 6.0);
    CHECK(average.distinctValues == 2 && average.tiedFixtures == 4);
    RankSpec dense;
    dense.ties = TieMode::Dense;
    RankPlan densePlan = planRankEqualise({1, 2, 3, 4}, "dimmer", tied, dense);
    CHECK_NEAR(planVal(densePlan.values, 1), 0.0);
    CHECK_NEAR(planVal(densePlan.values, 3), 1.0);
    RankSpec ordinal;
    ordinal.ties = TieMode::Ordinal;
    RankPlan ordinalPlan =
        planRankEqualise({4, 3, 2, 1}, "dimmer", tied, ordinal);
    // Ties break by selection order: fixture 2 precedes 1 here.
    CHECK_NEAR(planVal(ordinalPlan.values, 2), 0.0);
    CHECK_NEAR(planVal(ordinalPlan.values, 1), 1.0 / 3.0);
    CHECK_NEAR(planVal(ordinalPlan.values, 4), 2.0 / 3.0);
    CHECK_NEAR(planVal(ordinalPlan.values, 3), 1.0);

    RankPlan single = planRankEqualise({1}, "dimmer", tied);
    CHECK_NEAR(planVal(single.values, 1), 0.5);
    RankSpec ranged;
    ranged.lo = 0.2;
    ranged.hi = 0.8;
    ranged.invert = true;
    RankPlan inverted =
        planRankEqualise({1, 2, 3, 4}, "dimmer", clustered, ranged);
    CHECK_NEAR(planVal(inverted.values, 1), 0.8);
    CHECK_NEAR(planVal(inverted.values, 4), 0.2);
    RankSpec half;
    half.amount = 0.5;
    RankPlan blended = planRankEqualise({1, 4}, "dimmer", clustered, half);
    CHECK_NEAR(planVal(blended.values, 1), 0.05);
    CHECK_NEAR(planVal(blended.values, 4), 0.95);
    CHECK(planRankEqualise({9}, "dimmer", clustered).values.empty());
    CHECK(tieModeFromName("dense") == TieMode::Dense);
    CHECK(!tieModeFromName("nope"));
    CHECK((!RankSpec{TieMode::Average, 0.9, 0.1, 1.0, false}.validate().empty()));
}

// ------------------------------------------------------------------ morph
static ValueMap grid3(double centre, double rest) {
    ValueMap values;
    for (FixtureId id = 1; id <= 9; ++id)
        values[id]["dimmer"] = id == 5 ? centre : rest;
    return values;
}
static void testMorph() {
    std::vector<FixtureId> ids{1, 2, 3, 4, 5, 6, 7, 8, 9};
    MorphSpec spec;
    spec.columns = 3;

    spec.op = MorphOp::Dilate;  // spike spreads along the cross only
    MorphPlan dilated = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(dilated.values, 5), 1.0);
    CHECK_NEAR(planVal(dilated.values, 2), 1.0);
    CHECK_NEAR(planVal(dilated.values, 1), 0.0);  // corner untouched
    CHECK(dilated.changed == 4);
    CHECK_NEAR(dilated.maxDelta, 1.0);
    spec.shape = MorphShape::Square;
    MorphPlan square = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(square.values, 1), 1.0);
    spec.shape = MorphShape::Diamond;
    spec.radius = 2;
    MorphPlan diamond = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(diamond.values, 1), 1.0);  // manhattan distance 2
    spec.radius = 1;
    spec.shape = MorphShape::Cross;
    spec.iterations = 2;
    MorphPlan twice = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(twice.values, 1), 1.0);  // second pass reaches corner
    spec.iterations = 1;

    spec.op = MorphOp::Erode;  // hole spreads along the cross
    MorphPlan eroded = planMorph(ids, "dimmer", grid3(0.0, 1.0), spec);
    CHECK_NEAR(planVal(eroded.values, 2), 0.0);
    CHECK_NEAR(planVal(eroded.values, 1), 1.0);

    spec.op = MorphOp::Open;  // spike removed, flat field kept
    MorphPlan opened = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(opened.values, 5), 0.0);
    CHECK(opened.changed == 1);
    spec.op = MorphOp::Close;  // hole filled
    MorphPlan closed = planMorph(ids, "dimmer", grid3(0.0, 1.0), spec);
    CHECK_NEAR(planVal(closed.values, 5), 1.0);
    CHECK(closed.changed == 1);

    spec.op = MorphOp::Gradient;
    MorphPlan gradient = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(gradient.values, 5), 1.0);
    CHECK_NEAR(planVal(gradient.values, 2), 1.0);
    CHECK_NEAR(planVal(gradient.values, 1), 0.0);
    spec.op = MorphOp::TopHat;
    MorphPlan topHat = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(topHat.values, 5), 1.0);
    CHECK_NEAR(planVal(topHat.values, 2), 0.0);
    spec.op = MorphOp::BlackHat;
    MorphPlan blackHat = planMorph(ids, "dimmer", grid3(0.0, 1.0), spec);
    CHECK_NEAR(planVal(blackHat.values, 5), 1.0);
    CHECK_NEAR(planVal(blackHat.values, 2), 0.0);

    spec.op = MorphOp::Dilate;
    spec.radius = 0;  // identity
    MorphPlan identity = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK(identity.changed == 0);
    spec.op = MorphOp::Gradient;
    MorphPlan flat = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(flat.values, 5), 0.0);
    spec.radius = 1;
    spec.op = MorphOp::Dilate;
    spec.amount = 0.5;
    MorphPlan blended = planMorph(ids, "dimmer", grid3(1.0, 0.0), spec);
    CHECK_NEAR(planVal(blended.values, 2), 0.5);
    spec.amount = 1.0;

    ValueMap holed = grid3(1.0, 0.0);
    holed.erase(5);  // missing centre: absent from neighbourhoods
    MorphPlan missing = planMorph(ids, "dimmer", holed, spec);
    CHECK(missing.missing == std::vector<FixtureId>({5}));
    CHECK(missing.values.size() == 8);
    CHECK_NEAR(planVal(missing.values, 2), 0.0);
    // Short last row does not invent cells.
    MorphPlan shortRow = planMorph({1, 2, 3, 4, 5}, "dimmer", grid3(1.0, 0.0),
                                   spec);
    CHECK(shortRow.values.size() == 5);
    CHECK(morphOpFromName("top-hat") == MorphOp::TopHat);
    CHECK(morphShapeFromName("diamond") == MorphShape::Diamond);
    CHECK(!morphOpFromName("nope"));
    CHECK((!MorphSpec{MorphOp::Dilate, MorphShape::Cross, 0, 1, 1, 1.0}.validate().empty()));
}

// ----------------------------------------------------------------- facade
static void testFacade() {
    Prog21Desk desk;
    deskOf(desk).live.select({1, 2, 3, 4});
    desk.applyValues({{1, {{"dimmer", 0.10}}},
                      {2, {{"dimmer", 0.11}}},
                      {3, {{"dimmer", 0.12}}},
                      {4, {{"dimmer", 0.90}}}});
    CHECK(desk.curves.useStarterCurves() == 6);
    desk.bezierSpec.mode = BezierMode::Positional;
    EditReport21 bezier = desk.applyBezierSelection("dimmer", 1);  // linear
    CHECK(bezier.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 1.0 / 3.0);
    CHECK(desk.prog20.prog19.prog18.prog17.prog16.prog15.prog14.provenance
              .sourceOf(1, "dimmer") == prog14::ProvenanceSource::Effect);
    CHECK(desk.applyBezierSelection("dimmer", 99).skippedOther >= 1);

    desk.euclid.steps = 4;
    desk.euclid.pulses = 2;  // x.x.
    CHECK(euclideanString(desk.previewEuclid("dimmer").pattern) == "x.x.");
    EditReport21 euclid = desk.applyEuclidSelection("dimmer");
    CHECK(euclid.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 1.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.0);

    // Park still wins over a Hilbert write.
    desk.hilbert.columns = 2;
    deskOf(desk).park.parkAttribute(2, "dimmer", 0.0);
    EditReport21 hilbert = desk.applyHilbertSelection("dimmer");
    CHECK(hilbert.applied == 3 && hilbert.skippedParked == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 1.0 / 3.0);
    deskOf(desk).park.unparkAttribute(2, "dimmer");
    CHECK(desk.reorderSelectionHilbert());
    CHECK(deskOf(desk).live.selection().ids() ==
          std::vector<FixtureId>({1, 3, 4, 2}));
    deskOf(desk).live.select({1, 2, 3, 4});

    desk.applyValues({{1, {{"dimmer", 0.10}}},
                      {2, {{"dimmer", 0.11}}},
                      {3, {{"dimmer", 0.12}}},
                      {4, {{"dimmer", 0.90}}}});
    EditReport21 rank = desk.applyRankSelection("dimmer");
    CHECK(rank.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 2.0 / 3.0);

    deskOf(desk).live.select({1, 2, 3, 4, 5, 6, 7, 8, 9});
    desk.applyValues(grid3(1.0, 0.0));
    desk.morph.columns = 3;
    desk.morph.op = MorphOp::Open;
    EditReport21 morph = desk.applyMorphSelection("dimmer");
    CHECK(morph.applied == 9);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 5, "dimmer"), 0.0);
    // prog18's route spec has no default attributes; set them so
    // the whole-stack validation can read clean.
    desk.prog20.prog19.prog18.route.source = "red";
    desk.prog20.prog19.prog18.route.target = "green";
    CHECK(desk.validateAll().empty());
    CHECK(!desk.outputValues().empty());
}

// ------------------------------------------------------------ persistence
static void testPersistence() {
    Prog21Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.6);
    CHECK(desk.curves.useStarterCurves() == 6);
    CHECK(desk.curves.setLocked(5, true));
    CHECK(desk.curves.add({9, "Mine", 0.1, 0.2, 0.8, 0.9, false, "n"}));
    desk.bezierSpec.mode = BezierMode::Positional;
    desk.bezierSpec.amount = 0.75;
    desk.bezierSpec.reverse = true;
    desk.euclid.steps = 12;
    desk.euclid.pulses = 5;
    desk.euclid.rotation = 2;
    desk.euclid.invert = true;
    desk.euclid.onLevel = 0.9;
    desk.euclid.offLevel = 0.1;
    desk.hilbert.columns = 6;
    desk.hilbert.order = 3;
    desk.hilbert.reverse = true;
    desk.hilbert.phase = 0.25;
    desk.hilbert.lo = 0.1;
    desk.hilbert.hi = 0.9;
    desk.rank.ties = TieMode::Dense;
    desk.rank.lo = 0.2;
    desk.rank.hi = 0.8;
    desk.rank.amount = 0.5;
    desk.rank.invert = true;
    desk.morph.op = MorphOp::BlackHat;
    desk.morph.shape = MorphShape::Diamond;
    desk.morph.columns = 6;
    desk.morph.radius = 2;
    desk.morph.iterations = 3;
    desk.morph.amount = 0.5;

    std::string json = desk.toJson();
    Prog21Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.toJson() == json);  // stable round-trip
    CHECK(restored.curves.size() == 7);
    CHECK(restored.curves.find(5)->locked);
    CHECK(restored.curves.findByName("mine") != nullptr);
    CHECK(restored.bezierSpec.mode == BezierMode::Positional);
    CHECK_NEAR(restored.bezierSpec.amount, 0.75);
    CHECK(restored.bezierSpec.reverse);
    CHECK(restored.euclid.steps == 12 && restored.euclid.pulses == 5);
    CHECK(restored.euclid.rotation == 2 && restored.euclid.invert);
    CHECK(restored.hilbert.columns == 6 && restored.hilbert.order == 3);
    CHECK_NEAR(restored.hilbert.phase, 0.25);
    CHECK(restored.rank.ties == TieMode::Dense && restored.rank.invert);
    CHECK(restored.morph.op == MorphOp::BlackHat);
    CHECK(restored.morph.shape == MorphShape::Diamond);
    CHECK(restored.morph.radius == 2 && restored.morph.iterations == 3);
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"), 0.6);

    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":21}", &error));
    CHECK(!restored.fromJson(
        "{\"version\":21,\"prog20\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testBezier();
    testEuclid();
    testHilbert();
    testRank();
    testMorph();
    testFacade();
    testPersistence();
    std::cout << "prog21: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
