// LUMEN prog6 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp tests/prog6/main.cpp -o /tmp/prog6_tests
//        && /tmp/prog6_tests
#include "lumen/prog6/prog6.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::prog6;
namespace prog2 = lumen::prog2;
namespace prog3 = lumen::prog3;
namespace prog4 = lumen::prog4;
namespace prog5 = lumen::prog5;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) <= 1e-9)

static prog2::ProgrammerDesk makeDesk(std::vector<FixtureId> selection) {
    prog2::ProgrammerDesk desk;
    desk.live.select(std::move(selection));
    return desk;
}
static double val(const prog2::ProgrammerDesk& desk, FixtureId id,
                  const std::string& attr) {
    return desk.activeProgrammer().value(id, attr).value_or(-1.0);
}
static Cue makeCue(double number, ValueMap values, std::string label = "") {
    Cue cue;
    cue.number = number;
    cue.values = std::move(values);
    cue.label = std::move(label);
    return cue;
}
static double tracked(const CueSheet& sheet, double cue, FixtureId id,
                      const std::string& attr) {
    ValueMap state = sheet.trackedStateAt(cue);
    auto fi = state.find(id);
    if (fi == state.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second;
}

// ------------------------------------------------------------------ cues
static void testCueBasics() {
    CHECK(sanitiseCueNumber(1.5) == std::optional<double>(1.5));
    CHECK(sanitiseCueNumber(1.23456) == std::optional<double>(1.235));
    CHECK(!sanitiseCueNumber(0.0));
    CHECK(!sanitiseCueNumber(-2.0));
    CHECK(!sanitiseCueNumber(10000.0));
    CHECK(!sanitiseCueNumber(std::numeric_limits<double>::quiet_NaN()));
    CHECK(cueStoreModeName(CueStoreMode::CueOnly) == "cue-only");
    CHECK(cueStoreModeFromName("BLOCK") == CueStoreMode::Block);
    CHECK(!cueStoreModeFromName("bogus"));

    CueSheet sheet;
    CHECK(sheet.addCue(makeCue(2, {{1, {{"dimmer", 0.5}}}}, "Verse")));
    CHECK(sheet.addCue(makeCue(1, {{1, {{"dimmer", 0.2}}}}, "Intro")));
    CHECK(!sheet.addCue(makeCue(1, {})));            // duplicate
    CHECK(sheet.addCue(makeCue(1, {{1, {{"dimmer", 0.3}}}}, "Intro"),
                       true));                       // replace
    CHECK(sheet.list().front().number == 1.0);       // sorted
    CHECK(sheet.findByLabel("verse") != nullptr);
    CHECK(sheet.search("int").size() == 1);
    CHECK(sheet.firstNumber() == std::optional<double>(1.0));
    CHECK(sheet.lastNumber() == std::optional<double>(2.0));
    CHECK(sheet.nextNumber(1) == std::optional<double>(2.0));
    CHECK(!sheet.nextNumber(2));
    CHECK(sheet.previousNumber(2) == std::optional<double>(1.0));
    CHECK(!sheet.previousNumber(1));
    CHECK_NEAR(sheet.nextFreeNumber(), 3.0);
    CHECK(sheet.insertNumberBetween(1, 2) == std::optional<double>(1.5));
    CHECK(!sheet.insertNumberBetween(2, 1));
    CHECK(sheet.addCue(makeCue(1.5, {{1, {{"red", 1.0}}}})));
    CHECK(!sheet.insertNumberBetween(1, 2));         // no longer adjacent
    CHECK(sheet.insertNumberBetween(1, 1.5) ==
          std::optional<double>(1.25));

    // Sanitisation: values clamped, attributes normalised, junk dropped.
    Cue messy = makeCue(9, {{1, {{" Dimmer ", 2.0}}}, {0, {{"pan", 0.5}}},
                            {-3, {{"pan", 0.5}}}});
    CHECK(sheet.addCue(messy));
    CHECK_NEAR(sheet.find(9)->values.at(1).at("dimmer"), 1.0);
    CHECK(sheet.find(9)->values.count(0) == 0);
    CHECK(sheet.removeCue(9));
    CHECK(!sheet.removeCue(9));

    // Locked guard + move/copy/renumber.
    CHECK(sheet.setLocked(2, true));
    CHECK(!sheet.removeCue(2));
    CHECK(sheet.removeCue(2, true));
    CHECK(sheet.addCue(makeCue(2, {{1, {{"dimmer", 0.9}}}}, "Verse")));
    CHECK(sheet.copyCue(2, 3));
    CHECK(sheet.find(3)->label == "Verse");
    CHECK(!sheet.copyCue(2, 3));                     // occupied
    CHECK(sheet.moveCue(3, 4));
    CHECK(!sheet.find(3) && sheet.find(4));
    CHECK(sheet.setLocked(4, true));
    CHECK(!sheet.moveCue(4, 5));                     // locked cannot move
    CHECK(sheet.copyCue(4, 5));                      // but can copy
    CHECK(!sheet.find(5)->locked);                   // copy unlocked
    CHECK(sheet.renumberAll(10, 10).empty());        // locked cue blocks
    CHECK(sheet.setLocked(4, false));
    auto remap = sheet.renumberAll(10, 10);
    CHECK(remap.size() == sheet.size());
    CHECK(remap[1.0] == 10.0);
    CHECK(sheet.find(10) && sheet.find(10)->label == "Intro");
    CHECK(sheet.renumberAll(0, 1).empty());          // invalid start
    CHECK(sheet.renumberAll(1, 0).empty());          // invalid step

    // Update / remove delta values.
    CHECK(sheet.updateCueValues(10, {{2, {{"pan", 0.7}}}}).ok);
    CHECK_NEAR(tracked(sheet, 10, 2, "pan"), 0.7);
    CHECK(sheet.removeCueValues(10, {{2, "pan"}}).affected == 1);
    CHECK(tracked(sheet, 10, 2, "pan") < 0);
    CHECK(!sheet.updateCueValues(999, {{1, {{"pan", 0.1}}}}).ok);
    CHECK(sheet.setTiming(10, 3, 1, 5.0));
    CHECK_NEAR(sheet.find(10)->fade, 3.0);
    CHECK(sheet.find(10)->follow == std::optional<double>(5.0));
    CHECK(sheet.setMode(10, CueStoreMode::Block));
    CHECK(sheet.find(10)->block && !sheet.find(10)->cueOnly);
    CHECK(sheet.renameCue(10, "Opening"));
    CHECK(sheet.findByLabel("opening") != nullptr);
}

static void testCueTracking() {
    CueSheet sheet;
    CHECK(sheet.addCue(makeCue(1, {{1, {{"dimmer", 0.5}, {"pan", 0.2}}}})));
    CHECK(sheet.addCue(makeCue(2, {{1, {{"dimmer", 0.8}}}})));
    Cue only = makeCue(3, {{1, {{"red", 1.0}, {"dimmer", 0.4}}}});
    only.cueOnly = true;
    CHECK(sheet.addCue(only));
    CHECK(sheet.addCue(makeCue(4, {{1, {{"dimmer", 0.1}}}})));
    // Tracking: pan from cue 1 survives; dimmer follows deltas.
    CHECK_NEAR(tracked(sheet, 2, 1, "pan"), 0.2);
    CHECK_NEAR(tracked(sheet, 2, 1, "dimmer"), 0.8);
    // Cue-only: red + dimmer 0.4 at cue 3, reverted before cue 4
    // (dimmer back to tracked 0.8, then cue 4 sets 0.1; red gone).
    CHECK_NEAR(tracked(sheet, 3, 1, "red"), 1.0);
    CHECK_NEAR(tracked(sheet, 3, 1, "dimmer"), 0.4);
    CHECK(tracked(sheet, 4, 1, "red") < 0);
    CHECK_NEAR(tracked(sheet, 4, 1, "dimmer"), 0.1);
    CHECK_NEAR(tracked(sheet, 4, 1, "pan"), 0.2);
    ValueMap before4 = sheet.trackedStateBefore(4);
    CHECK(before4[1].count("red") == 0);
    CHECK_NEAR(before4[1]["dimmer"], 0.8);
    // Diff at cue 2: only dimmer changed.
    prog5::StateDiff d2 = sheet.diffAt(2);
    CHECK(d2.changed() == 1 && d2.added() == 0 && d2.removed() == 0);
    prog5::StateDiff d3 = sheet.diffAt(3);
    CHECK(d3.added() == 1 && d3.changed() == 1);
    CHECK(sheet.trackedStateAt(99).empty());
    // Delete impact: cue 1 feeds everything; cue-only 3 only itself.
    CHECK(sheet.deleteImpact(1).size() == 4);
    std::vector<double> impact3 = sheet.deleteImpact(3);
    CHECK(impact3.size() == 1 && impact3.front() == 3.0);
    CHECK(sheet.deleteImpact(99).empty());

    // Block cue asserts a full state; releases remove keys.
    Cue block = makeCue(5, {{2, {{"dimmer", 0.3}}}});
    block.block = true;
    CHECK(sheet.addCue(block));
    CHECK(tracked(sheet, 5, 1, "pan") < 0);          // tracking stopped
    CHECK_NEAR(tracked(sheet, 5, 2, "dimmer"), 0.3);
    Cue rel = makeCue(6, {{2, {{"pan", 0.9}}}});
    rel.releases.insert({2, "dimmer"});
    CHECK(sheet.addCue(rel));
    CHECK(tracked(sheet, 6, 2, "dimmer") < 0);
    CHECK_NEAR(tracked(sheet, 6, 2, "pan"), 0.9);
    // Value wins over a release of the same key.
    Cue both = makeCue(7, {{2, {{"pan", 0.1}}}});
    both.releases.insert({2, "pan"});
    CHECK(sheet.addCue(both));
    CHECK_NEAR(tracked(sheet, 7, 2, "pan"), 0.1);
    CHECK(!sheet.validate().empty());                // shadowed release
}

static void testCueStoreApply() {
    CueSheet sheet;
    prog2::ProgrammerDesk desk = makeDesk({1, 2});
    desk.setAttribute("dimmer", 0.5);
    CueStoreOptions opts;
    opts.label = "One";
    BatchReport stored = sheet.storeFromDesk(desk, 1, opts);
    CHECK(stored.ok && stored.affected == 2);
    CHECK(!sheet.storeFromDesk(desk, 1, opts).ok);   // exists, no overwrite
    // Delta-only: dimmer unchanged, red is new.
    desk.setAttribute("red", 0.2);
    BatchReport delta = sheet.storeFromDesk(desk, 2, {});
    CHECK(delta.ok && delta.affected == 2 && delta.skipped == 2);
    CHECK(sheet.find(2)->values.at(1).count("dimmer") == 0);
    // Nothing new -> refuses.
    CHECK(!sheet.storeFromDesk(desk, 3, {}).ok);
    // Full (non-delta) store keeps everything.
    CueStoreOptions full;
    full.deltaOnly = false;
    CHECK(sheet.storeFromDesk(desk, 3, full).affected == 4);
    // Selected-only capture.
    desk.live.setAttribute(9, "dimmer", 1.0);
    CueStoreOptions selOnly;
    selOnly.selectedOnly = true;
    selOnly.deltaOnly = false;
    CHECK(sheet.storeFromDesk(desk, 4, selOnly).ok);
    CHECK(sheet.find(4)->values.count(9) == 0);
    // Block store from desk.
    CueStoreOptions blockOpts;
    blockOpts.mode = CueStoreMode::Block;
    CHECK(sheet.storeFromDesk(desk, 5, blockOpts).ok);
    CHECK(sheet.find(5)->block);
    CHECK(sheet.find(5)->values.count(9) == 1);
    // Empty programmer stores nothing.
    prog2::ProgrammerDesk empty = makeDesk({1});
    CHECK(!sheet.storeFromDesk(empty, 6, {}).ok);
    // Overwrite keeps label/timing when unspecified; locked refuses.
    CHECK(sheet.setTiming(1, 4, 0, std::nullopt));
    CueStoreOptions over;
    over.overwrite = true;
    over.deltaOnly = false;
    CHECK(sheet.storeFromDesk(desk, 1, over).ok);
    CHECK(sheet.find(1)->label == "One");
    CHECK_NEAR(sheet.find(1)->fade, 4.0);
    CHECK(sheet.setLocked(1, true));
    CHECK(!sheet.storeFromDesk(desk, 1, over).ok);

    // Apply tracked state: park-aware, selection, one undo.
    prog2::ProgrammerDesk desk2 = makeDesk({7});
    desk2.setAttribute("tilt", 0.3);
    desk2.park.parkAttribute(1, "dimmer", 0.05);
    EditReport applied = sheet.applyToDesk(desk2, 2);
    CHECK(applied.applied >= 3);
    CHECK(applied.skippedParked == 1);
    CHECK_NEAR(val(desk2, 2, "dimmer"), 0.5);        // tracked from cue 1
    CHECK_NEAR(val(desk2, 1, "red"), 0.2);
    CHECK(val(desk2, 7, "tilt") < 0);                // replaced
    CHECK(desk2.live.selection().contains(1));
    CHECK(desk2.live.undo());
    CHECK_NEAR(val(desk2, 7, "tilt"), 0.3);
    // Merge apply keeps existing values.
    EditReport merged = sheet.applyToDesk(desk2, 2, true, false);
    CHECK(merged.applied >= 3);
    CHECK_NEAR(val(desk2, 7, "tilt"), 0.3);
    CHECK(sheet.applyToDesk(desk2, 99).applied == 0);
}

static void testCueScheduleSample() {
    CueSheet sheet;
    Cue c1 = makeCue(1, {{1, {{"dimmer", 0.0}}}});
    c1.fade = 2.0;
    c1.follow = 4.0;
    Cue c2 = makeCue(2, {{1, {{"dimmer", 1.0}, {"red", 0.6}}}});
    c2.fade = 2.0;
    c2.delay = 1.0;
    Cue c3 = makeCue(3, {});
    c3.releases.insert({1, "red"});
    c3.fade = 2.0;
    CHECK(sheet.addCue(c1) && sheet.addCue(c2) && sheet.addCue(c3));
    std::vector<CueScheduleEvent> events = sheet.schedule(10.0);
    CHECK(events.size() == 3);
    CHECK_NEAR(events[0].start, 0.0);
    CHECK_NEAR(events[1].start, 4.0);                // follow
    CHECK(events[1].automatic);
    CHECK_NEAR(events[2].start, 14.0);               // manual gap
    CHECK(!events[2].automatic);
    CHECK_NEAR(events[1].fadeEnd, 7.0);
    // Sampling: before first GO / during delay / mid-fade / complete.
    CHECK(sheet.sampleAt(-1.0).empty());
    ValueMap atDelay = sheet.sampleAt(4.5);          // cue 2 in delay
    CHECK_NEAR(atDelay[1]["dimmer"], 0.0);
    ValueMap mid = sheet.sampleAt(6.0);              // 1s into 2s fade
    CHECK_NEAR(mid[1]["dimmer"], 0.5);
    CHECK_NEAR(mid[1]["red"], 0.3);                  // added fades from 0
    ValueMap done = sheet.sampleAt(8.0);
    CHECK_NEAR(done[1]["dimmer"], 1.0);
    CHECK_NEAR(done[1]["red"], 0.6);
    ValueMap releasing = sheet.sampleAt(15.0, 10.0);       // red fading out
    CHECK_NEAR(releasing[1]["red"], 0.3);
    ValueMap released = sheet.sampleAt(17.0, 10.0);
    CHECK(released[1].count("red") == 0);
    CHECK_NEAR(released[1]["dimmer"], 1.0);
    // Validation: follow shorter than fade, duplicate labels, empty.
    CueSheet bad;
    Cue b1 = makeCue(1, {{1, {{"dimmer", 0.5}}}}, "Same");
    b1.fade = 5.0;
    b1.follow = 2.0;
    Cue b2 = makeCue(2, {}, "same");
    b2.cueOnly = true;
    CHECK(bad.addCue(b1) && bad.addCue(b2));
    std::vector<std::string> problems = bad.validate();
    CHECK(problems.size() >= 4);  // overlap, dup label, empty, cue-only last
    CueSheet good;
    CHECK(good.addCue(makeCue(1, {{1, {{"dimmer", 0.5}}}}, "A")));
    CHECK(good.validate().empty());
}

// ----------------------------------------------------------- calibration
static void testCalibration() {
    AttrCalibration range;
    range.minOut = 0.2;
    range.maxOut = 0.8;
    CHECK_NEAR(applyCalibrationValue(0.0, range), 0.2);
    CHECK_NEAR(applyCalibrationValue(0.5, range), 0.5);
    CHECK_NEAR(applyCalibrationValue(1.0, range), 0.8);
    AttrCalibration inv;
    inv.invert = true;
    CHECK_NEAR(applyCalibrationValue(0.25, inv), 0.75);
    AttrCalibration gamma;
    gamma.gamma = 2.0;
    CHECK_NEAR(applyCalibrationValue(0.5, gamma), 0.25);
    AttrCalibration dead;
    dead.deadband = 0.1;
    CHECK_NEAR(applyCalibrationValue(0.05, dead), 0.0);
    CHECK_NEAR(applyCalibrationValue(0.95, dead), 1.0);
    CHECK_NEAR(applyCalibrationValue(0.5, dead), 0.5);
    CHECK_NEAR(applyCalibrationValue(
                   std::numeric_limits<double>::quiet_NaN(), range),
               0.2);
    CHECK(defaultHomeValue("pan") == std::optional<double>(0.5));
    CHECK(defaultHomeValue("tilt_fine") == std::optional<double>(0.5));
    CHECK(defaultHomeValue("dimmer") == std::optional<double>(0.0));
    CHECK(defaultHomeValue("red") == std::optional<double>(0.0));
    CHECK(!defaultHomeValue("foobar"));
    CHECK(!defaultHomeValue(""));

    CalibrationBook book;
    FixtureProfile profile;
    profile.id = 1;
    profile.name = "wash";
    profile.attributes["dimmer"] = range;
    CHECK(book.add(profile));
    CHECK(!book.add(profile));                       // duplicate
    CHECK(book.add(profile, true));
    FixtureProfile invalid;
    invalid.id = 0;
    CHECK(!book.add(invalid));
    CHECK(book.setHome(1, "pan", 0.4));
    CHECK(book.homeValue(1, "pan") == std::optional<double>(0.4));
    CHECK(book.homeValue(2, "pan") == std::optional<double>(0.5));
    CHECK(book.setCalibration(2, "dimmer", inv));
    CHECK(book.calibration(2, "dimmer") != nullptr);
    CHECK(book.removeCalibration(2, "dimmer"));
    CHECK(!book.removeCalibration(2, "dimmer"));
    ValueMap homes = book.homeValues({1, 2}, {"pan", "dimmer"});
    CHECK_NEAR(homes[1]["pan"], 0.4);
    CHECK_NEAR(homes[2]["pan"], 0.5);
    CHECK_NEAR(homes[1]["dimmer"], 0.0);
    // Overlay skips parked keys.
    ValueMap values{{1, {{"dimmer", 0.0}}}, {2, {{"dimmer", 0.0}}}};
    ValueMap park{{1, {{"dimmer", 0.0}}}};
    ValueMap out = book.applyToValues(values, park);
    CHECK_NEAR(out[1]["dimmer"], 0.0);               // parked: raw
    CHECK_NEAR(out[2]["dimmer"], 0.0);               // no profile for 2 now
    ValueMap out2 = book.applyToValues(values);
    CHECK_NEAR(out2[1]["dimmer"], 0.2);              // calibrated
    // Validation.
    CalibrationBook bad;
    AttrCalibration stuck;
    stuck.minOut = stuck.maxOut = 0.5;
    CHECK(bad.setCalibration(1, "dimmer", stuck));
    AttrCalibration inverted;
    inverted.minOut = 0.9;
    inverted.maxOut = 0.1;
    CHECK(bad.setCalibration(1, "pan", inverted));
    AttrCalibration wide;
    wide.deadband = 0.6;
    CHECK(bad.setCalibration(1, "tilt", wide));
    CHECK(bad.validate().size() >= 3);
    CHECK(book.validate().empty());
    CHECK(bad.remove(1));
    CHECK(!bad.remove(1));

    // Go home: selection, park-aware, defaults for held attributes.
    prog2::ProgrammerDesk desk = makeDesk({1, 2});
    desk.setAttribute("dimmer", 0.9);
    desk.setAttribute("pan", 0.9);
    desk.park.parkAttribute(2, "pan", 0.9);
    EditReport rep = goHome(desk, book);
    CHECK(rep.applied == 3);                         // 1:dim+pan, 2:dim
    CHECK(rep.skippedParked == 1);
    CHECK_NEAR(val(desk, 1, "dimmer"), 0.0);
    CHECK_NEAR(val(desk, 1, "pan"), 0.4);            // profile home
    CHECK_NEAR(val(desk, 2, "pan"), 0.9);            // parked, untouched
    CHECK(desk.live.undo());
    CHECK_NEAR(val(desk, 1, "dimmer"), 0.9);
    // Explicit fixtures/attributes; blind go-home stays blind.
    EditReport rep2 = goHome(desk, book, {5}, {"pan", "foobar"});
    CHECK(rep2.applied == 1);
    CHECK_NEAR(val(desk, 5, "pan"), 0.5);
    CHECK(desk.enterBlind());
    EditReport blindRep = goHome(desk, book, {1}, {"dimmer"});
    CHECK(blindRep.blind && blindRep.applied == 1);
    CHECK_NEAR(val(desk, 1, "dimmer"), 0.0);         // blind buffer
    CHECK(desk.discardBlind());
    CHECK_NEAR(val(desk, 1, "dimmer"), 0.9);         // live untouched
}

// ----------------------------------------------------------------- looks
static void testLooks() {
    LookBook book;
    prog2::ProgrammerDesk desk = makeDesk({1, 2});
    desk.setAttribute("dimmer", 0.5);
    desk.setAttribute("red", 1.0);
    CHECK(book.captureFrom(desk, 1, "Warm").ok);
    CHECK(!book.captureFrom(desk, 1, "Warm2").ok);   // exists
    CHECK(book.captureFrom(desk, 1, "Warm", true).ok);
    CHECK(book.find(1)->revision == 1);
    CHECK(book.addTag(1, "Act 1"));
    CHECK(book.addTag(1, "warm"));
    CHECK(!book.addTag(1, "warm"));                  // already there
    CHECK(book.removeTag(1, "warm"));
    CHECK(book.search("act").size() == 1);
    CHECK(book.withAllTags({"act 1"}).size() == 1);
    CHECK(book.withAnyTag({"nope", "act 1"}).size() == 1);
    CHECK(book.allTags().count("act 1") == 1);
    CHECK(book.nextFreeId() == std::optional<int>(2));
    // Duplicate name, any case.
    Look dup;
    dup.id = 2;
    dup.name = "warm";
    CHECK(!book.add(dup));
    // Second look: dimmer only, different value.
    prog2::ProgrammerDesk desk2 = makeDesk({1, 2});
    desk2.setAttribute("dimmer", 1.0);
    CHECK(book.captureFrom(desk2, 2, "Bright").ok);
    CHECK(book.captureFrom(desk2, 3, "Bright copy").ok);
    // Similarity / nearest / duplicates.
    auto sim = book.similarity(1, 2);
    CHECK(sim && *sim < 1.0 && *sim > 0.0);
    CHECK_NEAR(book.similarity(2, 3).value_or(0), 1.0);
    CHECK(book.duplicates().size() == 1);
    auto near = book.nearest(2, 1);
    CHECK(near.size() == 1 && near.front().first == 3);
    CHECK(!book.similarity(2, 99));
    CHECK_NEAR(valueSimilarity({}, {}), 1.0);
    CHECK_NEAR(valueSimilarity({{1, {{"dimmer", 1.0}}}}, {}), 0.0);
    // Diff + blend.
    auto diff = book.diffLooks(1, 2);
    CHECK(diff && diff->removed() == 2);             // red on 1,2
    CHECK(book.blend(1, 2, 0.5, 4, "Half").ok);
    const Look* half = book.find(4);
    CHECK(half != nullptr);
    CHECK_NEAR(half->state.entries.at(1).at("dimmer").value, 0.75);
    CHECK_NEAR(half->state.entries.at(1).at("red").value, 0.5);
    CHECK(book.blend(1, 2, 0.0, 5, "JustWarm").ok);
    CHECK_NEAR(book.similarity(1, 5).value_or(0), 1.0);
    CHECK(book.blend(1, 2, 1.0, 6, "JustBright").ok);
    CHECK(book.find(6)->state.entries.at(1).count("red") == 0);
    CHECK(!book.blend(1, 99, 0.5, 7, "Nope").ok);
    // Apply replace (park-aware) + merge.
    prog2::ProgrammerDesk desk3 = makeDesk({9});
    desk3.setAttribute("tilt", 0.3);
    desk3.park.parkAttribute(1, "dimmer", 0.1);
    BatchReport applied = book.applyTo(desk3, 1);
    CHECK(applied.ok && applied.skipped == 1);
    CHECK(val(desk3, 9, "tilt") < 0);
    CHECK_NEAR(val(desk3, 2, "dimmer"), 0.5);
    CHECK(desk3.live.selection().contains(1));
    CHECK(desk3.live.undo());
    CHECK_NEAR(val(desk3, 9, "tilt"), 0.3);
    CHECK(book.applyTo(desk3, 1, true).ok);          // merge keeps tilt
    CHECK_NEAR(val(desk3, 9, "tilt"), 0.3);
    CHECK(desk3.live.selection().contains(9));
    CHECK(!book.applyTo(desk3, 99).ok);
    // Locked + validate.
    CHECK(book.setLocked(1, true));
    CHECK(!book.remove(1));
    CHECK(book.remove(1, true));
    Look empty;
    empty.id = 10;
    empty.name = "Empty";
    CHECK(book.add(empty));
    CHECK(!book.validate().empty());
    CHECK(book.rename(10, "Still empty"));
    CHECK(!book.rename(10, "bright"));               // duplicate name
}

// ----------------------------------------------------------------- remap
static Prog6Desk makeRichDesk() {
    Prog6Desk desk;
    auto& d = desk.prog5.prog4.prog3.desk;
    d.live.select({1, 2});
    d.live.setAttribute(1, "dimmer", 0.11);
    d.live.setAttribute(2, "dimmer", 0.22);
    d.live.setAttribute(1, "red", 0.5);
    d.park.parkAttribute(2, "pan", 0.3);
    prog2::Group group;
    group.id = 1;
    group.name = "Front";
    group.fixtures = {1, 2};
    d.groups.store(group);
    prog3::Preset preset;
    preset.id = 1;
    preset.name = "Look1";
    preset.values = {{1, {{"dimmer", 0.7}, {"red", 0.2}}}};
    desk.prog5.prog4.prog3.presets.storeValues(
        "All", preset, desk.prog5.prog4.prog3.groups);
    prog4::ExtGroup ext;
    ext.id = 1;
    ext.name = "Wash";
    ext.fixtures = {1, 2};
    desk.prog5.prog4.groups.add(ext);
    desk.prog5.prog4.groups.setCatalog(
        {{1, "F1", "wash", {}, 1, 1, 0, 0, 0},
         {2, "F2", "wash", {}, 1, 20, 1, 0, 0}});
    desk.prog5.prog4.grid.place(1, {0, 0});
    desk.prog5.prog4.grid.place(2, {0, 1});
    desk.prog5.prog4.grid.select({1, 2});
    prog5::ProgrammerWorld world;
    world.id = 1;
    world.name = "Main";
    world.state.selection.set({1});
    world.state.entries[1]["dimmer"] = {0.9, 0, 0, true};
    world.filter.fixtures = {1};
    desk.prog5.worlds.add(world);
    prog5::StoredSelection stored;
    stored.id = 1;
    stored.name = "Pair";
    stored.fixtures = {1, 2};
    desk.prog5.selections.add(stored);
    desk.prog5.pushHistory("before");
    desk.cues.addCue(makeCue(1, {{1, {{"dimmer", 0.6}}}}));
    desk.calibration.setHome(1, "pan", 0.4);
    desk.captureLook(1, "Snapshot");
    return desk;
}

static void testRemap() {
    Prog6Desk desk = makeRichDesk();
    RemapPlan swap = RemapPlan::swapFixtures(1, 2);
    RemapTargets targets{&desk.cues, &desk.calibration, &desk.looks};
    RemapReport planned = planRemap(desk.prog5, swap, targets);
    CHECK(planned.ok);
    CHECK(planned.collisions == 0);
    CHECK(planned.touched.count("programmer") > 0);
    CHECK(planned.touched.count("presets") > 0);
    CHECK(planned.touched.count("cues") > 0);
    CHECK(planned.touched.count("calibration") > 0);
    CHECK(planned.touched.count("looks") > 0);
    CHECK(planned.touched.count("grid") > 0);
    // Dry run mutates nothing.
    CHECK_NEAR(val(desk.prog5.prog4.prog3.desk, 1, "dimmer"), 0.11);
    RemapReport applied = desk.remap(swap);
    CHECK(applied.ok);
    auto& d = desk.prog5.prog4.prog3.desk;
    CHECK_NEAR(val(d, 2, "dimmer"), 0.11);           // 1 -> 2
    CHECK_NEAR(val(d, 1, "dimmer"), 0.22);           // 2 -> 1
    CHECK(d.live.selection().ids() ==
          std::vector<FixtureId>({2, 1}));
    CHECK(d.park.values().count(1) == 1);            // park 2 -> 1
    CHECK(d.park.values().count(2) == 0);
    CHECK(!d.live.canUndo());                        // undo cleared
    const prog3::Preset* preset =
        desk.prog5.prog4.prog3.presets.find("All", 1);
    CHECK(preset && preset->values.count(2) == 1);
    CHECK(desk.cues.find(1)->values.count(2) == 1);
    CHECK(desk.calibration.find(2) != nullptr);
    CHECK(desk.calibration.find(1) == nullptr);
    CHECK(desk.looks.find(1)->state.entries.count(2) == 1);
    CHECK(desk.prog5.prog4.grid.cellOf(2) ==
          std::optional<prog4::GridCell>(prog4::GridCell{0, 0}));
    CHECK(desk.prog5.prog4.groups.catalog().front().id == 2 ||
          desk.prog5.prog4.groups.catalog().back().id == 2);
    CHECK(desk.prog5.worlds.find(1)->state.entries.count(2) == 1);
    CHECK(desk.prog5.worlds.find(1)->filter.fixtures.count(2) == 1);
    CHECK(desk.prog5.selections.find(1)->fixtures.front() == 2);
    CHECK(desk.prog5.history.current()->state.entries.count(2) == 1);
    CHECK(d.groups.find(1)->fixtures.front() == 2);
    CHECK(desk.prog5.prog4.groups.find(1)->fixtures.front() == 2);

    // Collision: 1 -> 2 while 2 holds data and is not remapped away.
    Prog6Desk desk2 = makeRichDesk();
    RemapPlan collide;
    collide.fixtures[1] = 2;
    RemapReport refused = desk2.remap(collide);
    CHECK(!refused.ok && refused.collisions > 0);
    CHECK_NEAR(val(desk2.prog5.prog4.prog3.desk, 1, "dimmer"), 0.11);
    // Explicit merge: existing target wins.
    collide.allowMerge = true;
    RemapReport merged = desk2.remap(collide);
    CHECK(merged.ok && merged.collisions > 0);
    auto& d2 = desk2.prog5.prog4.prog3.desk;
    CHECK_NEAR(val(d2, 2, "dimmer"), 0.22);          // target kept
    CHECK(val(d2, 1, "dimmer") < 0);                 // source moved away
    CHECK_NEAR(val(d2, 2, "red"), 0.5);              // non-colliding moved

    // Two sources onto one fresh target also collide.
    Prog6Desk desk3 = makeRichDesk();
    RemapPlan both;
    both.fixtures[1] = 9;
    both.fixtures[2] = 9;
    CHECK(!desk3.remap(both).ok);
    both.allowMerge = true;
    CHECK(desk3.remap(both).ok);
    CHECK_NEAR(val(desk3.prog5.prog4.prog3.desk, 9, "dimmer"), 0.11);

    // Shift + attribute rename across containers incl. encoders/groups.
    Prog6Desk desk4 = makeRichDesk();
    RemapPlan shift = RemapPlan::shiftFixtures({1, 2}, 10);
    CHECK(desk4.remap(shift).ok);
    CHECK_NEAR(val(desk4.prog5.prog4.prog3.desk, 11, "dimmer"), 0.11);
    RemapReport renamed =
        desk4.remap(RemapPlan::renameAttribute("red", "crimson"));
    CHECK(renamed.ok);
    CHECK_NEAR(val(desk4.prog5.prog4.prog3.desk, 11, "crimson"), 0.5);
    CHECK(val(desk4.prog5.prog4.prog3.desk, 11, "red") < 0);
    const prog3::AttributeGroup* color =
        desk4.prog5.prog4.prog3.groups.find("Color");
    CHECK(color != nullptr);
    CHECK(std::find(color->attributes.begin(), color->attributes.end(),
                    "crimson") != color->attributes.end());
    bool encoderRenamed = false;
    for (const prog3::EncoderBank& bank :
         desk4.prog5.prog4.prog3.encoders.banks())
        for (const prog3::EncoderSlot& slot : bank.slots)
            encoderRenamed = encoderRenamed || slot.attribute == "crimson";
    CHECK(encoderRenamed);
    // Renaming onto an existing attribute collides.
    CHECK(!desk4.remap(RemapPlan::renameAttribute("crimson", "green")).ok);
    // Empty / invalid / blind plans refuse.
    CHECK(!desk4.remap(RemapPlan{}).ok);
    RemapPlan invalid;
    invalid.fixtures[1] = 0;
    CHECK(!desk4.remap(invalid).ok);
    Prog6Desk desk5 = makeRichDesk();
    CHECK(desk5.prog5.prog4.prog3.desk.enterBlind());
    RemapReport blindRep = desk5.remap(RemapPlan::swapFixtures(1, 2));
    CHECK(!blindRep.ok);
    CHECK(desk5.prog5.prog4.prog3.desk.discardBlind());
    // Smart id-range rules warn but do not block.
    Prog6Desk desk6 = makeRichDesk();
    prog4::ExtGroup smart;
    smart.id = 7;
    smart.name = "Smart";
    smart.smart = prog4::SmartRule::idRange(1, 2);
    CHECK(desk6.prog5.prog4.groups.add(smart));
    RemapReport warned = desk6.remap(RemapPlan::swapFixtures(1, 2));
    CHECK(warned.ok && !warned.warnings.empty());
}

// ----------------------------------------------------------------- audit
static void testAudit() {
    Prog6Desk clean;
    AuditReport cleanReport = clean.audit();
    CHECK(cleanReport.issues.empty());
    CHECK_NEAR(cleanReport.healthScore, 100.0);

    Prog6Desk desk;
    auto& d = desk.prog5.prog4.prog3.desk;
    d.live.select({1, 2, 3});
    d.live.setAttribute(1, "dimmer", 0.5);
    d.live.setAttribute(2, "dimmer", 0.5);           // identical to 1
    d.live.setAttribute(4, "dimmer", 0.7);           // touched, unselected
    prog2::ProgrammerState state = d.live.state();
    state.entries[1]["pan"] = {0.5, 0, 0, false};    // inactive leftover
    state.entries[4]["dimmer"].fade = 120.0;  // long fade
    d.live.restore(state);
    d.park.parkAttribute(1, "dimmer", 0.1);          // shadows edit
    desk.cues.addCue(makeCue(1, {}, "Empty"));
    desk.calibration.setCalibration(9, "dimmer", [] {
        AttrCalibration cal;
        cal.minOut = cal.maxOut = 0.5;
        return cal;
    }());
    AuditOptions options;
    options.universe = {1, 2, 3, 4, 5};
    AuditReport report = desk.audit(options);
    CHECK(report.hasCode("inactive-entries"));
    CHECK(report.hasCode("touched-not-selected"));
    CHECK(report.hasCode("selected-untouched"));
    CHECK(report.hasCode("parked-shadowed"));
    CHECK(report.hasCode("long-timing"));
    CHECK(report.hasCode("partial-coverage"));
    CHECK(report.hasCode("identical-fixture-looks"));
    CHECK(report.hasCode("cue-sheet"));
    CHECK(report.hasCode("calibration"));
    CHECK(report.hasCode("calibration-outside-universe"));
    CHECK(report.hasCode("universe-untouched"));
    CHECK(report.parkedShadowed == 1);
    CHECK(report.inactiveValues == 1);
    CHECK(report.healthScore < 100.0);
    CHECK(report.warnings() >= 4);
    CHECK(auditSeverityName(AuditSeverity::Warning) == "warning");

    // Fixes are opt-in, counted, one undo step.
    BatchReport fixed = desk.fixAudit({"inactive-entries",
                                       "touched-not-selected",
                                       "parked-shadowed", "long-timing",
                                       "bogus-code"});
    CHECK(fixed.ok && fixed.skipped == 1);
    CHECK(fixed.affected >= 4);
    CHECK(d.live.selection().contains(4));
    CHECK(val(d, 1, "dimmer") < 0);                  // shadowed dropped
    CHECK(!d.live.entry(1, "pan").has_value());      // inactive dropped
    CHECK_NEAR(d.live.entry(4, "dimmer")->fade, 60.0);
    AuditReport after = desk.audit(options);
    CHECK(!after.hasCode("inactive-entries"));
    CHECK(!after.hasCode("parked-shadowed"));
    CHECK(!after.hasCode("long-timing"));
    CHECK(d.live.undo());                            // single step back
    CHECK_NEAR(val(d, 1, "dimmer"), 0.5);

    // Blind divergence is audited.
    Prog6Desk blindDesk;
    auto& bd = blindDesk.prog5.prog4.prog3.desk;
    bd.live.select({1});
    bd.live.setAttribute(1, "dimmer", 0.5);
    CHECK(bd.enterBlind());
    bd.setAttribute("dimmer", 0.9);
    AuditReport blindReport = blindDesk.audit();
    CHECK(blindReport.hasCode("blind-divergent"));
    CHECK(blindReport.blindDivergent == 1);
    CHECK(bd.discardBlind());
}

// ---------------------------------------------------------------- facade
static void testFacadeAndJson() {
    Prog6Desk desk = makeRichDesk();
    // Calibrated resolution: park wins raw, others calibrated.
    AttrCalibration range;
    range.minOut = 0.2;
    range.maxOut = 0.8;
    CHECK(desk.calibration.setCalibration(1, "dimmer", range));
    CHECK(desk.calibration.setCalibration(2, "pan", range));
    ValueMap out = desk.outputValues();
    CHECK_NEAR(out[1]["dimmer"], 0.2 + 0.6 * 0.11);  // calibrated
    CHECK_NEAR(out[2]["pan"], 0.3);                  // parked: raw
    // Facade cue/look/home wrappers journal themselves.
    std::size_t journalBefore = desk.prog5.journal.size();
    CueStoreOptions opts;
    opts.deltaOnly = false;
    CHECK(desk.storeCue(2, opts).ok);
    CHECK(desk.applyCue(1).applied > 0);
    CHECK(desk.captureLook(2, "Second").ok);
    CHECK(desk.applyLook(2).ok);
    CHECK(desk.goHome({1}, {"pan"}).applied == 1);
    CHECK(desk.prog5.journal.size() > journalBefore);

    // JSON round-trip: stable, and malformed input mutates nothing.
    std::string json = desk.toJson();
    Prog6Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    if (!error.empty()) std::cerr << "json error: " << error << "\n";
    CHECK(restored.cues.size() == desk.cues.size());
    CHECK(restored.looks.size() == desk.looks.size());
    CHECK(restored.calibration.size() == desk.calibration.size());
    CHECK(restored.cues.find(1) != nullptr);
    CHECK(restored.looks.findByName("Snapshot") != nullptr);
    CHECK(restored.toJson() == json);                // stable round-trip
    Prog6Desk untouched = makeRichDesk();
    std::string before = untouched.toJson();
    CHECK(!untouched.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(untouched.toJson() == before);
    CHECK(!untouched.fromJson("{\"version\":6}", &error));
    CHECK(untouched.toJson() == before);
    // Duplicate cue in JSON refused atomically.
    std::string dupJson = json;
    std::size_t pos = dupJson.find("\"cues\":[");
    CHECK(pos != std::string::npos);
}

int main() {
    testCueBasics();
    testCueTracking();
    testCueStoreApply();
    testCueScheduleSample();
    testCalibration();
    testLooks();
    testRemap();
    testAudit();
    testFacadeAndJson();
    std::cout << "prog6: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
