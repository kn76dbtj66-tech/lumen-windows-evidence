// LUMEN prog5 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        tests/prog5/main.cpp -o /tmp/prog5_tests && /tmp/prog5_tests
#include "lumen/prog5/prog5.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

using namespace lumen::prog5;
namespace prog2 = lumen::prog2;
namespace prog3 = lumen::prog3;
namespace prog4 = lumen::prog4;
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
static Preset makePreset(int id, std::string name, ValueMap values,
                         PresetScope scope = PresetScope::Selective) {
    Preset p;
    p.id = id;
    p.name = std::move(name);
    p.values = std::move(values);
    p.scope = scope;
    return p;
}

// ------------------------------------------------------------ state diff
static void testDiff() {
    ValueMap a{{1, {{"dimmer", 0.5}, {"pan", 0.2}}}, {2, {{"dimmer", 1.0}}}};
    ValueMap b{{1, {{"dimmer", 0.5}, {"pan", 0.9}, {"tilt", 0.1}}}};
    StateDiff d = diffValueMaps(a, b);
    CHECK(d.added() == 1 && d.removed() == 1 && d.changed() == 1);
    CHECK(!d.identical());
    CHECK(diffValueMaps(a, a).identical());
    CHECK(diffValueMaps(a, b, 1.0).changed() == 0);  // epsilon swallows pan

    prog2::ProgrammerState sa, sb;
    sa.selection.set({1, 2});
    sb.selection.set({2, 3});
    sa.entries[1]["dimmer"] = {0.5, 0, 0, true};
    sb.entries[1]["dimmer"] = {0.5, 0, 0, false};  // inactive = absent
    StateDiff sd = diffStates(sa, sb);
    CHECK(sd.removed() == 1);
    CHECK(sd.selectionAdded == std::vector<FixtureId>({3}));
    CHECK(sd.selectionRemoved == std::vector<FixtureId>({1}));
}

// ----------------------------------------------------------------- worlds
static void testWorlds() {
    WorldBook book;
    ProgrammerWorld w1;
    w1.id = 1; w1.name = "Front"; w1.owner = "Antonio"; w1.priority = 1;
    CHECK(book.add(w1));
    CHECK(!book.add(w1));                       // duplicate id
    ProgrammerWorld dup = w1; dup.id = 2; dup.name = "front";
    CHECK(!book.add(dup));                      // duplicate name, any case
    ProgrammerWorld w2;
    w2.id = 2; w2.name = "Back"; w2.priority = 5;
    w2.filter.fixtures = {3, 4};
    w2.filter.attributes = {"Dimmer", "pan"};
    CHECK(book.add(w2));
    CHECK(book.list().front().id == 2);         // priority order
    CHECK(book.search("anto").size() == 1);
    CHECK(book.nextFreeId() == std::optional<int>(3));
    CHECK(book.findByName("BACK") && book.findByName("BACK")->id == 2);

    // Capture respects the filter.
    prog2::ProgrammerDesk desk = makeDesk({3, 4, 5});
    desk.setAttribute("dimmer", 0.8);
    desk.setAttribute("red", 1.0);              // filtered out for Back
    BatchReport captured = book.captureFrom(desk, 2);
    CHECK(captured.ok && captured.affected == 2 && captured.skipped == 4);
    CHECK(book.find(2)->state.selection.ids() ==
          std::vector<FixtureId>({3, 4}));
    CHECK(book.find(2)->revision == 1);

    // Apply Replace restores values + selection, park-aware.
    prog2::ProgrammerDesk desk2 = makeDesk({9});
    desk2.setAttribute("tilt", 0.3);
    desk2.park.parkAttribute(3, "dimmer", 0.1);
    BatchReport applied = book.applyTo(desk2, 2);
    CHECK(applied.ok && applied.affected == 1 && applied.skipped == 1);
    CHECK_NEAR(val(desk2, 4, "dimmer"), 0.8);
    CHECK(val(desk2, 9, "tilt") < 0);          // replaced away
    CHECK(desk2.live.selection().ids() == std::vector<FixtureId>({3, 4}));
    CHECK(desk2.live.undo());                   // one undo step
    CHECK_NEAR(val(desk2, 9, "tilt"), 0.3);

    // Merge apply unions selection and overlays.
    CHECK(book.applyTo(desk2, 2, WorldApplyMode::Merge).ok);
    CHECK(desk2.live.selection().contains(9));
    CHECK(desk2.live.selection().contains(3));

    // Switch captures the outgoing world first.
    WorldBook book2;
    ProgrammerWorld a; a.id = 1; a.name = "A";
    ProgrammerWorld b; b.id = 2; b.name = "B";
    CHECK(book2.add(a) && book2.add(b));
    prog2::ProgrammerDesk desk3 = makeDesk({1, 2});
    desk3.setAttribute("dimmer", 0.4);
    CHECK(book2.setActive(1));
    CHECK(book2.activeId() == std::optional<int>(1));
    desk3.setAttribute("dimmer", 0.9);          // edit while A active
    CHECK(book2.switchTo(desk3, 2).ok);         // A captures 0.9, B empty
    CHECK(desk3.live.selection().empty());
    CHECK_NEAR(book2.find(1)->state.entries.at(1).at("dimmer").value, 0.9);
    CHECK(book2.switchTo(desk3, 1).ok);         // back to A
    CHECK_NEAR(val(desk3, 1, "dimmer"), 0.9);
    CHECK(book2.switchTo(desk3, 1).ok);         // no-op
    CHECK(!book2.switchTo(desk3, 99).ok);
    // Locked active world blocks the switch.
    CHECK(book2.setLocked(1, true));
    CHECK(!book2.switchTo(desk3, 2).ok);
    CHECK(book2.activeId() == std::optional<int>(1));
    CHECK(book2.setLocked(1, false));

    // Conflicts + merge by priority + clone.
    WorldBook book3;
    ProgrammerWorld low; low.id = 1; low.name = "Low"; low.priority = 1;
    low.state.entries[1]["dimmer"] = {0.2, 0, 0, true};
    low.state.entries[1]["pan"] = {0.5, 0, 0, true};
    low.state.selection.set({1});
    ProgrammerWorld high; high.id = 2; high.name = "High"; high.priority = 9;
    high.state.entries[1]["dimmer"] = {0.7, 0, 0, true};
    high.state.entries[2]["dimmer"] = {0.3, 0, 0, true};
    high.state.selection.set({2, 1});
    CHECK(book3.add(low) && book3.add(high));
    auto conflicts = book3.conflicts();
    CHECK(conflicts.size() == 1);
    CHECK(conflicts[0].fixture == 1 && conflicts[0].attribute == "dimmer");
    CHECK(conflicts[0].holders.size() == 2);
    CHECK(book3.conflicts({1}).empty());
    CHECK(book3.mergeWorlds({1, 2}, 3, "Merged").ok);
    const ProgrammerWorld* merged = book3.find(3);
    CHECK(merged && merged->priority == 9);
    CHECK_NEAR(merged->state.entries.at(1).at("dimmer").value, 0.7);
    CHECK_NEAR(merged->state.entries.at(1).at("pan").value, 0.5);
    CHECK(merged->state.selection.ids() == std::vector<FixtureId>({1, 2}));
    CHECK(book3.cloneWorld(3, 4, "Copy").ok);
    CHECK(book3.find(4)->state.entries.size() == 2);
    CHECK(!book3.cloneWorld(3, 4, "Copy2").ok);
    auto diff = book3.diffWorlds(1, 2);
    CHECK(diff && diff->changed() == 1 && diff->added() == 1);

    // Steal / release.
    CHECK(book3.stealFixture(3, 4, 2).ok);
    CHECK(book3.find(3)->state.entries.count(2) == 0);
    CHECK(book3.find(4)->state.entries.count(2) == 1);
    CHECK(!book3.stealFixture(3, 4, 2).ok);     // no longer there
    CHECK(book3.releaseFixture(4, 2).ok);
    CHECK(book3.find(4)->state.entries.count(2) == 0);
    CHECK(!book3.releaseFixture(4, 2).ok);

    // Validate: empty world + value outside filter.
    WorldBook book4;
    ProgrammerWorld empty; empty.id = 1; empty.name = "Empty";
    ProgrammerWorld outside; outside.id = 2; outside.name = "Outside";
    outside.filter.fixtures = {1};
    outside.state.entries[7]["dimmer"] = {1, 0, 0, true};
    CHECK(book4.add(empty) && book4.add(outside));
    CHECK(book4.validate().size() == 2);
    CHECK(book4.remove(1));
    CHECK(!book4.remove(99));
    CHECK(book4.setLocked(2, true));
    CHECK(!book4.remove(2));
    CHECK(book4.remove(2, true));
}

// -------------------------------------------------------------- transforms
static void testTransforms() {
    CHECK_NEAR(applyTransformValue(0.9, ValueTransform::offset(0.2)), 1.0);
    CHECK_NEAR(applyTransformValue(0.9, ValueTransform::offset(0.2, true)), 0.1);
    CHECK_NEAR(applyTransformValue(0.1, ValueTransform::offset(-0.3, true)), 0.8);
    CHECK_NEAR(applyTransformValue(0.75, ValueTransform::scale(0.5)), 0.625);
    CHECK_NEAR(applyTransformValue(0.25, ValueTransform::invert()), 0.75);
    CHECK_NEAR(applyTransformValue(0.4, ValueTransform::quantize(5)), 0.5);
    CHECK_NEAR(applyTransformValue(0.5, ValueTransform::gamma(2.0)), 0.25);
    CHECK_NEAR(applyTransformValue(0.5, ValueTransform::threshold(0.5)), 1.0);
    CHECK_NEAR(applyTransformValue(0.49, ValueTransform::threshold(0.5)), 0.0);
    double r1 = applyTransformValue(0.5, ValueTransform::randomize(0.4, 7), 3);
    double r2 = applyTransformValue(0.5, ValueTransform::randomize(0.4, 7), 3);
    CHECK_NEAR(r1, r2);                          // deterministic
    CHECK(r1 >= 0.3 && r1 <= 0.7);
    CHECK(transformKindFromName("quantize") == TransformKind::Quantize);
    CHECK(!transformKindFromName("nope"));

    prog2::ProgrammerDesk desk = makeDesk({1, 2, 3});
    desk.setAttribute("dimmer", 0.5);
    desk.park.parkAttribute(2, "dimmer", 0.1);
    EditReport r = transformAttribute(desk, "dimmer",
                                      ValueTransform::offset(0.25));
    CHECK(r.applied == 2 && r.skippedParked == 1);
    CHECK_NEAR(val(desk, 1, "dimmer"), 0.75);
    CHECK_NEAR(val(desk, 2, "dimmer"), 0.5);     // parked: untouched
    CHECK(desk.live.undo());
    CHECK_NEAR(val(desk, 1, "dimmer"), 0.5);

    // createMissing=false only touches holders.
    ValueTransform t = ValueTransform::invert();
    t.createMissing = false;
    r = transformAttribute(desk, "pan", t);
    CHECK(r.applied == 0);
    t.createMissing = true;
    r = transformAttribute(desk, "pan", t);      // missing reads 0 -> 1
    CHECK(r.applied == 3);
    CHECK_NEAR(val(desk, 1, "pan"), 1.0);

    // Group transform + blind routing.
    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    prog2::ProgrammerDesk desk2 = makeDesk({1});
    desk2.setAttribute("red", 0.2);
    desk2.setAttribute("green", 0.4);
    ValueTransform noCreate = ValueTransform::scale(2.0, 0.0);
    noCreate.createMissing = false;
    r = transformGroup(desk2, reg, "Color", noCreate);
    CHECK(r.applied == 2);
    CHECK_NEAR(val(desk2, 1, "red"), 0.4);
    CHECK(desk2.enterBlind());
    r = transformAttribute(desk2, "red", ValueTransform::offset(0.1));
    CHECK(r.blind && r.applied == 1);
    CHECK_NEAR(val(desk2, 1, "red"), 0.5);       // blind buffer
    CHECK_NEAR(desk2.live.value(1, "red").value_or(-1), 0.4);
    CHECK(desk2.discardBlind());

    // Colour: red rotated +120deg = green; saturation 0 = grey.
    prog2::ProgrammerDesk desk3 = makeDesk({1});
    desk3.setAttribute("red", 1.0);
    desk3.setAttribute("green", 0.0);
    desk3.setAttribute("blue", 0.0);
    CHECK(adjustColor(desk3, 120.0).applied == 3);
    CHECK_NEAR(val(desk3, 1, "red"), 0.0);
    CHECK_NEAR(val(desk3, 1, "green"), 1.0);
    CHECK(adjustColor(desk3, 0.0, 0.0).applied == 3);
    CHECK_NEAR(val(desk3, 1, "red"), 1.0);
    CHECK_NEAR(val(desk3, 1, "green"), 1.0);
    CHECK_NEAR(val(desk3, 1, "blue"), 1.0);

    // Position: rotate 90deg around centre, then translate.
    prog2::ProgrammerDesk desk4 = makeDesk({1});
    desk4.setAttribute("pan", 0.75);
    desk4.setAttribute("tilt", 0.5);
    CHECK(transformPosition(desk4, 0.5, 0.5, 90.0).applied == 2);
    CHECK_NEAR(val(desk4, 1, "pan"), 0.5);
    CHECK_NEAR(val(desk4, 1, "tilt"), 0.75);
    CHECK(transformPosition(desk4, 0.5, 0.5, 0.0, 2.0, 0.0, -0.25).applied == 2);
    CHECK_NEAR(val(desk4, 1, "tilt"), 0.75);     // 0.5+0.25*2-0.25

    // Copy / swap attributes.
    prog2::ProgrammerDesk desk5 = makeDesk({1, 2});
    desk5.setAttribute("pan", 0.3);
    CHECK(copyAttribute(desk5, "pan", "tilt").applied == 2);
    CHECK_NEAR(val(desk5, 2, "tilt"), 0.3);
    desk5.live.select({1});
    desk5.setAttribute("tilt", 0.8);
    desk5.live.select({1, 2});
    CHECK(swapAttributes(desk5, "pan", "tilt").applied == 2);
    CHECK_NEAR(val(desk5, 1, "pan"), 0.8);
    CHECK_NEAR(val(desk5, 1, "tilt"), 0.3);
    CHECK(copyAttribute(desk5, "pan", "pan").applied == 0);

    // Clone / swap fixtures.
    prog2::ProgrammerDesk desk6 = makeDesk({1});
    desk6.setAttribute("dimmer", 0.6);
    desk6.setAttribute("red", 1.0);
    CHECK(cloneFixture(desk6, 1, {2, 3}).applied == 4);
    CHECK_NEAR(val(desk6, 3, "red"), 1.0);
    CHECK(cloneFixture(desk6, 1, {4}, {"dimmer"}).applied == 1);
    CHECK(val(desk6, 4, "red") < 0);
    desk6.live.select({2});
    desk6.setAttribute("dimmer", 0.1);
    CHECK(swapFixtures(desk6, 1, 2).applied == 2);
    CHECK_NEAR(val(desk6, 1, "dimmer"), 0.1);
    CHECK_NEAR(val(desk6, 2, "dimmer"), 0.6);
    CHECK(swapFixtures(desk6, 1, 1).applied == 0);

    // Mirror / rotate / sort / shuffle along the selection.
    prog2::ProgrammerDesk desk7 = makeDesk({1, 2, 3, 4});
    desk7.live.setAttribute(1, "dimmer", 0.1);
    desk7.live.setAttribute(2, "dimmer", 0.2);
    desk7.live.setAttribute(3, "dimmer", 0.3);
    desk7.live.setAttribute(4, "dimmer", 0.4);
    CHECK(mirrorSelectionValues(desk7, "dimmer").applied == 4);
    CHECK_NEAR(val(desk7, 1, "dimmer"), 0.4);
    CHECK_NEAR(val(desk7, 4, "dimmer"), 0.1);
    CHECK(rotateSelectionValues(desk7, "dimmer", 1).applied == 4);
    CHECK_NEAR(val(desk7, 1, "dimmer"), 0.1);    // was at 4 after mirror
    CHECK_NEAR(val(desk7, 2, "dimmer"), 0.4);
    CHECK(sortSelectionValues(desk7, "dimmer", true).applied == 4);
    CHECK_NEAR(val(desk7, 1, "dimmer"), 0.1);
    CHECK_NEAR(val(desk7, 4, "dimmer"), 0.4);
    CHECK(sortSelectionValues(desk7, "dimmer", false).applied == 4);
    CHECK_NEAR(val(desk7, 1, "dimmer"), 0.4);
    double before = val(desk7, 1, "dimmer") + val(desk7, 2, "dimmer") +
                    val(desk7, 3, "dimmer") + val(desk7, 4, "dimmer");
    CHECK(shuffleSelectionValues(desk7, "dimmer", 42).applied == 4);
    double after = val(desk7, 1, "dimmer") + val(desk7, 2, "dimmer") +
                   val(desk7, 3, "dimmer") + val(desk7, 4, "dimmer");
    CHECK_NEAR(before, after);                   // same multiset

    // Timing transform.
    prog2::ProgrammerDesk desk8 = makeDesk({1, 2});
    desk8.setAttribute("dimmer", 0.5, 2.0, 1.0);
    desk8.setAttribute("pan", 0.5, 4.0, 0.0);
    CHECK(transformTiming(desk8, "dimmer", 0.5, 2.0, 1.0, 0.0).applied == 2);
    auto entry = desk8.live.entry(1, "dimmer");
    CHECK(entry && std::abs(entry->fade - 2.0) < 1e-9);
    CHECK(entry && std::abs(entry->delay - 2.0) < 1e-9);
    CHECK(transformTiming(desk8, "", 1.0, 1.0).applied == 4);
}

// ------------------------------------------- knockout / extract / update
static void testKnockoutExtractUpdate() {
    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    prog2::ProgrammerDesk desk = makeDesk({1, 2});
    desk.setAttribute("dimmer", 0.5);
    desk.setAttribute("red", 1.0);
    desk.live.setAttribute(3, "dimmer", 0.9);    // not selected
    EditReport r = knockoutAttribute(desk, "dimmer");
    CHECK(r.applied == 2);
    CHECK(desk.live.activeValues().count(1) == 1);  // only red left active
    CHECK(desk.live.entry(1, "dimmer") && !desk.live.entry(1, "dimmer")->active);
    CHECK_NEAR(val(desk, 3, "dimmer"), 0.9);
    r = knockoutAttribute(desk, "dimmer", KnockoutMode::Remove, false);
    CHECK(r.applied == 1);                       // fixture 3 (1,2 inactive)
    CHECK(!desk.live.entry(3, "dimmer"));
    CHECK(desk.live.undo());
    CHECK(desk.live.entry(3, "dimmer").has_value());

    r = knockoutGroup(desk, reg, "Color", KnockoutMode::Remove);
    CHECK(r.applied == 2);
    CHECK(val(desk, 1, "red") < 0);
    desk.setAttribute("pan", 0.5);
    CHECK(knockoutFixture(desk, 1, KnockoutMode::Remove).applied == 1);
    CHECK(knockoutSelection(desk, KnockoutMode::Remove).applied == 1);

    // Release unchanged vs reference, extract, delta.
    prog2::ProgrammerDesk desk2 = makeDesk({1, 2});
    desk2.setAttribute("dimmer", 0.5);
    desk2.live.setAttribute(2, "dimmer", 0.8);
    desk2.setAttribute("pan", 0.25);
    ValueMap reference{{1, {{"dimmer", 0.5}, {"pan", 0.25}, {"tilt", 0.7}}},
                       {2, {{"dimmer", 0.5}}}};
    ValueMap delta = deltaValues(desk2.live.activeValues(), reference);
    CHECK(delta.size() == 1 && delta[2].count("dimmer") == 1);
    r = releaseUnchanged(desk2, reference);
    CHECK(r.applied == 2);                       // 1:dimmer,1:pan
    CHECK(desk2.live.activeValues().size() == 1);
    r = extractValues(desk2, reference);         // selection {1,2}
    CHECK(r.applied == 3);                       // tilt+dimmer/pan back,
                                                 // 2:dimmer kept (no overwrite)
    CHECK_NEAR(val(desk2, 2, "dimmer"), 0.8);
    CHECK_NEAR(val(desk2, 1, "tilt"), 0.7);
    r = extractValues(desk2, reference, {2}, {"dimmer"}, true);
    CHECK(r.applied == 1);
    CHECK_NEAR(val(desk2, 2, "dimmer"), 0.5);
    desk2.park.parkAttribute(1, "tilt", 0.0);
    r = extractValues(desk2, reference, {1}, {"tilt"}, true);
    CHECK(r.applied == 0 && r.skippedParked == 1);

    // Store delta preset.
    prog3::PresetPools pools;
    prog2::ProgrammerDesk desk3 = makeDesk({1, 2});
    desk3.setAttribute("red", 1.0);
    desk3.live.setAttribute(2, "red", 0.5);
    desk3.setAttribute("dimmer", 0.9);           // filtered out of Color
    ValueMap ref2{{1, {{"red", 1.0}}}, {2, {{"red", 0.25}}}};
    BatchReport stored = storeDeltaPreset(pools, desk3, reg, "Color", 5, ref2,
                                          "DeltaRed");
    CHECK(stored.ok && stored.affected == 1);
    const Preset* deltaPreset = pools.find("Color", 5);
    CHECK(deltaPreset && deltaPreset->values.size() == 1);
    CHECK(deltaPreset && deltaPreset->values.count(2) == 1);
    CHECK(!storeDeltaPreset(pools, desk3, reg, "Color", 6,
                            desk3.live.activeValues()).ok);

    // Update candidates + apply (selective and global, locked guard).
    prog3::PresetPools pools2;
    CHECK(pools2.storeValues(
              "Color",
              makePreset(1, "Warm", {{1, {{"red", 1.0}, {"green", 0.5}}},
                                     {2, {{"red", 0.8}}}}),
              reg, StoreMode::Overwrite).ok);
    CHECK(pools2.storeValues(
              "Color",
              makePreset(2, "Cool", {{3, {{"blue", 1.0}}}}),
              reg, StoreMode::Overwrite).ok);
    Preset global = makePreset(3, "AllRed", {{0, {{"red", 0.2}}}},
                               PresetScope::Global);
    global.group = "Color";
    CHECK(pools2.storeValues("Color", global, reg, StoreMode::Overwrite).ok);
    prog2::ProgrammerDesk desk4 = makeDesk({1, 2});
    desk4.live.setAttribute(1, "red", 0.6);      // changed vs Warm + global
    desk4.live.setAttribute(1, "green", 0.5);    // same as Warm
    desk4.live.setAttribute(2, "red", 0.8);      // same as Warm
    auto candidates = updateCandidates(pools2, desk4);
    CHECK(candidates.size() == 2);               // Cool has no overlap
    CHECK(candidates[0].slot == 1 && candidates[0].overlap == 3);
    CHECK(candidates[0].changed == 1);
    CHECK(candidates[0].pool == "Color");
    BatchReport updated = applyPresetUpdate(pools2, desk4, "Color", 1);
    CHECK(updated.ok && updated.affected == 1);
    CHECK_NEAR(pools2.find("Color", 1)->values.at(1).at("red"), 0.6);
    CHECK_NEAR(pools2.find("Color", 1)->values.at(2).at("red"), 0.8);
    CHECK(applyPresetUpdate(pools2, desk4, "Color", 1).affected == 0);
    CHECK(applyPresetUpdate(pools2, desk4, "Color", 3).ok);
    CHECK_NEAR(pools2.find("Color", 3)->values.at(0).at("red"), 0.6);
    CHECK(pools2.setLocked("Color", 1, true));
    desk4.live.setAttribute(1, "red", 0.1);
    CHECK(!applyPresetUpdate(pools2, desk4, "Color", 1).ok);
    CHECK(!applyPresetUpdate(pools2, desk4, "Color", 99).ok);
}

// ----------------------------------------- selection query / stored picks
static void testQueryAndStored() {
    prog2::ProgrammerDesk desk = makeDesk({1, 2, 3, 4});
    desk.live.setAttribute(1, "dimmer", 0.9);
    desk.live.setAttribute(2, "dimmer", 0.3);
    desk.live.setAttribute(3, "pan", 0.5);
    desk.park.parkAttribute(2, "dimmer", 0.3);
    std::vector<FixtureId> universe{1, 2, 3, 4, 4, 0};
    SelectionQuery q;
    q.attribute = "dimmer"; q.minValue = 0.5; q.maxValue = 1.0;
    CHECK(queryDesk(desk, universe, q) == std::vector<FixtureId>({1}));
    q.minValue = 0.0;
    CHECK(queryDesk(desk, universe, q) == std::vector<FixtureId>({1, 2}));
    q.parked = ParkedFilter::OnlyParked;
    CHECK(queryDesk(desk, universe, q) == std::vector<FixtureId>({2}));
    q.parked = ParkedFilter::ExcludeParked;
    CHECK(queryDesk(desk, universe, q) == std::vector<FixtureId>({1}));
    SelectionQuery touched;
    touched.touchedOnly = true;
    CHECK(queryDesk(desk, universe, touched) ==
          std::vector<FixtureId>({1, 2, 3}));
    SelectionQuery untouched;
    untouched.untouchedOnly = true;
    CHECK(queryDesk(desk, universe, untouched) == std::vector<FixtureId>({4}));
    SelectionQuery any;
    any.anyAttributeInRange = true; any.minValue = 0.45; any.maxValue = 0.55;
    CHECK(queryDesk(desk, universe, any) == std::vector<FixtureId>({3}));
    auto hits = selectByQuery(desk, universe, touched);
    CHECK(hits.size() == 3);
    CHECK(desk.live.selection().ids() == std::vector<FixtureId>({1, 2, 3}));

    // nextTouched follows selection order, then ascending remainder.
    prog2::ProgrammerDesk desk2 = makeDesk({3, 1});
    desk2.live.setAttribute(1, "dimmer", 1.0);
    desk2.live.setAttribute(3, "dimmer", 1.0);
    desk2.live.setAttribute(5, "dimmer", 1.0);
    CHECK(nextTouched(desk2, std::nullopt) == std::optional<FixtureId>(3));
    CHECK(nextTouched(desk2, 3) == std::optional<FixtureId>(1));
    CHECK(nextTouched(desk2, 1) == std::optional<FixtureId>(5));
    CHECK(nextTouched(desk2, 5) == std::optional<FixtureId>(3));  // wraps
    CHECK(!nextTouched(desk2, 5, true, false));
    CHECK(nextTouched(desk2, 3, false) == std::optional<FixtureId>(5));
    CHECK(nextTouched(desk2, 4) == std::optional<FixtureId>(5));
    prog2::ProgrammerDesk empty;
    CHECK(!nextTouched(empty, std::nullopt));

    // Stored selections.
    StoredSelections stored;
    CHECK(stored.captureFrom(desk, 1, "Touched").ok);
    CHECK(stored.find(1)->fixtures == std::vector<FixtureId>({1, 2, 3}));
    StoredSelection other;
    other.id = 2; other.name = "Evens"; other.fixtures = {2, 4, 4, 0};
    CHECK(stored.add(other));
    CHECK(stored.find(2)->fixtures == std::vector<FixtureId>({2, 4}));
    CHECK(!stored.add(other));
    CHECK(stored.derive(3, "Both", 1, 2, prog2::GroupOp::Intersect).ok);
    CHECK(stored.find(3)->fixtures == std::vector<FixtureId>({2}));
    CHECK(stored.derive(4, "OnlyA", 1, 2, prog2::GroupOp::Difference).ok);
    CHECK(stored.find(4)->fixtures == std::vector<FixtureId>({1, 3}));
    CHECK(stored.containing(2) == std::vector<int>({1, 2, 3}));
    CHECK(stored.search("even").size() == 1);
    prog2::ProgrammerDesk desk3 = makeDesk({9});
    CHECK(stored.recallTo(desk3, 2, RecallMode::Add));
    CHECK(desk3.live.selection().ids() == std::vector<FixtureId>({9, 2, 4}));
    CHECK(stored.recallTo(desk3, 1));
    CHECK(desk3.live.selection().ids() == std::vector<FixtureId>({1, 2, 3}));
    CHECK(!stored.recallTo(desk3, 99));
    CHECK(stored.validate({1, 2, 3, 4}).empty());
    CHECK(!stored.validate({1, 2}).empty());
    CHECK(stored.setLocked(1, true));
    CHECK(!stored.remove(1));
    CHECK(stored.remove(1, true));
    CHECK(stored.nextFreeId() == std::optional<int>(1));
}

// ------------------------------------------------------------ morph timeline
static void testMorph() {
    CHECK_NEAR(easeValue(Easing::Linear, 0.3), 0.3);
    CHECK_NEAR(easeValue(Easing::SmoothStep, 0.5), 0.5);
    CHECK_NEAR(easeValue(Easing::EaseIn, 0.5), 0.25);
    CHECK_NEAR(easeValue(Easing::EaseOut, 0.5), 0.75);
    CHECK_NEAR(easeValue(Easing::Sine, 0.5), 0.5);
    CHECK_NEAR(easeValue(Easing::Step, 0.99), 0.0);
    CHECK(easingFromName("ease-in-out") == Easing::EaseInOut);
    CHECK(morphLoopFromName("pingpong") == MorphLoop::PingPong);

    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    prog3::PresetPools pools;
    Preset red = makePreset(1, "Red", {{1, {{"red", 1.0}, {"green", 0.0}}}});
    red.fade = 2.0;
    Preset blue = makePreset(2, "Blue", {{1, {{"red", 0.0}, {"blue", 1.0}}}});
    blue.fade = 4.0; blue.delay = 1.0;
    CHECK(pools.storeValues("Color", red, reg, StoreMode::Overwrite).ok);
    CHECK(pools.storeValues("Color", blue, reg, StoreMode::Overwrite).ok);
    Preset global = makePreset(3, "Half", {{0, {{"dimmer", 0.5}}}},
                               PresetScope::Global);
    CHECK(pools.storeValues("All", global, reg, StoreMode::Overwrite).ok);

    MorphTimeline morph;
    CHECK(morph.validate(pools).size() == 1);    // empty
    CHECK(morph.addKeyframe({10.0, "Color", 2, Easing::Linear, "blue"}));
    CHECK(morph.addKeyframe({0.0, "Color", 1, Easing::Linear, "red"}));
    CHECK(morph.keyframes().front().slot == 1);  // sorted
    CHECK_NEAR(morph.duration(), 10.0);
    CHECK(morph.validate(pools).empty());
CHECK(morph.addKeyframe({5.0, "Color", 99, Easing::Linear, ""}));
    CHECK(morph.validate(pools).size() == 1);
    CHECK(morph.removePreset("color", 99) == 1);
    CHECK(morph.addKeyframe({0.0, "Color", 2, Easing::EaseIn, "replace"}));
    CHECK(morph.keyframes().front().slot == 2);  // same-time replace
    CHECK(morph.addKeyframe({0.0, "Color", 1, Easing::Linear, "red"}));
    CHECK(!morph.addKeyframe({-1.0, "Color", 1, Easing::Linear, ""}));
    CHECK(!morph.addKeyframe({1.0, "", 1, Easing::Linear, ""}));

    MorphSample mid = morph.sample(pools, {1}, 5.0);
    CHECK(mid.ok && mid.fromIndex == 0 && mid.toIndex == 1);
    CHECK_NEAR(mid.localT, 0.5);
    CHECK_NEAR(mid.values[1]["red"], 0.5);
    CHECK_NEAR(mid.values[1]["green"], 0.0);     // only in A: holds
    CHECK_NEAR(mid.values[1]["blue"], 1.0);      // only in B: holds
    CHECK_NEAR(mid.fade, 3.0);
    CHECK_NEAR(mid.delay, 0.5);
    CHECK_NEAR(morph.sample(pools, {1}, -5.0).time, 0.0);   // Once clamps
    CHECK_NEAR(morph.sample(pools, {1}, 99.0).time, 10.0);
    CHECK_NEAR(morph.mapTime(15.0, MorphLoop::Loop), 5.0);
    CHECK_NEAR(morph.mapTime(25.0, MorphLoop::Loop), 5.0);
    CHECK_NEAR(morph.mapTime(15.0, MorphLoop::PingPong), 5.0);
    CHECK_NEAR(morph.mapTime(12.0, MorphLoop::PingPong), 8.0);
    CHECK_NEAR(morph.mapTime(-2.0, MorphLoop::Loop), 8.0);

    // Global keyframe expands onto the selection.
    MorphTimeline morph2;
    CHECK(morph2.addKeyframe({0.0, "All", 3, Easing::Linear, ""}));
    CHECK(morph2.addKeyframe({2.0, "Color", 1, Easing::Linear, ""}));
    MorphSample g = morph2.sample(pools, {7, 8}, 0.0);
    CHECK(g.ok && g.values.size() == 3);  // 7,8 global + 1 selective hold
    CHECK_NEAR(g.values[7]["dimmer"], 0.5);

    // Apply to desk: park-aware, timing written, one undo.
    prog2::ProgrammerDesk desk = makeDesk({1});
    desk.park.parkAttribute(1, "blue", 0.0);
    EditReport r = morph.applyToDesk(desk, pools, 10.0);
    CHECK(r.applied == 1 && r.skippedParked == 1);  // end keyframe only
    CHECK_NEAR(val(desk, 1, "red"), 0.0);
    auto entry = desk.live.entry(1, "red");
    CHECK(entry && std::abs(entry->fade - 4.0) < 1e-9);
    CHECK(desk.live.undo());
    CHECK(val(desk, 1, "red") < 0);

    // Timeline editing.
    morph.shiftTimes(5.0);
    CHECK_NEAR(morph.keyframes().front().time, 5.0);
    morph.scaleTimes(0.5);
    CHECK_NEAR(morph.duration(), 5.0);
    morph.reverse();
    CHECK(morph.keyframes().front().slot == 2);
    CHECK(morph.keyframes().back().slot == 1);
    CHECK(morph.removeKeyframe(0));
    CHECK(!morph.removeKeyframe(99));
}

// ----------------------------------------------------- history + journal
static void testHistoryJournal() {
    HistoryTree tree;
    prog2::ProgrammerState s1, s2, s3;
    s1.selection.set({1});
    s1.entries[1]["dimmer"] = {0.1, 0, 0, true};
    s2 = s1; s2.entries[1]["dimmer"].value = 0.2;
    s3 = s1; s3.entries[1]["dimmer"].value = 0.3;
    int n1 = tree.push(s1, "one");
    int n2 = tree.push(s2, "two");
    CHECK(tree.currentId() == std::optional<int>(n2));
    CHECK(tree.path(n2) == std::vector<int>({n1, n2}));
    CHECK(tree.depth(n2) == 1 && tree.depth(n1) == 0);
    CHECK(tree.depth(99) == -1);
    auto checked = tree.checkout(n1);
    CHECK(checked && checked->selection.contains(1));
    int n3 = tree.push(s3, "branch");            // branch off n1
    CHECK(tree.children(n1) == std::vector<int>({n2, n3}));
    CHECK(tree.leaves() == std::vector<int>({n2, n3}));
    auto diff = tree.diffNodes(n2, n3);
    CHECK(diff && diff->changed() == 1);
    CHECK(tree.renameNode(n3, "alt"));
    CHECK(tree.find(n3)->label == "alt");
    CHECK(tree.validate().empty());
    // Prune keeps current path, drops the other leaf first.
    CHECK(tree.prune(2) == 1);
    CHECK(!tree.find(n2));
    CHECK(tree.find(n3) && tree.find(n1));
    CHECK(tree.prune(1) == 0);                   // protected path remains
    CHECK(tree.size() == 2);

    EditJournal journal;
    journal.record("transform", "offset", "dimmer", 3, 1, true);
    journal.record("world", "switch", "2", 5, 0, true);
    journal.record("transform", "invert", "pan", 2, 0, true);
    CHECK(journal.size() == 3);
    CHECK(journal.filter("transform").size() == 2);
    CHECK(journal.filter("", "dimmer").size() == 1);
    CHECK(journal.last(2).front().kind == "world");
    CHECK(journal.tick() == 3);
    journal.setLimit(2);
    CHECK(journal.size() == 2);
    journal.record("morph", "once", "1", 1, 0, true);
    CHECK(journal.size() == 2);
    CHECK(journal.entries().back().kind == "morph");
}

// ------------------------------------------------------------------ facade
static void testFacadeAndJson() {
    Prog5Desk desk;
    auto& prog2desk = desk.prog4.prog3.desk;
    prog2desk.live.select({1, 2});
    prog2desk.setAttribute("dimmer", 0.5);
    prog2desk.setAttribute("red", 1.0);
    CHECK(desk.createWorldFromDesk(1, "Main", "Antonio").ok);
    CHECK(desk.createWorldFromDesk(2, "Alt").ok);
    CHECK(desk.switchWorld(1).ok);
    CHECK(desk.worlds.activeId() == std::optional<int>(1));
    EditReport r = desk.transform("dimmer", ValueTransform::offset(0.25));
    CHECK(r.applied == 2);
    CHECK_NEAR(val(prog2desk, 1, "dimmer"), 0.75);
    int node = desk.pushHistory("after offset");
    CHECK(desk.knockout("red", KnockoutMode::Remove).applied == 2);
    CHECK(val(prog2desk, 1, "red") < 0);
    CHECK(desk.checkoutHistory(node));
    CHECK_NEAR(val(prog2desk, 1, "red"), 1.0);
    CHECK(!desk.checkoutHistory(999));
    CHECK(desk.journal.filter("transform").size() == 1);
    CHECK(desk.journal.filter("history").size() == 3);  // push+2 checkout

    // Morph through the facade.
    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    CHECK(desk.prog4.prog3.presets.storeValues(
              "Color", makePreset(1, "Red", {{1, {{"red", 1.0}}}}), reg,
              StoreMode::Overwrite).ok);
    CHECK(desk.prog4.prog3.presets.storeValues(
              "Color", makePreset(2, "Off", {{1, {{"red", 0.0}}}}), reg,
              StoreMode::Overwrite).ok);
    CHECK(desk.morph.addKeyframe({0.0, "Color", 1, Easing::Linear, ""}));
    CHECK(desk.morph.addKeyframe({4.0, "Color", 2, Easing::Linear, ""}));
    CHECK(desk.applyMorph(2.0).applied == 1);
    CHECK_NEAR(val(prog2desk, 1, "red"), 0.5);

    CHECK(desk.selections.captureFrom(prog2desk, 1, "Pair").ok);
    ValueMap out = desk.outputValues();
    CHECK(out.count(1) == 1);

    // JSON round-trip is stable and complete.
    std::string json = desk.toJson();
    Prog5Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    if (!error.empty()) std::cerr << "json error: " << error << "\n";
    CHECK(restored.worlds.size() == 2);
    CHECK(restored.worlds.activeId() == std::optional<int>(1));
    CHECK(restored.selections.size() == 1);
    CHECK(restored.morph.size() == 2);
    CHECK(restored.history.size() == 1);
    CHECK(restored.journal.size() == desk.journal.size());
    CHECK_NEAR(val(restored.prog4.prog3.desk, 1, "dimmer"), 0.75);
    CHECK(restored.toJson() == json);

    // Malformed input mutates nothing.
    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!restored.fromJson("{\"version\":5}", &error));
    CHECK(!restored.fromJson(
        "{\"prog4\":" + desk.prog4.toJson() +
            ",\"worlds\":{\"list\":[{\"id\":1,\"name\":\"X\"},"
            "{\"id\":1,\"name\":\"Y\"}]}}",
        &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testDiff();
    testWorlds();
    testTransforms();
    testKnockoutExtractUpdate();
    testQueryAndStored();
    testMorph();
    testHistoryJournal();
    testFacadeAndJson();
    std::cout << "prog5: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
