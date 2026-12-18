// Fixture depth-7 tests (lumen::fix7). Standalone build: see README.md.
#include "lumen/fix7/fix7.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::fix7;
namespace fixtures = lumen::fixtures;

static int g_checks = 0, g_fails = 0;
#define CHECK(...)                                                        \
    do {                                                                  \
        ++g_checks;                                                       \
        if (!(__VA_ARGS__)) {                                             \
            ++g_fails;                                                    \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #__VA_ARGS__); \
        }                                                                 \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
template <typename T>
static bool contains(const std::vector<T>& v, const T& x) {
    return std::find(v.begin(), v.end(), x) != v.end();
}
static bool anyContains(const std::vector<std::string>& v, const std::string& sub) {
    for (const auto& s : v)
        if (s.find(sub) != std::string::npos) return true;
    return false;
}

// ------------------------------------------------------------ fixture rig
static fixtures::ChannelFunction fn(const std::string& type, int lo, int hi) {
    fixtures::ChannelFunction f;
    f.type = type;
    f.dmxRange = {lo, hi};
    return f;
}
static void add(fixtures::FixtureDefinition& def, fixtures::Mode& mode,
                const std::string& key, const std::string& attr,
                std::vector<fixtures::ChannelFunction> functions,
                const std::string& fineOf = "") {
    fixtures::Channel ch;
    ch.key = key;
    ch.attribute = attr;
    ch.functions = std::move(functions);
    ch.fineOf = fineOf;
    def.channels[key] = ch;
    mode.channels.push_back(key);
}

// Spot, 12 slots: 1 Dimmer 2 Shutter 3 Pan 4 PanFine 5 Tilt 6 PanTiltSpeed
// 7 Red 8 ColorWheel 9 Gobo 10 Zoom 11 Maintenance 12 (empty)
static fixtures::FixtureDefinition spot() {
    fixtures::FixtureDefinition def;
    def.manufacturer = "Acme";
    def.model = "Spot 200";
    fixtures::Mode mode;
    mode.name = "Standard";
    add(def, mode, "Dimmer", "Dimmer", {fn("Intensity", 0, 255)});
    auto closed = fn("ShutterStrobe", 0, 15);
    closed.shutterClosed = true;
    auto open = fn("ShutterStrobe", 16, 31);
    open.shutterOpen = true;
    add(def, mode, "Shutter", "Shutter", {closed, open, fn("ShutterStrobe", 32, 255)});
    add(def, mode, "Pan", "Pan", {fn("Pan", 0, 255)});
    add(def, mode, "Pan fine", "Pan", {fn("Pan", 0, 255)}, "Pan");
    add(def, mode, "Tilt", "Tilt", {fn("Tilt", 0, 255)});
    add(def, mode, "P/T speed", "PanTiltSpeed", {fn("PanTiltSpeed", 0, 255)});
    auto red = fn("ColorIntensity", 0, 255);
    red.color = "Red";
    add(def, mode, "Red", "ColorAdd_R", {red});
    auto openSlot = fn("WheelSlot", 0, 31);
    openSlot.wheel = "Color wheel";
    openSlot.slotNumber = 0;
    openSlot.comment = "Open";
    auto blueSlot = fn("WheelSlot", 32, 63);
    blueSlot.wheel = "Color wheel";
    blueSlot.slotNumber = 1;
    blueSlot.color = "Blue";
    add(def, mode, "Color wheel", "ColorWheel", {openSlot, blueSlot});
    add(def, mode, "Gobo", "Gobo", {fn("WheelSlot", 0, 255)});
    add(def, mode, "Zoom", "Zoom", {fn("Zoom", 0, 255)});
    auto reset = fn("Maintenance", 200, 255);
    reset.comment = "Reset";
    add(def, mode, "Control", "Maintenance", {fn("NoFunction", 0, 199), reset});
    def.channels["Control"].defaultValue = 0;
    mode.channels.push_back(std::nullopt); // slot 12 empty
    def.modes.push_back(mode);
    return def;
}

static PatchRequest req(const std::string& id, int footprint) {
    PatchRequest r;
    r.id = id;
    r.footprint = footprint;
    return r;
}

// ------------------------------------------------------------- addressing
static void testAddressingBasics() {
    PatchOptions opt;
    opt.universeCount = 2;
    auto plan = planPatch({req("A", 10), req("B", 10), req("C", 500)}, {}, opt);
    CHECK(plan.complete());
    CHECK(plan.placement("A")->start == 1 && plan.placement("A")->end == 10);
    CHECK(plan.placement("B")->start == 11);
    CHECK(plan.placement("C")->universe == 2 && plan.placement("C")->start == 1);
    CHECK(plan.stats.usedSlots == 520);
    CHECK(plan.stats.freeSlots == 2 * 512 - 520);
    CHECK(placementLabel(*plan.placement("A")) == "U1 @ 1-10");
    CHECK(plan.placement("ZZ") == nullptr);

    // Reserved ranges are honoured and named when they block a lock.
    auto locked = req("L", 10);
    locked.universe = 1;
    locked.lockedStart = 100;
    auto p2 = planPatch({locked, req("D", 49)}, {{{1, 1, 50, "house"}}}, opt);
    CHECK(p2.placement("L")->start == 100 && p2.placement("L")->locked);
    CHECK(p2.placement("D")->start == 51); // first free block that fits
    CHECK(p2.stats.reservedSlots == 50);

    auto clash = req("X", 10);
    clash.universe = 1;
    clash.lockedStart = 45;
    auto p3 = planPatch({clash}, {{{1, 1, 50, "house"}}}, opt);
    CHECK(!p3.complete() && p3.unplaced[0].code == "locked-conflict");
    CHECK(p3.unplaced[0].detail.find("house") != std::string::npos);

    auto over = req("Y", 20);
    over.universe = 1;
    over.lockedStart = 500;
    auto p4 = planPatch({over}, {}, opt);
    CHECK(p4.unplaced[0].code == "locked-overflow");

    auto outside = req("Z", 4);
    outside.universe = 9;
    auto p5 = planPatch({outside}, {}, opt);
    CHECK(p5.unplaced[0].code == "universe-outside-window");

    // Two locks colliding: the second is reported, the first stays.
    auto l1 = req("L1", 10);
    l1.universe = 1; l1.lockedStart = 1;
    auto l2 = req("L2", 10);
    l2.universe = 1; l2.lockedStart = 5;
    auto p6 = planPatch({l1, l2}, {}, opt);
    CHECK(p6.placement("L1") && !p6.placement("L2"));
    CHECK(p6.unplaced[0].code == "locked-conflict");
}

static void testAddressingStrategies() {
    PatchOptions opt;
    opt.universeCount = 1;
    // Fragment U1 into blocks of 100 (1-100) and 300 (201-500).
    std::vector<ReservedRange> reserved = {{1, 101, 200, "a"}, {1, 501, 512, "b"}};
    auto first = planPatch({req("S", 50)}, reserved, opt);
    CHECK(first.placement("S")->start == 1); // first fit takes the small block
    opt.strategy = AllocStrategy::BestFit;
    auto best = planPatch({req("S", 50), req("BIG", 250)}, reserved, opt);
    CHECK(best.placement("S")->start == 1);   // smallest sufficient block
    CHECK(best.placement("BIG")->start == 201);
    CHECK(std::string(toString(AllocStrategy::BestFit)) == "best-fit");

    // Alignment: start-1 multiple of 16.
    PatchOptions o2;
    o2.universeCount = 1;
    auto aligned = req("AL", 10);
    aligned.alignment = 16;
    auto pa = planPatch({req("F", 3), aligned}, {}, o2);
    CHECK(pa.placement("AL")->start == 17);

    // Gap after, and default gap.
    auto gapped = req("G", 10);
    gapped.gapAfter = 6;
    auto pg = planPatch({gapped, req("H", 10)}, {}, o2);
    CHECK(pg.placement("H")->start == 17);
    CHECK(pg.stats.usedSlots == 20); // gaps are not "used"
    PatchOptions o3 = o2;
    o3.defaultGap = 2;
    auto pd = planPatch({req("G", 10), req("H", 10)}, {}, o3);
    CHECK(pd.placement("H")->start == 13);

    // A fixture ending exactly at 512 waives its trailing gap.
    auto tail = req("T", 512);
    tail.gapAfter = 10;
    auto pt = planPatch({tail}, {}, o2);
    CHECK(pt.complete() && pt.placement("T")->end == 512);
}

static void testAddressingGroupsAndValidation() {
    PatchOptions opt;
    opt.universeCount = 2;
    auto a = req("A", 100); a.group = "truss";
    auto b = req("B", 100); b.group = "truss"; b.gapAfter = 0;
    auto c = req("C", 400);
    // C first-fit would take U1 1-400, pushing the group to U2 intact.
    auto plan = planPatch({c, a, b}, {}, opt);
    CHECK(plan.complete());
    CHECK(plan.placement("A")->universe == 2 && plan.placement("A")->start == 1);
    CHECK(plan.placement("B")->start == 101);
    // Group too big for one universe: all members unplaced, same code.
    auto big1 = req("B1", 300); big1.group = "g";
    auto big2 = req("B2", 300); big2.group = "g";
    auto p2 = planPatch({big1, big2}, {}, opt);
    CHECK(p2.unplaced.size() == 2 && p2.unplaced[0].code == "no-space");
    // Locked inside a group is refused, not silently honoured.
    auto gl = req("GL", 10); gl.group = "g"; gl.universe = 1; gl.lockedStart = 1;
    auto p3 = planPatch({gl}, {}, opt);
    CHECK(p3.unplaced[0].code == "group-locked");
    // Group members pinning different universes.
    auto g1 = req("G1", 10); g1.group = "g"; g1.universe = 1;
    auto g2 = req("G2", 10); g2.group = "g"; g2.universe = 2;
    auto p4 = planPatch({g1, g2}, {}, opt);
    CHECK(p4.unplaced.size() == 2 && p4.unplaced[0].code == "invalid-request");

    // Validation surface.
    CHECK(anyContains(validatePatchInputs({req("A", 0)}, {}, opt), "invalid-request"));
    CHECK(anyContains(validatePatchInputs({req("A", 4), req("A", 4)}, {}, opt),
                      "duplicate-id"));
    auto noUniverse = req("N", 4);
    noUniverse.lockedStart = 10;
    CHECK(anyContains(validatePatchInputs({noUniverse}, {}, opt), "lockedStart"));
    CHECK(anyContains(validatePatchInputs({}, {{{1, 500, 600, ""}}}, opt),
                      "invalid-reserved"));
    PatchOptions bad;
    bad.universeCount = 0;
    CHECK(anyContains(validatePatchInputs({}, {}, bad), "invalid-options"));
    // Invalid request is unplaced, valid neighbours still place.
    auto p5 = planPatch({req("BAD", 999), req("OK", 4)}, {}, opt);
    CHECK(p5.placement("OK") && p5.unplaced[0].code == "invalid-request");

    // Fragmentation + free blocks.
    PatchOptions one;
    one.universeCount = 1;
    auto p6 = planPatch({req("A", 112)}, {{{1, 201, 512, "x"}}}, one);
    CHECK(p6.freeBlocks.size() == 1 && p6.freeBlocks[0].size() == 88);
    CHECK(near(p6.stats.fragmentationPct, 0.0));
    auto lockMid = req("M", 100);
    lockMid.universe = 1; lockMid.lockedStart = 207;
    auto p7 = planPatch({lockMid}, {}, one);
    CHECK(p7.freeBlocks.size() == 2);
    CHECK(p7.stats.largestFreeBlock == 206);
    CHECK(p7.stats.fragmentationPct > 40.0 && p7.stats.fragmentationPct < 60.0);
}

static void testAddressingHelpers() {
    CHECK(dipSwitchString(1).value() == "1-0-0-0-0-0-0-0-0");
    CHECK(!dipSwitchString(512)); // 9 switches encode 1..511 only
    CHECK(dipSwitchString(3).value() == "1-1-0-0-0-0-0-0-0");
    CHECK(!dipSwitches(0) && !dipSwitches(513) && !dipSwitches(512));
    CHECK(absoluteAddress(1, 1).value() == 1);
    CHECK(absoluteAddress(2, 1).value() == 513);
    CHECK(fromAbsolute(513).value() == std::make_pair(2, 1));
    CHECK(fromAbsolute(512).value() == std::make_pair(1, 512));
    CHECK(!absoluteAddress(0, 1) && !fromAbsolute(0));

    // checkPatch on a hand-entered patch.
    std::vector<Placement> hand = {{"A", 1, 1, 10, false},
                                   {"B", 1, 5, 14, false},
                                   {"C", 1, 505, 520, false},
                                   {"A", 2, 1, 4, false}};
    auto issues = checkPatch(hand, {{{2, 1, 50, "house"}}});
    CHECK(anyContains(issues, "overlap:"));
    CHECK(anyContains(issues, "overflow:"));
    CHECK(anyContains(issues, "duplicate-id:"));
    CHECK(anyContains(issues, "reserved-overlap:"));
    CHECK(checkPatch({{"A", 1, 1, 10, false}}, {}).empty());

    // suggestUniverseCount.
    PatchOptions opt;
    CHECK(suggestUniverseCount({req("A", 512), req("B", 512), req("C", 10)}, {}, opt)
              .value() == 3);
    CHECK(suggestUniverseCount({req("A", 10)}, {}, opt).value() == 1);
    CHECK(!suggestUniverseCount({req("A", 0)}, {}, opt));
}

// ------------------------------------------------------------ dependencies
static void testDependencyGraph() {
    auto def = spot();
    CHECK(!dependencyGraph(def, 5));
    auto graph = dependencyGraph(def, 0);
    CHECK(graph && graph->footprint == 12);
    CHECK(graph->nodes.size() == 11); // empty slot skipped
    CHECK(graph->node(4)->fine && graph->node(4)->coarseSlot == 3);
    CHECK(graph->node(12) == nullptr);
    // Red (7) is gated by dimmer (1) and shutter (2).
    CHECK(graph->gatingChain(7) == std::vector<int>({1, 2}));
    CHECK(graph->gatingChain(3).empty()); // position is not gated
    bool modulates = false, colourConflict = false, isolated = false, fineOf = false;
    for (const auto& e : graph->edges) {
        if (e.kind == EdgeKind::Modulates && e.fromSlot == 6) modulates = true;
        if (e.kind == EdgeKind::ColourConflict) colourConflict = true;
        if (e.kind == EdgeKind::Isolated && e.fromSlot == 11) isolated = true;
        if (e.kind == EdgeKind::FineOf && e.fromSlot == 4 && e.toSlot == 3) fineOf = true;
    }
    CHECK(modulates && colourConflict && isolated && fineOf);
    // Shutter channel holds mutually exclusive functions.
    bool shutterExclusion = false;
    for (const auto& ex : graph->exclusions)
        if (ex.slot == 2) shutterExclusion = contains(ex.functionTypes,
                                                      std::string("ShutterStrobe"));
    CHECK(shutterExclusion);
    CHECK(attributeFamily("ColorAdd_UV") == AttributeFamily::AdditiveColor);
    CHECK(attributeFamily("Whatever") == AttributeFamily::Generic);
    CHECK(isEmittingFamily(AttributeFamily::Gobo));
    CHECK(!isEmittingFamily(AttributeFamily::Position));

    auto companions = companionsFor(def, 0, 7);
    CHECK(companions.size() == 2);
    CHECK(companions[0].attribute == "Dimmer");
    CHECK(companionsFor(def, 0, 1).empty());
    CHECK(companionsFor(def, 0, 99).empty());
    auto fineCompanions = companionsFor(def, 0, 4);
    CHECK(fineCompanions.size() == 1 && fineCompanions[0].slot == 3);
}

static void testSnapshotAnalysis() {
    auto def = spot();
    // dimmer 0, shutter closed, red up, wheel blue, maintenance reset,
    // speed extreme, zoom unknown.
    std::vector<std::optional<int>> values = {0, 0, 128, 0, 128, 255,
                                              200, 40, 0, std::nullopt, 220, std::nullopt};
    auto findings = analyzeSnapshot(def, 0, values);
    CHECK(findings.has_value());
    std::vector<std::string> codes;
    for (const auto& f : *findings) codes.push_back(f.code);
    CHECK(contains(codes, std::string("maintenance-active")));
    CHECK(contains(codes, std::string("dimmer-zero-emitting")));
    CHECK(contains(codes, std::string("shutter-closed-emitting")));
    CHECK(contains(codes, std::string("dual-colour-systems")));
    CHECK(contains(codes, std::string("speed-extreme")));
    CHECK(contains(codes, std::string("unknown-value")));
    CHECK(findings->front().severity == Severity::Hazard); // hazards first

    // Healthy look: dimmer up, shutter open, red up, wheel open.
    std::vector<std::optional<int>> healthy = {200, 20, 128, 0, 128, 128,
                                               200, 0, 0, 100, 0, std::nullopt};
    auto ok = analyzeSnapshot(def, 0, healthy);
    CHECK(ok->size() == 1); // only the NoFunction warning below
    // Control at 0 sits in its NoFunction range, so it is reported:
    bool noFn = false;
    for (const auto& f : *ok) noFn = noFn || f.code == "nofunction-selected";
    CHECK(noFn);

    // Strobe behind a zero dimmer.
    std::vector<std::optional<int>> strobe = {0, 100, 128, 0, 128, 128,
                                              0, 0, 0, 100, 0, std::nullopt};
    auto sf = analyzeSnapshot(def, 0, strobe);
    bool strobeCode = false;
    for (const auto& f : *sf) strobeCode = strobeCode || f.code == "strobe-without-dimmer";
    CHECK(strobeCode);

    CHECK(!analyzeSnapshot(def, 0, {1, 2, 3})); // wrong size
    CHECK(!analyzeSnapshot(def, 9, values));    // bad mode
}

static void testApplyOrder() {
    auto def = spot();
    std::vector<int> dropped;
    auto steps = applyOrder(def, 0, {11, 7, 9, 3, 99, 12}, &dropped);
    CHECK(steps.has_value());
    CHECK(dropped == std::vector<int>({99, 12}));
    std::vector<int> order;
    for (const auto& s : *steps) order.push_back(s.slot);
    // shutter(suggested) -> pan -> pan fine(suggested) -> gobo -> red -> maintenance
    CHECK(order == std::vector<int>({2, 3, 4, 9, 7, 11}));
    CHECK(steps->front().suggested && steps->front().slot == 2);
    CHECK(steps->back().slot == 11 && !steps->back().suggested);
    // Fine alone pulls its coarse in as suggested.
    auto fineOnly = applyOrder(def, 0, {4});
    CHECK(fineOnly->size() == 2 && (*fineOnly)[0].slot == 3 &&
          (*fineOnly)[0].suggested && (*fineOnly)[1].slot == 4);
    CHECK(!applyOrder(def, 9, {1}));
    CHECK(applyOrder(def, 0, {})->empty());
}

// -------------------------------------------------------------- frame merge
static MergeSource source(const std::string& name, int priority, std::int64_t t,
                          std::vector<std::optional<int>> values) {
    MergeSource s;
    s.name = name;
    s.priority = priority;
    s.timestampMs = t;
    s.values = std::move(values);
    return s;
}
static std::vector<std::optional<int>> frame12(std::initializer_list<std::pair<int, int>> set) {
    std::vector<std::optional<int>> v(12, std::nullopt);
    for (auto [slot, value] : set) v[static_cast<std::size_t>(slot - 1)] = value;
    return v;
}

static void testMergePolicies() {
    auto def = spot();
    CHECK(mergePolicyFor("Dimmer") == MergePolicy::Htp);
    CHECK(mergePolicyFor("ColorAdd_R") == MergePolicy::Htp);
    CHECK(mergePolicyFor("Pan") == MergePolicy::Ltp);
    CHECK(mergePolicyFor("ColorWheel") == MergePolicy::Priority);
    CHECK(mergePolicyFor("Maintenance") == MergePolicy::Guarded);

    auto programmer = source("programmer", 10, 1000,
                             frame12({{1, 100}, {2, 20}, {3, 50}, {4, 7}, {7, 80}, {8, 40}}));
    auto playback = source("playback", 5, 2000,
                           frame12({{1, 180}, {2, 0}, {3, 90}, {7, 30}, {8, 0}}));
    auto merged = mergeFrame(def, 0, {programmer, playback}, MergeOptions{});
    CHECK(merged.has_value());
    const auto& slots = merged->slots;
    CHECK(slots[0].value == 180 && slots[0].source == "playback");   // HTP dimmer
    CHECK(slots[6].value == 80 && slots[6].source == "programmer");  // HTP red
    CHECK(slots[2].value == 90 && slots[2].source == "playback");    // LTP pan (newer)
    CHECK(slots[1].value == 20 && slots[1].source == "programmer");  // priority shutter
    CHECK(slots[7].value == 40 && slots[7].source == "programmer");  // priority wheel
    // Fine slot: playback won pan but supplied no fine -> unknown + warning.
    CHECK(!slots[3].value.has_value());
    CHECK(anyContains(merged->warnings, "fine value unknown"));
    // Priority disagreements are conflicts (shutter + wheel).
    CHECK(merged->conflicts.size() == 2);
    // Nobody drove zoom: unknown, not zero.
    CHECK(!slots[9].value.has_value() && slots[9].source.empty());
    CHECK(merged->frame().size() == 12);

    // Disabled and wrong-size sources.
    auto off = source("off", 99, 9999, frame12({{1, 255}}));
    off.enabled = false;
    auto wrong = source("wrong", 99, 9999, {1, 2, 3});
    auto m2 = mergeFrame(def, 0, {programmer, off, wrong}, MergeOptions{});
    CHECK(m2->slots[0].value == 100);
    CHECK(anyContains(m2->warnings, "ignored"));

    // Out-of-range values clamp with a warning.
    auto hot = source("hot", 1, 1, frame12({{1, 300}}));
    auto m3 = mergeFrame(def, 0, {hot}, MergeOptions{});
    CHECK(m3->slots[0].value == 255);
    CHECK(anyContains(m3->warnings, "clamped"));

    // Exact LTP tie: first declared kept, conflict reported.
    auto a = source("a", 5, 100, frame12({{3, 10}}));
    auto b = source("b", 5, 100, frame12({{3, 20}}));
    auto m4 = mergeFrame(def, 0, {a, b}, MergeOptions{});
    CHECK(m4->slots[2].value == 10 && m4->slots[2].source == "a");
    CHECK(m4->conflicts.size() == 1);
}

static void testMergeGuardedAndOverrides() {
    auto def = spot();
    auto rogue = source("rogue", 99, 5000, frame12({{1, 200}, {11, 220}}));
    // Maintenance refused by default; parked at declared default (0).
    auto m = mergeFrame(def, 0, {rogue}, MergeOptions{});
    CHECK(m->slots[10].value == 0 && m->slots[10].policy == MergePolicy::Held);
    CHECK(anyContains(m->warnings, "guarded"));
    // Previous value wins over the default when held.
    auto previous = frame12({{11, 42}});
    auto m2 = mergeFrame(def, 0, {rogue}, MergeOptions{}, &previous);
    CHECK(m2->slots[10].value == 42);
    // Explicitly enabled: highest priority drives it.
    MergeOptions enabled;
    enabled.maintenanceEnabled = true;
    auto m3 = mergeFrame(def, 0, {rogue}, enabled);
    CHECK(m3->slots[10].value == 220 && m3->slots[10].source == "rogue");

    // Grand master scales dimmer only.
    MergeOptions gm;
    gm.grandMaster = 0.5;
    auto look = source("look", 1, 1, frame12({{1, 200}, {7, 200}, {3, 200}}));
    auto m4 = mergeFrame(def, 0, {look}, gm);
    CHECK(m4->slots[0].value == 100);
    CHECK(m4->slots[6].value == 200 && m4->slots[2].value == 200);

    // Blackout: dimmer 0, shutter closed centre (0..15 -> 7), pan kept.
    MergeOptions bo;
    bo.blackout = true;
    auto m5 = mergeFrame(def, 0, {source("look", 1, 1,
                                         frame12({{1, 200}, {2, 20}, {3, 77}}))},
                         bo);
    CHECK(m5->slots[0].value == 0 && m5->slots[0].source == "blackout");
    CHECK(m5->slots[1].value == 7);
    CHECK(m5->slots[2].value == 77);

    // Freeze holds the previous frame verbatim and needs one.
    MergeOptions fz;
    fz.freeze = true;
    auto prev = frame12({{1, 33}, {3, 44}});
    auto m6 = mergeFrame(def, 0, {rogue}, fz, &prev);
    CHECK(m6->slots[0].value == 33 && m6->slots[0].policy == MergePolicy::Held);
    CHECK(!m6->slots[6].value.has_value());
    CHECK(!mergeFrame(def, 0, {rogue}, fz)); // no previous -> refused

    // Invalid options / mode / previous size.
    MergeOptions badGm;
    badGm.grandMaster = 1.5;
    CHECK(!mergeFrame(def, 0, {rogue}, badGm));
    badGm.grandMaster = std::numeric_limits<double>::quiet_NaN();
    CHECK(!mergeFrame(def, 0, {rogue}, badGm));
    CHECK(!mergeFrame(def, 9, {rogue}, MergeOptions{}));
    std::vector<std::optional<int>> shortPrev = {1, 2};
    CHECK(!mergeFrame(def, 0, {rogue}, MergeOptions{}, &shortPrev));
}

int main() {
    testAddressingBasics();
    testAddressingStrategies();
    testAddressingGroupsAndValidation();
    testAddressingHelpers();
    testDependencyGraph();
    testSnapshotAnalysis();
    testApplyOrder();
    testMergePolicies();
    testMergeGuardedAndOverrides();
    std::printf("fix7: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
