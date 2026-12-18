// LUMEN led15 tests: snow/ice, lightning/surge/earth, corrosion.
// Self-contained harness (no gtest), same style as tests/led14.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led15/*.cpp
//        tests/led15/main.cpp -o /tmp/led15_tests
#include "lumen/led15/led15.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led15;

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

// ------------------------------------------------------------------ snow
static void testSnowMath() {
    CHECK_NEAR(snowShapeFactorMu(0.0), 0.8, 1e-12);
    CHECK_NEAR(snowShapeFactorMu(30.0), 0.8, 1e-12);
    CHECK_NEAR(snowShapeFactorMu(45.0), 0.4, 1e-12);
    CHECK_NEAR(snowShapeFactorMu(60.0), 0.0, 1e-12);
    CHECK_NEAR(snowShapeFactorMu(90.0), 0.0, 1e-12);
    CHECK(snowShapeFactorMu(-1.0) == 0.0);
    CHECK(snowShapeFactorMu(kNaN) == 0.0);
    CHECK_NEAR(roofSnowLoadKpa(1.5, 0.8, 1.0, 1.0), 1.2, 1e-12);
    CHECK_NEAR(roofSnowLoadKpa(2.0, 0.8, 0.9, 1.1), 1.584, 1e-12);
    CHECK(roofSnowLoadKpa(-1.0, 0.8, 1.0, 1.0) == 0.0);
    CHECK_NEAR(driftSnowLoadKpa(1.2, 2.0), 2.4, 1e-12);
    CHECK(driftSnowLoadKpa(1.2, 0.0) == 0.0);
    CHECK_NEAR(*maxGroundSnowKpa(2.4, 0.8, 1.0, 1.0), 3.0, 1e-12);
    CHECK(!maxGroundSnowKpa(2.4, 0.0, 1.0, 1.0));   // unbounded
    CHECK(!maxGroundSnowKpa(0.0, 0.8, 1.0, 1.0));
    CHECK_NEAR(iceDensityKgM3(IceKind::Glaze), 917.0, 1e-9);
    CHECK_NEAR(iceDensityKgM3(IceKind::Rime), 600.0, 1e-9);
    CHECK(std::string(toString(IceKind::WetSnow)) == "wet-snow");
    CHECK_NEAR(icePressurePa(10.0), 89.927, 1e-2);
    CHECK_NEAR(icePressurePa(10.0, IceKind::Rime), 58.840, 1e-2);
    CHECK(icePressurePa(-5.0) == 0.0);
    CHECK_NEAR(*iceThicknessMmForPressure(icePressurePa(25.0)), 25.0, 1e-9);
    CHECK(!iceThicknessMmForPressure(-1.0));
    CHECK_NEAR(iceMassKg(20.0, 10.0), 183.4, 1e-9);
    CHECK_NEAR(snowMassKg(1.2, 20.0), 2447.32, 1e-1);
    CHECK(snowMassKg(kNaN, 20.0) == 0.0);
    CHECK_NEAR(meltEnergyKwh(100.0, 0.0), 9.2778, 1e-3);
    CHECK_NEAR(meltEnergyKwh(100.0, 10.0), 9.8611, 1e-3);
    CHECK(meltEnergyKwh(-1.0) == 0.0);
    CHECK_NEAR(deicingPowerW(100.0, 2.0, 0.5, 0.0), 9277.8, 1.0);
    CHECK(deicingPowerW(100.0, 0.0) == 0.0);
    CHECK(deicingPowerW(100.0, 2.0, 0.0) == 0.0);
    CHECK(deicingPowerW(100.0, 2.0, 1.5) == 0.0);
    // Heater power/time exact inverses.
    const double p = deicingPowerW(183.4, 4.0, 0.7, 5.0);
    CHECK_NEAR(*meltTimeHours(183.4, p, 0.7, 5.0), 4.0, 1e-9);
    CHECK(!meltTimeHours(100.0, 0.0));
    CHECK_NEAR(*criticalSlidingSlopeDeg(0.3), 16.699, 1e-2);
    CHECK_NEAR(*criticalSlidingSlopeDeg(0.0), 0.0, 1e-12);
    CHECK(!criticalSlidingSlopeDeg(-0.1));
    CHECK_NEAR(slidingSnowForceN(100.0, 30.0, 0.0), 490.33, 1e-1);
    CHECK(slidingSnowForceN(100.0, 10.0, 0.3) == 0.0);  // friction holds
    CHECK_NEAR(slidingSnowForceN(100.0, *criticalSlidingSlopeDeg(0.3), 0.3),
               0.0, 1e-6);
    CHECK(slidingSnowForceN(100.0, 95.0, 0.3) == 0.0);
    CHECK_NEAR(snowGuardLineLoadNPerM(100.0, 30.0, 0.0, 10.0), 73.55, 1e-1);
    CHECK(snowGuardLineLoadNPerM(100.0, 30.0, 0.0, 0.0) == 0.0);
}

static void testSnowPlan() {
    const SnowPlan plan = planSnow({SnowZone{}});
    CHECK(plan.ok);
    CHECK(plan.zones.size() == 1);
    CHECK_NEAR(plan.zones[0].roofLoadKpa, 1.2, 1e-12);
    CHECK_NEAR(plan.zones[0].totalLoadKpa, 1.2899, 1e-3);
    CHECK_NEAR(plan.zones[0].utilisation01, 0.516, 1e-3);
    CHECK_NEAR(plan.zones[0].iceMassKgValue, 183.4, 1e-9);
    CHECK_NEAR(plan.zones[0].requiredHeaterW, 6268.0, 5.0);
    CHECK_NEAR(*plan.zones[0].meltTimeHoursValue, 12.54, 0.05);
    CHECK(plan.zones[0].slidingForceN == 0.0);
    CHECK(hasCode(plan.issues, "snow.heaterUndersized"));
    CHECK(plan.worstZoneId == "TOP1");
    CHECK_NEAR(plan.totalInstalledHeaterW, 2000.0, 1e-9);

    SnowZone heavy;
    heavy.id = "DRIFT1";
    heavy.slopeDeg = 0.0;
    heavy.groundSnowKpa = 5.0;
    heavy.driftFactor = 2.0;
    const SnowPlan over = planSnow({SnowZone{}, heavy});
    CHECK(!over.ok);
    CHECK(hasCode(over.issues, "snow.overRated"));
    CHECK(hasCode(over.issues, "snow.drift"));
    CHECK(over.worstZoneId == "DRIFT1");
    CHECK(over.worstUtilisation01 > 1.0);

    SnowZone steep;
    steep.id = "FACE1";
    steep.slopeDeg = 45.0;
    steep.frictionMu = 0.1;
    const SnowPlan slide = planSnow({steep});
    CHECK(hasCode(slide.issues, "snow.sliding"));
    CHECK(slide.zones[0].guardLineLoadNPerM > 0.0);

    SnowZone bad;
    bad.id = "BAD";
    bad.areaM2 = -1.0;
    const SnowPlan mixed = planSnow({SnowZone{}, bad});
    CHECK(!mixed.ok);
    CHECK(mixed.zones.size() == 1);          // invalid excluded
    CHECK(hasCode(mixed.issues, "snow.area"));
    CHECK(!planSnow({}).ok);
    CHECK(hasCode(planSnow({}).issues, "snow.empty"));

    SnowZone esc;
    esc.id = "A,\"B";
    const SnowPlan ep = planSnow({esc});
    CHECK(contains(snowCsv(ep), "\"A,\"\"B\""));
    CHECK(contains(snowJson(ep), "A,\\\"B"));
    CHECK(contains(snowCsv(plan), "zone,ok,shapeMu"));
    CHECK(contains(snowJson(plan), "\"worstZoneId\":\"TOP1\""));
    CHECK(contains(snowReportText(plan), "Not a structural certification"));
    CHECK(contains(explainSnowAI(plan), "not a structural certification"));
    CHECK(contains(explainSnowAI(over), "Suggestion (preview only)"));
}

// ------------------------------------------------------------- lightning
static void testLightningMath() {
    CHECK_NEAR(groundFlashDensity(16.0), 1.28, 1e-12);
    CHECK_NEAR(groundFlashDensity(25.0), 2.236, 1e-2);
    CHECK(groundFlashDensity(0.0) == 0.0);
    CHECK(groundFlashDensity(-1.0) == 0.0);
    CHECK_NEAR(collectionAreaM2(12.0, 2.0, 7.0), 1997.44, 0.5);
    CHECK_NEAR(collectionAreaM2(10.0, 10.0, 0.0), 100.0, 1e-9);
    CHECK(collectionAreaM2(0.0, 2.0, 7.0) == 0.0);
    CHECK_NEAR(expectedStrikesPerYear(2.0, 500000.0), 1.0, 1e-12);
    CHECK_NEAR(*requiredEfficiency01(1e-3, 1e-5), 0.99, 1e-12);
    CHECK_NEAR(*requiredEfficiency01(1e-6, 1e-5), 0.0, 1e-12);
    CHECK(!requiredEfficiency01(1e-3, 0.0));
    CHECK_NEAR(*meanYearsBetweenStrikes(0.25), 4.0, 1e-12);
    CHECK(!meanYearsBetweenStrikes(0.0));
    CHECK(lpsClassForEfficiency(0.99) == LpsClass::I);
    CHECK(lpsClassForEfficiency(0.98) == LpsClass::I);
    CHECK(lpsClassForEfficiency(0.95) == LpsClass::II);
    CHECK(lpsClassForEfficiency(0.90) == LpsClass::III);
    CHECK(lpsClassForEfficiency(0.80) == LpsClass::IV);
    CHECK(lpsClassForEfficiency(0.79) == LpsClass::None);
    CHECK(lpsClassForEfficiency(kNaN) == LpsClass::None);
    CHECK(std::string(toString(LpsClass::III)) == "III");
    CHECK_NEAR(rollingSphereRadiusM(LpsClass::I), 20.0, 1e-9);
    CHECK_NEAR(rollingSphereRadiusM(LpsClass::IV), 60.0, 1e-9);
    CHECK(rollingSphereRadiusM(LpsClass::None) == 0.0);
    CHECK_NEAR(separationKi(LpsClass::I), 0.08, 1e-12);
    CHECK_NEAR(separationKi(LpsClass::IV), 0.04, 1e-12);
    CHECK_NEAR(protectedRadiusM(9.0, LpsClass::II), 21.424, 1e-2);
    CHECK_NEAR(protectedRadiusM(100.0, LpsClass::I), 20.0, 1e-9);  // cap
    CHECK(protectedRadiusM(9.0, LpsClass::None) == 0.0);
    CHECK_NEAR(protectedRadiusAtHeightM(9.0, 7.0, LpsClass::II), 2.163, 1e-2);
    CHECK(protectedRadiusAtHeightM(7.0, 9.0, LpsClass::II) == 0.0);
    CHECK_NEAR(separationDistanceM(LpsClass::II, 10.0, 0.66, 1.0), 0.396,
               1e-12);
    CHECK_NEAR(separationDistanceM(LpsClass::I, 10.0, 1.0, 0.5), 1.6, 1e-12);
    CHECK(separationDistanceM(LpsClass::None, 10.0) == 0.0);
    CHECK_NEAR(earthRodResistanceOhm(100.0, 3.0), 33.49, 0.1);
    CHECK(earthRodResistanceOhm(0.0, 3.0) == 0.0);
    // Longer rod / lower resistivity both help, monotonically.
    CHECK(earthRodResistanceOhm(100.0, 6.0) < earthRodResistanceOhm(100.0, 3.0));
    CHECK(earthRodResistanceOhm(50.0, 3.0) < earthRodResistanceOhm(100.0, 3.0));
    CHECK_NEAR(parallelRodsResistanceOhm(32.0, 4, 0.8), 10.0, 1e-12);
    CHECK(parallelRodsResistanceOhm(32.0, 0) == 0.0);
    CHECK(requiredEarthRods(32.0, 10.0, 0.8) == 4);
    CHECK(requiredEarthRods(33.49, 10.0, 0.8) == 5);
    CHECK(requiredEarthRods(5.0, 10.0, 0.8) == 1);
    CHECK(requiredEarthRods(0.0, 10.0) == -1);
    CHECK_NEAR(ringEarthResistanceOhm(100.0, 314.159), 1.592, 1e-2);
    CHECK_NEAR(earthPotentialRiseV(100000.0, 10.0), 1e6, 1e-6);
    CHECK_NEAR(spdLetThroughV(1500.0, 0.5, 1.0), 2000.0, 1e-9);
    CHECK_NEAR(spdLetThroughV(1500.0, 0.0, 5.0), 1500.0, 1e-9);
    CHECK_NEAR(surgeChargeC(20.0), 0.2, 1e-12);
    CHECK_NEAR(surgeEnergyJ(1500.0, 20.0), 300.0, 1e-9);
    CHECK_NEAR(protectionMarginRatio(4000.0, 2000.0), 2.0, 1e-12);
    CHECK(protectionMarginRatio(4000.0, 0.0) == 0.0);
    CHECK_NEAR(*maxSpdLeadLengthM(1500.0, 4000.0, 1.0), 1.7, 1e-12);
    CHECK(!maxSpdLeadLengthM(3500.0, 4000.0, 1.0));  // clamp > 0.8*Uw
    CHECK(!maxSpdLeadLengthM(1500.0, 4000.0, 0.0));
    // Max-lead inverse: at that length let-through == 0.8*Uw.
    CHECK_NEAR(spdLetThroughV(1500.0, *maxSpdLeadLengthM(1500.0, 4000.0, 2.0),
                              2.0),
               3200.0, 1e-9);
}

static void testLightningPlan() {
    LightningInputs in;
    in.circuits = {SurgeCircuit{}};
    const LightningPlan plan = planLightning(in);
    CHECK(plan.ok);
    CHECK_NEAR(plan.flashDensity, 2.236, 1e-2);
    CHECK_NEAR(plan.strikesPerYear, 0.004466, 1e-5);
    CHECK_NEAR(*plan.meanYearsBetween, 223.9, 1.0);
    CHECK_NEAR(*plan.requiredEfficiency, 0.9776, 1e-3);
    CHECK(plan.requiredClass == LpsClass::II);
    CHECK_NEAR(plan.separationM, 0.396, 1e-12);
    CHECK(!plan.wallTopProtected);
    CHECK(hasCode(plan.issues, "lps.mastCoverage"));
    CHECK_NEAR(plan.earthOhm, 10.466, 0.05);
    CHECK(plan.requiredRods == 5);
    CHECK(hasCode(plan.issues, "lps.earthHigh"));
    CHECK(plan.earthPotentialRiseVValue > 1e6);
    CHECK(plan.circuits.size() == 1);
    CHECK_NEAR(plan.circuits[0].letThroughV, 2000.0, 1e-9);
    CHECK_NEAR(plan.worstMarginRatio, 2.0, 1e-12);
    CHECK(plan.worstCircuitId == "MAINS1");

    LightningInputs bad = in;
    SurgeCircuit weak;
    weak.id = "DATA1";
    weak.clampV = 3500.0;
    weak.leadLengthM = 1.0;
    weak.peakCurrentKa = 50.0;  // > rated 40
    bad.circuits = {SurgeCircuit{}, weak};
    const LightningPlan bp = planLightning(bad);
    CHECK(!bp.ok);
    CHECK(hasCode(bp.issues, "surge.letThrough"));
    CHECK(hasCode(bp.issues, "surge.underRated"));
    CHECK(hasCode(bp.issues, "surge.clampTooHigh"));
    CHECK(bp.worstCircuitId == "DATA1");

    LightningInputs thin = in;
    SurgeCircuit t;
    t.clampV = 3000.0;  // let-through 3500, margin 1.143
    thin.circuits = {t};
    CHECK(hasCode(planLightning(thin).issues, "surge.thinMargin"));

    LightningInputs calm = in;
    calm.thunderstormDaysPerYear = 1.0;
    calm.circuits.clear();
    const LightningPlan cp = planLightning(calm);
    CHECK(*cp.requiredEfficiency == 0.0);
    CHECK(cp.requiredClass == LpsClass::None);
    CHECK(cp.separationM == 0.0);

    LightningInputs invalid = in;
    invalid.soilResistivityOhmM = 0.0;
    const LightningPlan ip = planLightning(invalid);
    CHECK(!ip.ok);
    CHECK(hasCode(ip.issues, "lps.soil"));

    CHECK(contains(lightningCsv(plan), "MAINS1,1,2000,2,300"));
    CHECK(contains(lightningJson(plan), "\"requiredClass\":\"II\""));
    CHECK(contains(lightningReportText(in, plan), "Not an LPS certification"));
    CHECK(contains(explainLightningAI(plan), "not an LPS certification"));
}

// -------------------------------------------------------------- corrosion
static void testCorrosionMath() {
    CHECK_NEAR(firstYearRateUmPerYear(Corrosivity::C3, Metal::CarbonSteel),
               35.0, 1e-9);
    CHECK_NEAR(firstYearRateUmPerYear(Corrosivity::C5, Metal::CarbonSteel),
               200.0, 1e-9);
    CHECK_NEAR(firstYearRateUmPerYear(Corrosivity::C3, Metal::Zinc), 1.5, 1e-9);
    CHECK(firstYearRateUmPerYear(Corrosivity::CX, Metal::CarbonSteel) >
          firstYearRateUmPerYear(Corrosivity::C1, Metal::CarbonSteel));
    CHECK(parseCorrosivity(" c5 ") == Corrosivity::C5);
    CHECK(parseCorrosivity("CX") == Corrosivity::CX);
    CHECK(!parseCorrosivity("C6"));
    CHECK(!parseCorrosivity(""));
    CHECK(std::string(toString(Corrosivity::CX)) == "CX");
    CHECK(std::string(toString(Metal::Stainless304)) == "stainless-304");
    CHECK_NEAR(corrosionExponentB(Metal::CarbonSteel), 0.65, 1e-12);
    CHECK_NEAR(metalLossUm(35.0, 1.0, 0.65), 35.0, 1e-12);
    CHECK_NEAR(metalLossUm(35.0, 25.0, 0.65), 283.6, 1.0);
    CHECK(metalLossUm(35.0, -1.0, 0.65) == 0.0);
    // Power-law inverse round-trip.
    const double life = *allowanceLifeYears(1000.0, 35.0, 0.65);
    CHECK_NEAR(metalLossUm(35.0, life, 0.65), 1000.0, 1e-6);
    CHECK_NEAR(life, 173.7, 1.0);
    CHECK(!allowanceLifeYears(1000.0, 0.0, 0.65));
    CHECK_NEAR(remainingThicknessMm(5.0, 283.6), 4.716, 1e-2);
    CHECK(remainingThicknessMm(1.0, 5000.0) == 0.0);
    CHECK_NEAR(sectionLoss01(5.0, 500.0), 0.1, 1e-12);
    CHECK_NEAR(temperatureAcceleration(30.0), 2.0, 1e-12);
    CHECK_NEAR(temperatureAcceleration(10.0), 0.5, 1e-12);
    CHECK(temperatureAcceleration(kNaN) == 0.0);
    CHECK_NEAR(coatingLifeYears(240.0, 8.0), 30.0, 1e-12);
    CHECK_NEAR(requiredDryFilmUm(25.0, 8.0), 200.0, 1e-12);
    CHECK(coatingLifeYears(240.0, 0.0) == 0.0);
    CHECK(recoatsInHorizon(10.0, 25.0) == 2);
    CHECK(recoatsInHorizon(10.0, 20.0) == 1);
    CHECK(recoatsInHorizon(10.0, 10.0) == 0);
    CHECK(recoatsInHorizon(0.0, 25.0) == -1);
    CHECK_NEAR(galvanicDeltaV(Metal::Zinc, Metal::Stainless304), 0.93, 1e-9);
    CHECK_NEAR(galvanicDeltaV(Metal::CarbonSteel, Metal::CarbonSteel), 0.0,
               1e-12);
    CHECK(galvanicRisk(Metal::Zinc, Metal::Stainless304, 1.0) ==
          GalvanicRisk::Severe);
    CHECK(galvanicRisk(Metal::CarbonSteel, Metal::Aluminium, 1.0) ==
          GalvanicRisk::Moderate);
    CHECK(galvanicRisk(Metal::CarbonSteel, Metal::Aluminium, 0.0) ==
          GalvanicRisk::Low);
    CHECK(galvanicRisk(Metal::Copper, Metal::Copper, 1.0) ==
          GalvanicRisk::Negligible);
    CHECK(std::string(toString(GalvanicRisk::Severe)) == "severe");
    CHECK_NEAR(cpCurrentDemandA(100.0, 20.0), 2.0, 1e-12);
    CHECK_NEAR(anodeCapacityAhPerKg(AnodeMaterial::Zinc), 780.0, 1e-9);
    CHECK_NEAR(requiredAnodeMassKg(2.0, 10.0, AnodeMaterial::Zinc), 264.3,
               0.5);
    CHECK_NEAR(*anodeLifeYears(requiredAnodeMassKg(2.0, 10.0,
                                                   AnodeMaterial::Zinc),
                               2.0, AnodeMaterial::Zinc),
               10.0, 1e-9);
    CHECK(!anodeLifeYears(100.0, 0.0, AnodeMaterial::Zinc));
    CHECK(requiredAnodeMassKg(2.0, 10.0, AnodeMaterial::Zinc, 0.0) == 0.0);
    CHECK(requiredAnodes(264.3, 25.0) == 11);
    CHECK(requiredAnodes(0.0, 25.0) == 0);
    CHECK(requiredAnodes(10.0, 0.0) == -1);
    // Aluminium anodes need far less mass than zinc for same duty.
    CHECK(requiredAnodeMassKg(2.0, 10.0, AnodeMaterial::AluminiumAlloy) <
          requiredAnodeMassKg(2.0, 10.0, AnodeMaterial::Zinc));
}

static void testCorrosionPlan() {
    const CorrosionPlan plan = planCorrosion({CorrosionMember{}});
    CHECK(plan.ok);
    CHECK(plan.members.size() == 1);
    CHECK_NEAR(plan.members[0].coatingLifeYearsValue, 30.0, 1e-12);
    CHECK(plan.members[0].lossAtTargetUm == 0.0);  // coating outlives target
    CHECK(plan.members[0].recoats == 0);
    CHECK_NEAR(plan.members[0].requiredDftUm, 200.0, 1e-12);
    CHECK_NEAR(plan.shortestAllowanceLifeYears, 203.7, 1.0);
    CHECK(plan.shortestLifeMemberId == "FRAME1");

    CorrosionMember harsh;
    harsh.id = "COAST1";
    harsh.category = Corrosivity::C5;
    harsh.coatingDftUm = 0.0;
    const CorrosionPlan hp = planCorrosion({harsh});
    CHECK(!hp.ok);
    CHECK_NEAR(hp.members[0].lossAtTargetUm, 1620.6, 5.0);
    CHECK(hasCode(hp.issues, "corr.allowanceExhausted"));
    CHECK(hasCode(hp.issues, "corr.uncoatedHarsh"));

    CorrosionMember galv;
    galv.id = "CAB1";
    galv.metal = Metal::Aluminium;
    galv.hasGalvanicMate = true;
    galv.galvanicMate = Metal::Stainless304;
    galv.electrolyte01 = 1.0;
    const CorrosionPlan gp = planCorrosion({galv});
    CHECK(gp.members[0].galvanic == GalvanicRisk::Severe);
    CHECK(gp.worstGalvanic == GalvanicRisk::Severe);
    CHECK(hasCode(gp.issues, "corr.galvanic"));
    galv.electricallyIsolated = true;
    CHECK(planCorrosion({galv}).members[0].galvanic ==
          GalvanicRisk::Negligible);

    CorrosionMember ss;
    ss.id = "TRIM1";
    ss.metal = Metal::Stainless304;
    ss.category = Corrosivity::C5;
    CHECK(hasCode(planCorrosion({ss}).issues, "corr.crevice"));

    CorrosionMember hot;
    hot.id = "HOT1";
    hot.tempC = 30.0;
    CHECK_NEAR(planCorrosion({hot}).members[0].firstYearRateUm, 70.0, 1e-9);

    CorrosionMember recoat;
    recoat.id = "PAINT1";
    recoat.coatingDftUm = 80.0;  // 10 yr life, 25 yr target
    const CorrosionPlan rp = planCorrosion({recoat});
    CHECK(rp.members[0].recoats == 2);
    CHECK(rp.totalRecoats == 2);
    CHECK(hasCode(rp.issues, "corr.recoat"));
    CHECK(rp.members[0].lossAtTargetUm > 0.0);  // bare years after coating

    CorrosionMember bad;
    bad.id = "BAD";
    bad.allowanceMm = 9.0;  // > thickness
    const CorrosionPlan mixed = planCorrosion({CorrosionMember{}, bad});
    CHECK(!mixed.ok);
    CHECK(mixed.members.size() == 1);
    CHECK(hasCode(mixed.issues, "corr.allowanceGt"));
    CHECK(!planCorrosion({}).ok);

    CHECK(contains(corrosionCsv(plan), "member,ok,firstYearRateUm"));
    CHECK(contains(corrosionJson(plan), "\"shortestLifeMemberId\":\"FRAME1\""));
    CHECK(contains(corrosionReportText(plan),
                   "not a corrosion certification"));
    CHECK(contains(explainCorrosionAI(plan), "not a corrosion certification"));
}

int main() {
    testSnowMath();
    testSnowPlan();
    testLightningMath();
    testLightningPlan();
    testCorrosionMath();
    testCorrosionPlan();
    std::cout << "led15: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
