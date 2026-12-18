// LUMEN led20 tests: aeolian sand, biofouling/pest, viscoelastic
// creep. Self-contained harness (no gtest), same style as led19.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/led20/*.cpp
//        tests/led20/main.cpp -o /tmp/led20_tests
#include "lumen/led20/led20.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led20;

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

// ------------------------------------------------------------------ sand
static void testSandMath() {
    const double thr = thresholdFrictionVelocityMs(0.00025);
    CHECK_NEAR(thr, 0.23024, 1e-4);
    CHECK(thresholdFrictionVelocityMs(0.001) > thr);  // coarser: harder
    CHECK(thresholdFrictionVelocityMs(0) == 0.0);
    CHECK(thresholdFrictionVelocityMs(0.001, 1000, 2000) == 0.0);
    CHECK(thresholdFrictionVelocityMs(kNaN) == 0.0);

    const double ustar = frictionVelocityMs(18, 3, 0.01);
    CHECK_NEAR(ustar, 1.29388, 1e-4);
    CHECK_NEAR(windSpeedForFrictionVelocityMs(ustar, 3, 0.01), 18, 1e-9);
    CHECK(frictionVelocityMs(18, 0.005, 0.01) == 0.0);  // below roughness
    CHECK_NEAR(windSpeedAtHeightMs(18, 3, 3, 0.01), 18, 1e-12);
    CHECK(windSpeedAtHeightMs(18, 3, 10, 0.01) > 18);
    CHECK_NEAR(mobilityRatio(ustar, thr), 5.6196, 1e-3);
    CHECK(mobilityRatio(1, 0) == 0.0);

    CHECK(classifyGrain(0.03) == GrainClass::Dust);
    CHECK(classifyGrain(0.0625) == GrainClass::FineSand);
    CHECK(classifyGrain(0.25) == GrainClass::MediumSand);
    CHECK(classifyGrain(1.0) == GrainClass::CoarseSand);
    CHECK(classifyGrain(3.0) == GrainClass::Granule);
    CHECK(!classifyGrain(0));       // unknown size: no class
    CHECK(!classifyGrain(kNaN));
    CHECK(parseGrainClass("fine-sand") == GrainClass::FineSand);
    CHECK(!parseGrainClass("gravel"));  // unknown never mapped
    CHECK(std::string(toString(GrainClass::Dust)) == "dust");

    CHECK(saltationFluxKgPerMPerS(thr, thr) == 0.0);   // at threshold
    CHECK(saltationFluxKgPerMPerS(thr * 0.9, thr) == 0.0);
    const double q = saltationFluxKgPerMPerS(ustar, thr);
    CHECK(q > 0.0);
    CHECK(saltationFluxKgPerMPerS(ustar * 1.5, thr) > q);  // ~u*^3 growth

    CHECK_NEAR(grainMassKg(0.001), 2650 * 3.141592653589793 / 6 * 1e-9, 1e-15);
    CHECK_NEAR(grainKineticEnergyJ(0.001, 10),
               0.5 * grainMassKg(0.001) * 100, 1e-18);
    CHECK(grainKineticEnergyJ(0.001, -1) == 0.0);
    CHECK_NEAR(impactSpeedMs(18, 0.6), 10.8, 1e-12);
    CHECK(impactSpeedMs(18, 1.5) == 0.0);
    CHECK_NEAR(kineticEnergyFluxWm2(0.002, 10), 0.1, 1e-12);

    const double rate = erosionRateUmPerHour(0.002, 10.8, 0.05, 2.5);
    CHECK_NEAR(rate, 0.03833, 1e-4);
    CHECK(erosionRateUmPerHour(0, 10.8, 0.05) == 0.0);
    CHECK(erosionRateUmPerHour(0.002, 10.8, 0) == 0.0);
    CHECK_NEAR(wearDepthUm(rate, 400), rate * 400, 1e-12);
    CHECK_NEAR(*stormHoursForWearUm(30, rate), 30 / rate, 1e-9);
    CHECK(!stormHoursForWearUm(30, 0));  // never consumed: nullopt
    const auto flux = massFluxForWearBudget(30, 400, 10.8, 0.05, 2.5);
    CHECK(flux && *flux > 0.002);        // default flux beats the budget
    CHECK_NEAR(erosionRateUmPerHour(*flux, 10.8, 0.05, 2.5) * 400, 30, 1e-9);
    CHECK(!massFluxForWearBudget(30, 400, 0, 0.05));
    CHECK_NEAR(remainingCoatingUm(60, 15), 45, 1e-12);
    CHECK(remainingCoatingUm(60, 90) == 0.0);
    CHECK_NEAR(coatingConsumed01(60, 15), 0.25, 1e-12);
    CHECK(coatingConsumed01(60, 120) == 1.0);

    const double vs = stokesSettlingVelocityMs(20e-6);
    CHECK_NEAR(vs, 0.0319, 1e-3);
    CHECK(particleReynolds(20e-6, vs) < 0.1);  // Stokes regime holds
    CHECK(stokesSettlingVelocityMs(0) == 0.0);
    CHECK_NEAR(*fallTimeS(10, vs), 10 / vs, 1e-9);
    CHECK(*fallTimeS(10, vs, 0.1) < *fallTimeS(10, vs));
    CHECK(!fallTimeS(10, 0));                  // never falls: nullopt
    CHECK_NEAR(driftDistanceM(5, 100), 500, 1e-12);

    CHECK_NEAR(visibilityM(0.0032), 1222.5, 1e-9);
    CHECK_NEAR(*extinctionForVisibilityPerM(1222.5), 0.0032, 1e-12);
    CHECK(visibilityM(0) == 0.0);
    CHECK_NEAR(extinctionFromPmPerM(800, 4), 0.0032, 1e-12);
    CHECK_NEAR(pathTransmittance01(0.0032, 0), 1.0, 1e-12);
    CHECK_NEAR(pathTransmittance01(0.0032, 1222.5), 0.02, 1e-3);
    CHECK_NEAR(*pathForContrastM(0.0032, 0.02), 1222.5, 1.0);
    CHECK(!pathForContrastM(0.0032, 1.0));
    CHECK(!pathForContrastM(0, 0.5));
}

static void testSandPlan() {
    SandPlan plan = planSand({SandExposure{}});
    CHECK(plan.ok);
    CHECK(plan.exposures.size() == 1);
    const auto& p = plan.exposures[0];
    CHECK(p.saltating);
    CHECK(p.mobilityRatio > 5.0);
    CHECK(p.wearOverHorizonUm < 30.0);
    CHECK(p.remainingCoatingUm > 30.0);
    CHECK(p.yearsToWearLimit && *p.yearsToWearLimit > 10.0);
    CHECK(p.requiredShelterFactor01 && *p.requiredShelterFactor01 == 1.0);
    CHECK_NEAR(p.visibilityM, 1222.5, 1e-9);
    CHECK(plan.worstExposureId == "FACE1");

    // Calm site: no saltation, no erosion claimed, info only.
    SandExposure calm; calm.id = "CALM"; calm.windSpeedMs = 2.0;
    SandPlan cp = planSand({calm});
    CHECK(cp.ok);
    CHECK(!cp.exposures[0].saltating);
    CHECK(cp.exposures[0].erosionRateUmPerHour == 0.0);
    CHECK(hasCode(cp.issues, "sand.noSaltation"));

    // Harsh storm: wear + visibility over caller limits.
    SandExposure harsh; harsh.id = "HARSH";
    harsh.faceMassFluxKgM2PerS = 0.05;
    harsh.pmConcentrationUgM3 = 20000;
    SandPlan hp = planSand({harsh});
    CHECK(!hp.ok);
    CHECK(hasCode(hp.issues, "sand.wearOverLimit"));
    CHECK(hasCode(hp.issues, "sand.coatingConsumed"));
    CHECK(hasCode(hp.issues, "sand.lowVisibility"));
    CHECK(hp.exposures[0].requiredShelterFactor01 &&
          *hp.exposures[0].requiredShelterFactor01 < 0.1);

    // Unknown inputs: excluded, plan not ok -- never within limits.
    SandExposure unk; unk.id = "UNK"; unk.grainDiameterMm = std::nullopt;
    SandPlan up = planSand({unk, SandExposure{}});
    CHECK(up.exposures.size() == 1);
    CHECK(!up.ok);
    CHECK(hasCode(up.issues, "sand.unknown"));
    SandExposure unk2; unk2.windSpeedMs = std::nullopt;
    CHECK(planSand({unk2}).exposures.empty());
    CHECK(!planSand({}).ok);

    CHECK(contains(sandCsv(plan), "exposure,ok,mobilityRatio"));
    CHECK(contains(sandJson(plan), "\"worstExposureId\":\"FACE1\""));
    CHECK(contains(sandReportText(plan), "FACE1:"));
    CHECK(contains(sandReportText(plan), "not a coating or site certification"));
    CHECK(contains(explainSandAI(plan), "Bagnold"));
    CHECK(contains(explainSandAI(plan), "never treated as within limits"));
}

// ------------------------------------------------------------------- bio
static void testBioMath() {
    CHECK_NEAR(logisticCoverage01(2500, 0.002, 2500, 0.9), 0.45, 1e-12);
    CHECK(logisticCoverage01(0, 0.002, 2500, 0.9) < 0.01);
    CHECK(logisticCoverage01(100000, 0.002, 2500, 0.9) <= 0.9);
    const auto days = daysForCoverage(0.25, 0.002, 2500, 0.9);
    CHECK(days && *days > 1825 && *days < 2500);
    CHECK_NEAR(logisticCoverage01(*days, 0.002, 2500, 0.9), 0.25, 1e-12);
    CHECK(!daysForCoverage(0.9, 0.002, 2500, 0.9));  // at capacity
    CHECK(!daysForCoverage(0, 0.002, 2500, 0.9));
    CHECK_NEAR(peakGrowthRatePerDay(0.002, 0.9), 0.00045, 1e-12);
    CHECK_NEAR(*doublingTimeDays(0.002), 346.57, 0.01);
    CHECK(!doublingTimeDays(0));
    // Cleaning to 5% residual re-seeds at the equivalent age.
    const auto age = equivalentAgeDays(0.05, 0.002, 2500, 0.9);
    CHECK(age && *age < 2500);
    CHECK_NEAR(logisticCoverage01(*age, 0.002, 2500, 0.9), 0.05, 1e-12);

    CHECK_NEAR(mouldTemperatureFactor01(25), 1.0, 1e-12);
    CHECK(mouldTemperatureFactor01(0) == 0.0);
    CHECK(mouldTemperatureFactor01(40) == 0.0);
    CHECK_NEAR(mouldTemperatureFactor01(12.5), 0.5, 1e-12);
    CHECK(mouldTemperatureFactor01(20, 30, 25, 40) == 0.0);  // bad ordering
    CHECK(mouldRhFactor01(0.8) == 0.0);                     // at critical
    CHECK_NEAR(mouldRhFactor01(0.9), 0.5, 1e-12);
    CHECK_NEAR(mouldRhFactor01(1.0), 1.0, 1e-12);
    CHECK_NEAR(mouldGrowthMmPerDay(22, 0.88, 1.2), 0.4224, 1e-9);
    CHECK(mouldGrowthMmPerDay(22, 0.7, 1.2) == 0.0);  // below critical RH
    CHECK_NEAR(*daysForColonyMm(10, 0.5), 20, 1e-12);
    CHECK(!daysForColonyMm(10, 0));
    const auto rh = rhForMouldRate01(0.5, 22, 1.2);
    CHECK(rh && *rh > 0.88 && *rh < 1.0);
    CHECK_NEAR(mouldGrowthMmPerDay(22, *rh, 1.2), 0.5, 1e-9);
    CHECK(!rhForMouldRate01(5.0, 22, 1.2));   // unreachable saturated
    CHECK(!rhForMouldRate01(0.1, -5, 1.2));   // no growth at any RH

    CHECK(parsePestKind("mosquito") == PestKind::Mosquito);
    CHECK(!parsePestKind("unknown"));         // never an excludable kind
    CHECK(!parsePestKind("dragon"));
    CHECK(std::string(toString(PestKind::Unknown)) == "unknown");
    CHECK_NEAR(*pestBodyWidthMm(PestKind::Mosquito), 1.2, 1e-12);
    CHECK(!pestBodyWidthMm(PestKind::Unknown));

    CHECK_NEAR(meshApertureMm(1.4, 0.3), 1.1, 1e-12);
    CHECK(meshApertureMm(0.3, 0.3) == 0.0);
    CHECK_NEAR(meshOpenArea01(1.4, 0.3), (1.1 / 1.4) * (1.1 / 1.4), 1e-12);
    CHECK_NEAR(*exclusionMargin(1.2, 1.1), 1.0909, 1e-4);
    CHECK(!exclusionMargin(0, 1.1));
    CHECK_NEAR(*maxPitchForExclusionMm(1.2, 0.3), 1.5, 1e-12);
    CHECK(meshAirflowFactor01(1.0) == 1.0);
    CHECK(meshAirflowFactor01(0.25) < 0.25);
    CHECK(meshAirflowFactor01(2.0) == 0.0);

    CHECK_NEAR(perchCoverage01(0.15, 0.2), 0.75, 1e-12);
    CHECK(perchCoverage01(0.3, 0.2) == 1.0);
    CHECK(*deterrentUnits(12, 0.2) == 60);
    CHECK(*deterrentUnits(12.1, 0.2) == 61);
    CHECK_NEAR(*spacingForCoverageM(0.15, 0.75), 0.2, 1e-12);
    CHECK(!spacingForCoverageM(0.15, 0));
    CHECK_NEAR(guanoAcidLoadMolM2Yr(0.4, 0.8), 0.32, 1e-12);
    CHECK_NEAR(*neutraliserDoseGM2(0.32, 84.0), 26.88, 1e-9);  // NaHCO3-ish
    CHECK_NEAR(*neutraliserDoseGM2(0.32, 100.0, 2.0), 16.0, 1e-12);
    CHECK(!neutraliserDoseGM2(0.32, 0));
    CHECK_NEAR(*runoffPh(0.01, 10), 3.0, 1e-12);  // 1e-3 mol/L
    CHECK(!runoffPh(0, 10));
    CHECK(!runoffPh(0.01, 0));

    CHECK_NEAR(vegetationHeightM(1.2, 0.5, 5, 6), 3.7, 1e-12);
    CHECK(vegetationHeightM(1.2, 0.5, 100, 6) == 6.0);  // capped
    CHECK_NEAR(*yearsToVegetationHeight(3.7, 1.2, 0.5, 6), 5.0, 1e-12);
    CHECK(*yearsToVegetationHeight(1.0, 1.2, 0.5, 6) == 0.0);
    CHECK(!yearsToVegetationHeight(7, 1.2, 0.5, 6));   // cap below: never
    CHECK(!yearsToVegetationHeight(3, 1.2, 0, 6));
    CHECK_NEAR(shadowLengthM(4, 45), 4.0, 1e-9);
    CHECK(shadowLengthM(4, 90) == 0.0);
    CHECK(shadowLengthM(4, 0) == 0.0);
    // Veg 6 m at 2 m, sun 45: shadow top 4 m, wall 2..7 -> 2/5 shaded.
    CHECK_NEAR(wallShadedFraction01(6, 2, 45, 2, 7), 0.4, 1e-12);
    CHECK(wallShadedFraction01(1, 10, 45, 2, 7) == 0.0);
    CHECK(wallShadedFraction01(20, 1, 45, 2, 7) == 1.0);
    CHECK_NEAR(*clearanceDistanceM(6, 45, 2), 4.0, 1e-9);
    CHECK(*clearanceDistanceM(1, 45, 2) == 0.0);
    CHECK(!clearanceDistanceM(6, 0, 2));
    CHECK_NEAR(*trimIntervalYears(4, 1.5, 0.5), 5.0, 1e-12);
    CHECK(!trimIntervalYears(4, 4, 0.5));
}

static void testBioPlan() {
    BioPlan plan = planBio({BioExposure{}});
    CHECK(plan.ok);
    const auto& p = plan.exposures[0];
    CHECK(p.coverageAtHorizon01 < 0.25);
    CHECK(p.daysToCoverageLimit && *p.daysToCoverageLimit > 1825);
    CHECK_NEAR(p.mouldRateMmPerDay, 0.4224, 1e-9);
    CHECK(p.exclusionMargin && *p.exclusionMargin > 1.0);
    CHECK_NEAR(p.perchCoverage01, 0.75, 1e-12);
    CHECK(p.shadedFractionAtHorizon01 == 0.0);
    CHECK(plan.worstExposureId == "FACE1");

    BioExposure bad; bad.id = "BAD";
    bad.algaeRatePerDay = 0.05; bad.algaeMidpointDays = 60;
    bad.relativeHumidity01 = 0.98; bad.meshPitchMm = 3.0;  // mosquito in
    bad.vegetationInitialM = 5.5; bad.vegetationDistanceM = 1.0;
    BioPlan bp = planBio({bad});
    CHECK(!bp.ok);
    CHECK(hasCode(bp.issues, "bio.coverageOverLimit"));
    CHECK(hasCode(bp.issues, "bio.mouldOverLimit"));
    CHECK(hasCode(bp.issues, "bio.pestNotExcluded"));
    CHECK(hasCode(bp.issues, "bio.shadeOverLimit"));

    // Unknown pest / conditions: excluded, never within limits.
    BioExposure unk; unk.id = "UNK"; unk.pest = PestKind::Unknown;
    BioPlan up = planBio({unk, BioExposure{}});
    CHECK(up.exposures.size() == 1);
    CHECK(!up.ok);
    CHECK(hasCode(up.issues, "bio.unknown"));
    BioExposure unk2; unk2.relativeHumidity01 = std::nullopt;
    CHECK(planBio({unk2}).exposures.empty());
    CHECK(!planBio({}).ok);

    CHECK(contains(bioCsv(plan), "exposure,ok,daysToCoverageLimit"));
    CHECK(contains(bioJson(plan), "\"worstExposureId\":\"FACE1\""));
    CHECK(contains(bioReportText(plan), "not a biological or pest-control"));
    CHECK(contains(explainBioAI(plan), "logistic"));
    CHECK(contains(explainBioAI(plan), "never treated as within limits"));
}

// ----------------------------------------------------------------- creep
static void testCreepMath() {
    const std::vector<PronyTerm> terms{{20.0, 100.0}, {10.0, 5000.0}};
    CHECK_NEAR(instantaneousModulusMpa(90, terms), 120, 1e-12);
    CHECK_NEAR(relaxationModulusMpa(0, 90, terms), 120, 1e-12);
    CHECK_NEAR(relaxationModulusMpa(1e9, 90, terms), 90, 1e-6);
    CHECK(relaxationModulusMpa(100, 90, terms) < 120);
    CHECK(relaxationModulusMpa(100, 90, terms) > 90);
    CHECK_NEAR(relaxationRatio01(0, 90, terms), 1.0, 1e-12);
    CHECK_NEAR(relaxationRatio01(1e9, 90, terms), 0.75, 1e-9);
    // An invalid/unknown arm poisons the whole call, never dropped.
    CHECK(relaxationModulusMpa(10, 90, {{-5.0, 100.0}}) == 0.0);
    CHECK(relaxationModulusMpa(10, 90, {{5.0, 0.0}}) == 0.0);
    CHECK(relaxationModulusMpa(-1, 90, terms) == 0.0);
    const auto tRatio = timeForRelaxationRatioHours(0.9, 90, 30, 1000);
    CHECK(tRatio.has_value());
    CHECK_NEAR(relaxationRatio01(*tRatio, 90, {{30.0, 1000.0}}), 0.9, 1e-12);
    CHECK(!timeForRelaxationRatioHours(0.7, 90, 30, 1000));  // below floor
    CHECK(!timeForRelaxationRatioHours(1.0, 90, 30, 1000));
    CHECK_NEAR(relaxedStressMpa(0.01, 0, 90, terms), 1.2, 1e-12);

    CHECK_NEAR(findleyCompliancePerMpa(0, 0.008, 0.0001, 0.25), 0.008, 1e-15);
    CHECK(findleyCompliancePerMpa(10000, 0.008, 0.0001, 0.25) > 0.008);
    CHECK(findleyCompliancePerMpa(100, 0.008, 0.0001, 1.5) == 0.0);
    CHECK_NEAR(findleyStrain01(1.0, 0, 0.008, 0.0001, 0.25), 0.008, 1e-15);
    const auto hrs = hoursForFindleyStrain(0.05, 1.0, 0.008, 0.0001, 0.25);
    CHECK(hrs.has_value());
    CHECK_NEAR(findleyStrain01(1.0, *hrs, 0.008, 0.0001, 0.25), 0.05, 1e-12);
    CHECK(!hoursForFindleyStrain(0.008, 1.0, 0.008, 0.0001, 0.25));
    CHECK(!findleyCreepRatePerHour(1.0, 0, 0.0001, 0.25));  // singular
    CHECK(findleyCreepRatePerHour(1.0, 100, 0.0001, 0.25).value() > 0);
    CHECK(*findleyCreepRatePerHour(1.0, 10000, 0.0001, 0.25) <
          *findleyCreepRatePerHour(1.0, 100, 0.0001, 0.25));  // decelerating
    CHECK_NEAR(secantCreepModulusMpa(0, 0.008, 0.0001, 0.25), 125, 1e-9);

    BurgersModel bm;  // E1 1000, E2 500, eta2 5000 (tau 10h), eta1 200000
    CHECK_NEAR(burgersRetardationHours(bm), 10, 1e-12);
    CHECK_NEAR(burgersStrain01(10, 0, bm), 0.01, 1e-15);
    CHECK(burgersStrain01(10, 1000, bm) > burgersStrain01(10, 10, bm));
    CHECK_NEAR(burgersPermanentStrain01(10, 1000, bm), 0.05, 1e-12);
    // Long recovery leaves only the permanent part.
    CHECK_NEAR(burgersResidualStrain01(10, 1000, 1e6, bm), 0.05, 1e-9);
    CHECK(burgersResidualStrain01(10, 1000, 0, bm) > 0.05);
    const double rec = burgersRecovered01(10, 1000, 1e6, bm);
    CHECK(rec > 0.0 && rec < 1.0);
    BurgersModel badBm = bm; badBm.flowViscosityMpaH = 0;
    CHECK(burgersStrain01(10, 100, badBm) == 0.0);

    CHECK_NEAR(*wlfLog10Shift(23, 23), 0.0, 1e-15);
    CHECK(*wlfLog10Shift(45, 23) < 0.0);          // hotter: faster
    CHECK(*wlfShiftFactor(45, 23) < 1.0);
    CHECK(*wlfLog10Shift(0, 23) > 0.0);           // colder: slower
    CHECK(!wlfLog10Shift(23 - 51.6, 23));         // Vogel point: unknown
    CHECK(!wlfLog10Shift(-60, 23));
    const auto red = reducedTimeHours(1000, 45, 23);
    CHECK(red && *red > 1000);                    // accelerated ageing
    CHECK_NEAR(*clockHoursForReduced(*red, 45, 23), 1000, 1e-6);
    CHECK_NEAR(*temperatureForWlfShiftC(*wlfLog10Shift(45, 23), 23), 45, 1e-9);
    CHECK(!temperatureForWlfShiftC(17.44, 23));   // asymptote
    CHECK(!reducedTimeHours(100, -60, 23));

    const double lm = larsonMillerParameter(100, 10000);
    CHECK_NEAR(lm, 373.15 * 24 / 1000, 1e-9);
    CHECK_NEAR(*ruptureLifeHours(lm, 100), 10000, 1e-6);
    CHECK_NEAR(*temperatureForLifeC(lm, 10000), 100, 1e-9);
    CHECK(*ruptureLifeHours(lm, 150) < 10000);    // hotter: shorter life
    CHECK(larsonMillerParameter(-300, 100) == 0.0);
    CHECK_NEAR(lifeFraction01(500, 1000), 0.5, 1e-12);
    CHECK(lifeFraction01(500, 0) == 0.0);

    CHECK_NEAR(remainingPreloadN(4000, 0.75), 3000, 1e-12);
    CHECK(remainingPreloadN(4000, 1.5) == 0.0);
    CHECK_NEAR(preloadLoss01(0.75), 0.25, 1e-12);
    CHECK_NEAR(*retorqueIntervalHours(0.9, 90, 30, 1000), *tRatio, 1e-12);
    CHECK(!retorqueIntervalHours(0.7, 90, 30, 1000));  // never falls that far
    CHECK_NEAR(compressionSet01(0.02, 0.1), 0.2, 1e-12);
    CHECK(compressionSet01(0.2, 0.1) == 1.0);
    CHECK_NEAR(creepSagMm(0.01, 2000), 20, 1e-12);
    CHECK(creepSagMm(kNaN, 2000) == 0.0);
}

static void testCreepPlan() {
    CreepPlan plan = planCreep({CreepExposure{}});
    CHECK(plan.ok);
    const auto& p = plan.exposures[0];
    CHECK(p.reducedTimeHours && *p.reducedTimeHours > p.serviceHours);
    CHECK(p.relaxationRatio01 >= 0.75 && p.relaxationRatio01 < 1.0);
    CHECK(p.remainingPreloadN > 2400);
    CHECK(p.creepStrain01 < 0.05);
    CHECK(p.hoursToStrainLimit.has_value());
    CHECK(p.lifeFraction01 < 0.5);
    CHECK(plan.worstExposureId == "GASKET1");

    CreepExposure bad; bad.id = "BAD";
    bad.stressMpa = 8.0; bad.temperatureC = 60.0;
    bad.equilibriumMpa = 10.0;  // deep relaxation -> preload loss
    CreepPlan bp = planCreep({bad});
    CHECK(!bp.ok);
    CHECK(hasCode(bp.issues, "creep.strainOverLimit"));
    CHECK(hasCode(bp.issues, "creep.preloadBelowMin"));

    // Unknown stress / WLF-unknown temperature: excluded, not ok.
    CreepExposure unk; unk.id = "UNK"; unk.stressMpa = std::nullopt;
    CreepPlan up = planCreep({unk, CreepExposure{}});
    CHECK(up.exposures.size() == 1);
    CHECK(!up.ok);
    CHECK(hasCode(up.issues, "creep.unknown"));
    CreepExposure cold; cold.temperatureC = -40.0;  // below Vogel point
    CreepPlan colp = planCreep({cold});
    CHECK(colp.exposures.empty());
    CHECK(hasCode(colp.issues, "creep.wlfUnknown"));
    CHECK(!planCreep({}).ok);

    CHECK(contains(creepCsv(plan), "exposure,ok,serviceHours"));
    CHECK(contains(creepJson(plan), "\"worstExposureId\":\"GASKET1\""));
    CHECK(contains(creepReportText(plan), "not a materials certification"));
    CHECK(contains(explainCreepAI(plan), "Prony"));
    CHECK(contains(explainCreepAI(plan), "never treated as within limits"));
}

int main() {
    testSandMath();
    testSandPlan();
    testBioMath();
    testBioPlan();
    testCreepMath();
    testCreepPlan();
    std::cout << "led20: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
