// LUMEN led21 tests: aeroelastic vortex, cable installation,
// crew heat stress. Self-contained harness (no gtest), led20 style.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/led21/*.cpp
//        tests/led21/main.cpp -o /tmp/led21_tests
#include "lumen/led21/led21.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led21;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) do { ++g_checks; const double _a = (a), _b = (b); \
    if (!(std::abs(_a - _b) <= (eps))) { ++g_failures; \
        std::cerr << "FAIL " << __FILE__ << ": " << __LINE__ << "  " #a " = " << _a \
                  << " expected " << _b << " +- " << (eps) << "\n"; } } while (0)

static bool hasCode(const IssueList& issues, const std::string& code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}
static bool contains(const std::string& s, const std::string& sub) {
    return s.find(sub) != std::string::npos;
}
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

// ------------------------------------------------------------------ aero
static void testAeroMath() {
    CHECK(parseSectionShape("circular") == SectionShape::Circular);
    CHECK(parseSectionShape("flat-plate") == SectionShape::FlatPlate);
    CHECK(!parseSectionShape("hexagonal"));  // unknown never mapped
    CHECK(std::string(toString(SectionShape::Square)) == "square");
    CHECK_NEAR(strouhalFor(SectionShape::Circular), 0.20, 1e-12);
    CHECK(strouhalFor(SectionShape::Square) < strouhalFor(SectionShape::Circular));

    CHECK_NEAR(sheddingFrequencyHz(0.2, 10, 0.3), 6.666667, 1e-5);
    CHECK_NEAR(windSpeedForSheddingMs(0.2, 6.666667, 0.3), 10, 1e-4);
    CHECK_NEAR(diameterForSheddingM(0.2, 10, 6.666667), 0.3, 1e-5);
    CHECK(sheddingFrequencyHz(0.2, 10, 0) == 0.0);
    CHECK(sheddingFrequencyHz(kNaN, 10, 0.3) == 0.0);
    CHECK(sheddingFrequencyHz(0.2, -1, 0.3) == 0.0);

    CHECK_NEAR(naturalFrequencyHz(40000, 100), 3.183099, 1e-5);
    CHECK_NEAR(periodS(2), 0.5, 1e-12);
    CHECK(periodS(0) == 0.0);

    CHECK_NEAR(reducedVelocity(10, 2, 0.3), 16.666667, 1e-5);
    CHECK_NEAR(criticalWindSpeedMs(2, 0.3, 0.2), 3.0, 1e-12);
    const SpeedBand band = lockInBandMs(2, 0.3, 0.2);
    CHECK_NEAR(band.lowMs, 2.4, 1e-12);
    CHECK_NEAR(band.highMs, 3.6, 1e-12);
    CHECK(inLockInBand(3.0, 2, 0.3, 0.2) == true);
    CHECK(inLockInBand(10, 2, 0.3, 0.2) == false);
    CHECK(!inLockInBand(kNaN, 2, 0.3, 0.2));   // unknown, not "outside"
    CHECK(!inLockInBand(3, 0, 0.3, 0.2));

    CHECK_NEAR(reynoldsNumber(10, 0.3), 205479.45, 1.0);
    CHECK(classifyFlowRegime(1e5) == FlowRegime::Subcritical);
    CHECK(classifyFlowRegime(3e5) == FlowRegime::Critical);
    CHECK(classifyFlowRegime(1e6) == FlowRegime::Supercritical);
    CHECK(!classifyFlowRegime(0));
    CHECK(!classifyFlowRegime(kNaN));

    const double delta = logDecrementFromDampingRatio(0.01);
    CHECK_NEAR(delta, 0.062835, 1e-5);
    CHECK_NEAR(dampingRatioFromLogDecrement(delta), 0.01, 1e-9);
    CHECK(logDecrementFromDampingRatio(1.0) == 0.0);
    const double sc = scrutonNumber(20, delta, 0.3);
    CHECK_NEAR(sc, 71.6198, 1e-3);
    CHECK_NEAR(logDecrementForScruton(sc, 20, 0.3), delta, 1e-9);
    CHECK_NEAR(dampingRatioForScruton(sc, 20, 0.3), 0.01, 1e-6);
    CHECK(scrutonNumber(20, delta, 0) == 0.0);

    CHECK_NEAR(vivAmplitudeRatio(0), 1.0, 1e-12);
    CHECK_NEAR(vivAmplitudeRatio(8), 0.5, 1e-12);
    CHECK(vivAmplitudeRatio(80) < vivAmplitudeRatio(8));
    CHECK_NEAR(vivAmplitudeM(8, 0.3), 0.15, 1e-12);
    CHECK_NEAR(scrutonForAmplitudeRatio(0.5), 8.0, 1e-12);
    CHECK_NEAR(vivAmplitudeRatio(scrutonForAmplitudeRatio(0.25)), 0.25, 1e-12);
    CHECK(scrutonForAmplitudeRatio(1.5) == 0.0);

    CHECK_NEAR(dynamicPressurePa(10), 61.25, 1e-9);
    CHECK_NEAR(liftPerLengthN(10, 0.3, 0.5), 9.1875, 1e-9);
    CHECK_NEAR(totalLiftN(10, 0.3, 0.5, 12), 110.25, 1e-9);
    CHECK(liftPerLengthN(10, 0.3, kNaN) == 0.0);

    CHECK_NEAR(*denHartogCriterion(-2.5, 0.5), -2.0, 1e-12);
    CHECK(gallopingProne(-2.5, 0.5) == true);
    CHECK(gallopingProne(-0.1, 0.5) == false);
    CHECK(!gallopingProne(kNaN, 0.5));
    CHECK_NEAR(gallopingOnsetMs(20, 2, delta, 0.3, -2.0), 42.9719, 1e-3);
    CHECK(gallopingOnsetMs(20, 2, delta, 0.3, 0.4) == 0.0);  // not prone
    CHECK(gallopingOnsetMs(20, 2, 0, 0.3, -2.0) == 0.0);      // no damping known

    CHECK_NEAR(sheddingCycles(5, 2), 36000, 1e-9);
    MinerReport miner = assessMiner({{5, 2, 72000.0}, {2, 1, 7200.0}});
    CHECK(miner.complete);
    CHECK_NEAR(miner.damage, 1.5, 1e-12);
    CHECK_NEAR(miner.totalCycles, 43200, 1e-9);
    CHECK(hasCode(miner.issues, "miner.damage-exceeded"));
    MinerReport unknown = assessMiner({{5, 2, std::nullopt}});
    CHECK(!unknown.complete);  // unknown allowable is never zero damage
    CHECK(hasCode(unknown.issues, "miner.unknown-allowable"));
    CHECK(!assessMiner({}).complete);
}

static AeroInput baseAero() {
    AeroInput in;
    in.id = "mast-1";
    in.shape = SectionShape::Circular;
    in.windMs = 10;
    in.diameterM = 0.3;
    in.naturalHz = 2;
    in.massPerLengthKgM = 20;
    in.dampingRatio = 0.01;
    return in;
}
static void testAeroAssess() {
    AeroReport ok = assessAeroelastic(baseAero());
    CHECK(ok.verdict == AeroVerdict::WithinPlanningLimits);
    CHECK_NEAR(*ok.sheddingHz, 6.666667, 1e-5);
    CHECK_NEAR(*ok.criticalWindMs, 3.0, 1e-12);
    CHECK(ok.inLockIn == false);

    AeroInput lock = baseAero(); lock.windMs = 3.0;
    CHECK(assessAeroelastic(lock).verdict == AeroVerdict::LockInRisk);

    AeroInput floppy = baseAero();
    floppy.massPerLengthKgM = 2; floppy.dampingRatio = 0.001;
    AeroReport floppyR = assessAeroelastic(floppy);
    CHECK(floppyR.verdict == AeroVerdict::HighAmplitudeRisk);
    CHECK(*floppyR.amplitudeRatio > 0.5);

    AeroInput gallop = baseAero();
    gallop.dClDalphaPerRad = -2.5; gallop.dragCoeff = 0.5;
    gallop.windMs = 50;  // above ~43 m/s onset
    AeroReport gallopR = assessAeroelastic(gallop);
    CHECK(gallopR.verdict == AeroVerdict::GallopingRisk);
    CHECK(gallopR.gallopingOnsetMs.has_value());
    gallop.windMs = 10;  // prone but below onset: not galloping verdict
    CHECK(assessAeroelastic(gallop).verdict != AeroVerdict::GallopingRisk);

    // Unknowns are indeterminate, never within limits.
    AeroInput noWind = baseAero(); noWind.windMs.reset();
    AeroReport r = assessAeroelastic(noWind);
    CHECK(r.verdict == AeroVerdict::Indeterminate);
    CHECK(hasCode(r.issues, "aero.unknown-wind"));
    AeroInput noShape = baseAero(); noShape.shape.reset();
    CHECK(assessAeroelastic(noShape).verdict == AeroVerdict::Indeterminate);
    AeroInput halfGallop = baseAero(); halfGallop.dragCoeff = 0.5;
    CHECK(assessAeroelastic(halfGallop).verdict == AeroVerdict::Indeterminate);
    AeroInput nanDamp = baseAero(); nanDamp.dampingRatio = kNaN;
    CHECK(assessAeroelastic(nanDamp).verdict == AeroVerdict::Indeterminate);
    // Present-but-NaN galloping pair is unknown, never within limits.
    AeroInput nanGallop = baseAero();
    nanGallop.dClDalphaPerRad = kNaN; nanGallop.dragCoeff = 0.5;
    AeroReport nanGallopR = assessAeroelastic(nanGallop);
    CHECK(nanGallopR.verdict == AeroVerdict::Indeterminate);
    CHECK(hasCode(nanGallopR.issues, "aero.unknown-galloping-input"));
    // Zero damping + galloping-prone: onset is 0, any wind gallops.
    AeroInput undamped = baseAero();
    undamped.dampingRatio = 0.0; undamped.amplitudeRatioLimit = 1.0;
    undamped.dClDalphaPerRad = -2.5; undamped.dragCoeff = 0.5;
    CHECK(assessAeroelastic(undamped).verdict ==
          AeroVerdict::GallopingRisk);

    auto batch = assessAeroelasticBatch({baseAero(), noWind});
    CHECK(batch.size() == 2);
    CHECK(worstAeroVerdict(batch) == AeroVerdict::Indeterminate);
    CHECK(!worstAeroVerdict({}));
    CHECK(contains(aeroReportJson(ok), "\"verdict\":\"within-planning-limits\""));
    CHECK(contains(aeroReportJson(r), "\"sheddingHz\":null"));
    CHECK(contains(aeroReportsCsv(batch), "mast-1,within-planning-limits"));
}

// ----------------------------------------------------------------- cable
static void testCableMath() {
    CHECK(parseCableKind("fibre") == CableKind::Fibre);
    CHECK(parseCableKind("dmx") == CableKind::Control);
    CHECK(!parseCableKind("rope"));  // unknown never mapped
    CHECK_NEAR(minBendRadiusMm(CableKind::Fibre, 5), 50, 1e-12);
    CHECK_NEAR(bendMarginRatio(50, CableKind::Fibre, 5), 1.0, 1e-12);
    CHECK(bendMarginRatio(25, CableKind::Fibre, 5) < 1.0);
    CHECK_NEAR(maxOuterDiameterForBendMm(CableKind::Power, 80), 10, 1e-12);
    CHECK(bendMarginRatio(0, CableKind::Power, 10) == 0.0);

    CHECK_NEAR(circleAreaMm2(10), 78.5398, 1e-3);
    CHECK_NEAR(conduitFillPercent({10, 10, 10}, 30), 33.3333, 1e-3);
    CHECK(conduitFillPercent({}, 30) == 0.0);
    CHECK(conduitFillPercent({10, kNaN}, 30) == 0.0);
    CHECK_NEAR(maxFillPercentForCount(1), 53, 1e-12);
    CHECK_NEAR(maxFillPercentForCount(2), 31, 1e-12);
    CHECK_NEAR(maxFillPercentForCount(5), 40, 1e-12);
    CHECK(maxFillPercentForCount(0) == 0.0);
    CHECK_NEAR(*fillHeadroomPercent({10, 10, 10}, 30), 6.6667, 1e-3);
    CHECK(!fillHeadroomPercent({}, 30));
    // 3x10mm in 30mm at 33% (cap 40): one more 10mm = 44% > cap.
    CHECK(maxAdditionalCables({10, 10, 10}, 30, 10) == std::size_t{0});
    // 1x10 in 30: adding 2 -> 3 cables 33%<=40; adding 3 -> 44% > 40.
    CHECK(maxAdditionalCables({10}, 30, 10) == std::size_t{2});
    CHECK(!maxAdditionalCables({}, 30, 10));
    CHECK_NEAR(requiredConduitIdMm({10, 10, 10}, 40), 27.3861, 1e-3);
    CHECK_NEAR(conduitFillPercent({10, 10, 10},
                                  requiredConduitIdMm({10, 10, 10}, 40)),
               40, 1e-6);
    CHECK(requiredConduitIdMm({10}, 0) == 0.0);

    CHECK_NEAR(jamRatio(30, 10), 3.0, 1e-12);
    CHECK(jamRiskThreeEqual(3, 30, 10) == true);
    CHECK(jamRiskThreeEqual(3, 40, 10) == false);
    CHECK(!jamRiskThreeEqual(2, 30, 10));   // model does not cover 2
    CHECK(!jamRiskThreeEqual(3, 30, kNaN)); // unknown, not "no risk"

    CHECK_NEAR(capstanMultiplier(0.3, 90), 1.601978, 1e-5);
    CHECK_NEAR(capstanMultiplier(0.3, 0), 1.0, 1e-12);
    CHECK_NEAR(bendAngleForMultiplierDeg(0.3, capstanMultiplier(0.3, 90)),
               90, 1e-9);
    CHECK(bendAngleForMultiplierDeg(0, 2) == 0.0);

    PullResult pull = pullingTension({{30, 90, 0.5}, {20, 0, 0}}, 20, 0.3);
    CHECK(pull.complete);
    CHECK_NEAR(pull.finalTensionN, 408.356, 1e-2);
    CHECK_NEAR(pull.maxTensionN, 408.356, 1e-2);
    CHECK_NEAR(pull.maxSidewallNPerM, 576.712, 1e-2);
    PullResult straight = pullingTension({{50, 0, 0}}, 20, 0.3);
    CHECK_NEAR(straight.finalTensionN, 300, 1e-9);
    CHECK(straight.maxSidewallNPerM == 0.0);
    // Bends multiply: pulling bend-first is far worse than bend-last.
    PullResult bendFirst = pullingTension({{0, 90, 0.5}, {50, 0, 0}}, 20, 0.3,
                                          100);
    CHECK(bendFirst.finalTensionN > straight.finalTensionN);
    CHECK(!pullingTension({}, 20, 0.3).complete);
    CHECK(!pullingTension({{10, 90, 0}}, 20, 0.3).complete);  // radius unknown
    CHECK(hasCode(pullingTension({{10, 90, 0}}, 20, 0.3).issues,
                  "cable.unknown-bend-radius"));
    CHECK(!pullingTension({{10, 0, 0}}, kNaN, 0.3).complete);
    // Capstan overflow is incomplete/unknown, never a finite fit.
    PullResult overflow = pullingTension({{10, 1000000, 0.5}}, 20, 1.0, 100);
    CHECK(!overflow.complete);
    CHECK(hasCode(overflow.issues, "cable.tension-overflow"));

    CHECK_NEAR(maxStraightPullLengthM(600, 20, 0.3), 100, 1e-9);
    CHECK(maxStraightPullLengthM(100, 20, 0.3, 100) == 0.0);
    CHECK_NEAR(sidewallPressureNPerM(500, 0.5), 1000, 1e-9);
    CHECK_NEAR(requiredBendRadiusM(500, 1000), 0.5, 1e-12);

    CHECK_NEAR(sagM(20, 10, 500), 0.5, 1e-12);
    CHECK_NEAR(horizontalTensionForSagN(20, 10, 0.5), 500, 1e-9);
    CHECK_NEAR(catenaryLengthApproxM(10, 0.5), 10.066667, 1e-5);
    CHECK(catenaryLengthApproxM(10, 0) == 10.0);
    CHECK_NEAR(trayUtilisation({2, 3, 5}, 20), 0.5, 1e-12);
    CHECK(trayUtilisation({}, 20) == 0.0);
    CHECK(trayUtilisation({2, kNaN}, 20) == 0.0);
}

static CablePlanInput baseCable() {
    CablePlanInput in;
    in.id = "run-1";
    in.kind = CableKind::Power;
    in.cableOdMm = {10, 10, 10};
    in.conduitInnerDiameterMm = 40;   // fill 18.75%, jam ratio 4
    in.tightestBendRadiusMm = 100;    // min 80 for 10mm power
    in.segments = {{30, 90, 0.5}, {20, 0, 0}};
    in.weightNPerM = 20;
    in.frictionMu = 0.3;
    in.tensionLimitN = 1000;
    in.sidewallLimitNPerM = 1000;
    return in;
}
static void testCableAssess() {
    CablePlanReport ok = assessCablePlan(baseCable());
    CHECK(ok.verdict == CableVerdict::WithinPlanningLimits);
    CHECK_NEAR(*ok.fillPercent, 18.75, 1e-9);
    CHECK(ok.jamRisk == false);
    CHECK(ok.pull && ok.pull->complete);

    CablePlanInput jam = baseCable(); jam.conduitInnerDiameterMm = 30;
    CHECK(assessCablePlan(jam).verdict == CableVerdict::JamRisk);

    CablePlanInput tight = baseCable(); tight.tightestBendRadiusMm = 40;
    CHECK(assessCablePlan(tight).verdict == CableVerdict::BendTooTight);

    CablePlanInput full = baseCable();
    full.cableOdMm = {10, 10, 10, 10, 10};  // 31.25% of 40mm... under 40 cap
    full.conduitInnerDiameterMm = 32;       // 48.8% > 40 cap, no jam (5)
    CHECK(assessCablePlan(full).verdict == CableVerdict::Overfilled);

    CablePlanInput weak = baseCable(); weak.tensionLimitN = 300;
    CHECK(assessCablePlan(weak).verdict == CableVerdict::TensionExceeded);
    CablePlanInput side = baseCable(); side.sidewallLimitNPerM = 400;
    CHECK(assessCablePlan(side).verdict == CableVerdict::SidewallExceeded);

    // Unknowns are indeterminate, never fit.
    CablePlanInput noKind = baseCable(); noKind.kind.reset();
    CablePlanReport r = assessCablePlan(noKind);
    CHECK(r.verdict == CableVerdict::Indeterminate);
    CHECK(hasCode(r.issues, "cable.unknown-kind"));
    CablePlanInput noLimit = baseCable(); noLimit.tensionLimitN.reset();
    CHECK(assessCablePlan(noLimit).verdict == CableVerdict::Indeterminate);
    CablePlanInput noCables = baseCable(); noCables.cableOdMm.clear();
    CHECK(assessCablePlan(noCables).verdict == CableVerdict::Indeterminate);
    CablePlanInput badSeg = baseCable();
    badSeg.segments = {{10, 90, 0}};  // bend radius unknown
    CHECK(assessCablePlan(badSeg).verdict == CableVerdict::Indeterminate);
    CablePlanInput overflowPlan = baseCable();
    overflowPlan.segments = {{10, 1000000, 0.5}};
    overflowPlan.frictionMu = 1.0;
    CHECK(assessCablePlan(overflowPlan).verdict ==
          CableVerdict::Indeterminate);

    // No pull plan at all: fill/bend/jam still judged.
    CablePlanInput noPull = baseCable(); noPull.segments.clear();
    noPull.tensionLimitN.reset(); noPull.sidewallLimitNPerM.reset();
    CHECK(assessCablePlan(noPull).verdict ==
          CableVerdict::WithinPlanningLimits);

    auto batch = assessCablePlanBatch({baseCable(), noKind});
    CHECK(worstCableVerdict(batch) == CableVerdict::Indeterminate);
    CHECK(!worstCableVerdict({}));
    CHECK(contains(cableReportJson(ok), "\"verdict\":\"within-planning-limits\""));
    CHECK(contains(cableReportsCsv(batch), "run-1,within-planning-limits"));
}

// ------------------------------------------------------------------ heat
static void testHeatMath() {
    CHECK_NEAR(*wbgtOutdoorC(25, 40, 35), 29.0, 1e-12);
    CHECK_NEAR(*wbgtIndoorC(25, 40), 29.5, 1e-12);
    CHECK_NEAR(*dryBulbForWbgtOutdoorC(29, 25, 40), 35, 1e-9);
    CHECK(!wbgtOutdoorC(kNaN, 40, 35));
    CHECK(!dryBulbForWbgtOutdoorC(80, -60, -60));  // no physical solution
    CHECK(!wbgtIndoorC(25, 200));
    CHECK_NEAR(*wetBulbStullC(30, 70), 25.5957, 1e-3);
    CHECK(!wetBulbStullC(30, 2));    // outside Stull validity
    CHECK(!wetBulbStullC(30, 100));

    CHECK_NEAR(*heatIndexC(35, 60), 45.0502, 1e-3);
    CHECK(*heatIndexC(35, 60) > 35);
    CHECK(!heatIndexC(20, 60));      // regression invalid: unknown
    CHECK(!heatIndexC(35, 140));
    CHECK_NEAR(vapourPressureHpa(35, 60), 33.6099, 1e-3);
    CHECK_NEAR(*apparentTemperatureC(35, 60, 2), 40.6913, 1e-3);
    CHECK(!apparentTemperatureC(35, 60, -1));

    CHECK(parseMetabolicClass("heavy") == MetabolicClass::Heavy);
    CHECK(!parseMetabolicClass("olympic"));  // never assumed light
    CHECK(metabolicRateW(MetabolicClass::Heavy) >
          metabolicRateW(MetabolicClass::Light));
    CHECK(continuousWbgtLimitC(MetabolicClass::VeryHeavy) <
          continuousWbgtLimitC(MetabolicClass::Rest));
    CHECK(parseClothing("impermeable") == Clothing::ImpermeableSuit);
    CHECK(!parseClothing("hi-vis"));  // never assumed normal
    CHECK_NEAR(effectiveWbgtC(28, Clothing::ImpermeableSuit), 39, 1e-12);
    CHECK_NEAR(clothingAdjustmentC(Clothing::Normal), 0, 1e-12);

    // Moderate limit 28C: full work at 28, half at 31, stop at 34.
    CHECK_NEAR(*workFraction(28, MetabolicClass::Moderate), 1.0, 1e-12);
    CHECK_NEAR(*workFraction(31, MetabolicClass::Moderate), 0.5, 1e-12);
    CHECK_NEAR(*workFraction(34, MetabolicClass::Moderate), 0.0, 1e-12);
    CHECK_NEAR(*workFraction(40, MetabolicClass::Moderate), 0.0, 1e-12);
    CHECK(!workFraction(kNaN, MetabolicClass::Moderate));
    // Effective WBGT legitimately exceeds 80C with clothing adjustment:
    // model must answer stop-work, not unknown/nullopt.
    CHECK_NEAR(*workFraction(91, MetabolicClass::Moderate), 0.0, 1e-12);
    CHECK(sweatRateLPerH(91, MetabolicClass::Moderate).has_value());
    CHECK_NEAR(*restMinutesPerHour(31, MetabolicClass::Moderate), 30, 1e-9);
    CHECK_NEAR(*maxEffectiveWbgtForWorkFraction(0.5, MetabolicClass::Moderate),
               31, 1e-12);
    CHECK_NEAR(*workFraction(*maxEffectiveWbgtForWorkFraction(
                                 0.25, MetabolicClass::Heavy),
                             MetabolicClass::Heavy),
               0.25, 1e-12);
    CHECK(!maxEffectiveWbgtForWorkFraction(1.5, MetabolicClass::Heavy));
    CHECK_NEAR(*productiveMinutes(31, MetabolicClass::Moderate, 8), 240, 1e-9);
    CHECK(!productiveMinutes(31, MetabolicClass::Moderate, 30));

    CHECK_NEAR(*sweatRateLPerH(30, MetabolicClass::Heavy), 0.991667, 1e-5);
    CHECK(*sweatRateLPerH(38, MetabolicClass::VeryHeavy) <= 1.8);
    CHECK_NEAR(*plannedIntakeLPerH(38, MetabolicClass::VeryHeavy), 1.0, 1e-12);
    CHECK(*fluidDeficitL(38, MetabolicClass::VeryHeavy, 8) > 0);
    CHECK_NEAR(*fluidDeficitL(26, MetabolicClass::Light, 8), 0.0, 1e-12);
    CHECK(!fluidDeficitL(30, MetabolicClass::Heavy, 0));
    CHECK_NEAR(sodiumLossMg(4), 4000, 1e-9);
    CHECK(sodiumLossMg(-1) == 0.0);

    CHECK_NEAR(*acclimatisationExposurePercent(1, false), 20, 1e-12);
    CHECK_NEAR(*acclimatisationExposurePercent(3, false), 60, 1e-12);
    CHECK_NEAR(*acclimatisationExposurePercent(9, false), 100, 1e-12);
    CHECK_NEAR(*acclimatisationExposurePercent(1, true), 50, 1e-12);
    CHECK_NEAR(*acclimatisationExposurePercent(4, true), 100, 1e-12);
    CHECK(!acclimatisationExposurePercent(0, false));
    CHECK(daysToFullExposure(false) == 5);
    CHECK(daysToFullExposure(true) == 4);
}

static HeatInput baseHeat() {
    HeatInput in;
    in.id = "crew-a";
    in.naturalWetBulbC = 22;
    in.globeC = 32;
    in.dryBulbC = 30;  // WBGT = 15.4+6.4+3 = 24.8
    in.outdoor = true;
    in.metabolic = MetabolicClass::Moderate;
    in.clothing = Clothing::Normal;
    in.shiftHours = 8;
    return in;
}
static void testHeatAssess() {
    HeatReport ok = assessHeatStress(baseHeat());
    CHECK(ok.verdict == HeatVerdict::WithinPlanningLimits);
    CHECK_NEAR(*ok.wbgtC, 24.8, 1e-9);
    CHECK_NEAR(*ok.workFraction, 1.0, 1e-12);

    HeatInput hot = baseHeat();
    hot.naturalWetBulbC = 27; hot.globeC = 45; hot.dryBulbC = 38;
    // WBGT = 18.9+9+3.8 = 31.7 -> moderate work fraction ~0.383
    HeatReport hotR = assessHeatStress(hot);
    CHECK(hotR.verdict == HeatVerdict::WorkRestRequired);
    CHECK_NEAR(*hotR.wbgtC, 31.7, 1e-9);
    CHECK(*hotR.restMinutesPerHour > 30);

    HeatInput suit = baseHeat();
    suit.clothing = Clothing::ImpermeableSuit;  // +11 -> 35.8 effective
    CHECK(assessHeatStress(suit).verdict == HeatVerdict::StopWorkPlanning);

    HeatInput indoor = baseHeat();
    indoor.outdoor = false; indoor.dryBulbC.reset();
    HeatReport inR = assessHeatStress(indoor);
    CHECK(inR.verdict == HeatVerdict::WithinPlanningLimits);
    CHECK_NEAR(*inR.wbgtC, 0.7 * 22 + 0.3 * 32, 1e-9);

    // Unknowns are indeterminate, never safe.
    HeatInput noWb = baseHeat(); noWb.naturalWetBulbC.reset();
    HeatReport r = assessHeatStress(noWb);
    CHECK(r.verdict == HeatVerdict::Indeterminate);
    CHECK(hasCode(r.issues, "heat.unknown-wet-bulb"));
    HeatInput noWork = baseHeat(); noWork.metabolic.reset();
    CHECK(assessHeatStress(noWork).verdict == HeatVerdict::Indeterminate);
    HeatInput noCloth = baseHeat(); noCloth.clothing.reset();
    CHECK(assessHeatStress(noCloth).verdict == HeatVerdict::Indeterminate);
    HeatInput noDry = baseHeat(); noDry.dryBulbC.reset();  // outdoor needs it
    CHECK(assessHeatStress(noDry).verdict == HeatVerdict::Indeterminate);
    // Extreme-but-plausible inputs + impermeable suit: effective WBGT
    // 91C must be stop-work with finite outputs, never a crash/safe.
    HeatInput extreme = baseHeat();
    extreme.naturalWetBulbC = 80; extreme.globeC = 80;
    extreme.dryBulbC = 80; extreme.clothing = Clothing::ImpermeableSuit;
    HeatReport extremeR = assessHeatStress(extreme);
    CHECK(extremeR.verdict == HeatVerdict::StopWorkPlanning);
    CHECK_NEAR(*extremeR.effectiveWbgtC, 91, 1e-9);
    CHECK_NEAR(*extremeR.workFraction, 0.0, 1e-12);
    CHECK(extremeR.fluidDeficitL.has_value());

    auto batch = assessHeatStressBatch({baseHeat(), hot, noWb});
    CHECK(batch.size() == 3);
    CHECK(worstHeatVerdict(batch) == HeatVerdict::Indeterminate);
    CHECK(!worstHeatVerdict({}));
    CHECK(contains(heatReportJson(ok), "\"verdict\":\"within-planning-limits\""));
    CHECK(contains(heatReportJson(r), "\"wbgtC\":null"));
    CHECK(contains(heatReportsCsv(batch), "crew-a,within-planning-limits"));
}

static void testCommon() {
    CHECK(std::string(toString(Severity::Error)) == "error");
    IssueList issues;
    addIssue(issues, Severity::Warning, "x", "y");
    CHECK(!hasErrors(issues));
    CHECK(countSeverity(issues, Severity::Warning) == 1);
    CHECK_NEAR(medianOf({1, 3, 2}), 2, 1e-12);
    CHECK_NEAR(meanOf({2, 4}), 3, 1e-12);
    CHECK(jsonEscape("a\"b") == "a\\\"b");
    CHECK(csvField("a,b") == "\"a,b\"");
    CHECK(num(2.5) == "2.5");
    CHECK(num(kNaN) == "0");
    // Indeterminate outranks every concrete verdict in all three areas.
    CHECK(aeroVerdictRank(AeroVerdict::Indeterminate) >
          aeroVerdictRank(AeroVerdict::GallopingRisk));
    CHECK(cableVerdictRank(CableVerdict::Indeterminate) >
          cableVerdictRank(CableVerdict::TensionExceeded));
    CHECK(heatVerdictRank(HeatVerdict::Indeterminate) >
          heatVerdictRank(HeatVerdict::StopWorkPlanning));
}

int main() {
    testAeroMath();
    testAeroAssess();
    testCableMath();
    testCableAssess();
    testHeatMath();
    testHeatAssess();
    testCommon();
    std::cout << "led21: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
