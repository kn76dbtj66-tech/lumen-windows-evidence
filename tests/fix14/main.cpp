// Fixture depth-14 tests (lumen::fix14). Standalone build: see README.md.
#include "lumen/fix14/fix14.hpp"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

using namespace lumen::fix14;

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
static bool hasCode(const std::vector<T>& v, const std::string& code) {
    for (const auto& i : v)
        if (i.code == code) return true;
    return false;
}
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static const double kInf = std::numeric_limits<double>::infinity();

// ------------------------------------------------------------- prism
static void testPrism() {
    CHECK(prismImageCount(3) == 3);
    CHECK(prismImageCount(8) == 8);
    CHECK(!prismImageCount(1)); // single facet does not split
    CHECK(!prismImageCount(0));
    CHECK(!prismImageCount(-3));
    CHECK(stackedPrismImageCount(3, 8) == 24);
    CHECK(!stackedPrismImageCount(1, 8));
    CHECK(!stackedPrismImageCount(3, 0));

    // offset = throw * tan(deviation); tan(45)=1
    CHECK(near(*prismImageOffsetM(10.0, 45.0), 10.0));
    CHECK(near(*prismImageOffsetM(10.0, 0.0), 0.0));
    CHECK(near(*prismImageOffsetM(0.0, 30.0), 0.0));
    CHECK(!prismImageOffsetM(-1.0, 30.0));
    CHECK(!prismImageOffsetM(10.0, 90.0));
    CHECK(!prismImageOffsetM(10.0, -1.0));
    CHECK(!prismImageOffsetM(kNaN, 30.0));
    CHECK(near(*prismDeviationDeg(10.0, 10.0), 45.0));
    CHECK(near(*prismDeviationDeg(0.0, 10.0), 0.0));
    CHECK(!prismDeviationDeg(1.0, 0.0));
    CHECK(!prismDeviationDeg(-1.0, 10.0));
    // round trip
    CHECK(near(*prismImageOffsetM(7.5, *prismDeviationDeg(2.0, 7.5)), 2.0));

    auto pos = prismImagePositions(4, 2.0, 0.0);
    CHECK(pos.size() == 4);
    CHECK(near(pos[0].xM, 2.0) && near(pos[0].yM, 0.0) && near(pos[0].angleDeg, 0.0));
    CHECK(near(pos[1].xM, 0.0) && near(pos[1].yM, 2.0) && near(pos[1].angleDeg, 90.0));
    CHECK(near(pos[2].xM, -2.0) && near(pos[2].angleDeg, 180.0));
    auto rot = prismImagePositions(3, 1.0, 370.0); // wraps to 10 deg
    CHECK(rot.size() == 3 && near(rot[0].angleDeg, 10.0) && near(rot[1].angleDeg, 130.0));
    auto neg = prismImagePositions(2, 1.0, -90.0);
    CHECK(near(neg[0].angleDeg, 270.0) && near(neg[1].angleDeg, 90.0));
    CHECK(prismImagePositions(1, 1.0, 0.0).empty());
    CHECK(prismImagePositions(3, -1.0, 0.0).empty());
    CHECK(prismImagePositions(3, 1.0, kNaN).empty());
    CHECK(prismImagePositions(3, 0.0, 0.0).size() == 3); // on axis: all at centre

    CHECK(near(*prismAdjacentSeparationM(2, 1.5), 3.0)); // diameter
    CHECK(near(*prismAdjacentSeparationM(6, 1.0), 1.0)); // hexagon chord = r
    CHECK(near(*prismAdjacentSeparationM(4, 1.0), std::sqrt(2.0)));
    CHECK(!prismAdjacentSeparationM(1, 1.0));
    CHECK(prismImagesOverlap(6, 1.0, 1.1) == true);
    CHECK(prismImagesOverlap(6, 1.0, 1.0) == false); // touching is not overlap
    CHECK(prismImagesOverlap(6, 1.0, 0.5) == false);
    CHECK(!prismImagesOverlap(6, 1.0, -0.5));
    CHECK(!prismImagesOverlap(1, 1.0, 0.5));

    CHECK(near(*prismOrbitPeriodSeconds(30.0), 2.0));
    CHECK(near(*prismOrbitPeriodSeconds(-30.0), 2.0)); // direction-agnostic
    CHECK(!prismOrbitPeriodSeconds(0.0));               // stopped: unknown, not inf
    CHECK(!prismOrbitPeriodSeconds(kInf));
    // 2*pi*1m at 60rpm = 2*pi m/s
    CHECK(near(*prismImageSpeedMps(1.0, 60.0), 6.283185307, 1e-6));
    CHECK(near(*prismImageSpeedMps(1.0, 0.0), 0.0));
    CHECK(!prismImageSpeedMps(-1.0, 60.0));
    CHECK(near(*prismRpmForImageSpeed(1.0, 6.283185307), 60.0, 1e-4));
    CHECK(near(*prismRpmForImageSpeed(2.0, 0.0), 0.0));
    CHECK(!prismRpmForImageSpeed(0.0, 1.0));
    CHECK(!prismRpmForImageSpeed(1.0, -1.0));

    CHECK(near(*frostWidenedBeamDeg(20.0, 5.0), 30.0));
    CHECK(near(*frostWidenedBeamDeg(20.0, 0.0), 20.0));
    CHECK(!frostWidenedBeamDeg(170.0, 5.0)); // would reach 180: not clamped
    CHECK(!frostWidenedBeamDeg(0.0, 5.0));
    CHECK(!frostWidenedBeamDeg(20.0, -1.0));
    CHECK(near(*frostAreaRatio(20.0, 20.0), 1.0));
    CHECK(*frostAreaRatio(20.0, 40.0) > 4.0); // tan ratio squared, > (40/20)^2
    CHECK(near(*frostIlluminanceRatio(20.0, 40.0) * *frostAreaRatio(20.0, 40.0), 1.0));
    CHECK(near(*frostIlluminanceRatio(20.0, 20.0), 1.0));
    CHECK(!frostAreaRatio(0.0, 40.0));
    CHECK(!frostAreaRatio(20.0, 180.0));

    // batch
    std::vector<PrismRequest> reqs = {
        {"A", 3, 10.0, 45.0, 30.0},
        {"B", 8, 10.0, 0.0, std::nullopt},
        {"C", std::nullopt, 10.0, 10.0, std::nullopt}, // unknown facets
        {"D", 1, 10.0, 10.0, std::nullopt},            // invalid facets
        {"A", 3, 10.0, 10.0, std::nullopt},            // duplicate
    };
    auto rep = planPrisms(reqs);
    CHECK(rep.entries.size() == 5);
    CHECK(rep.ready == 2 && rep.unknown == 1 && rep.invalid == 2);
    CHECK(rep.entries[0].verdict == PrismVerdict::Ready);
    CHECK(rep.entries[0].images == 3 && near(*rep.entries[0].offsetM, 10.0));
    CHECK(near(*rep.entries[0].orbitPeriodSeconds, 2.0));
    CHECK(!rep.entries[1].orbitPeriodSeconds); // rpm unknown: not invented
    CHECK(rep.entries[2].verdict == PrismVerdict::Unknown && !rep.entries[2].images);
    CHECK(rep.entries[3].verdict == PrismVerdict::Invalid);
    CHECK(hasCode(rep.issues, "duplicate_id"));
    CHECK(!rep.totalImages); // unknown prism: no total, never zero-filled
    CHECK(rep.mostImagesId && *rep.mostImagesId == "B");

    auto all = planPrisms({{"X", 3, 5.0, 10.0, std::nullopt}, {"Y", 4, 5.0, 10.0, 0.0}});
    CHECK(all.totalImages == 7);
    CHECK(all.ready == 2);
    CHECK(!all.entries[1].orbitPeriodSeconds); // stopped prism: period unknown
    auto empty = planPrisms({});
    CHECK(empty.entries.empty() && !empty.totalImages && !empty.mostImagesId);
}

// ------------------------------------------------------------- chain
static void testChain() {
    CHECK(validateChainLimits({}).empty());
    CHECK(validateChainLimits({32, 100.0}).empty());
    CHECK(hasCode(validateChainLimits({0, std::nullopt}), "invalid_max_fixtures"));
    CHECK(hasCode(validateChainLimits({std::nullopt, -5.0}), "invalid_max_length"));
    CHECK(hasCode(validateChainLimits({std::nullopt, kNaN}), "invalid_max_length"));

    std::vector<ChainFixture> fx = {{"F1", 10.0}, {"F2", 5.0}, {"F3", 5.0}, {"F4", 5.0}};
    // no limits: one run, unjudged
    auto nolimit = planChains(fx, {});
    CHECK(nolimit.verdict == ChainVerdict::Unknown);
    CHECK(nolimit.runs.size() == 1 && near(*nolimit.runs[0].lengthM, 25.0));
    CHECK(nolimit.terminatorsNeeded == 1 && nolimit.splitterPortsNeeded == 1);
    CHECK(hasCode(nolimit.issues, "no_limits_declared"));

    // count limit 2/run -> 2 runs
    auto byCount = planChains(fx, {2, std::nullopt});
    CHECK(byCount.verdict == ChainVerdict::Ready);
    CHECK(byCount.runs.size() == 2);
    CHECK(byCount.runs[0].fixtureIds.size() == 2 && byCount.runs[1].fixtureIds.size() == 2);
    CHECK(near(*byCount.runs[0].lengthM, 15.0) && near(*byCount.runs[1].lengthM, 10.0));
    CHECK(byCount.terminatorsNeeded == 2 && byCount.splitterPortsNeeded == 2);
    CHECK(near(byCount.knownCableTotalM, 25.0));
    CHECK(near(*byCount.longestRunM, 15.0));

    // length limit 16: F1+F2=15, F3 would make 20 -> new run (5+5=10)
    auto byLen = planChains(fx, {std::nullopt, 16.0});
    CHECK(byLen.verdict == ChainVerdict::Ready);
    CHECK(byLen.runs.size() == 2);
    CHECK(near(*byLen.runs[0].lengthM, 15.0) && near(*byLen.runs[1].lengthM, 10.0));
    // exact boundary fits
    auto exact = planChains(fx, {std::nullopt, 25.0});
    CHECK(exact.runs.size() == 1 && exact.verdict == ChainVerdict::Ready);
    // both limits: count binds first
    auto both = planChains(fx, {3, 100.0});
    CHECK(both.runs.size() == 2 && both.runs[0].fixtureIds.size() == 3);

    // lone segment over the limit: Exceeds, alone in its run
    auto over = planChains({{"G1", 50.0}, {"G2", 5.0}}, {std::nullopt, 20.0});
    CHECK(over.verdict == ChainVerdict::Exceeds);
    CHECK(over.runs.size() == 2 && over.runs[0].fixtureIds.size() == 1);
    CHECK(hasCode(over.issues, "segment_exceeds_run_limit"));

    // unknown segment: run length unknown, total is a lower bound
    auto unk = planChains({{"H1", 10.0}, {"H2", std::nullopt}, {"H3", 5.0}}, {32, 100.0});
    CHECK(unk.verdict == ChainVerdict::Unknown);
    CHECK(unk.runs.size() == 1 && !unk.runs[0].lengthM);
    CHECK(near(unk.knownCableTotalM, 15.0) && unk.unknownSegmentCount == 1);
    CHECK(!unk.longestRunM); // no fully-known run

    // invalid values / duplicates / bad limits
    auto bad = planChains({{"I1", -3.0}, {"I1", 5.0}, {"", 5.0}}, {32, 100.0});
    CHECK(bad.verdict == ChainVerdict::Invalid);
    CHECK(hasCode(bad.issues, "invalid_cable"));
    CHECK(hasCode(bad.issues, "duplicate_id"));
    CHECK(hasCode(bad.issues, "empty_id"));
    CHECK(bad.fixtureCount == 3); // nothing vanishes
    CHECK(planChains(fx, {0, std::nullopt}).verdict == ChainVerdict::Invalid);
    auto empty = planChains({}, {32, 100.0});
    CHECK(empty.runs.empty() && empty.terminatorsNeeded == 0);
    CHECK(empty.verdict == ChainVerdict::Ready);

    CHECK(minRunsByCount(0, 32) == 0);
    CHECK(minRunsByCount(32, 32) == 1);
    CHECK(minRunsByCount(33, 32) == 2);
    CHECK(!minRunsByCount(10, 0));
    CHECK(!minRunsByCount(-1, 32));
    CHECK(near(*chainRunHeadroomM(15.0, 20.0), 5.0));
    CHECK(near(*chainRunHeadroomM(25.0, 20.0), -5.0));
    CHECK(!chainRunHeadroomM(15.0, 0.0));
    CHECK(near(*cableWithSlackM(10.0, 0.1), 11.0));
    CHECK(near(*cableWithSlackM(10.0, 0.0), 10.0));
    CHECK(!cableWithSlackM(10.0, -0.1));
    auto cuts = cableCutList({10.0, 5.0, 2.0}, 0.1);
    CHECK(cuts && cuts->cutsM.size() == 3);
    CHECK(near(cuts->totalM, 18.7) && near(*cuts->longestCutM, 11.0));
    CHECK(!cableCutList({10.0, -1.0}, 0.1)); // no partial cut list
    auto nocuts = cableCutList({}, 0.1);
    CHECK(nocuts && nocuts->cutsM.empty() && !nocuts->longestCutM);
    CHECK(cableEnds(4) == 8);
    CHECK(cableEnds(0) == 0);
    CHECK(!cableEnds(-1));
}

// ------------------------------------------------------------- battery
static void testBattery() {
    CHECK(near(*capacityWhFromAh(10.0, 14.4), 144.0));
    CHECK(near(*ampHoursFromWh(144.0, 14.4), 10.0));
    CHECK(!capacityWhFromAh(10.0, 0.0));
    CHECK(!ampHoursFromWh(-1.0, 12.0));
    CHECK(near(*deratedCapacityWh(200.0, 0.8), 160.0));
    CHECK(!deratedCapacityWh(200.0, 0.0));
    CHECK(!deratedCapacityWh(200.0, 1.1));

    CHECK(near(*batteryRuntimeHours(200.0, 50.0, 0.8), 3.2));
    CHECK(near(*batteryRuntimeHours(200.0, 50.0, 1.0), 4.0));
    CHECK(!batteryRuntimeHours(200.0, 0.0, 0.8)); // unbounded: unknown, not inf
    CHECK(!batteryRuntimeHours(200.0, 50.0, 0.0));
    CHECK(!batteryRuntimeHours(-1.0, 50.0, 0.8));
    CHECK(near(*showEnergyWh(50.0, 2.0, 0.25), 125.0));
    CHECK(near(*showEnergyWh(50.0, 2.0, 0.0), 100.0));
    CHECK(!showEnergyWh(50.0, 2.0, -0.1));
    CHECK(near(*requiredCapacityWh(50.0, 2.0, 0.8, 0.25), 156.25));
    CHECK(!requiredCapacityWh(50.0, 2.0, 0.0, 0.0));
    // required capacity exactly suffices (margin 0)
    auto exact = assessBattery({"E", 156.25, 50.0, 0.8}, {2.0, 0.25});
    CHECK(exact.verdict == BatteryVerdict::Sufficient && near(*exact.marginWh, 0.0));

    CHECK(near(*socAfterHours(1.0, 200.0, 50.0, 2.0), 0.5));
    CHECK(near(*socAfterHours(0.5, 200.0, 50.0, 4.0), -0.5)); // deficit visible
    CHECK(!socAfterHours(1.1, 200.0, 50.0, 1.0));
    CHECK(!socAfterHours(1.0, 0.0, 50.0, 1.0));
    CHECK(near(*equivalentCycles(1000.0, 200.0), 5.0));
    CHECK(!equivalentCycles(1000.0, 0.0));

    CHECK(near(*chargeTimeHours(200.0, 100.0, 0.8, 0.0, 1.0), 2.5));
    CHECK(near(*chargeTimeHours(200.0, 100.0, 1.0, 0.5, 1.0), 1.0));
    CHECK(near(*chargeTimeHours(200.0, 100.0, 0.8, 0.7, 0.7), 0.0));
    CHECK(!chargeTimeHours(200.0, 100.0, 0.8, 0.9, 0.5)); // discharge, not charge
    CHECK(!chargeTimeHours(200.0, 0.0, 0.8, 0.0, 1.0));
    CHECK(!chargeTimeHours(200.0, 100.0, 0.0, 0.0, 1.0));
    CHECK(!chargeTimeHours(200.0, 100.0, 1.2, 0.0, 1.0));

    CHECK(validateShowRequirement({2.0, 0.25}).empty());
    CHECK(hasCode(validateShowRequirement({0.0, 0.0}), "invalid_show_hours"));
    CHECK(hasCode(validateShowRequirement({2.0, -0.1}), "invalid_reserve"));

    std::vector<BatteryFixture> fleet = {
        {"P1", 200.0, 50.0, 0.8},            // usable 160 >= 125 sufficient
        {"P2", 100.0, 50.0, 0.8},            // usable 80 < 125 insufficient
        {"P3", std::nullopt, 50.0, 0.8},     // unknown capacity
        {"P4", 200.0, 50.0, std::nullopt},   // usable missing: unknown, not 1.0
        {"P5", -10.0, 50.0, 0.8},            // invalid
        {"P1", 200.0, 50.0, 0.8},            // duplicate
    };
    auto rep = evaluateBatteries(fleet, {2.0, 0.25});
    CHECK(rep.sufficient == 1 && rep.insufficient == 1);
    CHECK(rep.unknown == 2 && rep.invalid == 2);
    CHECK(rep.passRate && near(*rep.passRate, 0.5)); // assessed only
    CHECK(rep.fixtures[0].verdict == BatteryVerdict::Sufficient);
    CHECK(near(*rep.fixtures[0].runtimeHours, 3.2));
    CHECK(near(*rep.fixtures[0].marginWh, 35.0));
    CHECK(rep.fixtures[1].verdict == BatteryVerdict::Insufficient);
    CHECK(near(*rep.fixtures[1].marginWh, -45.0));
    CHECK(rep.fixtures[3].verdict == BatteryVerdict::Unknown);
    CHECK(hasCode(rep.issues, "duplicate_id"));
    CHECK(rep.shortestRuntimeId && *rep.shortestRuntimeId == "P2");

    auto none = evaluateBatteries({{"Q", std::nullopt, std::nullopt, std::nullopt}}, {2.0, 0.0});
    CHECK(!none.passRate && none.unknown == 1);
    auto badShow = evaluateBatteries({{"Q", 200.0, 50.0, 0.8}}, {0.0, 0.0});
    CHECK(badShow.fixtures[0].verdict == BatteryVerdict::Unknown); // unjudgeable
    CHECK(hasCode(badShow.issues, "invalid_show_hours"));
    // zero draw: margin still judgeable, runtime unknown
    auto idle = assessBattery({"Z", 100.0, 0.0, 0.8}, {2.0, 0.25});
    CHECK(idle.verdict == BatteryVerdict::Sufficient && !idle.runtimeHours);

    // charging schedule: LPT on 2 chargers: 5,4,3,2 -> [5,2]=7, [4,3]=7
    auto plan = planCharging({{"A", 2.0}, {"B", 5.0}, {"C", 3.0}, {"D", 4.0}}, 2);
    CHECK(plan.verdict == ChargeVerdict::Ready);
    CHECK(plan.chargers.size() == 2);
    CHECK(near(*plan.makespanHours, 7.0));
    CHECK(plan.chargers[0].fixtureIds.size() == 2 && plan.chargers[0].fixtureIds[0] == "B");
    CHECK(near(plan.chargers[0].totalHours, 7.0) && near(plan.chargers[1].totalHours, 7.0));
    auto one = planCharging({{"A", 2.0}, {"B", 3.0}}, 1);
    CHECK(near(*one.makespanHours, 5.0));
    auto many = planCharging({{"A", 2.0}}, 4); // spare chargers stay empty
    CHECK(many.chargers.size() == 4 && near(*many.makespanHours, 2.0));
    auto nojobs = planCharging({}, 2);
    CHECK(nojobs.verdict == ChargeVerdict::Ready && near(*nojobs.makespanHours, 0.0));

    auto unk = planCharging({{"A", 2.0}, {"B", std::nullopt}}, 2);
    CHECK(unk.verdict == ChargeVerdict::Unknown);
    CHECK(!unk.makespanHours && unk.unknownJobs == 1);
    CHECK(hasCode(unk.issues, "unknown_charge_hours"));
    auto inv = planCharging({{"A", -1.0}, {"A", 2.0}}, 2);
    CHECK(inv.verdict == ChargeVerdict::Invalid && inv.invalidJobs == 2);
    CHECK(planCharging({{"A", 1.0}}, 0).verdict == ChargeVerdict::Invalid);
}

int main() {
    testPrism();
    testChain();
    testBattery();
    std::printf("fix14: %d checks, %d failures\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
