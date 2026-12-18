// LUMEN led16 tests: fire/egress, glare/contrast, fasteners/fatigue.
// Self-contained harness (no gtest), same style as tests/led15.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/led16/*.cpp
//        tests/led16/main.cpp -o /tmp/led16_tests
#include "lumen/led16/led16.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led16;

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

// ------------------------------------------------------------------ fire
static void testFireMath() {
    CHECK_NEAR(growthAlphaKwPerS2(FireGrowth::Fast), 0.0469, 1e-12);
    CHECK_NEAR(growthAlphaKwPerS2(FireGrowth::Ultrafast), 0.1876, 1e-12);
    CHECK(std::string(toString(FireGrowth::Medium)) == "medium");
    CHECK_NEAR(hrrKw(FireGrowth::Fast, 100.0), 469.0, 1e-9);
    CHECK(hrrKw(FireGrowth::Fast, -1.0) == 0.0);
    CHECK_NEAR(*timeToHrrS(FireGrowth::Fast, 1000.0), 146.02, 1e-2);
    CHECK_NEAR(*timeToHrrS(FireGrowth::Slow, 1000.0), 584.21, 1e-2);
    CHECK(!timeToHrrS(FireGrowth::Fast, 0.0));
    // hrr/time exact inverse round-trip.
    CHECK_NEAR(hrrKw(FireGrowth::Medium, *timeToHrrS(FireGrowth::Medium, 500.0)),
               500.0, 1e-9);
    CHECK_NEAR(plumeMassFlowKgS(700.0, 4.25), 7.0297, 1e-3);
    CHECK(plumeMassFlowKgS(0.0, 4.0) == 0.0);
    CHECK_NEAR(*smokeFillingAsetS(400.0, 6.0, 2.5, 1000.0), 199.15, 1e-1);
    CHECK(!smokeFillingAsetS(400.0, 2.5, 6.0, 1000.0));  // clear above ceiling
    CHECK(!smokeFillingAsetS(400.0, 6.0, 2.5, 0.0));
    // Bigger fire fills faster; bigger room fills slower.
    CHECK(*smokeFillingAsetS(400.0, 6.0, 2.5, 2000.0) <
          *smokeFillingAsetS(400.0, 6.0, 2.5, 1000.0));
    CHECK(*smokeFillingAsetS(800.0, 6.0, 2.5, 1000.0) >
          *smokeFillingAsetS(400.0, 6.0, 2.5, 1000.0));
    CHECK_NEAR(walkingSpeedMps(0.0), 1.4, 1e-12);
    CHECK_NEAR(walkingSpeedMps(0.5), 1.2138, 1e-9);
    CHECK_NEAR(walkingSpeedMps(10.0), 0.1, 1e-12);  // crush floor
    CHECK(walkingSpeedMps(kNaN) == 0.0);
    CHECK_NEAR(travelTimeS(30.0, 0.5), 24.716, 1e-2);
    CHECK_NEAR(rsetS(30.0, 10.0, 60.0, 30.0, 0.5), 124.716, 1e-2);
    CHECK(rsetS(-1.0, 10.0, 60.0, 30.0, 0.5) == 0.0);
    CHECK_NEAR(effectiveWidthM(3.2), 2.9, 1e-12);
    CHECK_NEAR(effectiveWidthM(0.2), 0.0, 1e-12);  // boundary eats it all
    CHECK_NEAR(exitFlowPersonsPerS(3.2), 3.77, 1e-9);
    CHECK_NEAR(*flowTimeS(200.0, 3.2), 53.050, 1e-2);
    CHECK(!flowTimeS(200.0, 0.2));
    CHECK_NEAR(*requiredExitWidthM(200.0, 150.0), 1.3256, 1e-3);
    // Width/flow exact inverses.
    CHECK_NEAR(*flowTimeS(200.0, *requiredExitWidthM(200.0, 150.0)), 150.0, 1e-9);
    CHECK(!requiredExitWidthM(0.0, 150.0));
    CHECK_NEAR(occupantLoad(400.0, 2.0), 200.0, 1e-12);
    CHECK_NEAR(occupantLoad(401.0, 2.0), 201.0, 1e-12);  // rounds up
    CHECK(occupantLoad(400.0, 0.0) == 0.0);
    CHECK(exitsRequired(50.0) == 1);
    CHECK(exitsRequired(51.0) == 2);
    CHECK(exitsRequired(500.0) == 2);
    CHECK(exitsRequired(501.0) == 3);
    CHECK(exitsRequired(1001.0) == 4);
    CHECK(exitsRequired(0.0) == 0);
    CHECK_NEAR(jacketHeatMjPerKg(CableJacket::Lszh), 24.0, 1e-12);
    CHECK_NEAR(jacketSmokeFactor01(CableJacket::Pvc), 1.0, 1e-12);
    CHECK(jacketSmokeFactor01(CableJacket::Lszh) <
          jacketSmokeFactor01(CableJacket::Pvc));
    CHECK(std::string(toString(CableJacket::Silicone)) == "silicone");
    CHECK_NEAR(cableFireLoadMj(300.0, 0.4, CableJacket::Lszh), 2880.0, 1e-9);
    CHECK(cableFireLoadMj(-1.0, 0.4, CableJacket::Pvc) == 0.0);
    CHECK_NEAR(fireLoadDensityMjM2(2880.0, 400.0), 7.2, 1e-12);
    CHECK(extinguishersRequired(400.0) == 2);
    CHECK(extinguishersRequired(100.0) == 1);
    CHECK(extinguishersRequired(10000.0) == 50);  // area governs
    CHECK(extinguishersRequired(0.0) == 0);
    CHECK_NEAR(emergencyLuxAt(120.0, 3.0, 0.0), 120.0 / 9.0, 1e-9);
    CHECK_NEAR(emergencyLuxAt(120.0, 3.0, 6.0), 1.1926, 1e-3);
    CHECK(emergencyLuxAt(120.0, 3.0, 12.0) < emergencyLuxAt(120.0, 3.0, 6.0));
    CHECK(emergencyLuxAt(0.0, 3.0, 6.0) == 0.0);
    CHECK_NEAR(signViewingDistanceM(150.0), 30.0, 1e-12);
    CHECK_NEAR(*requiredLetterHeightMm(30.0), 150.0, 1e-9);
    CHECK(!requiredLetterHeightMm(0.0));
    CHECK_NEAR(batteryDurationH(17.0, 24.0, 60.0), 5.78, 1e-9);
    CHECK_NEAR(*requiredBatteryAh(3.0, 24.0, 60.0), 8.8235, 1e-3);
    CHECK_NEAR(batteryDurationH(*requiredBatteryAh(3.0, 24.0, 60.0), 24.0, 60.0),
               3.0, 1e-9);
    CHECK(batteryDurationH(17.0, 24.0, 60.0, 1.5) == 0.0);
    CHECK(!requiredBatteryAh(3.0, 24.0, 0.0));
}

static void testEgressPlan() {
    const EgressPlan plan = planEgress({EgressZone{}});
    CHECK(plan.ok);
    CHECK(plan.zones.size() == 1);
    CHECK_NEAR(plan.zones[0].occupants, 200.0, 1e-12);
    CHECK(plan.zones[0].exitsRequiredCount == 2);
    CHECK_NEAR(*plan.zones[0].marginS, 199.15 - 124.716, 0.2);
    CHECK(plan.worstZoneId == "HALL1");
    CHECK(plan.issues.empty());

    EgressZone bad;  // everything wrong at once
    bad.id = "BAD";
    bad.preMovementS = 600.0;          // RSET >> ASET
    bad.exitCount = 1;                 // needs 2
    bad.travelDistanceM = 60.0;        // over limit
    bad.totalExitWidthM = 0.9;         // slow flow
    bad.jacket = CableJacket::Pvc;     // smoky
    bad.extinguishersInstalled = 1;    // needs 2
    bad.emergencyIntensityCd = 10.0;   // dim
    bad.signLetterMm = 50.0;           // 10 m < 25 m
    bad.batteryAh = 2.0;               // short
    const EgressPlan bp = planEgress({EgressZone{}, bad});
    CHECK(!bp.ok);
    CHECK(bp.zones.size() == 2);
    CHECK(bp.worstZoneId == "BAD");
    CHECK(hasCode(bp.issues, "fire.asetRset"));
    CHECK(hasCode(bp.issues, "fire.exitCount"));
    CHECK(hasCode(bp.issues, "fire.travelLong"));
    CHECK(hasCode(bp.issues, "fire.flowSlow"));
    CHECK(hasCode(bp.issues, "fire.smokyCable"));
    CHECK(hasCode(bp.issues, "fire.extinguisherShort"));
    CHECK(hasCode(bp.issues, "fire.emergencyDim"));
    CHECK(hasCode(bp.issues, "fire.signSmall"));
    CHECK(hasCode(bp.issues, "fire.batteryShort"));

    EgressZone invalid;
    invalid.id = "INV";
    invalid.clearHeightM = 9.0;  // above ceiling
    const EgressPlan mixed = planEgress({EgressZone{}, invalid});
    CHECK(!mixed.ok);
    CHECK(mixed.zones.size() == 1);
    CHECK(hasCode(mixed.issues, "fire.heights"));
    CHECK(!planEgress({}).ok);

    CHECK(contains(egressCsv(plan), "zone,ok,occupants,exitsRequired"));
    CHECK(contains(egressJson(plan), "\"worstZoneId\":\"HALL1\""));
    CHECK(contains(egressReportText(plan),
                   "not a fire-engineering certification"));
    CHECK(contains(explainEgressAI(plan),
                   "not a fire-engineering certification"));
}

// ----------------------------------------------------------------- glare
static void testGlareMath() {
    const double amb = reflectedLuminanceCdM2(300.0, 0.08);
    CHECK_NEAR(amb, 7.6394, 1e-3);
    CHECK(reflectedLuminanceCdM2(300.0, 1.5) == 0.0);
    CHECK_NEAR(effectiveContrastRatio(800.0, 0.5, amb), 99.225, 1e-2);
    CHECK_NEAR(effectiveContrastRatio(800.0, 0.5, 0.0), 1600.0, 1e-9);
    CHECK_NEAR(effectiveContrastRatio(0.0, 0.0, 5.0), 1.0, 1e-12);
    CHECK(effectiveContrastRatio(-1.0, 0.5, amb) == 0.0);
    CHECK_NEAR(*requiredWhiteCdM2(50.0, 0.5, amb), 399.33, 1e-1);
    CHECK(!requiredWhiteCdM2(1.0, 0.5, amb));
    // Required-white / contrast exact inverse.
    CHECK_NEAR(effectiveContrastRatio(*requiredWhiteCdM2(50.0, 0.5, amb),
                                      0.5, amb),
               50.0, 1e-9);
    CHECK_NEAR(*maxAmbientCdM2(50.0, 800.0, 0.5), 15.816, 1e-2);
    CHECK(!maxAmbientCdM2(2000.0, 800.0, 0.5));  // dark ratio only 1600
    CHECK_NEAR(*maxAmbientLux(50.0, 800.0, 0.5, 0.08), 621.11, 1e-1);
    CHECK(!maxAmbientLux(50.0, 800.0, 0.5, 0.0));  // unbounded
    // At the lux budget the contrast is exactly the target.
    CHECK_NEAR(effectiveContrastRatio(
                   800.0, 0.5,
                   reflectedLuminanceCdM2(*maxAmbientLux(50.0, 800.0, 0.5, 0.08),
                                          0.08)),
               50.0, 1e-9);
    CHECK_NEAR(contrastWithShading(800.0, 0.5, amb, 1.0), 1600.0, 1e-9);
    CHECK(contrastWithShading(800.0, 0.5, amb, 1.5) == 0.0);
    CHECK_NEAR(*requiredShading01(50.0, 800.0, 0.5, amb), 0.0, 1e-12);
    const double bright = reflectedLuminanceCdM2(2000.0, 0.08);
    const double shade = *requiredShading01(50.0, 800.0, 0.5, bright);
    CHECK(shade > 0.0 && shade < 1.0);
    CHECK_NEAR(contrastWithShading(800.0, 0.5, bright, shade), 50.0, 1e-6);
    CHECK(!requiredShading01(2000.0, 800.0, 0.5, amb));
    CHECK_NEAR(veilingLuminanceCdM2(20.0, 10.0), 2.0, 1e-12);
    CHECK_NEAR(veilingLuminanceCdM2(20.0, 0.5), 200.0, 1e-9);   // clamp to 1
    CHECK_NEAR(veilingLuminanceCdM2(20.0, 90.0), 200.0 / 900.0, 1e-9);
    CHECK(veilingLuminanceCdM2(20.0, 0.0) == 0.0);
    CHECK(contrastWithVeiling(800.0, 0.5, 2.0) <
          effectiveContrastRatio(800.0, 0.5, 0.0));
    CHECK_NEAR(glareAngleDeg(4.0, 12.0), 18.435, 1e-2);
    CHECK(glareAngleDeg(4.0, 0.0) == 0.0);
    CHECK_NEAR(specularReflectionDeg(35.0), -35.0, 1e-12);
    CHECK(specularReflectionDeg(120.0) == 0.0);
    CHECK(specularVisible(35.0, -35.0, 5.0));
    CHECK(specularVisible(35.0, -31.0, 5.0));
    CHECK(!specularVisible(35.0, -20.0, 5.0));
    CHECK(!specularVisible(35.0, 35.0, 5.0));  // same side: no mirror hit
    CHECK_NEAR(hoodCutoffDeg(0.5, 0.5), 45.0, 1e-9);
    CHECK(hoodCutoffDeg(0.0, 0.5) == 0.0);
    CHECK_NEAR(solidAngleSr(2.0, 15.0), 0.008889, 1e-5);
    CHECK_NEAR(solidAngleSr(100.0, 1.0), 2.0 * kPi, 1e-9);  // hemisphere cap
    CHECK(solidAngleSr(2.0, 15.0, 60.0) < solidAngleSr(2.0, 15.0, 0.0));
    CHECK_NEAR(positionIndexApprox(0.0), 1.0, 1e-12);
    CHECK_NEAR(positionIndexApprox(12.0), 2.0, 1e-12);
    const auto ugr = ugrIndex(50.0, {GlareSource{8000.0, 2.0 / 225.0,
                                                 positionIndexApprox(18.435)}});
    CHECK_NEAR(*ugr, 19.21, 5e-2);
    CHECK(!ugrIndex(0.0, {GlareSource{}}));
    CHECK(!ugrIndex(50.0, {}));
    // Brighter background lowers UGR; brighter source raises it.
    CHECK(*ugrIndex(200.0, {GlareSource{8000.0, 0.01, 2.0}}) <
          *ugrIndex(50.0, {GlareSource{8000.0, 0.01, 2.0}}));
}

static void testGlarePlan() {
    const GlarePlan plan = planGlare({ViewingZone{}});
    CHECK(plan.ok);
    CHECK(plan.zones.size() == 1);
    CHECK_NEAR(plan.zones[0].contrastRatio, 99.225, 1e-2);
    CHECK(plan.zones[0].specularHit);  // default geometry mirrors
    CHECK(hasCode(plan.issues, "glare.specularHit"));
    CHECK(!hasCode(plan.issues, "glare.contrastLow"));

    ViewingZone washed;
    washed.id = "WASHED";
    washed.ambientLux = 5000.0;      // contrast crushed
    washed.eyeLux = 500.0;           // heavy veiling
    washed.glareOffsetM = 0.5;       // near axis
    washed.sourceLuminanceCdM2 = 60000.0;
    washed.viewerAngleDeg = 10.0;    // no specular hit
    const GlarePlan wp = planGlare({ViewingZone{}, washed});
    CHECK(wp.worstZoneId == "WASHED");
    CHECK(hasCode(wp.issues, "glare.contrastLow"));
    CHECK(hasCode(wp.issues, "glare.veiling"));
    CHECK(hasCode(wp.issues, "glare.nearAxis"));
    CHECK(hasCode(wp.issues, "glare.ugrHigh"));
    CHECK(hasCode(wp.issues, "glare.moreWhite"));

    ViewingZone unreachable;
    unreachable.id = "DIM";
    unreachable.wallWhiteCdM2 = 10.0;  // dark ratio 20 < target 50
    const GlarePlan up = planGlare({unreachable});
    CHECK(!up.ok);
    CHECK(hasCode(up.issues, "glare.unreachable"));

    ViewingZone invalid;
    invalid.id = "INV";
    invalid.reflectance01 = 2.0;
    const GlarePlan mixed = planGlare({ViewingZone{}, invalid});
    CHECK(!mixed.ok);
    CHECK(mixed.zones.size() == 1);
    CHECK(hasCode(mixed.issues, "glare.ambient"));
    CHECK(!planGlare({}).ok);

    CHECK(contains(glareCsv(plan), "zone,ok,ambientCdM2,contrastRatio"));
    CHECK(contains(glareJson(plan), "\"worstZoneId\":\"STALLS\""));
    CHECK(contains(glareReportText(plan),
                   "not a lighting-design certification"));
    CHECK(contains(explainGlareAI(plan),
                   "not a lighting-design certification"));
}

// -------------------------------------------------------------- fastener
static void testFastenerMath() {
    const double as = boltStressAreaMm2(12.0, 1.75);
    CHECK_NEAR(as, 84.266, 1e-2);  // M12 coarse, textbook 84.3 mm2
    CHECK(boltStressAreaMm2(12.0, 12.0) == 0.0);
    CHECK(boltStressAreaMm2(0.0, 1.75) == 0.0);
    CHECK_NEAR(proofStrengthMpa(BoltClass::Class88), 640.0, 1e-12);
    CHECK_NEAR(ultimateStrengthMpa(BoltClass::Class109), 1000.0, 1e-12);
    CHECK(std::string(toString(BoltClass::StainlessA270)) == "A2-70");
    const double preload = preloadFromTorqueN(86.0, 0.20, 12.0);
    CHECK_NEAR(preload, 35833.33, 1e-1);
    CHECK(preloadFromTorqueN(86.0, 0.0, 12.0) == 0.0);
    CHECK_NEAR(*torqueForPreloadNm(preload, 0.20, 12.0), 86.0, 1e-9);
    CHECK(!torqueForPreloadNm(0.0, 0.20, 12.0));
    // Oiled threads preload more at the same torque.
    CHECK(preloadFromTorqueN(86.0, 0.15, 12.0) > preload);
    CHECK_NEAR(preloadStressMpa(preload, as), 425.24, 1e-1);
    CHECK_NEAR(proofUtilisation01(preload, as, BoltClass::Class88),
               0.6644, 1e-3);
    CHECK_NEAR(maxPreloadN(0.7, as, BoltClass::Class88),
               0.7 * 640.0 * as, 1e-6);
    CHECK_NEAR(proofUtilisation01(maxPreloadN(0.7, as, BoltClass::Class88),
                                  as, BoltClass::Class88),
               0.7, 1e-12);
    CHECK_NEAR(clampAfterRelaxationN(preload, 0.10), 32250.0, 1e-1);
    CHECK(clampAfterRelaxationN(preload, 1.5) == 0.0);
    CHECK_NEAR(slipCapacityN(0.30, 32250.0 * 8, 1), 77400.0, 1.0);
    CHECK_NEAR(slipCapacityN(0.30, 32250.0 * 8, 2), 154800.0, 2.0);
    CHECK(slipCapacityN(0.30, 1000.0, 0) == 0.0);
    CHECK_NEAR(*requiredClampN(20000.0, 0.30, 1), 83333.33, 1e-1);
    CHECK(!requiredClampN(20000.0, 0.0, 1));  // friction can never hold
    CHECK_NEAR(slipCapacityN(0.30, *requiredClampN(20000.0, 0.30, 1), 1),
               25000.0, 1e-6);  // 1.25 safety factor round-trip
    CHECK_NEAR(boltShearCapacityN(as, BoltClass::Class88, 1),
               0.6 * 800.0 * as, 1e-6);
    CHECK_NEAR(boltShearCapacityN(as, BoltClass::Class88, 2),
               2.0 * boltShearCapacityN(as, BoltClass::Class88, 1), 1e-6);
    CHECK_NEAR(minEngagementMm(12.0), 12.0, 1e-12);
    CHECK_NEAR(minEngagementMm(12.0, 1.5), 18.0, 1e-12);
    CHECK_NEAR(anchorBreakoutKn(30.0, 100.0), 39.436, 1e-2);
    CHECK(anchorBreakoutKn(30.0, 100.0, false) >
          anchorBreakoutKn(30.0, 100.0, true));
    CHECK(anchorBreakoutKn(0.0, 100.0) == 0.0);
    CHECK_NEAR(*requiredEmbedmentMm(39.436, 30.0), 100.0, 1e-1);
    CHECK_NEAR(anchorBreakoutKn(30.0, *requiredEmbedmentMm(15.0, 30.0)),
               15.0, 1e-9);
    CHECK(!requiredEmbedmentMm(0.0, 30.0));
    CHECK_NEAR(pryingTensionN(1000.0, 0.25), 1250.0, 1e-12);
    CHECK(pryingTensionN(1000.0, -0.1) == 0.0);
    CHECK_NEAR(fatigueLifeCycles(90.0, 90.0, 2e6, 3.0), 2e6, 1.0);
    CHECK_NEAR(fatigueLifeCycles(60.0, 90.0, 2e6, 3.0), 6.75e6, 1.0);
    CHECK(fatigueLifeCycles(0.0, 90.0, 2e6, 3.0) == 0.0);
    CHECK_NEAR(*allowableStressRangeMpa(1e6, 90.0, 2e6, 3.0), 113.39, 1e-1);
    CHECK_NEAR(fatigueLifeCycles(*allowableStressRangeMpa(1e6, 90.0, 2e6, 3.0),
                                 90.0, 2e6, 3.0),
               1e6, 1.0);
    CHECK(!allowableStressRangeMpa(0.0, 90.0, 2e6, 3.0));
    const auto damage = minerDamage({{100000.0, 60.0}, {10000.0, 90.0}},
                                    90.0, 2e6, 3.0);
    CHECK_NEAR(*damage, 0.019815, 1e-5);
    CHECK(!minerDamage({}, 90.0, 2e6, 3.0));
    CHECK(!minerDamage({{100.0, 60.0}}, 0.0, 2e6, 3.0));
    // Invalid blocks are skipped, valid ones still count.
    CHECK_NEAR(*minerDamage({{10000.0, 90.0}, {-5.0, 60.0}}, 90.0, 2e6, 3.0),
               0.005, 1e-12);
    CHECK_NEAR(*remainingLifeFactor(*damage), 50.467, 1e-2);
    CHECK(!remainingLifeFactor(0.0));
}

static void testFastenerPlan() {
    const FastenerPlan plan = planFasteners({JointSpec{}});
    CHECK(plan.ok);
    CHECK(plan.joints.size() == 1);
    CHECK_NEAR(plan.joints[0].proofUtilisation, 0.6644, 1e-3);
    CHECK_NEAR(plan.joints[0].slipUtilisation01, 0.2584, 1e-3);
    CHECK_NEAR(plan.joints[0].anchorUtilisation01, 0.3804, 1e-3);
    CHECK_NEAR(*plan.joints[0].fatigueDamage, 0.019815, 1e-5);
    CHECK(plan.worstJointId == "BRACKET1");
    CHECK(plan.issues.empty());

    JointSpec bad;
    bad.id = "BAD";
    bad.torqueNm = 200.0;              // over proof
    bad.shearLoadN = 500000.0;         // slip + shear failure
    bad.engagementMm = 6.0;            // short
    bad.anchorTensileN = 60000.0;      // breakout
    bad.spectrum = {{3000000.0, 90.0}};  // Miner damage 1.5
    bad.relaxation01 = 0.4;
    const FastenerPlan bp = planFasteners({JointSpec{}, bad});
    CHECK(!bp.ok);
    CHECK(bp.worstJointId == "BAD");
    CHECK(hasCode(bp.issues, "fast.overProof"));
    CHECK(hasCode(bp.issues, "fast.slip"));
    CHECK(hasCode(bp.issues, "fast.shear"));
    CHECK(hasCode(bp.issues, "fast.engagementShort"));
    CHECK(hasCode(bp.issues, "fast.anchorBreakout"));
    CHECK(hasCode(bp.issues, "fast.fatigue"));
    CHECK(hasCode(bp.issues, "fast.relaxHigh"));

    JointSpec loose;
    loose.id = "LOOSE";
    loose.torqueNm = 20.0;  // under-preload warning only
    loose.spectrum = {};
    const FastenerPlan lp = planFasteners({loose});
    CHECK(hasCode(lp.issues, "fast.underPreload"));
    CHECK(hasCode(lp.issues, "fast.noSpectrum"));
    CHECK(!lp.joints[0].fatigueDamage);

    JointSpec invalid;
    invalid.id = "INV";
    invalid.pitchMm = 20.0;  // pitch >= diameter
    const FastenerPlan mixed = planFasteners({JointSpec{}, invalid});
    CHECK(!mixed.ok);
    CHECK(mixed.joints.size() == 1);
    CHECK(hasCode(mixed.issues, "fast.thread"));
    CHECK(!planFasteners({}).ok);

    CHECK(contains(fastenerCsv(plan), "joint,ok,stressAreaMm2"));
    CHECK(contains(fastenerJson(plan), "\"worstJointId\":\"BRACKET1\""));
    CHECK(contains(fastenerReportText(plan),
                   "not a structural certification"));
    CHECK(contains(explainFastenerAI(plan),
                   "not a structural certification"));
}

int main() {
    testFireMath();
    testEgressPlan();
    testGlareMath();
    testGlarePlan();
    testFastenerMath();
    testFastenerPlan();
    std::cout << "led16: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
