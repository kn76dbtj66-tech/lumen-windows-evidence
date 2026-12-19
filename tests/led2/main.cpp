// LUMEN led2 tests: pixel patch planning, power calc, processor mapping.
// Self-contained harness (no gtest), same style as tests/patch2.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led2/*.cpp
//        tests/led2/main.cpp -o /tmp/led2_tests
#include "lumen/led2/led2.hpp"

#include <cmath>
#include <iostream>
#include <set>

using namespace lumen::led2;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (std::abs(_a - _b) > (eps)) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static bool hasCode(const IssueList& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static PixelRunSpec run(std::string id, std::int64_t px,
                        ColorFormat f = ColorFormat::RGB) {
    PixelRunSpec r;
    r.id = std::move(id);
    r.pixelCount = px;
    r.format = f;
    return r;
}

// ------------------------------------------------------------ pixel patch
static void testPixelBasics() {
    CHECK(channelsPerPixel(ColorFormat::Mono) == 1);
    CHECK(channelsPerPixel(ColorFormat::GRB) == 3);
    CHECK(channelsPerPixel(ColorFormat::RGBW) == 4);
    CHECK(channelsPerPixel(ColorFormat::RGBWAUV) == 6);
    CHECK(componentAt(ColorFormat::GRB, 0) == 'G');
    CHECK(componentAt(ColorFormat::GRB, 2) == 'B');
    CHECK(componentAt(ColorFormat::GRB, 3) == '\0');
    CHECK(componentAt(ColorFormat::Mono, 0) == 'W');

    // 170 RGB pixels = 510 channels: exactly one universe (2 slots spare,
    // a 171st pixel must not be split across the boundary).
    auto plan = planPixelPatch({run("a", 170)});
    CHECK(plan.ok());
    CHECK(plan.segments.size() == 1);
    CHECK(plan.segments[0].universe == 1);
    CHECK(plan.segments[0].startAddress == 1);
    CHECK(plan.segments[0].endAddress == 510);
    CHECK(plan.universesUsed == 1);
    CHECK_NEAR(plan.meanUtilization, 510.0 / 512.0, 1e-9);

    plan = planPixelPatch({run("a", 171)});
    CHECK(plan.segments.size() == 2);
    CHECK(plan.segments[1].universe == 2);
    CHECK(plan.segments[1].startAddress == 1);
    CHECK(plan.segments[1].endAddress == 3);
    CHECK(plan.segments[1].firstControlPixel == 170);
    CHECK(plan.universesUsed == 2);

    // RGBW: 128 px fill a universe exactly.
    plan = planPixelPatch({run("w", 129, ColorFormat::RGBW)});
    CHECK(plan.segments.size() == 2);
    CHECK(plan.segments[0].endAddress == 512);
    CHECK(plan.segments[1].endAddress == 4);

    // Compact packing of consecutive runs, then gap / align / non-compact.
    plan = planPixelPatch({run("a", 100), run("b", 70)});
    CHECK(plan.segments.size() == 2);
    CHECK(plan.segments[1].universe == 1 && plan.segments[1].startAddress == 301);
    CHECK(plan.segments[1].endAddress == 510);

    PixelPatchOptions opt;
    opt.gapChannels = 2;
    plan = planPixelPatch({run("a", 100), run("b", 50)}, opt);
    CHECK(plan.segments.size() == 2);
    CHECK(plan.segments[1].startAddress == 303);

    auto aligned = run("b", 100);
    aligned.alignToUniverse = true;
    plan = planPixelPatch({run("a", 100), aligned});
    CHECK(plan.segments[1].universe == 2 && plan.segments[1].startAddress == 1);

    opt = PixelPatchOptions{};
    opt.compact = false;
    plan = planPixelPatch({run("a", 10), run("b", 10)}, opt);
    CHECK(plan.segments[1].universe == 2);

    opt = PixelPatchOptions{};
    opt.firstUniverse = 7;
    plan = planPixelPatch({run("a", 10)}, opt);
    CHECK(plan.segments[0].universe == 7);
}

static void testPixelGroupingPinsReserved() {
    auto grouped = run("g", 100);
    grouped.groupSize = 10; // 10 control pixels, 30 channels
    CHECK(grouped.controlPixels() == 10);
    auto plan = planPixelPatch({grouped});
    CHECK(plan.segments[0].endAddress == 30);
    auto loc = locatePixel(plan, {grouped}, "g", 95);
    CHECK(loc && loc->controlPixel == 9 && loc->address == 28 && loc->universe == 1);
    CHECK(!locatePixel(plan, {grouped}, "g", 100));
    CHECK(!locatePixel(plan, {grouped}, "nope", 0));
    // Partial last group still costs a control pixel.
    grouped.pixelCount = 101;
    CHECK(grouped.controlPixels() == 11);

    // Reserved head range: planner starts after it.
    plan = planPixelPatch({run("a", 10)}, {}, {ReservedRange{1, 1, 100, "dimmers"}});
    CHECK(plan.ok());
    CHECK(plan.segments[0].startAddress == 101);
    CHECK(plan.universes[0].reservedChannels == 100);
    CHECK(plan.universes[0].freeChannels == 512 - 100 - 30);

    // Reserved block mid-universe: segment, jump over, continue.
    plan = planPixelPatch({run("a", 200)}, {}, {ReservedRange{1, 301, 400, "x"}});
    CHECK(plan.segments.size() == 3);
    CHECK(plan.segments[0].endAddress == 300);          // 100 px
    CHECK(plan.segments[1].startAddress == 401);        // 37 px -> 401..511
    CHECK(plan.segments[1].endAddress == 511);
    CHECK(plan.segments[2].universe == 2);
    CHECK(plan.segments[2].controlPixels == 63);
    CHECK(validatePixelSegments(plan.segments, {run("a", 200)}).empty());

    // Pins honoured; conflicting pin reported, never silently moved.
    auto pinned = run("p", 10);
    pinned.startUniverse = 5;
    pinned.startAddress = 10;
    plan = planPixelPatch({pinned});
    CHECK(plan.ok() && plan.segments[0].universe == 5 && plan.segments[0].startAddress == 10);

    plan = planPixelPatch({pinned}, {}, {ReservedRange{5, 1, 50, "x"}});
    CHECK(!plan.ok());
    CHECK(hasCode(plan.issues, "pin_conflict"));
    CHECK(plan.segments.empty());
    CHECK(plan.summary("p") && !plan.summary("p")->placed);
}

static void testPixelUnsplittableAndFailures() {
    auto big = run("big", 200); // 600 ch > 512
    big.allowSplitAcrossUniverses = false;
    auto plan = planPixelPatch({big});
    CHECK(hasCode(plan.issues, "run_too_big_unsplittable"));
    CHECK(plan.segments.empty());

    // Unsplittable run that does not fit the tail moves to a fresh universe.
    auto whole = run("whole", 100);
    whole.allowSplitAcrossUniverses = false;
    plan = planPixelPatch({run("a", 100), whole});
    CHECK(plan.ok());
    CHECK(plan.segments[1].universe == 2 && plan.segments[1].startAddress == 1);

    // Universe budget: failed run leaves nothing behind, later run still fits.
    PixelPatchOptions opt;
    opt.maxUniverses = 1;
    plan = planPixelPatch({run("a", 200), run("b", 10)}, opt);
    CHECK(hasCode(plan.issues, "does_not_fit"));
    CHECK(plan.summary("a") && !plan.summary("a")->placed);
    CHECK(plan.summary("b") && plan.summary("b")->placed);
    CHECK(plan.segments.size() == 1 && plan.segments[0].runId == "b");

    // Duplicates, disabled, invalid.
    auto disabled = run("off", 10);
    disabled.enabled = false;
    plan = planPixelPatch({run("a", 10), run("a", 10), disabled, run("bad", 0)});
    CHECK(hasCode(plan.issues, "duplicate_run_id"));
    CHECK(hasCode(plan.issues, "run_disabled"));
    CHECK(hasCode(plan.issues, "bad_run"));
    CHECK(plan.totalPhysicalPixels == 10);

    // Bad options / reserved ranges.
    opt = PixelPatchOptions{};
    opt.universeCapacity = 999;
    CHECK(hasCode(planPixelPatch({run("a", 1)}, opt).issues, "bad_capacity"));
    plan = planPixelPatch({run("a", 1)}, {}, {ReservedRange{1, 500, 600, "x"}});
    CHECK(hasCode(plan.issues, "bad_reserved_range"));

    // Independent validation catches imported-patch errors.
    std::vector<PixelSegment> bad = {
        {"a", 0, 1, 1, 300, 0, 100},
        {"b", 0, 1, 250, 400, 0, 50},   // overlaps a
        {"c", 0, 1, 500, 600, 0, 10},   // out of range
    };
    auto issues = validatePixelSegments(bad, {run("a", 100), run("d", 5)});
    CHECK(hasCode(issues, "segment_overlap"));
    CHECK(hasCode(issues, "segment_out_of_range"));
    CHECK(hasCode(issues, "run_unpatched"));
    std::vector<PixelSegment> gap = {{"a", 0, 1, 1, 150, 0, 50},
                                     {"a", 1, 1, 151, 300, 60, 50}};
    CHECK(hasCode(validatePixelSegments(gap, {run("a", 110)}), "coverage_gap"));

    // Estimate + addressing helpers + reports.
    auto est = estimatePatch({run("a", 340)});
    CHECK(est.channels == 1020 && est.universes == 2 && est.pixelsPerUniverse == 170);
    est = estimatePatch({run("a", 10), run("b", 10, ColorFormat::RGBW)});
    CHECK(est.pixelsPerUniverse == 0); // mixed formats
    auto art = artNetFromLogical(1);
    CHECK(art && art->net == 0 && art->subNet == 0 && art->universe == 0);
    art = artNetFromLogical(257);
    CHECK(art && art->net == 1 && art->subNet == 0 && art->universe == 0);
    CHECK(logicalFromArtNet({127, 15, 15}) == std::optional<int>(32768));
    CHECK(!artNetFromLogical(32769));
    CHECK(!logicalFromArtNet({128, 0, 0}));
    CHECK(sacnUniverseValid(63999) && !sacnUniverseValid(64000) && !sacnUniverseValid(0));

    plan = planPixelPatch({run("a\"x", 10)});
    CHECK(pixelPatchCsv(plan).find("run,segment,universe") == 0);
    CHECK(pixelPatchJson(plan).find("a\\\"x") != std::string::npos);
    CHECK(pixelPatchReport(plan, {run("a\"x", 10)}).find("1 universe") != std::string::npos);
}

static void testGridOrder() {
    auto order = gridChainOrder(4, 3); // serpentine rows, top-left
    CHECK((order == std::vector<int>{0, 1, 2, 3, 7, 6, 5, 4, 8, 9, 10, 11}));
    GridOrderOptions opt;
    opt.serpentine = false;
    order = gridChainOrder(4, 2, opt);
    CHECK((order == std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7}));
    opt = GridOrderOptions{};
    opt.columnMajor = true;
    order = gridChainOrder(2, 3, opt);
    CHECK((order == std::vector<int>{0, 2, 4, 5, 3, 1}));
    opt = GridOrderOptions{};
    opt.start = GridStart::BottomRight;
    order = gridChainOrder(4, 3, opt);
    CHECK(order.front() == 11);
    CHECK(std::set<int>(order.begin(), order.end()).size() == 12);
    CHECK(gridChainIndex(4, 3, 0, 1) == 7);
    CHECK(gridChainIndex(4, 3, 4, 0) == -1);
    CHECK(gridChainOrder(0, 3).empty());
}

// ------------------------------------------------------------------ power
static void testPowerTotals() {
    LoadSpec panel;
    panel.id = "panel";
    panel.count = 10;
    panel.maxWattsEach = 180;
    panel.avgWattsEach = 90;
    panel.idleWattsEach = 10;
    panel.powerFactor = 0.9;
    panel.inrushFactor = 3;
    PowerOptions opt;
    opt.brightness = 0.5;
    auto totals = totalLoad({panel}, opt);
    CHECK(totals.ok());
    CHECK(totals.units == 10);
    CHECK_NEAR(totals.nameplateMaxW, 1800, 1e-9);
    CHECK_NEAR(totals.designW, 950, 1e-9);   // 10 * (10 + 170*0.5)
    CHECK_NEAR(totals.typicalW, 500, 1e-9);  // 10 * (10 + 80*0.5)
    CHECK_NEAR(totals.idleW, 100, 1e-9);
    CHECK_NEAR(totals.weightedPowerFactor, 0.9, 1e-9);
    CHECK_NEAR(totals.peakInrushW, 2850, 1e-9);

    opt.brightness = 0; // idle only
    CHECK_NEAR(totalLoad({panel}, opt).designW, 100, 1e-9);
    opt.brightness = 1;
    opt.brightnessExponent = 2; // gamma curve at full = full
    CHECK_NEAR(totalLoad({panel}, opt).designW, 1800, 1e-9);
    opt.brightness = 0.5;       // (10 + 170*0.25) * 10
    CHECK_NEAR(totalLoad({panel}, opt).designW, 525, 1e-9);

    // Unknown avg -> assumed fraction of max.
    panel.avgWattsEach = 0;
    opt = PowerOptions{};
    CHECK_NEAR(typicalWatts(panel, opt), 900, 1e-9); // 10 * 180 * 0.5

    LoadSpec bad = panel;
    bad.avgWattsEach = 999;
    CHECK(hasCode(totalLoad({bad}).issues, "bad_avg_watts"));
    bad = panel;
    bad.count = 0;
    CHECK(hasCode(totalLoad({bad}).issues, "bad_count"));
    CHECK(hasCode(totalLoad({}).issues, "no_loads"));
}

static void testCircuits() {
    CircuitSpec circuit; // 230 V, 16 A, derating 0.8, pf 0.95
    circuit.id = "c1";
    CHECK_NEAR(circuit.usableWatts(), 2796.8, 1e-6);
    CHECK_NEAR(circuit.ratedWatts(), 3496.0, 1e-6);
    CHECK_NEAR(currentAmps(2796.8, circuit, 0.95), 12.8, 1e-9);
    CircuitSpec three;
    three.voltageV = 400;
    three.breakerAmps = 32;
    three.phases = 3;
    CHECK_NEAR(three.usableWatts(), std::sqrt(3.0) * 400 * 32 * 0.8 * 0.95, 1e-6);
    CHECK_NEAR(currentAmps(three.usableWatts(), three, 0.95), 25.6, 1e-9);
    CircuitSpec broken = circuit;
    broken.phases = 2;
    CHECK(broken.usableWatts() == 0);

    CHECK(circuitsNeeded(5000, circuit, 1.25) == 3);
    CHECK(circuitsNeeded(0, circuit) == 0);
    CHECK(circuitsNeeded(100, broken) == -1);

    LoadSpec panel;
    panel.id = "panel";
    panel.maxWattsEach = 180;
    CHECK(unitsPerCircuit(panel, circuit) == 12); // 2796.8 / (180*1.25)

    // First-fit decreasing packs 600+400 onto each 1000 W circuit.
    auto mkLoad = [](const char* id, int count, double w) {
        LoadSpec l;
        l.id = id;
        l.count = count;
        l.maxWattsEach = w;
        return l;
    };
    CircuitSpec small;
    small.voltageV = 100;
    small.breakerAmps = 10;
    small.derating = 1;
    small.powerFactor = 1;
    CircuitSpec s1 = small, s2 = small;
    s1.id = "s1";
    s2.id = "s2";
    PowerOptions opt;
    opt.safetyMargin = 1;
    auto assignment = assignToCircuits({mkLoad("a", 2, 600), mkLoad("b", 2, 400)},
                                       {s1, s2}, opt);
    CHECK(assignment.ok());
    CHECK(assignment.circuits.size() == 2);
    CHECK_NEAR(assignment.circuits[0].designW, 1000, 1e-9);
    CHECK_NEAR(assignment.circuits[1].designW, 1000, 1e-9);
    CHECK(assignment.circuits[0].loadIds.size() == 2);
    CHECK(hasCode(assignment.issues, "circuit_near_limit"));

    // Oversize unit + no circuits are reported, never split/dropped.
    assignment = assignToCircuits({mkLoad("huge", 1, 1500)}, {s1}, opt);
    CHECK(!assignment.ok());
    CHECK(assignment.unassigned.size() == 1);
    CHECK(hasCode(assignment.issues, "unit_fits_nowhere"));
    assignment = assignToCircuits({mkLoad("a", 1, 100)}, {}, opt);
    CHECK(hasCode(assignment.issues, "no_circuits"));

    // Phase balance (LPT): 1000/900/800/100 -> 1000, 900, 900.
    std::vector<CircuitLoad> loads(4);
    loads[0].designW = 1000;
    loads[1].designW = 900;
    loads[2].designW = 800;
    loads[3].designW = 100;
    auto balance = balancePhases(loads);
    CHECK_NEAR(balance.wattsL1, 1000, 1e-9);
    CHECK_NEAR(balance.wattsL2, 900, 1e-9);
    CHECK_NEAR(balance.wattsL3, 900, 1e-9);
    CHECK(balance.assignment[3] == "L3");
    CHECK_NEAR(balance.imbalanceFraction, 100.0 / (2800.0 / 3.0), 1e-9);
    CHECK(balancePhases({}).imbalanceFraction == 0);
}

static void testPsuCableEnergy() {
    auto psu = sizePsus(1000, 350); // usable 280 each
    CHECK(psu.ok() && psu.psuCount == 4);
    CHECK_NEAR(psu.usablePerPsuW, 280, 1e-9);
    CHECK_NEAR(psu.loadFractionPerPsu, 1000.0 / 1400.0, 1e-9);
    CHECK(sizePsus(0, 350).psuCount == 0);
    CHECK(!sizePsus(100, 0).ok());
    CHECK(!sizePsus(100, 350, 1.5).ok());

    auto drop = voltageDrop(120, 12, 10, 2.5); // 10 A, loop 0.14 ohm
    CHECK_NEAR(drop.currentA, 10, 1e-9);
    CHECK_NEAR(drop.loopResistanceOhm, 0.14, 1e-9);
    CHECK_NEAR(drop.dropV, 1.4, 1e-9);
    CHECK_NEAR(drop.endVoltageV, 10.6, 1e-9);
    CHECK(hasCode(drop.issues, "voltage_drop_high"));
    CHECK(!voltageDrop(120, 12, 10, 0).ok());

    CHECK_NEAR(maxCableLengthM(120, 12, 2.5, 0.05), 18.0 / 4.2, 1e-9);
    CHECK(maxCableLengthM(0, 12, 2.5) == -1);
    auto section = requiredSectionMm2(120, 12, 10, 0.05);
    CHECK(section && *section == 6.0);
    CHECK(!requiredSectionMm2(100000, 12, 100, 0.01)); // beyond 95 mm2
    // Consistency: chosen section really keeps the drop in budget.
    drop = voltageDrop(120, 12, 10, *section);
    CHECK(drop.dropFraction <= 0.05 + 1e-12);

    auto energy = energyUse(2000, 5, 0.30, 0.25);
    CHECK_NEAR(energy.kWh, 10, 1e-9);
    CHECK_NEAR(energy.cost, 3.0, 1e-9);
    CHECK_NEAR(energy.co2Kg, 2.5, 1e-9);
    CHECK(!energyUse(-1, 5).issues.empty());

    LoadSpec panel;
    panel.id = "panel";
    panel.count = 2;
    panel.maxWattsEach = 180;
    auto totals = totalLoad({panel});
    CHECK(powerReport(totals).find("360 W") != std::string::npos);
}

// -------------------------------------------------------------- processor
static void testProcessorSpecs() {
    auto gigabit = ProcessorSpec::gigabit4Port();
    // 1 Gbps * 0.8 / (24 bit * 60 Hz) = 555555 px: bandwidth binds first.
    CHECK(gigabit.bandwidthPixelCap() == 555555);
    CHECK(gigabit.effectivePixelsPerPort() == 555555);
    CHECK(hasCode(gigabit.problems(), "bandwidth_is_binding"));
    auto ten = ProcessorSpec::tenGigabit4Port();
    CHECK(ten.effectivePixelsPerPort() == 2300000); // datasheet cap binds
    CHECK(ten.effectiveTotalPixels() == 4 * 2300000);

    ProcessorSpec bad = gigabit;
    bad.redundantPorts = 4;
    CHECK(hasCode(bad.problems(), "bad_redundant_ports"));
    CHECK(bad.usablePorts() == 0);

    CHECK_NEAR(requiredBandwidthGbps(555555, 8, 3, 60), 1.0, 1e-5);
    CHECK_NEAR(maxRefreshHz(1000000, 1.0, 8, 3), 100.0 / 3.0, 1e-6);
    CHECK(maxRefreshHz(0, 1.0, 8, 3) == 0);
    CHECK(processorsNeeded(1000000, gigabit, 0.9) == 1);
    CHECK(processorsNeeded(2000000, gigabit, 0.9) == 2); // 4*555555*0.9 < 2M
    CHECK(processorsNeeded(0, gigabit) == 0);
    CHECK(processorsNeeded(10, bad) == -1);
}

static TileSpec tile(const char* id, int w, int h, int count = 1, int gridCols = 0) {
    TileSpec t;
    t.id = id;
    t.widthPx = w;
    t.heightPx = h;
    t.count = count;
    t.gridCols = gridCols;
    return t;
}

static void testProcessorMapping() {
    // 8x5 wall of 128x128 panels on one 4x1G processor.
    auto plan = planProcessorMapping({tile("panel", 128, 128, 40, 8)},
                                     {ProcessorSpec::gigabit4Port()});
    CHECK(plan.ok());
    CHECK(plan.totalPixels == 40 * 16384);
    CHECK(plan.canvasWidthPx == 1024 && plan.canvasHeightPx == 640);
    CHECK(plan.ports.size() == 4);
    CHECK(plan.ports[0].tileIds.size() == 33); // 33*16384 = 540672 <= 555555
    CHECK(plan.ports[1].tileIds.size() == 7);
    CHECK(plan.ports[2].tileIds.empty());
    CHECK(plan.maxPortLoadFraction > 0.9);
    CHECK(hasCode(plan.issues, "port_near_limit"));
    const auto* first = plan.placement("panel#1");
    CHECK(first && first->port == 1 && first->chainIndex == 0);
    CHECK(first && first->canvasX == 0 && first->canvasY == 0);
    const auto* ninth = plan.placement("panel#9"); // second row, first col
    CHECK(ninth && ninth->canvasX == 0 && ninth->canvasY == 128);
    CHECK(plan.ports[0].bboxWidthPx == 1024);

    // Balance vs fill on uneven tiles.
    ProcessorSpec spec = ProcessorSpec::tenGigabit4Port();
    spec.portCount = 2;
    spec.maxPixelsPerPort = 100000;
    std::vector<TileSpec> tiles = {tile("a", 200, 200), tile("b", 200, 200),
                                   tile("c", 300, 200)}; // 40k, 40k, 60k
    auto fill = planProcessorMapping(tiles, {spec}, PortStrategy::FillSequential);
    CHECK(fill.ports[0].pixels == 80000 && fill.ports[1].pixels == 60000);
    auto balanced = planProcessorMapping(tiles, {spec}, PortStrategy::BalanceLoad);
    CHECK(balanced.ports[0].pixels == 60000 && balanced.ports[1].pixels == 80000);
    CHECK(balanced.ok() && fill.ok());

    // Chain limit, bbox limit, total cap, redundant port, oversize tile.
    spec.maxChainPanels = 2;
    plan = planProcessorMapping({tile("p", 128, 128, 5, 5)}, {spec});
    CHECK(plan.ports[0].tileIds.size() == 2 && plan.ports[1].tileIds.size() == 2);
    CHECK(plan.unassigned.size() == 1);
    CHECK(hasCode(plan.issues, "no_port_capacity"));

    spec = ProcessorSpec::tenGigabit4Port();
    spec.portCount = 2;
    spec.maxPortWidthPx = 256; // chains of at most 2 panels side by side
    plan = planProcessorMapping({tile("p", 128, 128, 4, 4)}, {spec});
    CHECK(plan.ok());
    CHECK(plan.ports[0].tileIds.size() == 2 && plan.ports[1].tileIds.size() == 2);

    spec = ProcessorSpec::gigabit4Port();
    spec.redundantPorts = 1;
    plan = planProcessorMapping({tile("p", 128, 128, 4, 4)}, {spec});
    CHECK(plan.ports.size() == 4);
    CHECK(plan.ports[3].redundant && plan.ports[3].tileIds.empty());
    CHECK(explainPlan(plan).find("1 redundant") != std::string::npos);

    plan = planProcessorMapping({tile("huge", 4000, 4000)},
                                {ProcessorSpec::gigabit4Port()});
    CHECK(hasCode(plan.issues, "tile_too_big_for_port"));
    CHECK(plan.unassigned.size() == 1);
    plan = planProcessorMapping({tile("p", 128, 128)}, {});
    CHECK(hasCode(plan.issues, "no_processors"));
    plan = planProcessorMapping({tile("p", 0, 128)}, {ProcessorSpec::gigabit4Port()});
    CHECK(hasCode(plan.issues, "bad_tile"));

    // Scaling advice + suggestions + reports.
    auto advice = scaleAdvice(1024, 640, 1920, 1080);
    CHECK(advice.fitsNative);
    CHECK(advice.aspectMismatch);
    CHECK_NEAR(advice.scale, 1.6875, 1e-9);
    CHECK(advice.scaledWidthPx == 1728 && advice.scaledHeightPx == 1080);
    advice = scaleAdvice(1920, 1080, 1920, 1080);
    CHECK(advice.fitsNative && !advice.aspectMismatch && advice.scale == 1.0);

    auto suggestions = suggestProcessorSetup({tile("p", 128, 128, 40, 8)},
                                             ProcessorSpec::gigabit4Port(), true);
    CHECK(!suggestions.empty());
    CHECK(suggestions[0].processors >= 1);
    CHECK(suggestions[0].redundantPortsEach == 1);
    CHECK(suggestions[0].confidence > 0.5);

    plan = planProcessorMapping({tile("p", 128, 128, 2, 2)},
                                {ProcessorSpec::gigabit4Port()});
    CHECK(processorCsv(plan).find("p#1,proc-1,1,0,0,0,128,128") != std::string::npos);
    CHECK(processorJson(plan).find("lumen.led2.processormap/1") != std::string::npos);
    CHECK(processorReport(plan).find("Processor map") == 0);
}

// ------------------------------------------------------------- integration
static void testWallIntegration() {
    // 8x4 wall, 128x128 panels, 180 W each: patch + power + processor agree.
    constexpr int panels = 32;
    auto patch = planPixelPatch({run("wall", panels * 128 * 128)});
    CHECK(patch.ok());
    CHECK(patch.totalPhysicalPixels == 524288);
    CHECK(validatePixelSegments(patch.segments,
                                {run("wall", panels * 128 * 128)}).empty());

    LoadSpec panel;
    panel.id = "panel";
    panel.count = panels;
    panel.maxWattsEach = 180;
    panel.avgWattsEach = 90;
    auto totals = totalLoad({panel});
    CHECK_NEAR(totals.designW, 5760, 1e-9);
    CircuitSpec circuit;
    circuit.id = "distro";
    const int needed = circuitsNeeded(totals.designW, circuit, 1.25);
    CHECK(needed == 3); // 7200 / 2796.8 -> 3
    std::vector<CircuitSpec> circuits;
    for (int i = 0; i < needed; ++i) {
        CircuitSpec c = circuit;
        c.id = "c" + std::to_string(i + 1);
        circuits.push_back(c);
    }
    auto assignment = assignToCircuits({panel}, circuits);
    CHECK(assignment.ok());
    auto balance = balancePhases(assignment.circuits);
    CHECK(balance.imbalanceFraction < 0.1); // balanced assignment: 11/11/10 panels
    CHECK(assignment.circuits[0].loadIds.size() == 11);
    CHECK(assignment.circuits[2].loadIds.size() == 10);

    auto plan = planProcessorMapping({tile("panel", 128, 128, panels, 8)},
                                     {ProcessorSpec::gigabit4Port()});
    CHECK(plan.ok());
    CHECK(plan.canvasWidthPx == 1024 && plan.canvasHeightPx == 512);
    CHECK(plan.totalPixels == patch.totalPhysicalPixels);
}

// ------------------------------------------------- pixel-mapping editor
static void testPixelMapEditor() {
    auto ed = makeDemoPixelMap();
    CHECK(ed.state().width == 12 && ed.state().height == 6);
    CHECK(ed.state().fixtures.size() == 60);
    int assigned = 0;
    for (auto& c : ed.state().cells) if (!c.empty()) ++assigned;
    CHECK(assigned == 60); // 12 cells left empty for editing
    CHECK(!hasCode(ed.validate(), "dmx-overlap"));
    CHECK(hasCode(ed.validate(), "empty-cells"));
    // Serpentine: fixture 13 starts row 2 at the right edge.
    CHECK(ed.cellOf(ed.state().fixtures[12].id) == 1 * 12 + 11);
    CHECK(ed.cellOf(ed.state().fixtures[0].id) == 0);

    // Assign moves a fixture; occupant becomes unassigned; undo/redo.
    const std::string first = ed.state().fixtures[0].id;
    const std::string second = ed.state().fixtures[1].id;
    CHECK(ed.assign(11, 5, first));            // empty cell, move
    CHECK(ed.cellOf(first) == 71);
    CHECK(ed.state().cells[0].empty());
    CHECK(ed.assign(1, 0, first));             // onto second's cell
    CHECK(ed.cellOf(second) == -1);
    CHECK(ed.undo() && ed.cellOf(first) == 71 && ed.cellOf(second) == 1);
    CHECK(ed.redo() && ed.cellOf(first) == 1);
    CHECK(ed.undo() && ed.undo() && ed.cellOf(first) == 0);
    CHECK(!ed.assign(12, 0, first));           // out of grid, no change
    CHECK(!ed.assign(0, 0, "nope"));
    CHECK(ed.cellOf(first) == 0);
    CHECK(ed.swapCells(0, 0, 1, 0));
    CHECK(ed.cellOf(first) == 1 && ed.cellOf(second) == 0);
    CHECK(ed.unassign(1, 0) && ed.cellOf(first) == -1);
    CHECK(ed.undo() && ed.cellOf(first) == 1);

    // Resize keeps in-bounds, drops out-of-bounds assignments.
    CHECK(ed.resize(6, 3));
    CHECK(ed.state().cells.size() == 18);
    CHECK(ed.undo() && ed.state().width == 12);
    CHECK(!ed.resize(0, 3));
    CHECK(ed.clearAssignments());
    CHECK(ed.cellOf(second) == -1);
    CHECK(hasCode(ed.validate(), "unassigned-fixture"));
    CHECK(ed.autoAssign(false));               // linear order
    CHECK(ed.cellOf(ed.state().fixtures[12].id) == 12);

    // Add/remove fixture + duplicate/patch rejection.
    MapFixture extra; extra.id = "extra"; extra.universe = 9; extra.address = 1;
    CHECK(ed.addFixture(extra));
    CHECK(!ed.addFixture(extra));
    MapFixture bad = extra; bad.id = "bad"; bad.address = 511; // RGB overflows
    CHECK(!ed.addFixture(bad));
    CHECK(ed.assign(11, 5, "extra"));
    CHECK(ed.removeFixture("extra"));
    CHECK(ed.state().cells[71].empty());
    CHECK(!ed.removeFixture("extra"));
}

static void testPixelMapSampleDmx() {
    PixelMapState st; st.width = 2; st.height = 1; st.cells = {"a", "b"};
    MapFixture a; a.id = "a"; a.format = ColorFormat::RGBW; a.address = 1;
    MapFixture b; b.id = "b"; b.format = ColorFormat::GRB; b.address = 5;
    st.fixtures = {a, b};
    st.params.generator = Generator::Solid;
    st.params.colorA = {1.0, 0.5, 0.0};
    PixelMapEditor ed(st);
    auto res = ed.sample(0.0);
    CHECK(res.ok());
    CHECK(res.universes.size() == 1);
    const auto& u = res.universes.at(1);
    CHECK(u[0] == 255 && u[1] == 128 && u[2] == 0 && u[3] == 0); // RGBW, W=min=0
    CHECK(u[4] == 128 && u[5] == 255 && u[6] == 0);              // GRB order
    CHECK(res.activeChannels == 4);
    CHECK(res.checksum != 0);
    // Brightness + gamma shape the bytes.
    auto p = st.params; p.brightness = 0.5; p.gamma = 2.0;
    CHECK(ed.setParams(p));
    res = ed.sample(0.0);
    CHECK(res.universes.at(1)[0] == 128);  // 1^2 * .5
    CHECK(res.universes.at(1)[1] == 32);   // .5^2 * .5 = .125
    CHECK(!ed.setParams([&]{ auto q = p; q.brightness = 2; return q; }()));

    // Every generator: right size, in range, deterministic, animated ones move.
    for (auto g : {Generator::Solid, Generator::Gradient, Generator::Rainbow,
                   Generator::Checker, Generator::Plasma, Generator::Chase,
                   Generator::Bars}) {
        ContentParams cp; cp.generator = g;
        auto f1 = generateContent(12, 6, cp, 0.0);
        auto f2 = generateContent(12, 6, cp, 0.0);
        CHECK(f1.size() == 72 && f1 == f2);
        bool inRange = true;
        for (auto& c : f1)
            inRange &= c.r >= 0 && c.r <= 1 && c.g >= 0 && c.g <= 1 &&
                       c.b >= 0 && c.b <= 1;
        CHECK(inRange);
        if (g == Generator::Plasma || g == Generator::Rainbow ||
            g == Generator::Chase)
            CHECK(generateContent(12, 6, cp, 1.0) != f1);
    }
    CHECK(generateContent(0, 6, ContentParams{}, 0).empty());

    // Source raster sampling e2e: 2x1 red|blue, nearest + bilinear centre.
    PixelMapState st2; st2.width = 2; st2.height = 1; st2.cells = {"a", "b"};
    MapFixture a2; a2.id = "a"; a2.address = 1;
    MapFixture b2; b2.id = "b"; b2.address = 4;
    st2.fixtures = {a2, b2};
    PixelMapEditor ed2(st2);
    std::vector<Rgb> src = {{1, 0, 0}, {0, 0, 1}};
    res = ed2.sampleSource(src, 2, 1, SampleMode::Nearest);
    CHECK(res.universes.at(1)[0] == 255 && res.universes.at(1)[5] == 255);
    CHECK(res.universes.at(1)[2] == 0 && res.universes.at(1)[3] == 0);
    res = ed2.sampleSource(src, 4, 1, SampleMode::Nearest); // bad source
    CHECK(hasCode(res.issues, "bad-source"));

    // Overlap: reported, neither fixture half-written.
    PixelMapState st3 = st2; st3.fixtures[1].address = 2;
    PixelMapEditor ed3(st3);
    CHECK(hasCode(ed3.validate(), "dmx-overlap"));
    res = ed3.sample(0.0);
    CHECK(!res.ok() && res.activeChannels == 0);
}

static void testPixelMapSaveLoad() {
    auto ed = makeDemoPixelMap();
    CHECK(ed.assign(11, 5, ed.state().fixtures[0].id));
    const std::string json = ed.toJson();
    PixelMapEditor loaded;
    CHECK(loaded.fromJson(json));
    CHECK(loaded.state() == ed.state());
    CHECK(loaded.sample(0.5).checksum == ed.sample(0.5).checksum);
    CHECK(loaded.undo()); // load is one undo step (back to empty 12x6)
    CHECK(loaded.state().fixtures.empty());
    CHECK(loaded.redo() && loaded.state() == ed.state());
    // Malformed / foreign / duplicate data rejected, state untouched.
    const auto before = loaded.state();
    CHECK(!loaded.fromJson("{not json"));
    CHECK(!loaded.fromJson("{\"format\":\"other\"}"));
    std::string dup = json;
    const auto pos = dup.find("\"cells\":[\"");
    CHECK(pos != std::string::npos);
    dup.replace(pos + 9, 0, "\"" + ed.state().fixtures[1].id + "\",");
    // (now cells has 73 entries -> rejected on size)
    CHECK(!loaded.fromJson(dup));
    CHECK(loaded.state() == before);
    CHECK(!loaded.lastError().empty());
}

int main() {
    testPixelBasics();
    testPixelGroupingPinsReserved();
    testPixelUnsplittableAndFailures();
    testGridOrder();
    testPowerTotals();
    testCircuits();
    testPsuCableEnergy();
    testProcessorSpecs();
    testProcessorMapping();
    testWallIntegration();
    testPixelMapEditor();
    testPixelMapSampleDmx();
    testPixelMapSaveLoad();
    std::cout << "led2 tests: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
