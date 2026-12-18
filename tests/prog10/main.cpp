// LUMEN prog10 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp tests/prog10/main.cpp
//        -o /tmp/prog10_tests && /tmp/prog10_tests
#include "lumen/prog10/prog10.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::prog10;
namespace prog2 = lumen::prog2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) <= 1e-9)

static double mapVal(const ValueMap& values, FixtureId id,
                     const std::string& attr) {
    auto fi = values.find(id);
    if (fi == values.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second;
}
static prog2::ProgrammerDesk& deskOf(Prog10Desk& desk) {
    return desk.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
static ChannelFunction fn(const char* attr, const char* label, double lo,
                          double hi) {
    ChannelFunction f;
    f.attribute = attr;
    f.label = label;
    f.lo = lo;
    f.hi = hi;
    return f;
}

// ------------------------------------------------------- channel functions
static void testFunctions() {
    FunctionBook book;
    CHECK(book.add(fn("Shutter", "closed", 0.0, 0.05)));
    CHECK(book.add(fn("shutter", "open", 0.05, 0.55)));
    CHECK(book.add(fn("shutter", "strobe", 0.55, 1.0)));
    CHECK(!book.add(fn("shutter", "overlap", 0.5, 0.6)));   // overlaps open
    CHECK(!book.add(fn("shutter", "OPEN", 0.6, 0.7)));      // label clash
    CHECK(!book.add(fn("", "x", 0.0, 0.5)));
    CHECK(!book.add(fn("shutter", "bad", 0.8, 0.2)));       // lo > hi
    CHECK(book.add(fn("shutter", "strobe fast", 0.8, 1.0), true));  // replace
    CHECK(book.functions("shutter").size() == 3);
    CHECK(book.labelFor("shutter", 0.0).value_or("") == "closed");
    CHECK(book.labelFor("shutter", 0.05).value_or("") == "open");  // edge up
    CHECK(book.labelFor("shutter", 1.0).value_or("") == "strobe fast");
    CHECK(!book.labelFor("pan", 0.5));
    // Gap between open (ends .55) and strobe fast (starts .8).
    auto gaps = book.gaps("shutter");
    CHECK(gaps.size() == 1);
    CHECK_NEAR(gaps[0].first, 0.55);
    CHECK_NEAR(gaps[0].second, 0.8);
    CHECK_NEAR(book.coverage("shutter"), 0.75);
    CHECK(book.labelFor("shutter", 0.7) == std::nullopt);
    // Snap: nearest range, centre target; modes.
    CHECK_NEAR(book.snap("shutter", 0.7).value_or(-1), 0.9);
    CHECK_NEAR(book.snap("shutter", 0.6).value_or(-1), 0.3);  // nearer open
    CHECK_NEAR(book.snap("shutter", 0.3, SnapMode::LowEdge).value_or(-1),
               0.05);
    CHECK(book.snap("shutter", 0.3, SnapMode::HighEdge).value_or(0) < 0.55);
    CHECK_NEAR(book.snap("shutter", 0.3, SnapMode::KeepIfInside)
                   .value_or(-1),
               0.3);
    CHECK_NEAR(book.snap("shutter", 0.7, SnapMode::KeepIfInside)
                   .value_or(-1),
               0.9);
    CHECK(!book.snap("pan", 0.5));
    // Custom snap value.
    ChannelFunction gobo = fn("gobo", "gobo 1", 0.125, 0.25);
    gobo.snapValue = 0.2;
    CHECK(book.add(gobo));
    CHECK_NEAR(book.snap("gobo", 0.18).value_or(-1), 0.2);
    // Stepping.
    CHECK_NEAR(book.step("shutter", 0.3, +1).value_or(-1), 0.9);
    CHECK_NEAR(book.step("shutter", 0.9, +1).value_or(-1), 0.025);  // wrap
    CHECK(!book.step("shutter", 0.9, +1, false));
    CHECK_NEAR(book.step("shutter", 0.3, -1).value_or(-1), 0.025);
    CHECK_NEAR(book.step("shutter", 0.025, -1).value_or(-1), 0.9);  // wrap
    CHECK_NEAR(book.step("shutter", 0.7, +1).value_or(-1), 0.9);  // in gap
    CHECK_NEAR(book.step("shutter", 0.7, -1).value_or(-1), 0.3);
    CHECK(!book.step("shutter", 0.3, 0));
    CHECK(book.search("STROBE").size() == 1);
    CHECK(book.validate().empty());
    CHECK(book.remove("shutter", "Strobe Fast"));
    CHECK(!book.remove("shutter", "strobe fast"));
    // Defaults install once, then clash-refuse.
    FunctionBook defaults;
    CHECK(defaults.installDefaults() > 10);
    CHECK(defaults.installDefaults() == 0);
    CHECK_NEAR(defaults.coverage("shutter"), 1.0);
    CHECK(defaults.labelFor("gobo", 0.99).value_or("") == "gobo 7");
    CHECK(defaults.validate().empty());
    // Pure snap/describe over a value map.
    auto report = snapValues({{1, {{"shutter", 0.7}, {"pan", 0.5}}},
                              {2, {{"shutter", 0.3}}}},
                             defaults);
    CHECK(report.snapped == 1);    // 0.7 -> 0.65
    CHECK(report.unchanged == 1);  // 0.3 is already the open centre
    CHECK(report.noFunction == 1);
    CHECK_NEAR(mapVal(report.values, 1, "pan"), 0.5);  // untouched
    auto described = describeValues(
        {{1, {{"shutter", 0.02}, {"pan", 0.5}}}}, defaults);
    CHECK(described.size() == 1);
    CHECK((described[{1, "shutter"}] == "closed"));
    // Mode name round-trip.
    CHECK(snapModeFromName("keep-if-inside") == SnapMode::KeepIfInside);
    CHECK(!snapModeFromName("bogus"));
}

// ------------------------------------------------------------ merge modes
static void testMergeModes() {
    MergeModes modes;
    CHECK(modes.modeFor("dimmer") == MergeMode::Htp);   // convention
    CHECK(modes.modeFor("intensity") == MergeMode::Htp);
    CHECK(modes.modeFor("pan") == MergeMode::Ltp);
    CHECK(modes.modeFor("red") == MergeMode::Ltp);
    modes.setFeature(FeatureGroup::Color, MergeMode::Htp);
    CHECK(modes.modeFor("red") == MergeMode::Htp);
    CHECK(modes.setAttribute("red", MergeMode::Lowest));  // attr wins
    CHECK(modes.modeFor("red") == MergeMode::Lowest);
    CHECK(modes.clearAttribute("red"));
    CHECK(modes.modeFor("red") == MergeMode::Htp);
    modes.setDefault(MergeMode::Htp);
    CHECK(modes.modeFor("pan") == MergeMode::Htp);  // desk default
    modes.setDefault(std::nullopt);
    CHECK(modes.modeFor("pan") == MergeMode::Ltp);
    CHECK(!modes.setAttribute("", MergeMode::Htp));
    CHECK(modes.validate().empty());
    CHECK(mergeModeFromName("htp") == MergeMode::Htp);
    CHECK(!mergeModeFromName("max"));

    MergeModes plain;
    ValueMap merged = mergeValues(
        {{1, {{"dimmer", 0.4}, {"pan", 0.2}}}},
        {{1, {{"dimmer", 0.9}, {"pan", 0.8}, {"tilt", 0.5}}},
         {2, {{"dimmer", 0.3}}}},
        plain);
    CHECK_NEAR(mapVal(merged, 1, "dimmer"), 0.9);  // HTP: base higher
    CHECK_NEAR(mapVal(merged, 1, "pan"), 0.2);     // LTP: programmer wins
    CHECK_NEAR(mapVal(merged, 1, "tilt"), 0.5);    // base only passes
    CHECK_NEAR(mapVal(merged, 2, "dimmer"), 0.3);
    // Parked key reads as parked, whatever the mode.
    ValueMap parked = mergeValues({{1, {{"dimmer", 0.4}}}},
                                  {{1, {{"dimmer", 0.9}}}}, plain,
                                  {{1, {{"dimmer", 0.1}}}});
    CHECK_NEAR(mapVal(parked, 1, "dimmer"), 0.1);
    // Lowest.
    MergeModes lowest;
    lowest.setAttribute("dimmer", MergeMode::Lowest);
    CHECK_NEAR(mapVal(mergeValues({{1, {{"dimmer", 0.4}}}},
                                  {{1, {{"dimmer", 0.9}}}}, lowest),
                      1, "dimmer"),
               0.4);
    // Resolved overlay with provenance; parked protected.
    ResolvedMap resolved;
    resolved[1]["dimmer"] = {0.4, prog2::ValueLayer::Programmer, ""};
    resolved[1]["pan"] = {0.2, prog2::ValueLayer::Programmer, ""};
    std::size_t changed = applyMergeToResolved(
        resolved, {{1, {{"dimmer", 0.9}, {"pan", 0.8}}}}, plain);
    CHECK(changed == 1);
    CHECK_NEAR(resolved[1]["dimmer"].value, 0.9);
    CHECK(resolved[1]["dimmer"].layerName == "base+htp");
    CHECK_NEAR(resolved[1]["pan"].value, 0.2);  // LTP untouched
    ResolvedMap resolved2;
    resolved2[1]["dimmer"] = {0.1, prog2::ValueLayer::Park, ""};
    CHECK(applyMergeToResolved(resolved2, {{1, {{"dimmer", 0.9}}}}, plain,
                               {{1, {{"dimmer", 0.1}}}}) == 0);
    CHECK_NEAR(resolved2[1]["dimmer"].value, 0.1);
}

// ---------------------------------------------------------- recent values
static void testRecents() {
    RecentValues recents(3);
    CHECK(recents.record("Dimmer", 0.5));
    CHECK(recents.record("dimmer", 0.8));
    CHECK(recents.record("dimmer", 0.5005));  // epsilon-merges with 0.5
    auto list = recents.list("dimmer");
    CHECK(list.size() == 2);
    CHECK_NEAR(list[0].value, 0.5005);  // MRU front
    CHECK(list[0].count == 2);
    CHECK_NEAR(recents.lastValue("dimmer").value_or(-1), 0.5005);
    CHECK(!recents.record("", 0.5));
    CHECK(!recents.record("dimmer",
                          std::numeric_limits<double>::quiet_NaN()));
    // Capacity trims oldest non-favourites; favourites survive.
    CHECK(recents.setFavourite("dimmer", 0.8, true, "house"));
    recents.record("dimmer", 0.1);
    recents.record("dimmer", 0.2);
    recents.record("dimmer", 0.3);
    list = recents.list("dimmer");
    bool hasFavourite = false, hasOld = false;
    for (const RecentEntry& e : list) {
        if (e.favourite) hasFavourite = true;
        if (std::abs(e.value - 0.5005) < 1e-9) hasOld = true;
    }
    CHECK(hasFavourite);
    CHECK(!hasOld);  // trimmed
    CHECK(recents.favourites("dimmer").size() == 1);
    CHECK(recents.favourites()[0].label == "house");
    // Most used ranking.
    recents.record("pan", 0.1);
    recents.record("pan", 0.2);
    recents.record("pan", 0.2);
    recents.record("pan", 0.2);
    auto used = recents.mostUsed("pan", 1);
    CHECK(used.size() == 1 && used[0].count == 3);
    CHECK(recents.totalRecords() >= 8);
    CHECK(recents.search("HOUSE").size() == 1);
    CHECK(recents.remove("pan", 0.1));
    CHECK(!recents.remove("pan", 0.1));
    recents.clear("pan");
    CHECK(recents.list("pan").empty());
    recents.clear("", true);  // keep favourites
    CHECK(recents.size() == 1);
    CHECK(recents.validate().empty());
    // Pinning a never-used value creates a count-0 favourite.
    CHECK(recents.setFavourite("tilt", 0.25, true, "home"));
    CHECK(recents.favourites("tilt")[0].count == 0);
    CHECK(!recents.setFavourite("tilt", 0.9, false));  // nothing to unpin
}

// --------------------------------------------------------- timing palettes
static void testTimings() {
    TimingPalette slow;
    slow.id = 1;
    slow.name = "Slow ballad";
    slow.perFeature[FeatureGroup::Dimmer] = {4.0, 0.0};
    slow.perFeature[FeatureGroup::Position] = {6.0, 1.0};
    slow.perAttribute["strobe"] = {0.0, 0.0};
    slow.fallback = Timing{2.0, 0.5};
    CHECK_NEAR(slow.timingFor("dimmer")->fade, 4.0);
    CHECK_NEAR(slow.timingFor("pan")->fade, 6.0);
    CHECK_NEAR(slow.timingFor("strobe")->fade, 0.0);   // attr override
    CHECK_NEAR(slow.timingFor("red")->fade, 2.0);      // fallback
    TimingPalette bare;
    bare.id = 2;
    bare.name = "Bare";
    CHECK(!bare.timingFor("dimmer"));
    CHECK(!bare.validate().empty());  // defines nothing

    TimingBook book;
    CHECK(book.add(slow));
    CHECK(!book.add(slow));  // duplicate id
    TimingPalette dupe = slow;
    dupe.id = 9;
    CHECK(!book.add(dupe));  // duplicate name
    CHECK(book.findByName("slow BALLAD") != nullptr);
    CHECK(book.duplicate(1, 2, "Slow copy"));
    CHECK(book.setLocked(2, true));
    CHECK(!book.remove(2));
    CHECK(book.remove(2, true));
    CHECK(book.nextFreeId().value_or(0) == 2);
    CHECK(book.validate().empty());

    // Blend + scale.
    TimingPalette fast;
    fast.id = 3;
    fast.name = "Fast";
    fast.perFeature[FeatureGroup::Dimmer] = {0.0, 0.0};
    fast.fallback = Timing{0.0, 0.0};
    TimingPalette mid = blendPalettes(slow, fast, 0.5);
    CHECK_NEAR(mid.timingFor("dimmer")->fade, 2.0);
    CHECK_NEAR(mid.timingFor("pan")->fade, 3.0);  // vs fast fallback
    TimingPalette doubled = scalePalette(slow, 2.0);
    CHECK_NEAR(doubled.timingFor("dimmer")->fade, 8.0);
    CHECK_NEAR(scalePalette(slow, -1.0).timingFor("dimmer")->fade, 0.0);

    // Capture means from entries; apply rewrites timing only.
    EntryMap entries;
    entries[1]["dimmer"] = {0.8, 2.0, 0.0, true};
    entries[2]["dimmer"] = {0.6, 4.0, 1.0, true};
    entries[1]["pan"] = {0.5, 10.0, 0.0, true};
    entries[1]["red"] = {1.0, 99.0, 0.0, false};  // inactive: skipped
    TimingPalette captured = capturePalette(entries, 5, "Captured");
    CHECK_NEAR(captured.timingFor("dimmer")->fade, 3.0);
    CHECK_NEAR(captured.timingFor("dimmer")->delay, 0.5);
    CHECK_NEAR(captured.timingFor("pan")->fade, 10.0);
    EntryMap target;
    target[1]["dimmer"] = {0.8, 0.0, 0.0, true};
    target[1]["red"] = {1.0, 0.0, 0.0, true};
    TimingReport report = applyTiming(target, slow);
    CHECK(report.applied == 2);
    CHECK_NEAR(target[1]["dimmer"].fade, 4.0);
    CHECK_NEAR(target[1]["dimmer"].value, 0.8);  // value untouched
    CHECK_NEAR(target[1]["red"].fade, 2.0);
    report = applyTiming(target, bare);
    CHECK(report.applied == 0 && report.skippedNoTiming == 2);
}

// ------------------------------------------------------ operator profiles
static void testOperators() {
    OperatorBook book;
    CHECK(book.allows(1, "dimmer", 1.0));  // no active profile
    CHECK(book.add(makeProfile(1, "Admin", OperatorRole::Admin)));
    CHECK(book.add(makeProfile(2, "Guest", OperatorRole::Viewer)));
    OperatorProfile colourOnly = makeProfile(3, "Colour op",
                                             OperatorRole::Custom);
    colourOnly.features = {FeatureGroup::Color};
    colourOnly.fixtures = {1, 2, 3};
    colourOnly.maxValue = 0.8;
    CHECK(book.add(colourOnly));
    CHECK(!book.add(makeProfile(3, "Other", OperatorRole::Operator)));
    CHECK(book.setActive(3));
    CHECK(book.allows(1, "red", 0.5));
    CHECK(!book.allows(1, "pan", 0.5));       // feature not allowed
    CHECK(!book.allows(9, "red", 0.5));       // fixture out of scope
    CHECK(!book.allows(1, "red", 0.9));       // above ceiling
    CHECK(book.allows(1, "red"));             // timing edit: no ceiling
    CHECK(book.denialReason(1, "pan", 0.5).has_value());
    CHECK(book.countDenied({{1, {{"red", 0.5}, {"pan", 0.5}}}}) == 1);
    CHECK(!book.remove(3));                   // active guard
    CHECK(book.setActive(2));                 // viewer
    CHECK(!book.allows(1, "red", 0.1));
    CHECK(book.denialReason(1, "red", 0.1)
              .value_or("")
              .find("read-only") != std::string::npos);
    CHECK(book.setActive(1));                 // admin bypasses narrowing
    CHECK(book.allows(99, "pan", 1.0));
    CHECK(book.setActive(0));
    CHECK(book.active() == nullptr);
    CHECK(!book.setActive(77));
    CHECK(book.validate().empty());
    CHECK(operatorRoleFromName("viewer") == OperatorRole::Viewer);
    // Viewer that may edit is a validation problem.
    OperatorProfile bad = makeProfile(8, "Bad", OperatorRole::Viewer);
    bad.canEdit = true;
    CHECK(!bad.validate().empty());
}

// ------------------------------------------------------------------ facade
static void testFacadeEdits() {
    Prog10Desk desk;
    deskOf(desk).live.select({1, 2, 3});
    EditReport10 report = desk.setAttribute("dimmer", 0.75, 2.0);
    CHECK(report.applied == 3);
    CHECK_NEAR(mapVal(deskOf(desk).live.activeValues(), 2, "dimmer"),
               0.75);
    CHECK_NEAR(desk.recents.lastValue("dimmer").value_or(-1), 0.75);
    // Park + lock + profile refusals counted separately.
    deskOf(desk).park.parkAttribute(1, "dimmer", 0.1);
    desk.prog9.locks.lock(2, "dimmer", "anto");
    OperatorProfile narrow = makeProfile(1, "Narrow", OperatorRole::Custom);
    narrow.fixtures = {1, 2};  // fixture 3 out of scope
    CHECK(desk.operators.add(narrow));
    CHECK(desk.setActiveOperator(1));
    report = desk.setAttribute("dimmer", 0.5);
    CHECK(report.applied == 0);
    CHECK(report.skippedParked == 1);
    CHECK(report.skippedLocked == 1);
    CHECK(report.skippedDenied == 1);
    CHECK(desk.denialReason(3, "dimmer", 0.5).has_value());
    CHECK(desk.setActiveOperator(0));
    // One undo step for the whole edit.
    deskOf(desk).live.select({3});
    desk.setAttribute("pan", 0.25);
    CHECK(deskOf(desk).live.undo());
    CHECK(!deskOf(desk).live.value(3, "pan").has_value());
    // applyValues merge + replace (parked/locked survive replace).
    deskOf(desk).live.select({1, 2, 3});
    report = desk.applyValues({{3, {{"red", 1.0}}}});
    CHECK(report.applied == 1);
    report = desk.applyValues({{3, {{"blue", 0.5}}}}, false);
    CHECK(report.applied == 1);
    CHECK(report.removed >= 1);  // red (and pan-less entries) dropped
    CHECK_NEAR(mapVal(deskOf(desk).live.activeValues(), 1, "dimmer"),
               0.75);  // parked entry kept
    // Recent recall + favourite.
    CHECK(desk.favouriteLast("dimmer", "house"));
    deskOf(desk).live.select({3});
    report = desk.recallFavourite("dimmer");
    CHECK(report.applied == 1);
    CHECK_NEAR(mapVal(deskOf(desk).live.activeValues(), 3, "dimmer"),
               0.75);
    report = desk.recallRecent("dimmer", 99);
    CHECK(report.applied == 0 && report.skippedOther == 1);
}

static void testFacadeFunctionsTimings() {
    Prog10Desk desk;
    desk.functions.installDefaults();
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("shutter", 0.7);  // inside strobe slow
    auto described = desk.describeSelection("shutter");
    CHECK(described[1] == "strobe slow");
    EditReport10 report = desk.snapSelection("shutter");
    CHECK(report.applied == 2);
    CHECK_NEAR(mapVal(deskOf(desk).live.activeValues(), 1, "shutter"),
               0.65);  // centre of 0.55..0.75
    report = desk.stepSelection("shutter", +1);
    CHECK(report.applied == 2);
    CHECK_NEAR(mapVal(deskOf(desk).live.activeValues(), 1, "shutter"),
               0.85);  // strobe fast centre
    report = desk.stepSelection("pan", +1);  // no functions for pan
    CHECK(report.applied == 0 && report.skippedOther == 2);
    // Timing palette capture + apply, profile-guarded.
    desk.setAttribute("dimmer", 0.8, 3.0, 0.5);
    CHECK(desk.captureTimingPalette(1, "Captured"));
    desk.setAttribute("dimmer", 0.8, 0.0, 0.0);
    report = desk.applyTimingPalette(1);
    CHECK(report.applied >= 2);
    auto entry = deskOf(desk).live.entry(1, "dimmer");
    // Dimmer-feature mean of dimmer (3s) and shutter (0s) entries.
    CHECK(entry && std::abs(entry->fade - 1.5) <= 1e-9);
    CHECK(entry && std::abs(entry->value - 0.8) <= 1e-9);
    report = desk.applyTimingPalette(99);
    CHECK(report.applied == 0 && report.skippedOther == 1);
    CHECK(desk.validateAll().empty());
}

static void testFacadeResolve() {
    Prog10Desk desk;
    deskOf(desk).live.select({1});
    desk.setAttribute("dimmer", 0.4);
    desk.setAttribute("pan", 0.2);
    ValueMap base{{1, {{"dimmer", 0.9}, {"pan", 0.8}}}};
    ValueMap out = desk.outputValues(base);
    CHECK_NEAR(mapVal(out, 1, "dimmer"), 0.9);  // HTP default
    CHECK_NEAR(mapVal(out, 1, "pan"), 0.2);     // LTP default
    ResolvedMap resolved = desk.resolve(base);
    CHECK(resolved[1]["dimmer"].layerName == "base+htp");
    // Forcing dimmer LTP restores programmer-wins.
    desk.mergeModes.setAttribute("dimmer", MergeMode::Ltp);
    CHECK_NEAR(mapVal(desk.outputValues(base), 1, "dimmer"), 0.4);
    desk.mergeModes.clearAttribute("dimmer");
    // Park beats HTP merge.
    deskOf(desk).park.parkAttribute(1, "dimmer", 0.1);
    CHECK_NEAR(mapVal(desk.outputValues(base), 1, "dimmer"), 0.1);
    deskOf(desk).park.unparkAttribute(1, "dimmer");
    // Safety interlock still runs after the merge (cap wins over HTP).
    lumen::prog7::InterlockRule cap;
    cap.id = 1;
    cap.name = "dimmer cap";
    cap.attribute = "dimmer";
    cap.limit = 0.6;
    CHECK(desk.prog9.prog8.prog7.interlocks.add(cap));
    ValueMap capped = desk.outputValues(base);
    CHECK_NEAR(mapVal(capped, 1, "dimmer"), 0.6);  // not the HTP 0.9
    CHECK(desk.prog9.prog8.prog7.interlocks.remove(1));
    CHECK_NEAR(mapVal(desk.outputValues(base), 1, "dimmer"), 0.9);
    ResolvedMap rate = desk.resolveRate(base, 1.0);
    CHECK_NEAR(rate[1]["dimmer"].value, 0.9);
    desk.resetRateMemory();
}

static void testFacadeJson() {
    Prog10Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.8);
    desk.functions.installDefaults();
    desk.mergeModes.setAttribute("pan", MergeMode::Htp);
    desk.mergeModes.setFeature(FeatureGroup::Color, MergeMode::Lowest);
    desk.mergeModes.setDefault(MergeMode::Ltp);
    desk.favouriteLast("dimmer", "house \"quoted\"");
    TimingPalette palette;
    palette.id = 1;
    palette.name = "Ballad";
    palette.perFeature[FeatureGroup::Dimmer] = {4.0, 0.5};
    palette.perAttribute["strobe"] = {0.0, 0.0};
    palette.fallback = Timing{2.0, 0.0};
    CHECK(desk.timings.add(palette));
    OperatorProfile profile = makeProfile(1, "Colour op",
                                          OperatorRole::Custom);
    profile.features = {FeatureGroup::Color};
    profile.fixtures = {1, 2};
    profile.maxValue = 0.8;
    CHECK(desk.operators.add(profile));
    CHECK(desk.setActiveOperator(1));

    std::string json = desk.toJson();
    Prog10Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(restored.functions.labelFor("shutter", 0.02).value_or("") ==
          "closed");
    CHECK(restored.mergeModes.modeFor("pan") == MergeMode::Htp);
    CHECK(restored.mergeModes.modeFor("red") == MergeMode::Lowest);
    CHECK(restored.recents.favourites("dimmer").size() == 1);
    CHECK(restored.recents.favourites("dimmer")[0].label ==
          "house \"quoted\"");
    CHECK(restored.timings.find(1) != nullptr);
    CHECK_NEAR(restored.timings.find(1)->timingFor("dimmer")->fade, 4.0);
    CHECK(restored.operators.activeId() == 1);
    CHECK(!restored.operators.allows(1, "pan", 0.5));
    CHECK_NEAR(mapVal(restored.outputValues(), 1, "dimmer"), 0.8);
    CHECK(restored.toJson() == json);  // stable round-trip

    // Malformed input mutates nothing.
    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":10}", &error));  // no prog9
    CHECK(!restored.fromJson(
        "{\"version\":10,\"prog9\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testFunctions();
    testMergeModes();
    testRecents();
    testTimings();
    testOperators();
    testFacadeEdits();
    testFacadeFunctionsTimings();
    testFacadeResolve();
    testFacadeJson();
    std::cout << "prog10: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
