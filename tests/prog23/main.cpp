// LUMEN prog23 programmer-depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/prog2/prog2.cpp
//        src/prog3/prog3.cpp src/prog4/prog4.cpp src/prog5/prog5.cpp
//        src/prog6/prog6.cpp src/prog7/prog7.cpp src/prog8/prog8.cpp
//        src/prog9/prog9.cpp src/prog10/prog10.cpp src/prog11/prog11.cpp
//        src/prog12/prog12.cpp src/prog13/prog13.cpp src/prog14/prog14.cpp
//        src/prog15/prog15.cpp src/prog16/prog16.cpp src/prog17/prog17.cpp
//        src/prog18/prog18.cpp src/prog19/prog19.cpp src/prog20/prog20.cpp
//        src/prog21/prog21.cpp src/prog22/prog22.cpp src/prog23/prog23.cpp
//        tests/prog23/main.cpp -o /tmp/prog23_tests && /tmp/prog23_tests
#include "lumen/prog23/prog23.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <set>

using namespace lumen::prog23;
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
static prog2::ProgrammerDesk& deskOf(Prog23Desk& desk) {
    return desk.prog22.prog21.prog20.prog19.prog18.prog17.prog16.prog15
        .prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5
        .prog4.prog3.desk;
}
static double planVal(const ValueMap& values, FixtureId id,
                      const std::string& attr = "dimmer") {
    auto fi = values.find(id);
    if (fi == values.end()) return -1.0;
    auto ai = fi->second.find(attr);
    return ai == fi->second.end() ? -1.0 : ai->second;
}
static ValueMap rowOf(std::initializer_list<double> vals) {
    ValueMap out;
    FixtureId id = 1;
    for (double v : vals) out[id++]["dimmer"] = v;
    return out;
}

// --------------------------------------------------------------- isotonic
static void testIsotonic() {
    std::vector<double> fit = isotonicFit({0.1, 0.9, 0.2, 0.8});
    CHECK(fit.size() == 4);
    CHECK_NEAR(fit[0], 0.1);
    CHECK_NEAR(fit[1], 0.55);  // 0.9/0.2 pooled
    CHECK_NEAR(fit[2], 0.55);
    CHECK_NEAR(fit[3], 0.8);

    std::vector<double> down =
        isotonicFit({0.9, 0.1, 0.8, 0.2}, {}, IsoDirection::Decreasing);
    CHECK_NEAR(down[0], 0.9);
    CHECK_NEAR(down[1], 0.45);
    CHECK_NEAR(down[2], 0.45);
    CHECK_NEAR(down[3], 0.2);

    // Weighted pooling: the heavier side pulls the block level.
    CHECK_NEAR(isotonicFit({1.0, 0.0}, {3.0, 1.0})[0], 0.75);
    CHECK_NEAR(isotonicFit({1.0, 0.0}, {1.0, 3.0})[0], 0.25);
    // Bad weights read as 1.
    CHECK_NEAR(isotonicFit({1.0, 0.0}, {0.0, -2.0})[0], 0.5);

    // Minimum step turns a flat look into an even ramp.
    std::vector<double> stepped =
        isotonicFit({0.5, 0.5, 0.5}, {}, IsoDirection::Increasing, 0.1);
    CHECK_NEAR(stepped[0], 0.4);
    CHECK_NEAR(stepped[1], 0.5);
    CHECK_NEAR(stepped[2], 0.6);
    std::vector<double> steppedDown =
        isotonicFit({0.5, 0.5, 0.5}, {}, IsoDirection::Decreasing, 0.1);
    CHECK_NEAR(steppedDown[0], 0.6);
    CHECK_NEAR(steppedDown[2], 0.4);

    CHECK(isotonicFit({}).empty());
    CHECK_NEAR(isotonicFit({0.3})[0], 0.3);
    std::vector<double> mono = isotonicFit({0.1, 0.2, 0.2, 0.9});
    CHECK_NEAR(mono[1], 0.2);
    CHECK_NEAR(mono[3], 0.9);
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK_NEAR(isotonicFit({nan, 1.0})[0], 0.0);

    // The fit is the closest monotone sequence: brute-force a
    // coarse grid for a 3-point case and compare SSE.
    std::vector<double> y = {0.8, 0.1, 0.6};
    std::vector<double> f = isotonicFit(y);
    double fitSse = 0.0;
    for (int i = 0; i < 3; ++i) fitSse += (f[i] - y[i]) * (f[i] - y[i]);
    for (int a = 0; a <= 20; ++a)
        for (int b = a; b <= 20; ++b)
            for (int c = b; c <= 20; ++c) {
                double sse = (a / 20.0 - y[0]) * (a / 20.0 - y[0]) +
                             (b / 20.0 - y[1]) * (b / 20.0 - y[1]) +
                             (c / 20.0 - y[2]) * (c / 20.0 - y[2]);
                CHECK(fitSse <= sse + 1e-12);
            }

    ValueMap current = rowOf({0.1, 0.9, 0.2, 0.8});
    IsoPlan plan = planIsotonic({1, 2, 3, 4, 5}, "dimmer", current);
    CHECK(plan.missing == std::vector<FixtureId>({5}));
    CHECK(plan.violations == 1);
    CHECK(plan.blocks.size() == 3);
    CHECK(plan.blocks[1].start == 1 && plan.blocks[1].end == 2);
    CHECK(plan.blocks[1].count() == 2);
    CHECK_NEAR(plan.blocks[1].value, 0.55);
    CHECK_NEAR(plan.residualSse, 0.245);
    CHECK(plan.changed == 2);
    CHECK_NEAR(plan.maxDelta, 0.35);
    CHECK_NEAR(planVal(plan.values, 2), 0.55);

    IsoSpec half;
    half.amount = 0.5;
    IsoPlan blended = planIsotonic({1, 2, 3, 4}, "dimmer", current, half);
    CHECK_NEAR(planVal(blended.values, 2), 0.725);
    IsoSpec zero;
    zero.amount = 0.0;
    IsoPlan identity = planIsotonic({1, 2, 3, 4}, "dimmer", current, zero);
    CHECK(identity.changed == 0);
    CHECK_NEAR(planVal(identity.values, 2), 0.9);

    IsoSpec bad;
    bad.minStep = 0.5;
    CHECK(!bad.validate().empty());
    bad.minStep = 0.1;
    bad.amount = 2.0;
    CHECK(!bad.validate().empty());
    CHECK(isoDirectionFromName("DOWN") == IsoDirection::Decreasing);
    CHECK(!isoDirectionFromName("sideways").has_value());
    CHECK(isoDirectionName(IsoDirection::Increasing) == "increasing");
}

// ------------------------------------------------------------- components
static ValueMap grid3x3() {
    // 1 1 0 / 0 1 0 / 0 0 1  (mask at threshold 0.5)
    return rowOf({1, 1, 0, 0, 1, 0, 0, 0, 1});
}
static void testComponents() {
    ComponentSpec spec;
    spec.columns = 3;
    ComponentPlan plan =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", grid3x3(), spec);
    CHECK(plan.components.size() == 2);
    CHECK(plan.maskCount == 4);
    CHECK(plan.largestSize == 3);
    CHECK(plan.components[0].fixtures ==
          std::vector<FixtureId>({1, 2, 5}));
    CHECK(plan.components[1].fixtures == std::vector<FixtureId>({9}));
    CHECK(plan.labelOf.at(5) == 0 && plan.labelOf.at(9) == 1);
    CHECK(plan.labelOf.count(3) == 0);  // non-mask unlabelled
    CHECK(plan.components[0].minRow == 0 && plan.components[0].maxRow == 1);
    CHECK(plan.components[0].minCol == 0 && plan.components[0].maxCol == 1);
    // LabelLevel: first component lo, last hi, non-mask lo.
    CHECK_NEAR(planVal(plan.values, 1), 0.0);
    CHECK_NEAR(planVal(plan.values, 9), 1.0);
    CHECK_NEAR(planVal(plan.values, 3), 0.0);

    spec.connectivity = Connectivity::Eight;  // 5 touches 9 diagonally
    ComponentPlan eight =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", grid3x3(), spec);
    CHECK(eight.components.size() == 1);
    CHECK(eight.largestSize == 4);
    CHECK_NEAR(planVal(eight.values, 1), 0.5);  // single label -> mid
    spec.connectivity = Connectivity::Four;

    spec.mode = ComponentMode::SizeLevel;
    ComponentPlan sized =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", grid3x3(), spec);
    CHECK_NEAR(planVal(sized.values, 1), 1.0);
    CHECK_NEAR(planVal(sized.values, 9), 1.0 / 3.0);

    ValueMap varied = rowOf({0.6, 0.9, 0.2, 0.1, 0.75, 0.3, 0.0, 0.4, 0.8});
    spec.mode = ComponentMode::MeanLevel;
    ComponentPlan mean =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", varied, spec);
    CHECK_NEAR(mean.components[0].mean, 0.75);
    CHECK_NEAR(mean.components[0].minValue, 0.6);
    CHECK_NEAR(mean.components[0].maxValue, 0.9);
    CHECK_NEAR(planVal(mean.values, 2), 0.75);
    CHECK_NEAR(planVal(mean.values, 3), 0.2);  // non-mask unchanged

    spec.mode = ComponentMode::KeepLargest;
    ComponentPlan keep =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", varied, spec);
    CHECK_NEAR(planVal(keep.values, 2), 0.9);  // largest kept as-is
    CHECK_NEAR(planVal(keep.values, 9), 0.0);  // stray region deleted
    CHECK_NEAR(planVal(keep.values, 3), 0.0);  // non-mask deleted too

    spec.mode = ComponentMode::RemoveSmall;
    spec.minSize = 2;
    ComponentPlan cleaned =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", varied, spec);
    CHECK_NEAR(planVal(cleaned.values, 9), 0.0);
    CHECK_NEAR(planVal(cleaned.values, 3), 0.2);  // non-mask untouched
    spec.minSize = 1;
    ComponentPlan nothingRemoved =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", varied, spec);
    CHECK_NEAR(planVal(nothingRemoved.values, 9), 0.8);

    // Inverted mask: the dark cells form two regions.
    spec.mode = ComponentMode::LabelLevel;
    spec.invertMask = true;
    ComponentPlan dark =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", grid3x3(), spec);
    CHECK(dark.maskCount == 5);
    CHECK(dark.components.size() == 2);
    spec.invertMask = false;

    // A missing centre splits the main region; it never bridges.
    ValueMap holed = grid3x3();
    holed.erase(5);
    ComponentPlan split =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", holed, spec);
    CHECK(split.missing == std::vector<FixtureId>({5}));
    CHECK(split.components.size() == 2);
    CHECK(split.components[0].fixtures == std::vector<FixtureId>({1, 2}));
    CHECK(planVal(split.values, 5) == -1.0);

    // Amount blends toward the target.
    spec.mode = ComponentMode::KeepLargest;
    spec.amount = 0.5;
    ComponentPlan blended =
        planComponents({1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer", varied, spec);
    CHECK_NEAR(planVal(blended.values, 9), 0.4);

    ComponentSpec bad;
    bad.columns = 0;
    CHECK(!bad.validate().empty());
    bad.columns = 3;
    bad.lo = 0.8;
    bad.hi = 0.2;
    CHECK(!bad.validate().empty());
    CHECK(componentModeFromName("keep-largest") ==
          ComponentMode::KeepLargest);
    CHECK(connectivityFromName("8") == Connectivity::Eight);
    CHECK(!componentModeFromName("bogus").has_value());
}

// -------------------------------------------------------------- bilateral
static void testBilateral() {
    BilateralSpec spec;
    spec.columns = 4;
    // Flat stays flat, no gradient.
    BilateralPlan flat =
        planBilateral({1, 2, 3, 4}, "dimmer", rowOf({0.5, 0.5, 0.5, 0.5}),
                      spec);
    CHECK(flat.changed == 0);
    CHECK_NEAR(flat.gradientBefore, 0.0);
    CHECK_NEAR(flat.meanAfter, 0.5);

    // Hard edge: a tight range kernel preserves it, a loose one
    // (plain Gaussian) bleeds across.
    ValueMap edge = rowOf({0.0, 0.0, 1.0, 1.0});
    spec.sigmaSpace = 10.0;
    spec.sigmaRange = 0.05;
    BilateralPlan kept = planBilateral({1, 2, 3, 4}, "dimmer", edge, spec);
    CHECK(planVal(kept.values, 2) < 0.01);
    CHECK(planVal(kept.values, 3) > 0.99);
    spec.sigmaRange = 2.0;
    BilateralPlan bled = planBilateral({1, 2, 3, 4}, "dimmer", edge, spec);
    CHECK(planVal(bled.values, 2) > 0.25);
    // The edge jump itself shrinks (mean gradient over a pure
    // step is conserved, so compare the jump across the edge).
    CHECK(planVal(bled.values, 3) - planVal(bled.values, 2) < 0.5);
    CHECK(planVal(kept.values, 3) - planVal(kept.values, 2) > 0.98);

    // Impulse on a dark field survives a tight range kernel.
    BilateralSpec grid;
    grid.columns = 3;
    grid.sigmaRange = 0.15;
    BilateralPlan impulse = planBilateral(
        {1, 2, 3, 4, 5, 6, 7, 8, 9}, "dimmer",
        rowOf({0, 0, 0, 0, 1, 0, 0, 0, 0}), grid);
    CHECK(planVal(impulse.values, 5) > 0.99);
    CHECK(planVal(impulse.values, 1) < 0.01);

    // Small noise on a flat field is smoothed (gradient drops).
    BilateralSpec row;
    row.columns = 4;
    row.sigmaRange = 0.15;
    BilateralPlan denoised = planBilateral(
        {1, 2, 3, 4}, "dimmer", rowOf({0.50, 0.54, 0.46, 0.50}), row);
    CHECK(denoised.gradientAfter < denoised.gradientBefore);
    CHECK(denoised.changed > 0);
    CHECK_NEAR(denoised.meanBefore, 0.5);

    // Radius 0 and amount 0 are identities; missing stays missing.
    row.radius = 0;
    BilateralPlan identity = planBilateral(
        {1, 2, 3, 4}, "dimmer", rowOf({0.1, 0.9, 0.2, 0.8}), row);
    CHECK(identity.changed == 0);
    row.radius = 1;
    row.amount = 0.0;
    CHECK(planBilateral({1, 2, 3, 4}, "dimmer",
                        rowOf({0.1, 0.9, 0.2, 0.8}), row)
              .changed == 0);
    ValueMap holed = rowOf({0.5, 0.5, 0.5, 0.5});
    holed.erase(2);
    row.amount = 1.0;
    BilateralPlan missing = planBilateral({1, 2, 3, 4}, "dimmer", holed, row);
    CHECK(missing.missing == std::vector<FixtureId>({2}));
    CHECK(planVal(missing.values, 2) == -1.0);
    CHECK_NEAR(planVal(missing.values, 1), 0.5);

    // More iterations smooth more.
    BilateralSpec iter;
    iter.columns = 4;
    iter.sigmaRange = 2.0;
    BilateralPlan one =
        planBilateral({1, 2, 3, 4}, "dimmer", edge, iter);
    iter.iterations = 8;
    BilateralPlan many =
        planBilateral({1, 2, 3, 4}, "dimmer", edge, iter);
    CHECK(many.gradientAfter < one.gradientAfter);

    BilateralSpec bad;
    bad.radius = 99;
    CHECK(!bad.validate().empty());
    bad.radius = 1;
    bad.sigmaRange = 0.0;
    CHECK(!bad.validate().empty());
}

// ------------------------------------------------------------ phyllotaxis
static void testPhyllotaxis() {
    CHECK_NEAR(goldenAngleDegrees(), 137.50776405003785);
    PhylloPoint centre = phyllotaxisPoint(0);
    CHECK_NEAR(centre.x, 0.0);
    CHECK_NEAR(centre.y, 0.0);
    PhylloPoint first = phyllotaxisPoint(1);
    CHECK_NEAR(first.radius, 1.0);
    CHECK_NEAR(first.angleDegrees, goldenAngleDegrees());
    CHECK_NEAR(first.x * first.x + first.y * first.y, 1.0);
    CHECK_NEAR(phyllotaxisPoint(4).radius, 2.0);
    // Quarter-turn divergence walks the axes.
    PhylloPoint q1 = phyllotaxisPoint(1, 90.0);
    CHECK_NEAR(q1.x, 0.0);
    CHECK_NEAR(q1.y, 1.0);
    PhylloPoint q2 = phyllotaxisPoint(2, 90.0);
    CHECK_NEAR(q2.x, -std::sqrt(2.0));
    CHECK_NEAR(q2.y, 0.0);
    // Invalid divergence reads as golden.
    CHECK_NEAR(phyllotaxisPoint(1, 720.0).angleDegrees,
               goldenAngleDegrees());
    CHECK_NEAR(phyllotaxisPoint(1, -5.0).angleDegrees,
               goldenAngleDegrees());

    PhylloSpec spec;  // Radius, golden
    PhylloPlan plan = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK(plan.points.size() == 5);
    CHECK_NEAR(planVal(plan.values, 1), 0.0);
    CHECK_NEAR(planVal(plan.values, 2), 0.5);
    CHECK_NEAR(planVal(plan.values, 3), std::sqrt(0.5));
    CHECK_NEAR(planVal(plan.values, 5), 1.0);
    spec.reverse = true;
    PhylloPlan reversed = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK_NEAR(planVal(reversed.values, 1), 1.0);
    CHECK_NEAR(planVal(reversed.values, 5), 0.0);
    spec.reverse = false;
    spec.lo = 0.2;
    spec.hi = 0.6;
    PhylloPlan scaled = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK_NEAR(planVal(scaled.values, 1), 0.2);
    CHECK_NEAR(planVal(scaled.values, 5), 0.6);
    spec.lo = 0.0;
    spec.hi = 1.0;

    spec.mode = PhylloMode::Angle;
    spec.divergenceDegrees = 90.0;
    PhylloPlan angle = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK_NEAR(planVal(angle.values, 1), 0.0);
    CHECK_NEAR(planVal(angle.values, 2), 0.25);
    CHECK_NEAR(planVal(angle.values, 4), 0.75);
    CHECK_NEAR(planVal(angle.values, 5), 0.0);  // wraps
    spec.phaseTurns = 0.5;
    PhylloPlan phased = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK_NEAR(planVal(phased.values, 1), 0.5);
    spec.phaseTurns = 0.0;

    spec.mode = PhylloMode::SpiralIndex;
    PhylloPlan spiral = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK_NEAR(planVal(spiral.values, 3), 0.5);
    spec.mode = PhylloMode::Ring;
    PhylloPlan ring = planPhyllotaxis({1, 2, 3, 4, 5}, "dimmer", spec);
    CHECK_NEAR(planVal(ring.values, 2), 0.0);            // sqrt(1)
    CHECK_NEAR(planVal(ring.values, 3), std::sqrt(2.0) - 1.0);
    CHECK_NEAR(planVal(ring.values, 5), 0.0);            // sqrt(4)

    // Single fixture reads mid-range; duplicates collapse.
    PhylloPlan single = planPhyllotaxis({7, 7}, "dimmer", PhylloSpec{});
    CHECK(single.values.size() == 1);
    CHECK_NEAR(planVal(single.values, 7), 0.5);
    CHECK(planPhyllotaxis({}, "dimmer").values.empty());

    // Golden packing spaces points better than 90-degree spokes.
    std::vector<FixtureId> many;
    for (FixtureId id = 1; id <= 50; ++id) many.push_back(id);
    PhylloPlan golden = planPhyllotaxis(many, "dimmer", PhylloSpec{});
    PhylloSpec spokes;
    spokes.divergenceDegrees = 90.0;
    PhylloPlan spokePlan = planPhyllotaxis(many, "dimmer", spokes);
    CHECK(golden.minSpacing > spokePlan.minSpacing);
    CHECK(golden.minSpacing > 0.1);

    // Angle order sweeps around the disc.
    PhylloSpec quarter;
    quarter.divergenceDegrees = 90.0;
    CHECK(phyllotaxisOrder({1, 2, 3, 4, 5}, quarter) ==
          std::vector<FixtureId>({1, 5, 2, 3, 4}));
    CHECK(phyllotaxisOrder({}, quarter).empty());

    PhylloSpec bad;
    bad.divergenceDegrees = 360.0;
    CHECK(!bad.validate().empty());
    bad.divergenceDegrees = 0.0;  // golden sentinel is valid
    CHECK(bad.validate().empty());
    CHECK(phylloModeFromName("ring") == PhylloMode::Ring);
    CHECK(!phylloModeFromName("bogus").has_value());
}

// ------------------------------------------------------------- gray-scott
static void testGrayScott() {
    CHECK_NEAR(grayScottPresetParams(GrayScottPreset::Coral).first, 0.0545);
    CHECK_NEAR(grayScottPresetParams(GrayScottPreset::Mitosis).second,
               0.0649);
    CHECK(grayScottPresetFromName("MAZE") == GrayScottPreset::Maze);
    CHECK(grayScottSeedFromName("center") == GrayScottSeed::Centre);
    CHECK(grayScottFieldFromName("diff") == GrayScottField::Difference);
    CHECK(!grayScottPresetFromName("bogus").has_value());

    // 32x32: on a tiny torus the coral fills the grid, exhausts
    // U everywhere and collapses; here it has room to grow.
    std::vector<FixtureId> grid;
    for (FixtureId id = 1; id <= 1024; ++id) grid.push_back(id);
    GrayScottSpec spec;
    spec.columns = 32;
    spec.steps = 0;  // seed field only
    GrayScottPlan seed = planGrayScott(grid, "dimmer", {}, spec);
    CHECK(seed.values.size() == 1024);
    CHECK(seed.activeCells == 36);      // 6x6 centre patch
    CHECK_NEAR(seed.maxV, 1.0);
    CHECK_NEAR(seed.meanV, 36.0 / 1024.0);
    CHECK_NEAR(planVal(seed.values, 496), 1.0);  // V=1, gain clamps
    CHECK_NEAR(planVal(seed.values, 1), 0.0);
    CHECK(seed.stepsRun == 0);
    CHECK_NEAR(seed.feedUsed, 0.0545);  // coral preset
    CHECK_NEAR(seed.killUsed, 0.062);

    // The pattern grows and is deterministic.
    spec.steps = 200;
    GrayScottPlan grown = planGrayScott(grid, "dimmer", {}, spec);
    GrayScottPlan again = planGrayScott(grid, "dimmer", {}, spec);
    CHECK(grown.activeCells > 36);
    CHECK(grown.maxV > 0.25);
    CHECK(grown.meanV > seed.meanV);
    CHECK(grown.values == again.values);
    for (const auto& [id, attrs] : grown.values) {
        (void)id;
        double v = attrs.at("dimmer");
        CHECK(v >= 0.0 && v <= 1.0);
    }

    // Ring seed: active ring, dark centre.
    spec.steps = 0;
    spec.seed = GrayScottSeed::Ring;
    GrayScottPlan ring = planGrayScott(grid, "dimmer", {}, spec);
    CHECK(ring.activeCells > 4);
    CHECK_NEAR(planVal(ring.values, 496), 0.0);
    spec.seed = GrayScottSeed::Centre;

    // FromCurrent seeding and the U / Difference fields.
    spec.seed = GrayScottSeed::FromCurrent;
    spec.gain = 1.0;
    ValueMap current = rowOf({0.8, 0.0, 0.4, 0.2});
    GrayScottSpec small = spec;
    small.columns = 2;
    GrayScottPlan fromCur =
        planGrayScott({1, 2, 3, 4, 5}, "dimmer", current, small);
    CHECK(fromCur.missing == std::vector<FixtureId>({5}));
    CHECK_NEAR(planVal(fromCur.values, 1), 0.8);  // V = value
    CHECK_NEAR(planVal(fromCur.values, 5), 0.0);
    small.field = GrayScottField::U;
    GrayScottPlan uField =
        planGrayScott({1, 2, 3, 4}, "dimmer", current, small);
    CHECK_NEAR(planVal(uField.values, 1), 0.2);  // U = 1 - V
    small.field = GrayScottField::Difference;
    GrayScottPlan diff =
        planGrayScott({1, 2, 3, 4}, "dimmer", current, small);
    CHECK_NEAR(planVal(diff.values, 1), 0.2);  // (0.2-0.8+1)/2
    CHECK_NEAR(planVal(diff.values, 2), 1.0);

    // Wrap vs clamped edges diverge once chemistry reaches a border.
    GrayScottSpec edge;
    edge.columns = 4;
    edge.steps = 60;
    edge.seed = GrayScottSeed::FromCurrent;
    ValueMap corner = rowOf({1, 0, 0, 0, 0, 0, 0, 0,
                             0, 0, 0, 0, 0, 0, 0, 0});
    std::vector<FixtureId> ids16;
    for (FixtureId id = 1; id <= 16; ++id) ids16.push_back(id);
    edge.wrap = true;
    GrayScottPlan wrapped = planGrayScott(ids16, "dimmer", corner, edge);
    edge.wrap = false;
    GrayScottPlan clamped = planGrayScott(ids16, "dimmer", corner, edge);
    CHECK(wrapped.values != clamped.values);

    // Custom feed/kill, and Custom preset falls back to the spec.
    GrayScottSpec custom;
    custom.usePreset = false;
    custom.feed = 0.03;
    custom.kill = 0.05;
    CHECK_NEAR(custom.feedKill().first, 0.03);
    custom.usePreset = true;
    custom.preset = GrayScottPreset::Custom;
    CHECK_NEAR(custom.feedKill().second, 0.05);
    custom.preset = GrayScottPreset::Waves;
    CHECK_NEAR(custom.feedKill().first, 0.014);

    // Short last row: only real fixtures are valued.
    GrayScottSpec ragged;
    ragged.columns = 4;
    ragged.steps = 10;
    GrayScottPlan raggedPlan = planGrayScott(
        {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}, "dimmer", {}, ragged);
    CHECK(raggedPlan.values.size() == 10);

    GrayScottSpec bad;
    bad.steps = -1;
    CHECK(!bad.validate().empty());
    bad.steps = 10;
    bad.feed = 0.3;
    CHECK(!bad.validate().empty());
    bad.feed = 0.05;
    bad.gain = 99.0;
    CHECK(!bad.validate().empty());
}

// ----------------------------------------------------------------- facade
static void testFacade() {
    Prog23Desk desk;
    deskOf(desk).live.select({1, 2, 3, 4});
    desk.applyValues(rowOf({0.1, 0.9, 0.2, 0.8}));
    EditReport23 iso = desk.applyIsotonicSelection("dimmer");
    CHECK(iso.applied == 4);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 2, "dimmer"), 0.55);
    CHECK(desk.prog22.prog21.prog20.prog19.prog18.prog17.prog16.prog15
              .prog14.provenance.sourceOf(1, "dimmer") ==
          prog14::ProvenanceSource::Relative);

    deskOf(desk).live.select({1, 2, 3, 4, 5, 6, 7, 8, 9});
    desk.applyValues(grid3x3());
    desk.components.columns = 3;
    desk.components.mode = ComponentMode::KeepLargest;
    EditReport23 comps = desk.applyComponentsSelection("dimmer");
    CHECK(comps.applied == 9);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 9, "dimmer"), 0.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 1.0);
    CHECK(desk.previewComponents("dimmer").components.size() == 1);

    desk.bilateral.columns = 3;
    EditReport23 bil = desk.applyBilateralSelection("dimmer");
    CHECK(bil.applied == 9);

    // Park still wins over a phyllotaxis write.
    deskOf(desk).park.parkAttribute(2, "dimmer", 0.0);
    EditReport23 phyllo = desk.applyPhyllotaxisSelection("dimmer");
    CHECK(phyllo.applied == 8 && phyllo.skippedParked == 1);
    deskOf(desk).park.unparkAttribute(2, "dimmer");
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 1, "dimmer"), 0.0);
    CHECK_NEAR(entryVal(deskOf(desk).live.entries(), 9, "dimmer"), 1.0);

    deskOf(desk).live.select({1, 2, 3, 4, 5});
    desk.phyllo.divergenceDegrees = 90.0;
    CHECK(desk.reorderSelectionPhyllotaxis());
    CHECK(deskOf(desk).live.selection().ids() ==
          std::vector<FixtureId>({1, 5, 2, 3, 4}));
    desk.phyllo.divergenceDegrees = 0.0;

    deskOf(desk).live.select({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
                              15, 16});
    desk.grayScott.columns = 4;
    desk.grayScott.steps = 50;
    EditReport23 gs = desk.applyGrayScottSelection("dimmer");
    CHECK(gs.applied == 16);
    CHECK(desk.previewGrayScott("dimmer").maxV > 0.0);

    // prog18's route spec has no default attributes; set them so
    // the whole-stack validation can read clean.
    desk.prog22.prog21.prog20.prog19.prog18.route.source = "red";
    desk.prog22.prog21.prog20.prog19.prog18.route.target = "green";
    CHECK(desk.validateAll().empty());
    CHECK(!desk.outputValues().empty());
}

// ------------------------------------------------------------ persistence
static void testPersistence() {
    Prog23Desk desk;
    deskOf(desk).live.select({1, 2});
    desk.setAttribute("dimmer", 0.6);
    desk.isotonic.direction = IsoDirection::Decreasing;
    desk.isotonic.minStep = 0.05;
    desk.isotonic.amount = 0.75;
    desk.components.columns = 6;
    desk.components.threshold = 0.4;
    desk.components.invertMask = true;
    desk.components.connectivity = Connectivity::Eight;
    desk.components.mode = ComponentMode::RemoveSmall;
    desk.components.minSize = 3;
    desk.components.lo = 0.1;
    desk.components.hi = 0.9;
    desk.components.amount = 0.5;
    desk.bilateral.columns = 6;
    desk.bilateral.radius = 2;
    desk.bilateral.sigmaSpace = 1.5;
    desk.bilateral.sigmaRange = 0.25;
    desk.bilateral.iterations = 3;
    desk.bilateral.amount = 0.5;
    desk.phyllo.mode = PhylloMode::Ring;
    desk.phyllo.divergenceDegrees = 99.5;
    desk.phyllo.phaseTurns = 0.25;
    desk.phyllo.lo = 0.1;
    desk.phyllo.hi = 0.9;
    desk.phyllo.reverse = true;
    desk.grayScott.columns = 12;
    desk.grayScott.steps = 321;
    desk.grayScott.preset = GrayScottPreset::Maze;
    desk.grayScott.usePreset = false;
    desk.grayScott.feed = 0.03;
    desk.grayScott.kill = 0.05;
    desk.grayScott.seed = GrayScottSeed::Ring;
    desk.grayScott.wrap = false;
    desk.grayScott.field = GrayScottField::Difference;
    desk.grayScott.gain = 1.5;
    desk.grayScott.lo = 0.1;
    desk.grayScott.hi = 0.9;

    std::string json = desk.toJson();
    Prog23Desk restored;
    std::string error;
    CHECK(restored.fromJson(json, &error));
    CHECK(error.empty());
    CHECK(restored.toJson() == json);  // stable round-trip
    CHECK(restored.isotonic.direction == IsoDirection::Decreasing);
    CHECK_NEAR(restored.isotonic.minStep, 0.05);
    CHECK(restored.components.connectivity == Connectivity::Eight);
    CHECK(restored.components.mode == ComponentMode::RemoveSmall);
    CHECK(restored.components.invertMask);
    CHECK(restored.components.minSize == 3);
    CHECK(restored.bilateral.radius == 2);
    CHECK_NEAR(restored.bilateral.sigmaRange, 0.25);
    CHECK(restored.bilateral.iterations == 3);
    CHECK(restored.phyllo.mode == PhylloMode::Ring);
    CHECK_NEAR(restored.phyllo.divergenceDegrees, 99.5);
    CHECK(restored.phyllo.reverse);
    CHECK(restored.grayScott.preset == GrayScottPreset::Maze);
    CHECK(!restored.grayScott.usePreset);
    CHECK(restored.grayScott.steps == 321);
    CHECK(restored.grayScott.seed == GrayScottSeed::Ring);
    CHECK(!restored.grayScott.wrap);
    CHECK(restored.grayScott.field == GrayScottField::Difference);
    CHECK_NEAR(entryVal(deskOf(restored).live.entries(), 1, "dimmer"), 0.6);

    std::string before = restored.toJson();
    CHECK(!restored.fromJson("{not json", &error));
    CHECK(!error.empty());
    CHECK(!restored.fromJson("{\"version\":23}", &error));
    CHECK(!restored.fromJson(
        "{\"version\":23,\"prog22\":\"{broken\"}", &error));
    CHECK(restored.toJson() == before);
}

int main() {
    testIsotonic();
    testComponents();
    testBilateral();
    testPhyllotaxis();
    testGrayScott();
    testFacade();
    testPersistence();
    std::cout << "prog23: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
