// LUMEN prog16 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp src/prog13/prog13.cpp src/prog14/prog14.cpp
//        src/prog15/prog15.cpp src/prog16/prog16.cpp tests/prog16/main.cpp
//        -o /tmp/prog16_tests && /tmp/prog16_tests
#include "lumen/prog16/prog16.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::prog16;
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
static prog2::ProgrammerDesk& deskOf(Prog16Desk& desk) {
    return desk.prog15.prog14.prog13.prog12.prog11.prog10.prog9.prog8
        .prog7.prog6.prog5.prog4.prog3.desk;
}
static SizeMaster makeSize(int id, const std::string& name,
                           std::set<FixtureId> fixtures,
                           const std::string& attribute, double center,
                           double size) {
    SizeMaster master;
    master.id = id;
    master.name = name;
    master.fixtures = std::move(fixtures);
    master.attribute = attribute;
    master.center = center;
    master.size = size;
    return master;
}
static RangeGuard makeGuard(int id, const std::string& name,
                            const std::string& attribute, double minValue,
                            double maxValue) {
    RangeGuard guard;
    guard.id = id;
    guard.name = name;
    guard.attribute = attribute;
    guard.minValue = minValue;
    guard.maxValue = maxValue;
    return guard;
}
static AttrGang makeGang(int id, const std::string& name,
                         const std::string& master, const std::string& slave,
                         double ratio, double offset) {
    AttrGang gang;
    gang.id = id;
    gang.name = name;
    gang.master = master;
    gang.slave = slave;
    gang.ratio = ratio;
    gang.offset = offset;
    return gang;
}

// ------------------------------------------------------- bitmap patterns
static void testBitmaps() {
    BitmapBook book;
    CHECK(book.add("Cross", {"#.#", ".#.", "#.#"}));
    const BitmapPattern* cross = book.find("cross");
    CHECK(cross && cross->width() == 3 && cross->height() == 3);
    CHECK(cross->onCount() == 5 && cross->cellCount() == 9);
    CHECK(cross->cell(1, 1) && !cross->cell(1, 0));
    CHECK(!cross->cell(9, 9));  // out of range reads off
    // Input alphabets normalise; bad shapes are refused.
    CHECK(book.add("dots", {"X0", "1 "}));
    CHECK(book.find("dots")->rows ==
          std::vector<std::string>({"#.", "#."}));
    CHECK(!book.add("ragged", {"##", "#"}));
    CHECK(!book.add("badchar", {"#?"}));
    CHECK(!book.add("empty", {}));
    CHECK(!book.add("CROSS", {"#"}));            // name clash
    CHECK(book.add("Cross", {"#.#", ".#.", "#.#"}, true));  // replace
    CHECK(book.rename("dots", "pair"));
    CHECK(!book.rename("pair", "cross"));        // clash
    CHECK(book.duplicate("pair", "pair2"));
    CHECK(book.search("pai").size() == 2);

    // Paint row-major; off cells optional; tiling repeats.
    ValueMap plan = book.planApply("cross", {1, 2, 3, 4, 5, 6, 7, 8, 9},
                                   "dimmer", 1.0, 0.0);
    CHECK(plan.size() == 9);
    CHECK_NEAR(plan.at(1).at("dimmer"), 1.0);
    CHECK_NEAR(plan.at(2).at("dimmer"), 0.0);
    CHECK_NEAR(plan.at(5).at("dimmer"), 1.0);
    ValueMap onOnly = book.planApply("cross", {1, 2, 3, 4, 5, 6, 7, 8, 9},
                                     "dimmer", 0.8, 0.0, false);
    CHECK(onOnly.size() == 5);
    CHECK_NEAR(onOnly.at(9).at("dimmer"), 0.8);
    std::vector<FixtureId> twelve = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    CHECK(book.planApply("cross", twelve, "dimmer").size() == 9);
    ValueMap tiled =
        book.planApply("cross", twelve, "dimmer", 1.0, 0.0, true, true);
    CHECK(tiled.size() == 12);
    CHECK_NEAR(tiled.at(10).at("dimmer"), 1.0);  // wraps to cell 0
    CHECK_NEAR(tiled.at(11).at("dimmer"), 0.0);
    CHECK(book.coverage("cross", twelve) ==
          std::make_pair(std::size_t{9}, std::size_t{3}));
    CHECK(book.coverage("cross", twelve, true).second == 0);
    CHECK(book.coverage("nope", twelve).first == 0);
    // Duplicate/invalid ids dropped, order kept.
    ValueMap dedup = book.planApply("pair", {5, 5, 0, 6}, "dimmer");
    CHECK(dedup.size() == 2 && dedup.count(5) && dedup.count(6));

    // Transforms.
    CHECK(book.add("arrow", {"#..", "..."}));
    CHECK(book.transform("arrow", BitmapOp::FlipHorizontal));
    CHECK(book.find("arrow")->rows ==
          std::vector<std::string>({"..#", "..."}));
    CHECK(book.transform("arrow", BitmapOp::ShiftRight));  // wraps
    CHECK(book.find("arrow")->rows ==
          std::vector<std::string>({"#..", "..."}));
    CHECK(book.transform("arrow", BitmapOp::Rotate90));
    CHECK(book.find("arrow")->width() == 2);
    CHECK(book.find("arrow")->height() == 3);
    CHECK(book.find("arrow")->rows ==
          std::vector<std::string>({".#", "..", ".."}));
    CHECK(book.transform("arrow", BitmapOp::Invert));
    CHECK(book.find("arrow")->onCount() == 5);
    CHECK(book.transform("arrow", BitmapOp::ShiftUp));
    CHECK(book.find("arrow")->rows ==
          std::vector<std::string>({"##", "##", "#."}));
    CHECK(!book.transform("nope", BitmapOp::Invert));
    CHECK(book.setCell("arrow", 1, 2, true));
    CHECK(book.find("arrow")->onCount() == 6);
    CHECK(!book.setCell("arrow", 2, 0, true));  // out of bounds
    CHECK(bitmapOpFromName("rotate90") == BitmapOp::Rotate90);
    CHECK(!bitmapOpFromName("spin"));
    CHECK(book.validate().empty());
}

// ---------------------------------------------------------- size masters
static void testSizes() {
    SizeBook book;
    CHECK(book.add(makeSize(1, "Front", {1, 2}, "dimmer", 0.5, 0.5)));
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.9), 0.7);
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.1), 0.3);
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.5), 0.5);   // centre fixed
    CHECK_NEAR(book.scaleFor(3, "dimmer", 0.9), 0.9);   // not in scope
    CHECK_NEAR(book.scaleFor(1, "pan", 0.9), 0.9);      // other attribute
    CHECK(book.covers(1, "dimmer") && !book.covers(1, "pan"));
    // Exaggeration clamps at the rails.
    CHECK(book.setSize(1, 2.0));
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.9), 1.0);
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.6), 0.7);
    CHECK(!book.setSize(1, 2.5));                       // out of range
    CHECK(book.setSize(1, 0.5));
    // A second master stacks sequentially (id order).
    CHECK(book.add(makeSize(2, "All", {1}, "", 0.0, 0.5)));
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.9), 0.35);  // 0.7 then halved
    CHECK_NEAR(book.scaleFor(1, "pan", 0.8), 0.4);      // all-attribute
    CHECK(book.setEnabled(2, false));
    CHECK_NEAR(book.scaleFor(1, "dimmer", 0.9), 0.7);
    // Bake plan holds only keys that move.
    ValueMap values{{1, {{"dimmer", 0.9}, {"pan", 0.5}}},
                    {3, {{"dimmer", 0.9}}}};
    ValueMap affected = book.applyTo(values, true);
    CHECK(affected.size() == 1);
    CHECK_NEAR(affected.at(1).at("dimmer"), 0.7);
    CHECK(book.affectedKeys(values).size() == 1);
    CHECK(book.applyTo(values).size() == 2);  // full preview keeps all
    // Identity size covers nothing.
    CHECK(book.setSize(1, 1.0));
    CHECK(!book.covers(1, "dimmer"));
    CHECK(book.applyTo(values, true).empty());
    CHECK(book.setSize(1, 0.5));
    // Locked masters refuse edits without force.
    CHECK(book.setLocked(1, true));
    CHECK(!book.setSize(1, 0.25));
    CHECK(book.setSize(1, 0.25, true));
    CHECK(!book.remove(1));
    CHECK(book.remove(1, true));
    // Fixture bookkeeping: last fixture cannot leave.
    CHECK(book.addFixture(2, 7));
    CHECK(book.removeFixture(2, 1));
    CHECK(!book.removeFixture(2, 7));
    CHECK(book.forFixture(7).size() == 1);
    CHECK(book.nextFreeId() == 1);
    CHECK(!book.add(makeSize(3, "all", {1}, "", 0.5, 1.0)));  // name clash
    CHECK(!book.add(makeSize(3, "Bad", {}, "", 0.5, 1.0)));    // no fixtures
    CHECK(book.duplicate(2, 3, "Copy"));
    CHECK(!book.find(3)->locked);
    CHECK(book.search("cop").size() == 1);
    CHECK(book.validate().empty());
}

// --------------------------------------------------------- look sequence
static void testLooks() {
    LookBook book;
    CHECK(book.addStep("A", {{1, {{"dimmer", 1.0}}}}));
    CHECK(book.addStep("B", {{1, {{"dimmer", 0.0}}}, {2, {{"dimmer", 1.0}}}}));
    CHECK(book.addStep("C", {{2, {{"dimmer", 0.5}}}}, 2.0));
    CHECK(!book.addStep("a", {}));                       // name clash
    CHECK(book.addStep("A", {{1, {{"dimmer", 0.9}}}}, 0.0, true));
    CHECK_NEAR(book.find("A")->values.at(1).at("dimmer"), 0.9);
    CHECK(book.current() == -1 && book.planCurrent().empty());
    // Loop travel wraps both ways.
    CHECK(book.next() == 0);
    CHECK(book.next() == 1);
    CHECK(book.peekNext() == 2);
    CHECK(book.next() == 2);
    CHECK(book.next() == 0);                             // wrap
    CHECK(book.previous() == 2);                         // wrap back
    CHECK_NEAR(book.progress(), 1.0);
    // Blend toward next over the union (missing side = 0).
    CHECK(book.goTo("B"));
    ValueMap blend = book.blendToNext(0.5);              // B -> C
    CHECK_NEAR(blend.at(1).at("dimmer"), 0.0);
    CHECK_NEAR(blend.at(2).at("dimmer"), 0.75);
    CHECK_NEAR(book.blendToNext(2.0).at(2).at("dimmer"), 0.5);  // clamped
    // Once travel stops at the ends.
    book.mode = SequenceMode::Once;
    CHECK(book.goTo(2) && book.atEnd());
    CHECK(!book.next());
    CHECK(book.current() == 2);
    CHECK(book.previous() == 1);
    CHECK(book.goTo(0) && book.atStart());
    CHECK(!book.previous());
    // Ping-pong bounces.
    book.mode = SequenceMode::PingPong;
    book.resetCursor();
    CHECK(book.next() == 0);
    CHECK(book.next() == 1);
    CHECK(book.next() == 2);
    CHECK(book.next() == 1);
    CHECK(book.direction() == -1);
    CHECK(book.next() == 0);
    CHECK(book.next() == 1);
    // Editing keeps the cursor on its step.
    CHECK(book.goTo("B"));
    CHECK(book.insertStep(0, LookStep{"Intro", {}, 0.0, ""}));
    CHECK(book.current() == 2);                          // B shifted
    CHECK(book.moveStep(0, 3));
    CHECK(book.current() == 1);
    CHECK(book.steps()[1].name == "B");
    CHECK(book.removeStep("Intro"));
    CHECK(book.current() == 1);
    CHECK(book.duplicateStep(1, "B2"));
    CHECK(book.size() == 4);
    CHECK(book.renameStep(3, "Encore"));
    CHECK(!book.renameStep(3, "A"));
    CHECK(book.removeStep(1));                           // remove landed
    CHECK(book.current() == -1);
    CHECK(sequenceModeFromName("ping-pong") == SequenceMode::PingPong);
    CHECK(!sequenceModeFromName("shuffle"));
    CHECK(book.validate().empty());
    book.clear();
    CHECK(!book.next() && !book.peekNext());
}

// -------------------------------------------------------- value watchdog
static void testWatchdog() {
    WatchdogBook book;
    RangeGuard guard = makeGuard(1, "Dimmer safe", "dimmer", 0.1, 0.9);
    guard.forbiddenLow = 0.4;
    guard.forbiddenHigh = 0.6;
    CHECK(book.add(guard));
    ValueMap values{{1, {{"dimmer", 0.05}}},
                    {2, {{"dimmer", 0.95}}},
                    {3, {{"dimmer", 0.45}}},
                    {4, {{"dimmer", 0.55}}},
                    {5, {{"dimmer", 0.4}}},    // band edge: legal
                    {6, {{"dimmer", 0.2}, {"pan", 0.5}}}};
    auto violations = book.check(values);
    CHECK(violations.size() == 4);
    CHECK(violations[0].kind == ViolationKind::BelowMin);
    CHECK_NEAR(violations[0].suggested, 0.1);
    CHECK(violations[1].kind == ViolationKind::AboveMax);
    CHECK_NEAR(violations[1].suggested, 0.9);
    CHECK(violations[2].kind == ViolationKind::InForbiddenBand);
    CHECK_NEAR(violations[2].suggested, 0.4);   // nearest edge
    CHECK_NEAR(violations[3].suggested, 0.6);
    CHECK(!book.isClean(values));
    ValueMap fix = book.planFix(values);
    CHECK(fix.size() == 4);
    ValueMap fixed = values;
    for (const auto& [fixture, attrs] : fix)
        for (const auto& [attr, value] : attrs) fixed[fixture][attr] = value;
    CHECK(book.isClean(fixed));
    // Scoped + disabled guards.
    RangeGuard scoped = makeGuard(2, "Pan limit", "pan", 0.0, 0.5);
    scoped.fixtures = {6};
    CHECK(book.add(scoped));
    CHECK(book.check({{6, {{"pan", 0.8}}}}).size() == 1);
    CHECK(book.check({{7, {{"pan", 0.8}}}}).empty());
    CHECK(book.setEnabled(2, false));
    CHECK(book.check({{6, {{"pan", 0.8}}}}).empty());
    CHECK(book.guardsFor("dimmer").size() == 1);
    // Non-finite reports as below-min.
    double nan = std::numeric_limits<double>::quiet_NaN();
    auto nanCheck = book.check({{1, {{"dimmer", nan}}}});
    CHECK(nanCheck.size() == 1 &&
          nanCheck[0].kind == ViolationKind::BelowMin);
    // Invalid guards refused; locked guards protected.
    CHECK(!book.add(makeGuard(3, "Bad", "dimmer", 0.8, 0.2)));
    RangeGuard badBand = makeGuard(3, "Bad band", "dimmer", 0.1, 0.9);
    badBand.forbiddenLow = 0.05;  // outside allowed range
    badBand.forbiddenHigh = 0.5;
    CHECK(!book.add(badBand));
    CHECK(book.setLocked(1, true));
    CHECK(!book.remove(1));
    CHECK(book.remove(1, true));
    CHECK(book.nextFreeId() == 1);
    CHECK(violationKindName(ViolationKind::InForbiddenBand) ==
          "forbidden-band");
    CHECK(book.validate().empty());
}

// --------------------------------------------------------- attribute gangs
static void testGangs() {
    GangBook book;
    CHECK(book.add(makeGang(1, "Mirror tilt", "pan", "tilt", -1.0, 1.0)));
    CHECK(book.add(makeGang(2, "Zoom follows", "tilt", "zoom", 0.5, 0.0)));
    ValueMap plan = book.planFrom({{1, {{"pan", 0.25}}}, {2, {{"dimmer", 1.0}}}});
    CHECK_NEAR(plan.at(1).at("tilt"), 0.75);
    CHECK_NEAR(plan.at(1).at("zoom"), 0.375);  // chain propagates
    CHECK(plan.count(2) == 0);                 // no master key, no plan
    CHECK(plan.at(1).count("pan") == 0);       // masters never written
    CHECK(book.driving("tilt").size() == 1);
    CHECK(book.drivenBy("tilt").size() == 1);
    // Scoped gang.
    AttrGang scoped = makeGang(3, "Gobo spin", "dimmer", "gobo", 1.0, 0.0);
    scoped.fixtures = {2};
    CHECK(book.add(scoped));
    ValueMap scopedPlan =
        book.planFrom({{1, {{"dimmer", 0.5}}}, {2, {{"dimmer", 0.5}}}});
    CHECK(scopedPlan.count(1) == 0);
    CHECK_NEAR(scopedPlan.at(2).at("gobo"), 0.5);
    // Disabled gangs do not fire; ratio/offset edits are guarded.
    CHECK(book.setEnabled(3, false));
    CHECK(book.planFrom({{2, {{"dimmer", 0.5}}}}).empty());
    CHECK(book.setLocked(1, true));
    CHECK(!book.setRatio(1, 1.0));
    CHECK(book.setRatio(1, -1.0, true));
    CHECK(!book.setOffset(1, 2.0, true));      // out of range
    CHECK(!book.add(makeGang(4, "Self", "pan", "pan", 1.0, 0.0)));
    CHECK(!book.add(makeGang(4, "mirror tilt", "a", "b", 1.0, 0.0)));
    // Cycles are reported but planning still terminates.
    GangBook cyclic;
    CHECK(cyclic.add(makeGang(1, "AB", "a", "b", 1.0, 0.0)));
    CHECK(cyclic.add(makeGang(2, "BA", "b", "a", 1.0, 0.0)));
    CHECK(cyclic.cycles().size() == 1);
    CHECK(cyclic.cycles()[0] ==
          std::vector<std::string>({"a", "b"}));
    CHECK(!cyclic.validate().empty());
    ValueMap cyclePlan = cyclic.planFrom({{1, {{"a", 0.3}}}});
    CHECK_NEAR(cyclePlan.at(1).at("b"), 0.3);
    CHECK(book.cycles().empty());
    CHECK(book.validate().empty());
}

// -------------------------------------------------------------- facade
static void testFacade() {
    Prog16Desk desk;
    deskOf(desk).live.select({1, 2, 3, 4});
    CHECK(desk.setAttribute("dimmer", 0.8).applied == 4);

    // Bitmap paint over the selection, provenance = effect.
    CHECK(desk.bitmaps.add("diag", {"#.", ".#"}));
    EditReport16 painted = desk.applyBitmapSelection("diag", "dimmer");
    CHECK(painted.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 1.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 4, "dimmer"), 1.0);
    CHECK(desk.prog15.prog14.provenance.sourceOf(1, "dimmer") ==
          prog14::ProvenanceSource::Effect);
    deskOf(desk).live.select({1, 2, 3, 4, 5});  // 5 past the last cell
    EditReport16 overflow = desk.applyBitmapSelection("diag", "dimmer");
    CHECK(overflow.applied == 4 && overflow.skippedOther == 1);
    CHECK(desk.applyBitmapSelection("nope", "dimmer").skippedOther >= 1);

    // Size master: preview read-only, bake writes, park skips.
    deskOf(desk).live.select({1, 2, 3});
    desk.setAttribute("dimmer", 0.9);
    CHECK(desk.sizes.add(makeSize(1, "Front", {1, 2}, "dimmer", 0.5, 0.5)));
    CHECK_NEAR(desk.previewSized().at(1).at("dimmer"), 0.7);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.9);
    deskOf(desk).park.parkAttribute(2, "dimmer", 0.9);
    EditReport16 baked = desk.bakeSizes();
    CHECK(baked.applied == 1 && baked.skippedParked == 1);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.7);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 3, "dimmer"), 0.9);
    deskOf(desk).park.unparkAttribute(2, "dimmer");
    CHECK(desk.setSizeLevel(1, 1.0));
    CHECK(desk.bakeSizes().skippedOther == 1);  // identity: nothing moves

    // Look sequence: capture two looks, step and blend.
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 1.0);
    CHECK(desk.captureLook("full"));
    desk.setAttribute("dimmer", 0.0);
    CHECK(desk.captureLook("out"));
    CHECK(!desk.captureLook("full"));            // clash without replace
    CHECK(desk.nextLook().applied >= 2);         // lands on "full"
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 1.0);
    CHECK(desk.prog15.prog14.provenance.sourceOf(1, "dimmer") ==
          prog14::ProvenanceSource::Preset);
    CHECK(desk.applyLookBlend(0.5).applied >= 2);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.5);
    CHECK(desk.looks.current() == 0);            // blend does not advance
    CHECK(desk.nextLook().applied >= 2);         // "out"
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.0);
    CHECK(desk.goLook("full").applied >= 2);
    CHECK(desk.goLook("nope").skippedOther == 1);

    // Watchdog: audit then fix through the guarded path.
    RangeGuard guard = makeGuard(1, "Dimmer cap", "dimmer", 0.0, 0.6);
    CHECK(desk.watchdog.add(guard));
    CHECK(desk.watchdogViolations().size() >= 2);
    CHECK(desk.fixWatchdog().applied >= 2);
    CHECK(desk.watchdogViolations().empty());
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.6);
    CHECK(desk.fixWatchdog().skippedOther == 1);  // clean: nothing to fix

    // Gangs: pan drives tilt inverted, provenance = relative.
    CHECK(desk.gangs.add(makeGang(1, "Mirror", "pan", "tilt", -1.0, 1.0)));
    desk.setAttribute("pan", 0.25);
    CHECK_NEAR(desk.previewGangs().at(1).at("tilt"), 0.75);
    CHECK(desk.applyGangs().applied >= 2);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "tilt"), 0.75);
    CHECK(desk.prog15.prog14.provenance.sourceOf(1, "tilt") ==
          prog14::ProvenanceSource::Relative);
    CHECK(desk.validateAll().empty());
}

// --------------------------------------------------------- persistence
static void testPersistence() {
    Prog16Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.6);
    BitmapPattern pattern;
    pattern.name = "diag \"x\"";
    pattern.rows = {"#.", ".#"};
    pattern.notes = "checker";
    CHECK(desk.bitmaps.add(pattern));
    CHECK(desk.sizes.add(makeSize(1, "Front", {1, 2}, "", 0.25, 1.5)));
    desk.sizes.setLocked(1, true);
    CHECK(desk.captureLook("warm", 2.0));
    desk.setAttribute("dimmer", 0.2);
    CHECK(desk.captureLook("cool"));
    desk.looks.mode = SequenceMode::PingPong;
    CHECK(desk.nextLook().applied >= 1);
    RangeGuard guard = makeGuard(1, "Cap", "dimmer", 0.1, 0.9);
    guard.forbiddenLow = 0.4;
    guard.forbiddenHigh = 0.6;
    guard.fixtures = {1};
    CHECK(desk.watchdog.add(guard));
    AttrGang gang = makeGang(1, "Mirror", "pan", "tilt", -1.0, 1.0);
    gang.fixtures = {2};
    CHECK(desk.gangs.add(gang));

    std::string json = desk.toJson();
    Prog16Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.toJson() == json);  // stable round-trip
    CHECK(restored.bitmaps.find("diag \"x\"")->notes == "checker");
    CHECK(restored.sizes.find(1)->locked);
    CHECK_NEAR(restored.sizes.find(1)->center, 0.25);
    CHECK(restored.looks.mode == SequenceMode::PingPong);
    CHECK(restored.looks.current() == 0);
    CHECK_NEAR(restored.looks.steps()[0].fadeBeats, 2.0);
    CHECK(restored.watchdog.find(1)->hasForbiddenBand());
    CHECK(restored.watchdog.find(1)->fixtures == std::set<FixtureId>{1});
    CHECK_NEAR(restored.gangs.find(1)->ratio, -1.0);
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"), 0.6);

    // Malformed input mutates nothing, nested document included.
    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":16}", &error));
    CHECK(!restored.fromJson(
        "{\"version\":16,\"prog15\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testBitmaps();
    testSizes();
    testLooks();
    testWatchdog();
    testGangs();
    testFacade();
    testPersistence();
    std::cout << "prog16: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
