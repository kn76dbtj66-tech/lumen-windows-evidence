// LUMEN prog4 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp tests/prog4/main.cpp
//        -o /tmp/prog4_tests && /tmp/prog4_tests
#include "lumen/prog4/pool_sheet.hpp"
#include "lumen/core/dmx_engine.hpp"
#include "lumen/core/fixture.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

using namespace lumen::prog4;
namespace prog2 = lumen::prog2;
namespace prog3 = lumen::prog3;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b) CHECK(std::abs((a) - (b)) <= 1e-9)

static Preset makePreset(int id, std::string name, ValueMap values,
                         PresetScope scope = PresetScope::Selective,
                         std::string tag = "") {
    Preset p;
    p.id = id;
    p.name = std::move(name);
    p.values = std::move(values);
    p.scope = scope;
    p.tag = std::move(tag);
    return p;
}
static bool store(prog3::PresetPools& pools, const prog3::AttributeGroupRegistry& reg,
                  Preset preset, const std::string& pool = "Color") {
    return pools.storeValues(pool, std::move(preset), reg,
                             StoreMode::Overwrite).ok;
}

// ------------------------------------------------------------ pool layout
static void testPoolLayoutAndView() {
    PoolLayout layout{4, 2, true};
    CHECK(layout.slotsPerPage() == 8);
    auto pos = poolPosition(layout, 9);
    CHECK(pos && pos->page == 1 && pos->row == 0 && pos->col == 0);
    pos = poolPosition(layout, 6);
    CHECK(pos && pos->page == 0 && pos->row == 1 && pos->col == 1);
    CHECK(!poolPosition(layout, 0));
    CHECK(slotAtPosition(layout, 1, 1, 3) == std::optional<int>(16));
    CHECK(!slotAtPosition(layout, 0, 2, 0));
    CHECK(!slotAtPosition(layout, 0, 0, 4));
    CHECK(PoolLayout({0, -3, true}).slotsPerPage() == 1);

    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    prog3::PresetPools pools;
    CHECK(store(pools, reg, makePreset(2, "Red", {{1, {{"red", 1.0}}}})));
    CHECK(store(pools, reg, makePreset(9, "Blue", {{1, {{"blue", 1.0}}}})));
    PresetMetaStore meta;
    meta.setPinned("color", 2, true);
    meta.setColor("Color", 2, "#ff0000");
    PresetReferences refs;
    CHECK(refs.add({"cue", "1", "Color", 2, ""}));

    PresetPoolView view("Color", layout);
    CHECK(view.pageCount(pools) == 2);
    auto cells = view.cells(pools, &meta, &refs);
    CHECK(cells.size() == 8);
    CHECK(!cells[0].occupied && cells[0].isCursor);
    CHECK(cells[1].occupied && cells[1].name == "Red" && cells[1].pinned);
    CHECK(cells[1].referenced && cells[1].referenceCount == 1);
    CHECK(cells[1].color == "#ff0000" && cells[1].valueCount == 1);
    CHECK(view.nextPage(pools) && view.page() == 1);
    CHECK(view.cursorSlot() == 9);            // cursor follows the page
    CHECK(view.cells(pools)[0].name == "Blue");
    CHECK(view.nextPage(pools) && view.page() == 0);   // wraps
    CHECK(!view.goToPage(pools, 5));

    CHECK(view.goToSlot(4));
    CHECK(view.moveCursor(0, 1) == 1);        // column wraps inside the row
    CHECK(view.goToSlot(8));
    CHECK(view.moveCursor(1, 0) == 12);       // row step crosses the page
    CHECK(view.page() == 1);
    view.layout.wrapCursor = false;
    CHECK(view.goToSlot(1));
    CHECK(view.moveCursor(0, -1) == 1);       // clamped
    CHECK(view.moveCursor(-1, 0) == 1);

    CHECK(view.goToSlot(1));
    CHECK(view.nextOccupied(pools) == std::optional<int>(2));
    CHECK(view.nextOccupied(pools) == std::optional<int>(9));
    CHECK(view.nextOccupied(pools) == std::optional<int>(2));  // wraps
    CHECK(view.nextOccupied(pools, false) == std::optional<int>(9));
    CHECK(view.goToSlot(2));
    CHECK(view.nextEmpty(pools) == std::optional<int>(3));
    CHECK(view.nextEmpty(pools, false) == std::optional<int>(1));
    view.noteRecalled(9);
    CHECK(view.cellForSlot(pools, 9).isLastRecalled);
}

// ------------------------------------------------- metadata / references
static void testMetaRefsFilterStats() {
    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    prog3::PresetPools pools;
    CHECK(store(pools, reg, makePreset(1, "Warm", {{1, {{"red", 1.0}, {"green", 0.5}}},
                                                   {2, {{"red", 1.0}, {"green", 0.5}}}},
                                       PresetScope::Selective, "look")));
    CHECK(store(pools, reg, makePreset(2, "Cold", {{0, {{"blue", 1.0}}}},
                                       PresetScope::Global, "look")));
    CHECK(store(pools, reg, makePreset(5, "Strobe-ish", {{3, {{"red", 0.2}}}})));
    pools.setLocked("Color", 5, true);

    PresetMetaStore meta;
    meta.setPinned("Color", 5, true);
    meta.setNotes("Color", 1, "opening look");
    meta.recordUse("Color", 1, 10);
    meta.recordUse("Color", 2, 20);
    meta.recordUse("Color", 1, 30);
    CHECK(meta.get("color", 1).useCount == 2);
    CHECK(meta.mru("Color") == std::vector<int>({1, 2}));
    CHECK(meta.mru("Color", 1) == std::vector<int>({1}));
    CHECK(meta.pinned("Color") == std::vector<int>({5}));

    PresetReferences refs;
    CHECK(refs.add({"cue", "12.5", "Color", 1, "intro"}));
    CHECK(!refs.add({"cue", "12.5", "color", 1, "dupe"}));
    CHECK(refs.add({"executor", "3", "Color", 1, ""}));
    CHECK(refs.add({"cue", "99", "Color", 77, "gone"}));
    CHECK(refs.countFor("Color", 1) == 2);
    CHECK(refs.forOwner("cue", "12.5").size() == 1);
    auto dangling = refs.dangling(pools);
    CHECK(dangling.size() == 1 && dangling[0].slot == 77);
    CHECK(refs.removeOwner("executor", "3") == 1);

    PresetFilter filter;
    auto all = filterPresets(pools, "Color", filter, &meta, &refs);
    CHECK(all.size() == 3 && all[0].id == 5);   // pinned first
    filter.needle = "opening";
    CHECK(filterPresets(pools, "Color", filter, &meta).size() == 1);
    filter = PresetFilter{};
    filter.tag = "LOOK";
    CHECK(filterPresets(pools, "Color", filter).size() == 2);
    filter = PresetFilter{};
    filter.scope = PresetScope::Global;
    CHECK(filterPresets(pools, "Color", filter)[0].id == 2);
    filter = PresetFilter{};
    filter.locked = true;
    CHECK(filterPresets(pools, "Color", filter)[0].id == 5);
    filter = PresetFilter{};
    filter.referencedOnly = true;
    CHECK(filterPresets(pools, "Color", filter, nullptr, &refs)[0].id == 1);
    filter = PresetFilter{};
    filter.minValues = 4;
    CHECK(filterPresets(pools, "Color", filter)[0].id == 1);

    PresetStats stats = presetStats(*pools.find("Color", 1));
    CHECK(stats.values == 4 && stats.fixtures == 2 && stats.attributes == 2);
    CHECK(stats.uniform);
    CHECK_NEAR(stats.meanValue, 0.75);
    CHECK_NEAR(stats.minValue, 0.5);
    PoolStats ps = poolStats(pools, "Color");
    CHECK(ps.presets == 3 && ps.locked == 1 && ps.global == 1);
    CHECK(ps.firstSlot == std::optional<int>(1));
    CHECK(ps.lastSlot == std::optional<int>(5) && ps.gaps == 2);

    Preset a = makePreset(1, "A", {{1, {{"red", 1.0}, {"green", 0.5}}}});
    Preset b = makePreset(2, "B", {{1, {{"red", 0.5}, {"blue", 1.0}}}});
    PresetDiff diff = diffPresets(a, b);
    CHECK(diff.changed() == 1 && diff.onlyA() == 1 && diff.onlyB() == 1);
    CHECK(diffPresets(a, a).identical());

    Preset bad = makePreset(3, "Bad", {{1, {{"pan", 0.5}, {"red", 2.0}}}});
    auto problems = validatePreset(bad, "Color", reg);
    CHECK(problems.size() == 2);   // pan outside Color + value out of range
    CHECK(validatePool(pools, "Color", reg).empty());
    Preset badGlobal = makePreset(4, "BG", {{7, {{"red", 1.0}}}},
                                  PresetScope::Global);
    CHECK(!validatePreset(badGlobal, "Color", reg).empty());

    // Metadata prune drops entries for deleted presets.
    meta.setColor("Color", 42, "#000000");
    CHECK(meta.prune(pools) == 1);
    CHECK(!meta.find("Color", 42));
}

// ------------------------------------------------------ transformations
static void testPresetTransforms() {
    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    Preset selective = makePreset(1, "Sel", {{1, {{"red", 1.0}}},
                                             {2, {{"red", 0.0}, {"blue", 1.0}}}});
    auto globalAvg = makeGlobalPreset(selective, true);
    CHECK(globalAvg && globalAvg->scope == PresetScope::Global);
    CHECK_NEAR(globalAvg->values[0]["red"], 0.5);
    CHECK_NEAR(globalAvg->values[0]["blue"], 1.0);
    auto globalFirst = makeGlobalPreset(selective, false);
    CHECK(globalFirst && globalFirst->values[0].size() == 1);
    CHECK(!makeGlobalPreset(*globalAvg, true));       // already global
    auto back = makeSelectivePreset(*globalAvg, {5, 6, 6, -1});
    CHECK(back && back->fixtures() == std::vector<int>({5, 6}));
    CHECK(!makeSelectivePreset(selective, {1}));      // already selective
    CHECK(!makeSelectivePreset(*globalAvg, {}));

    Preset a = makePreset(1, "A", {{1, {{"red", 0.0}}}});
    a.fade = 0.0;
    Preset b = makePreset(2, "B", {{1, {{"red", 1.0}}}});
    b.fade = 4.0;
    auto mid = blendPresets(a, b, 0.25, 3, "Mid");
    CHECK(mid && mid->id == 3 && mid->name == "Mid");
    CHECK_NEAR(mid->values[1]["red"], 0.25);
    CHECK_NEAR(mid->fade, 1.0);
    Preset globalB = makePreset(2, "GB", {{0, {{"red", 1.0}}}},
                                PresetScope::Global);
    auto mixed = blendPresets(a, globalB, 0.5, 4);
    CHECK(mixed && mixed->scope == PresetScope::Selective);
    CHECK_NEAR(mixed->values[1]["red"], 0.5);
    CHECK(!blendPresets(a, b, 0.5, 0));

    prog3::PresetPools pools;
    CHECK(storeTransformed(pools, "Color", *mid, reg).ok);
    CHECK(!storeTransformed(pools, "Color", *mid, reg).ok);  // occupied
    CHECK(storeTransformed(pools, "Color", *mid, reg, true).ok);

    // Update from desk preserves name/tag/scope, refuses when locked.
    prog3::Prog3Desk desk;
    desk.desk.activeProgrammer().select({1, 2});
    desk.desk.setAttribute("red", 1.0);
    prog3::PresetStoreOptions opts;
    opts.name = "Keep Me";
    opts.tag = "hero";
    CHECK(desk.storePreset("Color", 7, opts).ok);
    desk.desk.setAttribute("red", 0.25);
    CHECK(updatePresetFromDesk(desk.presets, "Color", 7, desk, reg).ok);
    const Preset* updated = desk.presets.find("Color", 7);
    CHECK(updated && updated->name == "Keep Me" && updated->tag == "hero");
    CHECK_NEAR(updated->values.at(1).at("red"), 0.25);
    desk.presets.setLocked("Color", 7, true);
    CHECK(!updatePresetFromDesk(desk.presets, "Color", 7, desk, reg).ok);
    CHECK(!updatePresetFromDesk(desk.presets, "Color", 99, desk, reg).ok);
}

// ------------------------------------------------------------ batch ops
static void testPresetBatch() {
    auto reg = prog3::AttributeGroupRegistry::makeDefault();
    prog3::PresetPools pools;
    CHECK(store(pools, reg, makePreset(2, "Bravo", {{1, {{"red", 1.0}}}})));
    CHECK(store(pools, reg, makePreset(5, "Alpha", {{1, {{"green", 1.0}}}})));
    CHECK(store(pools, reg, makePreset(9, "Charlie", {{1, {{"blue", 1.0}}}})));
    PresetReferences refs;
    PresetMetaStore meta;
    CHECK(refs.add({"cue", "1", "Color", 5, ""}));
    meta.setPinned("Color", 5, true);

    // Guarded delete: referenced refuses, force removes ref + meta.
    CHECK(!deletePresetGuarded(pools, "Color", 5, &refs, &meta).ok);
    CHECK(pools.find("Color", 5));
    CHECK(deletePresetGuarded(pools, "Color", 5, &refs, &meta, true).ok);
    CHECK(!pools.find("Color", 5) && refs.size() == 0 && !meta.find("Color", 5));
    CHECK(store(pools, reg, makePreset(5, "Alpha", {{1, {{"green", 1.0}}}})));
    CHECK(refs.add({"cue", "1", "Color", 5, ""}));
    meta.setPinned("Color", 5, true);

    // Compact renumbers densely; refs/meta follow.
    BatchReport compacted = compactPool(pools, "Color", 1, &refs, &meta);
    CHECK(compacted.ok && compacted.affected == 3);
    CHECK(compacted.remap.at(2) == 1 && compacted.remap.at(5) == 2 &&
          compacted.remap.at(9) == 3);
    CHECK(pools.find("Color", 2)->name == "Alpha");
    CHECK(refs.isReferenced("Color", 2) && meta.get("Color", 2).pinned);

    // Sort by name renumbers again.
    BatchReport sorted = sortPoolByName(pools, "Color", 1, &refs, &meta);
    CHECK(sorted.ok);
    CHECK(pools.find("Color", 1)->name == "Alpha");
    CHECK(pools.find("Color", 2)->name == "Bravo");
    CHECK(pools.find("Color", 3)->name == "Charlie");
    CHECK(refs.isReferenced("Color", 1));

    // Rename by pattern; locked presets are skipped.
    pools.setLocked("Color", 2, true);
    BatchReport renamed = renameRange(pools, "Color", {1, 3}, "Look {n} ({name})");
    CHECK(renamed.ok && renamed.affected == 2 && renamed.skipped == 1);
    CHECK(pools.find("Color", 1)->name == "Look 1 (Alpha)");
    CHECK(pools.find("Color", 2)->name == "Bravo");
    CHECK(pools.find("Color", 3)->name == "Look 3 (Charlie)");
    CHECK(setTagRange(pools, "Color", {1, 3}, "show").affected == 2);
    CHECK(setLockedRange(pools, "Color", {1, 3}, false).affected == 3);

    // Swap keeps references attached to the preset, not the slot.
    CHECK(swapPresets(pools, "Color", 1, 3, &refs, &meta).ok);
    CHECK(pools.find("Color", 3)->name == "Look 1 (Alpha)");
    CHECK(refs.isReferenced("Color", 3));
    CHECK(meta.get("Color", 3).pinned);

    // Move/copy tracked.
    CHECK(movePresetTracked(pools, "Color", 3, "Color", 10, &refs, &meta).ok);
    CHECK(!pools.find("Color", 3) && pools.find("Color", 10));
    CHECK(refs.isReferenced("Color", 10));
    CHECK(!movePresetTracked(pools, "Color", 10, "Color", 2, &refs, &meta).ok);
    CHECK(copyPresetTracked(pools, "Color", 10, "All", 1, &meta).ok);
    CHECK(pools.find("All", 1) && meta.get("All", 1).pinned);
    CHECK(meta.get("All", 1).useCount == 0);

    // Duplicate range: overlapping destinations use the snapshot.
    prog3::PresetPools pools2;
    CHECK(store(pools2, reg, makePreset(1, "One", {{1, {{"red", 1.0}}}})));
    CHECK(store(pools2, reg, makePreset(2, "Two", {{1, {{"green", 1.0}}}})));
    CHECK(!duplicateRange(pools2, "Color", {1, 2}, 1).ok);   // dest occupied
    CHECK(duplicateRange(pools2, "Color", {1, 2}, 1, nullptr, true).ok);
    CHECK(pools2.find("Color", 2)->name == "One");   // old slot 1, no cascade
    CHECK(pools2.find("Color", 3)->name == "Two");
    CHECK(!duplicateRange(pools2, "Color", {1, 2}, 0).ok);
    CHECK(!duplicateRange(pools2, "Color", {1, 2}, -5, nullptr, true).ok);

    // Delete range skips locked/referenced unless forced.
    pools2.setLocked("Color", 2, true);
    PresetReferences refs2;
    CHECK(refs2.add({"cue", "1", "Color", 3, ""}));
    BatchReport deleted = deleteRange(pools2, "Color", {1, 3}, &refs2);
    CHECK(deleted.affected == 1 && deleted.skipped == 2);
    CHECK(deleteRange(pools2, "Color", {1, 3}, &refs2, nullptr, true).affected == 2);
    CHECK(pools2.size("Color") == 0 && refs2.size() == 0);
}

// ------------------------------------------------------------------ groups
static std::vector<FixtureInfo> makeCatalog() {
    std::vector<FixtureInfo> catalog;
    auto add = [&](int id, std::string name, std::string type,
                   std::set<std::string> tags, int universe, int address,
                   double x, double y) {
        FixtureInfo info;
        info.id = id; info.name = std::move(name); info.type = std::move(type);
        info.tags = std::move(tags); info.universe = universe;
        info.address = address; info.x = x; info.y = y;
        catalog.push_back(std::move(info));
    };
    add(1, "Front Wash L", "wash", {"front"}, 1, 1, -3, 4);
    add(2, "Front Wash R", "wash", {"front"}, 1, 21, 3, 4);
    add(3, "Back Spot L", "spot", {"back"}, 1, 41, -2, -4);
    add(4, "Back Spot R", "spot", {"back"}, 1, 61, 2, -4);
    add(5, "Beam 1", "beam", {"fx"}, 2, 1, -1, 0);
    add(6, "Beam 2", "beam", {"fx"}, 2, 21, 1, 0);
    add(7, "Beam 3", "beam", {"fx", "front"}, 2, 41, 0, 2);
    add(8, "House", "wash", {"house"}, 3, 1, 0, 8);
    return catalog;
}
static ExtGroup makeGroup(int id, std::string name, std::vector<int> fixtures) {
    ExtGroup g;
    g.id = id;
    g.name = std::move(name);
    g.fixtures = std::move(fixtures);
    return g;
}

static void testSmartAndNestedGroups() {
    GroupBook book;
    book.setCatalog(makeCatalog());
    CHECK(evaluateSmart(SmartRule::typeIs("WASH"), book.catalog()) ==
          std::vector<int>({1, 2, 8}));
    CHECK(evaluateSmart(SmartRule::allOf({SmartRule::typeIs("wash"),
                                          SmartRule::tagHas("front")}),
                        book.catalog()) == std::vector<int>({1, 2}));
    CHECK(evaluateSmart(SmartRule::anyOf({SmartRule::typeIs("spot"),
                                          SmartRule::idRange(8, 8)}),
                        book.catalog()) == std::vector<int>({3, 4, 8}));
    CHECK(evaluateSmart(SmartRule::negate(SmartRule::universeIs(1)),
                        book.catalog()) == std::vector<int>({5, 6, 7, 8}));
    CHECK(evaluateSmart(SmartRule::zone(-3, 0, 0, 5), book.catalog()) ==
          std::vector<int>({1, 5, 7}));
    CHECK(evaluateSmart(SmartRule::nameContains("beam"), book.catalog()) ==
          std::vector<int>({5, 6, 7}));
    CHECK(evaluateSmart(SmartRule::addressRange(40, 61), book.catalog()) ==
          std::vector<int>({3, 4, 7}));
    CHECK(evaluateSmart(SmartRule::none(), book.catalog()).empty());
    CHECK(evaluateSmart(SmartRule::all(), book.catalog()).size() == 8);

    ExtGroup smart = makeGroup(10, "All Beams", {});
    smart.smart = SmartRule::typeIs("beam");
    CHECK(book.add(smart));
    CHECK(book.flatten(10) == std::vector<int>({5, 6, 7}));

    CHECK(book.add(makeGroup(1, "Front", {1, 2, 2, -1})));  // deduped
    CHECK(book.find(1)->fixtures == std::vector<int>({1, 2}));
    CHECK(!book.add(makeGroup(2, "front", {3})));            // name collision
    ExtGroup parent = makeGroup(2, "All Wash+Beam", {8});
    parent.childGroups = {1, 10};
    CHECK(book.add(parent));
    CHECK(book.flatten(2) == std::vector<int>({8, 1, 2, 5, 6, 7}));
    CHECK(book.depthOf(2) == 1 && book.depthOf(1) == 0);
    CHECK(book.containsFixture(2, 6) && !book.containsFixture(2, 3));
    CHECK(book.groupsForFixture(1) == std::vector<int>({1, 2}));
    CHECK(book.validate().empty());

    // Frozen guard + rename collision.
    CHECK(book.setFrozen(1, true));
    CHECK(!book.remove(1));
    CHECK(!book.add(makeGroup(1, "Front", {9}), true));
    CHECK(book.setFrozen(1, false));
    CHECK(!book.rename(1, "All Beams"));
    CHECK(book.rename(1, "Front Wash"));

    // Cycle: flatten terminates, validate reports it.
    ExtGroup cycA = makeGroup(20, "CycA", {1});
    cycA.childGroups = {21};
    ExtGroup cycB = makeGroup(21, "CycB", {2});
    cycB.childGroups = {20, 99};
    CHECK(book.add(cycA));
    CHECK(book.add(cycB));
    CHECK(book.flatten(20) == std::vector<int>({1, 2}));
    auto problems = book.validate();
    CHECK(problems.size() == 3);  // cycle x2 + missing child 99
    CHECK(book.remove(20) && book.remove(21));

    // Recall modes.
    Selection selection;
    CHECK(book.recall(2, selection));
    CHECK(selection.ids() == std::vector<int>({8, 1, 2, 5, 6, 7}));
    CHECK(book.recall(1, selection, RecallMode::Remove));
    CHECK(selection.ids() == std::vector<int>({8, 5, 6, 7}));
    CHECK(!book.recall(999, selection));

    // prog2 interop.
    prog2::GroupStore store;
    book.exportTo(store);
    CHECK(store.find(2) && store.find(2)->fixtures.size() == 6);
    GroupBook imported;
    imported.importFrom(store);
    CHECK(imported.flatten(10) == std::vector<int>({5, 6, 7}));
    CHECK(imported.nextFreeId() == std::optional<int>(3));
}

static void testGroupOpsAndExpression() {
    GroupBook book;
    book.setCatalog(makeCatalog());
    CHECK(book.add(makeGroup(1, "A", {1, 2, 3})));
    CHECK(book.add(makeGroup(2, "B", {3, 4})));
    CHECK(book.add(makeGroup(3, "C", {3, 5})));

    std::string error;
    auto expr = evaluateGroupExpression(book, "1 + 2 & 3", &error);
    CHECK(expr && *expr == std::vector<int>({1, 2, 3}));  // & binds tighter
    expr = evaluateGroupExpression(book, "(1 + 2) & 3", &error);
    CHECK(expr && *expr == std::vector<int>({3}));
    expr = evaluateGroupExpression(book, "[A] - [B]", &error);
    CHECK(expr && *expr == std::vector<int>({1, 2}));
    CHECK(!evaluateGroupExpression(book, "1 +", &error) && !error.empty());
    CHECK(!evaluateGroupExpression(book, "77", &error));
    CHECK(!evaluateGroupExpression(book, "[Nope]", &error));
    CHECK(!evaluateGroupExpression(book, "1 2", &error));

    CHECK(book.derive(4, "A minus B", 1, 2, prog2::GroupOp::Difference).ok);
    CHECK(book.flatten(4) == std::vector<int>({1, 2}));
    CHECK(book.merge({1, 2, 3}, 5, "Merged").ok);
    CHECK(book.flatten(5) == std::vector<int>({1, 2, 3, 4, 5}));
    CHECK(book.interleave(1, 2, 6, "Interleaved").ok);
    CHECK(book.flatten(6) == std::vector<int>({1, 3, 2, 4}));

    CHECK(book.add(makeGroup(7, "Six", {1, 2, 3, 4, 5, 6})));
    BatchReport split = book.split(7, SplitMode::OddEven, 20, "OE");
    CHECK(split.ok && split.affected == 2);
    CHECK(book.flatten(split.remap.at(1)) == std::vector<int>({1, 3, 5}));
    CHECK(book.flatten(split.remap.at(2)) == std::vector<int>({2, 4, 6}));
    split = book.split(7, SplitMode::Blocks, 30, "Block", 2);
    CHECK(split.affected == 3);
    CHECK(book.flatten(split.remap.at(3)) == std::vector<int>({5, 6}));
    split = book.split(7, SplitMode::Wings, 40, "Wing");
    CHECK(book.flatten(split.remap.at(1)) == std::vector<int>({1, 2, 3}));
    CHECK(book.flatten(split.remap.at(2)) == std::vector<int>({6, 5, 4}));
    split = book.split(7, SplitMode::Halves, 50, "Half");
    CHECK(book.flatten(split.remap.at(2)) == std::vector<int>({4, 5, 6}));
    CHECK(!book.split(999, SplitMode::Blocks, 60, "X").ok);
    // Split onto a taken id skips forward.
    split = book.split(7, SplitMode::Halves, 1, "Skip");
    CHECK(split.ok && split.remap.at(1) > 7);

    // Reorder by catalogue keys.
    CHECK(book.add(makeGroup(60, "Order", {2, 1, 8, 5})));
    CHECK(book.reorderFixtures(60, GroupReorder::PositionX));
    CHECK(book.find(60)->fixtures == std::vector<int>({1, 5, 8, 2}));
    CHECK(book.reorderFixtures(60, GroupReorder::Name));
    CHECK(book.find(60)->fixtures == std::vector<int>({5, 1, 2, 8}));
    CHECK(book.reorderFixtures(60, GroupReorder::Reverse));
    CHECK(book.find(60)->fixtures == std::vector<int>({8, 2, 1, 5}));
    CHECK(book.reorderFixtures(60, GroupReorder::IdAsc));
    std::vector<int> before = book.find(60)->fixtures;
    CHECK(book.reorderFixtures(60, GroupReorder::Shuffle, 42));
    std::vector<int> shuffled = book.find(60)->fixtures;
    CHECK(book.reorderFixtures(60, GroupReorder::IdAsc));
    CHECK(book.reorderFixtures(60, GroupReorder::Shuffle, 42));
    CHECK(book.find(60)->fixtures == shuffled);   // deterministic
    std::sort(shuffled.begin(), shuffled.end());
    CHECK(shuffled == before);                   // still a permutation
}

static void testGroupMasters() {
    GroupBook book;
    CHECK(book.add(makeGroup(1, "ScaleHalf", {1, 2})));
    CHECK(book.add(makeGroup(2, "Inhibit", {2, 3})));
    CHECK(book.add(makeGroup(3, "Add", {4})));
    CHECK(book.setMaster(1, true, MasterMode::Scale, 0.5));
    CHECK(book.setMaster(2, true, MasterMode::Inhibit, 0.3));
    CHECK(book.setMaster(3, true, MasterMode::Additive, 0.25));
    ResolvedMap resolved;
    resolved[1]["dimmer"] = {0.8, prog2::ValueLayer::Programmer, ""};
    resolved[2]["dimmer"] = {0.8, prog2::ValueLayer::Programmer, ""};
    resolved[3]["dimmer"] = {0.8, prog2::ValueLayer::Programmer, ""};
    book.applyMasters(resolved);
    CHECK_NEAR(resolved[1]["dimmer"].value, 0.4);          // scaled
    CHECK_NEAR(resolved[2]["dimmer"].value, 0.3);          // scaled then capped
    CHECK_NEAR(resolved[3]["dimmer"].value, 0.3);          // capped
    CHECK_NEAR(resolved[4]["dimmer"].value, 0.25);         // additive creates
    CHECK(resolved[4]["dimmer"].layerName == "group-master:Add");

    // Flash overrides the level; disabled masters do nothing.
    CHECK(book.setFlash(1, true));
    ResolvedMap flashed;
    flashed[1]["dimmer"] = {0.8, prog2::ValueLayer::Programmer, ""};
    book.applyMasters(flashed);
    CHECK_NEAR(flashed[1]["dimmer"].value, 0.8);
    CHECK(book.setMaster(1, false, MasterMode::Scale, 0.0));
    CHECK(book.setFlash(1, false));
    ResolvedMap untouched;
    untouched[1]["dimmer"] = {0.8, prog2::ValueLayer::Programmer, ""};
    book.applyMasters(untouched);
    CHECK_NEAR(untouched[1]["dimmer"].value, 0.8);
    CHECK(masterModeFromName("inhibit") == MasterMode::Inhibit);
    CHECK(!masterModeFromName("bogus"));
}

// ----------------------------------------------------------- selection grid
static void testGridPlacementAndTraversal() {
    SelectionGrid grid;
    grid.autoLayout({1, 2, 3, 4, 5, 6, 7, 8, 9}, 3);
    CHECK(grid.rows() == 3 && grid.columns() == 3);
    CHECK(grid.cellOf(5) == std::optional<GridCell>(GridCell{1, 1}));
    CHECK(grid.fixtureAt({2, 2}) == std::optional<int>(9));
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({1, 2, 3, 4, 5, 6, 7, 8, 9}));
    CHECK(grid.order(Traversal::ColumnMajor) ==
          std::vector<int>({1, 4, 7, 2, 5, 8, 3, 6, 9}));
    CHECK(grid.order(Traversal::SerpentineRows) ==
          std::vector<int>({1, 2, 3, 6, 5, 4, 7, 8, 9}));
    CHECK(grid.order(Traversal::SerpentineColumns) ==
          std::vector<int>({1, 4, 7, 8, 5, 2, 3, 6, 9}));
    CHECK(grid.order(Traversal::ReverseRowMajor) ==
          std::vector<int>({9, 8, 7, 6, 5, 4, 3, 2, 1}));
    CHECK(grid.order(Traversal::Diagonal) ==
          std::vector<int>({1, 2, 4, 3, 5, 7, 6, 8, 9}));
    CHECK(grid.order(Traversal::Spiral) ==
          std::vector<int>({1, 2, 3, 6, 9, 8, 7, 4, 5}));
    CHECK(grid.order(Traversal::Checkerboard) ==
          std::vector<int>({1, 3, 5, 7, 9, 2, 4, 6, 8}));
    CHECK(grid.order(Traversal::RadialIn).front() == 5);
    CHECK(grid.order(Traversal::RadialOut).back() == 5);
    auto sweep = grid.order(Traversal::AngleSweep);
    CHECK(std::vector<int>(sweep.begin(), sweep.begin() + 5) ==
          std::vector<int>({6, 3, 2, 1, 4}));
    CHECK(traversalFromName("spiral") == Traversal::Spiral);
    CHECK(!traversalFromName("bogus"));

    // Spatial queries.
    CHECK(grid.rectangle({0, 1}, {1, 2}) == std::vector<int>({2, 3, 5, 6}));
    CHECK(grid.rectangle({1, 2}, {0, 1}) == std::vector<int>({2, 3, 5, 6}));
    CHECK(grid.rowFixtures(1) == std::vector<int>({4, 5, 6}));
    CHECK(grid.columnFixtures(0) == std::vector<int>({1, 4, 7}));
    CHECK(grid.diagonalFixtures() == std::vector<int>({1, 5, 9}));
    CHECK(grid.diagonalFixtures(true) == std::vector<int>({3, 5, 7}));
    CHECK(grid.ring({1, 1}, 1) == std::vector<int>({1, 2, 3, 4, 6, 7, 8, 9}));
    CHECK(grid.ring({1, 1}, 0) == std::vector<int>({5}));
    CHECK(grid.neighbours(5) == std::vector<int>({1, 2, 3, 4, 6, 7, 8, 9}));
    CHECK(grid.neighbours(5, false) == std::vector<int>({2, 4, 6, 8}));
    CHECK(grid.neighbours(1, false) == std::vector<int>({2, 4}));
    CHECK(grid.checkerboard(0) == std::vector<int>({1, 3, 5, 7, 9}));
    CHECK(grid.checkerboard(1) == std::vector<int>({2, 4, 6, 8}));

    // Placement collisions / swap / move.
    CHECK(!grid.place(10, {0, 0}));
    CHECK(grid.place(1, {2, 2}, true));        // 1 and 9 trade cells
    CHECK(grid.cellOf(1) == std::optional<GridCell>(GridCell{2, 2}));
    CHECK(grid.cellOf(9) == std::optional<GridCell>(GridCell{0, 0}));
    CHECK(grid.place(1, {0, 0}, true));        // trade back
    CHECK(!grid.moveFixture(1, -1, 0));
    // Wrap target (2,0) is occupied by 7: without swap the move fails
    // and nothing changes.
    CHECK(!grid.moveFixture(1, -1, 0, false, true));
    CHECK(grid.cellOf(1) == std::optional<GridCell>(GridCell{0, 0}));
    CHECK(grid.moveFixture(1, -1, 0, true, true));    // wrap + swap with 7
    CHECK(grid.cellOf(1) == std::optional<GridCell>(GridCell{2, 0}));
    CHECK(grid.cellOf(7) == std::optional<GridCell>(GridCell{0, 0}));
    CHECK(grid.placedCount() == 9);
}

static void testGridLayoutTransforms() {
    SelectionGrid grid;
    grid.autoLayout({1, 2, 3, 4, 5, 6}, 3, true);   // serpentine layout
    CHECK(grid.cellOf(4) == std::optional<GridCell>(GridCell{1, 2}));
    CHECK(grid.cellOf(6) == std::optional<GridCell>(GridCell{1, 0}));

    grid.autoLayout({1, 2, 3, 4, 5, 6}, 3);
    grid.flipHorizontal();
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({3, 2, 1, 6, 5, 4}));
    grid.flipHorizontal();
    grid.flipVertical();
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({4, 5, 6, 1, 2, 3}));
    grid.flipVertical();
    grid.rotate90(true);
    CHECK(grid.rows() == 3 && grid.columns() == 2);
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({4, 1, 5, 2, 6, 3}));
    grid.rotate90(false);
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({1, 2, 3, 4, 5, 6}));
    grid.transpose();
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({1, 4, 2, 5, 3, 6}));
    grid.transpose();
    grid.shift(0, 1, true);                    // columns wrap
    CHECK(grid.order(Traversal::RowMajor) ==
          std::vector<int>({3, 1, 2, 6, 4, 5}));

    // Layout from stage positions: y descending becomes rows.
    SelectionGrid staged;
    staged.layoutFromPositions(makeCatalog());
    CHECK(staged.cellOf(8) == std::optional<GridCell>(GridCell{0, 3}));  // house, top
    CHECK(staged.cellOf(1)->row == 1 && staged.cellOf(1)->col == 0);
    CHECK(staged.cellOf(2)->row == 1);
    CHECK(staged.cellOf(3)->row == staged.rows() - 1);   // back row last
    CHECK(staged.placedCount() == 8);
}

static void testGridSelectionCursorHistory() {
    SelectionGrid grid;
    grid.autoLayout({1, 2, 3, 4, 5, 6, 7, 8, 9}, 3);
    grid.selectRectangle({0, 0}, {1, 1});
    CHECK(grid.selection() == std::vector<int>({1, 2, 4, 5}));
    grid.selectRow(2, RecallMode::Add);
    CHECK(grid.selection() == std::vector<int>({1, 2, 4, 5, 7, 8, 9}));
    grid.selectColumn(0, RecallMode::Remove);
    CHECK(grid.selection() == std::vector<int>({2, 5, 8, 9}));
    grid.invertSelection();
    CHECK(grid.selection() == std::vector<int>({1, 3, 4, 6, 7}));
    grid.reorderSelection(Traversal::ColumnMajor);
    CHECK(grid.selection() == std::vector<int>({1, 4, 7, 3, 6}));
    CHECK(grid.undoSelection());
    CHECK(grid.selection() == std::vector<int>({1, 3, 4, 6, 7}));
    CHECK(grid.redoSelection());
    CHECK(grid.selection() == std::vector<int>({1, 4, 7, 3, 6}));
    grid.clearSelection();
    CHECK(grid.selection().empty() && grid.canUndoSelection());
    CHECK(grid.undoSelection());
    CHECK(grid.selectionSize() == 5);

    // Cursor + anchor extend + toggle.
    grid.clearSelection();
    grid.setCursor({0, 0}, true);
    CHECK(grid.moveCursor(1, 2) == GridCell({1, 2}));
    grid.extendSelectionToCursor();
    CHECK(grid.selection() == std::vector<int>({1, 2, 3, 4, 5, 6}));
    CHECK(grid.moveCursor(0, 1, false, true) == GridCell({1, 0}));  // wrap
    CHECK(grid.moveCursor(0, -1) == GridCell({1, 0}));              // clamp
    grid.setCursor({2, 2});
    CHECK(grid.toggleCursorFixture());
    CHECK(grid.isSelected(9));
    CHECK(grid.toggleCursorFixture());
    CHECK(!grid.isSelected(9));

    // Skip-empty cursor movement over a sparse grid.
    SelectionGrid sparse;
    CHECK(sparse.place(1, {0, 0}));
    CHECK(sparse.place(2, {0, 3}));
    CHECK(sparse.place(3, {2, 0}));
    sparse.setCursor({0, 0});
    CHECK(sparse.moveCursor(0, 1, true) == GridCell({0, 3}));
    CHECK(sparse.moveCursor(0, 1, true) == GridCell({0, 3}));  // stays
    sparse.setCursor({0, 0});
    CHECK(sparse.moveCursor(1, 0, true) == GridCell({2, 0}));

    // Subselection partitions.
    SelectionGrid sub;
    sub.autoLayout({1, 2, 3, 4, 5, 6}, 3);
    sub.selectAll();
    sub.setPartition(SelectionGrid::Partition::Blocks, 2);
    CHECK(sub.blocks().size() == 3);
    CHECK(sub.activeBlockIds() == std::vector<int>({1, 2}));
    CHECK(sub.nextBlock() == std::vector<int>({3, 4}));
    CHECK(sub.nextBlock(false) == std::vector<int>({1, 2}));
    sub.setPartition(SelectionGrid::Partition::Wings);
    CHECK(sub.blocks() == std::vector<std::vector<int>>({{1, 6}, {2, 5}, {3, 4}}));
    sub.setPartition(SelectionGrid::Partition::OddEven);
    CHECK(sub.blocks() == std::vector<std::vector<int>>({{1, 3, 5}, {2, 4, 6}}));
    CHECK(sub.setActiveBlock(1));
    CHECK(sub.commitActiveBlock());
    CHECK(sub.selection() == std::vector<int>({2, 4, 6}));
    CHECK(sub.undoSelection());
    CHECK(sub.selection() == std::vector<int>({1, 2, 3, 4, 5, 6}));
}

// ------------------------------------------------------------------ facade
static void testFacade() {
    Prog4Desk desk;
    desk.groups.setCatalog(makeCatalog());
    CHECK(desk.groups.add(makeGroup(1, "Front", {1, 2})));
    ExtGroup beams = makeGroup(2, "Beams", {});
    beams.smart = SmartRule::typeIs("beam");
    CHECK(desk.groups.add(beams));
    desk.grid.autoLayout({1, 2, 3, 4, 5, 6, 7, 8}, 4);

    // Group recall drives desk + grid selection, one undo step.
    CHECK(desk.recallGroup(1));
    CHECK(desk.prog3.desk.activeProgrammer().selection().ids() ==
          std::vector<int>({1, 2}));
    CHECK(desk.grid.selection() == std::vector<int>({1, 2}));
    CHECK(desk.recallGroupExpression("[Front] + [Beams]"));
    CHECK(desk.prog3.desk.activeProgrammer().selection().ids() ==
          std::vector<int>({1, 2, 5, 6, 7}));
    std::string error;
    CHECK(!desk.recallGroupExpression("[Nope]", RecallMode::Replace, &error));
    CHECK(!error.empty());
    CHECK(desk.prog3.desk.activeProgrammer().undo());
    CHECK(desk.prog3.desk.activeProgrammer().selection().ids() ==
          std::vector<int>({1, 2}));

    // Grid selection applies to the desk.
    desk.grid.selectRectangle({0, 0}, {0, 3});
    desk.applyGridSelection();
    CHECK(desk.prog3.desk.activeProgrammer().selection().ids() ==
          std::vector<int>({1, 2, 3, 4}));

    // Store / recall with usage tracking.
    desk.prog3.desk.setAttribute("red", 1.0);
    prog3::PresetStoreOptions opts;
    opts.name = "Hero Red";
    CHECK(desk.storePreset("Color", 3, opts).ok);
    CHECK(desk.poolView("Color").cursorSlot() == 3);
    desk.prog3.desk.activeProgrammer().clearValues();
    auto recalled = desk.recallPreset("Color", 3);
    CHECK(recalled.ok && recalled.applied == 4);
    CHECK(desk.presetMeta.get("Color", 3).useCount == 1);
    CHECK(desk.poolView("color").lastRecalled() == std::optional<int>(3));
    CHECK(desk.tick() == 1);

    // Referenced preset refuses delete through the facade too.
    CHECK(desk.presetRefs.add({"cue", "1", "Color", 3, ""}));
    CHECK(!desk.deletePreset("Color", 3).ok);
    CHECK(desk.movePreset("Color", 3, "Color", 8).ok);
    CHECK(desk.presetRefs.isReferenced("Color", 8));
    CHECK(desk.compactPool("Color", 1).ok);
    CHECK(desk.prog3.presets.find("Color", 1));
    CHECK(desk.presetRefs.isReferenced("Color", 1));

    // Resolution: group master scales, park still wins over the master.
    Prog4Desk out;
    CHECK(out.groups.add(makeGroup(1, "All", {1, 2})));
    CHECK(out.groups.setMaster(1, true, MasterMode::Scale, 0.5));
    out.prog3.desk.activeProgrammer().select({1, 2});
    out.prog3.desk.setAttribute("dimmer", 0.8);
    CHECK(out.prog3.desk.park.parkAttribute(1, "dimmer", 0.9));
    ValueMap values = out.outputValues();
    CHECK_NEAR(values[1]["dimmer"], 0.9);   // parked, master cannot touch it
    CHECK_NEAR(values[2]["dimmer"], 0.4);   // scaled by the master
}

static void testPersistence() {
    Prog4Desk desk;
    desk.groups.setCatalog(makeCatalog());
    ExtGroup beams = makeGroup(2, "Beams", {});
    beams.smart = SmartRule::allOf({SmartRule::typeIs("beam"),
                                    SmartRule::negate(SmartRule::idRange(7, 7))});
    beams.color = "#22d3ee";
    beams.masterEnabled = true;
    beams.masterMode = MasterMode::Inhibit;
    beams.masterLevel = 0.6;
    CHECK(desk.groups.add(beams));
    CHECK(desk.groups.add(makeGroup(1, "Front \"quoted\"", {1, 2})));
    desk.grid.autoLayout({1, 2, 3, 4, 5, 6, 7, 8}, 4);
    desk.grid.select({5, 6});
    desk.grid.setCursor({1, 2});
    desk.prog3.desk.activeProgrammer().select({1, 2});
    desk.prog3.desk.setAttribute("red", 1.0);
    CHECK(desk.storePreset("Color", 4).ok);
    CHECK(desk.recallPreset("Color", 4).ok);
    desk.presetMeta.setPinned("Color", 4, true);
    desk.presetMeta.setNotes("Color", 4, "line1\nline2");
    CHECK(desk.presetRefs.add({"cue", "2.5", "Color", 4, "intro"}));
    desk.poolView("Color").layout = PoolLayout{5, 4, false};
    desk.poolView("Color").goToSlot(4);

    std::string json = desk.toJson();
    Prog4Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    if (!error.empty()) std::cerr << "json error: " << error << "\n";
    CHECK(restored.groups.flatten(2) == std::vector<int>({5, 6}));
    CHECK(restored.groups.find(1)->name == "Front \"quoted\"");
    CHECK(restored.groups.find(2)->masterMode == MasterMode::Inhibit);
    CHECK_NEAR(restored.groups.find(2)->masterLevel, 0.6);
    CHECK(restored.groups.catalog().size() == 8);
    CHECK(restored.grid.placedCount() == 8);
    CHECK(restored.grid.selection() == std::vector<int>({5, 6}));
    CHECK(restored.grid.cursor() == GridCell({1, 2}));
    CHECK(restored.prog3.presets.find("Color", 4));
    CHECK(restored.presetMeta.get("Color", 4).pinned);
    CHECK(restored.presetMeta.get("Color", 4).notes == "line1\nline2");
    CHECK(restored.presetMeta.get("Color", 4).useCount == 1);
    CHECK(restored.presetRefs.isReferenced("Color", 4));
    const PresetPoolView* view = restored.findPoolView("color");
    CHECK(view && view->layout.columns == 5 && !view->layout.wrapCursor);
    CHECK(view && view->cursorSlot() == 4);
    CHECK(view && view->lastRecalled() == std::optional<int>(4));
    CHECK(restored.tick() == desk.tick());
    CHECK(restored.toJson() == json);   // stable round-trip

    // Malformed input mutates nothing.
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(restored.groups.flatten(2) == std::vector<int>({5, 6}));
    CHECK(!restored.fromJson("{\"version\":4}", &error));  // no prog3 state
    CHECK(restored.prog3.presets.find("Color", 4));
}


// ------------------------------------------------- S11.01 pool + S08.04 sheet
static void testPoolSheetModels() {
    namespace core = lumen::core;
    Prog4Desk desk;
    auto& prog = desk.prog3.desk.activeProgrammer();
    prog.select({1, 2});
    prog.setAttribute("dimmer", 0.75);
    prog.setAttribute("red", 1.0);
    PresetPoolModel pool(desk);
    pool.setPool("All");
    pool.setLayout({4, 2, true});
    prog3::PresetStoreOptions opt; opt.name = "Warm Look"; opt.tag = "intro";
    CHECK(pool.store(1, opt).ok);
    CHECK(pool.cell(1) && pool.cell(1)->occupied && pool.cell(1)->name == "Warm Look");
    CHECK(pool.cells().size() == 8);
    // Second preset + paging/search ranking.
    prog.setAttribute("dimmer", 0.25);
    opt.name = "Cold Wash"; opt.tag = "verse";
    CHECK(pool.store(9, opt).ok);
    CHECK(pool.pageCount() == 2);
    CHECK(pool.goToPage(0) && pool.nextPage() && pool.page() == 1 && pool.cursorSlot() == 9);
    CHECK(pool.previousPage() && pool.page() == 0);
    auto hits = pool.search("warm");
    CHECK(hits.size() == 1 && hits[0].slot == 1 && hits[0].score >= 80);
    CHECK(pool.searchAll("wash").size() == 1);
    auto page = pool.searchPage("", 1, 1);
    CHECK(page.total == 2 && page.pageCount == 2 && page.hits.size() == 1);
    CHECK(pool.setPinned(9, true).ok);
    CHECK(pool.search("")[0].slot == 9);  // pinned first
    // Update from programmer, rename, duplicate, lock guard, delete+undo/redo.
    prog.setAttribute("dimmer", 0.5);
    CHECK(pool.update(1).ok);
    CHECK(desk.prog3.presets.find("All", 1)->values.at(1).at("dimmer") == 0.5);
    CHECK(pool.rename(1, "Warm Finale").ok);
    auto dup = pool.duplicate(1);
    CHECK(dup.ok && desk.prog3.presets.find("All", 2));
    CHECK(pool.setLocked(2, true).ok);
    CHECK(!pool.remove(2).ok);                    // locked refuses
    CHECK(pool.setLocked(2, false).ok);
    CHECK(pool.remove(2).ok && !desk.prog3.presets.find("All", 2));
    CHECK(pool.canUndo() && pool.undo() && desk.prog3.presets.find("All", 2));
    CHECK(pool.canRedo() && pool.redo() && !desk.prog3.presets.find("All", 2));
    CHECK(pool.undo());                            // restore for recall below
    // Recall is a programmer undo step; apply renders to virtual DMX.
    core::PatchManager patch;
    CHECK(patch.addProfile(core::makeRgbwProfile()).ok);
    CHECK(patch.patch({1, "Wash 1", "generic-rgbw", "5ch", 1, 1}).ok);
    CHECK(patch.patch({2, "Wash 2", "generic-rgbw", "5ch", 1, 6}).ok);
    core::DmxEngine engine;
    engine.addUniverse(1);
    prog.clearValues();
    auto applied = pool.applyToDmx(1, patch, engine);
    CHECK(applied.ok() && applied.render.channelsWritten >= 4);
    CHECK(engine.effectiveValue(1, 1) == 128);     // dimmer 0.5 -> 128
    CHECK(engine.effectiveValue(1, 2) == 255);     // red 1.0
    CHECK(pool.lastRecalled() == std::optional<int>(1));
    CHECK(prog.canUndo() && prog.undo());          // recall undone
    CHECK(!prog.value(1, "dimmer").has_value());
    CHECK(prog.redo());
    // Fixture sheet: live values from engine snapshot + provenance.
    FixtureSheetModel sheet(desk, patch);
    sheet.rebuild();
    sheet.refreshFromEngine(engine);
    CHECK(sheet.size() == 2);
    CHECK(sheet.row(1) && sheet.row(1)->cell("dimmer"));
    CHECK_NEAR(sheet.row(1)->dimmer(), 128.0 / 255.0);
    CHECK(sheet.row(1)->cell("dimmer")->percentText() == "50%");
    CHECK(sheet.row(1)->cell("dimmer")->programmer.has_value());
    CHECK(sheet.stats().active == 2);
    CHECK(!sheet.columns().empty() && sheet.columns()[0] == "dimmer");
    SheetFilter f; f.needle = "wash 2";
    CHECK(sheet.rows(f).size() == 1 && sheet.rows(f)[0].id == 2);
    f.needle = "1.6";                              // universe.address
    CHECK(sheet.rows(f).size() == 1 && sheet.rows(f)[0].id == 2);
    CHECK(sheet.page(SheetFilter{}, SheetSort::DimmerDesc, 0, 1).total == 2);
    // Changed-cell tracking between refreshes.
    engine.setChannel("programmer", 1, 1, 255, core::MergeMode::Ltp);
    sheet.refreshFromEngine(engine);
    CHECK(sheet.stats().changedCells >= 1);
    CHECK(sheet.row(1)->cell("dimmer")->changed);
    // Selection sync both ways (sheet -> desk programmer, desk -> sheet).
    CHECK(sheet.tapRow(2));
    CHECK(prog.selection().ids() == std::vector<int>({2}));
    CHECK(sheet.tapRow(1, true));
    CHECK(sheet.selection() == std::vector<int>({2, 1}));
    CHECK(prog.selection().ids() == std::vector<int>({2, 1}));
    prog.select({1});
    sheet.syncFromDesk();
    CHECK(sheet.selection() == std::vector<int>({1}));
    CHECK(sheet.selectRange(1, 2));
    CHECK(sheet.selection() == std::vector<int>({1, 2}));
    sheet.clearSelection();
    CHECK(prog.selection().empty());
    // AI hooks: preview mutates nothing, apply is validated + logged.
    AiIntent intent; intent.kind = AiIntent::Kind::SelectFixtures;
    intent.needle = "wash"; intent.confidence = 0.9;
    intent.rationale = "select washes";
    CHECK(sheet.aiPreview(intent).valid && sheet.selection().empty());
    CHECK(sheet.aiApply(intent).ok && sheet.selection().size() == 2);
    sheet.aiTeach(intent, true);
    CHECK(sheet.aiLog().size() == 2);
    AiIntent bad; bad.kind = AiIntent::Kind::Delete; bad.pool = "All";
    bad.slot = 999; bad.confidence = 0.5;
    CHECK(!pool.aiPreview(bad).valid && !pool.aiApply(bad).ok);
    CHECK(pool.aiRead().find("Warm Finale") != std::string::npos);
    CHECK(sheet.aiRead().find("fixtures=2") != std::string::npos);
}

int main() {
    testPoolLayoutAndView();
    testMetaRefsFilterStats();
    testPresetTransforms();
    testPresetBatch();
    testSmartAndNestedGroups();
    testGroupOpsAndExpression();
    testGroupMasters();
    testGridPlacementAndTraversal();
    testGridLayoutTransforms();
    testGridSelectionCursorHistory();
    testFacade();
    testPersistence();
    testPoolSheetModels();
    std::cout << "prog4: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}
