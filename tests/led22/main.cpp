// LUMEN led22 tests: ESD handling, indoor air, lifting/rigging.
// Self-contained harness (no gtest), led21 style.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/led22/*.cpp
//        tests/led22/main.cpp -o /tmp/led22_tests
#include "lumen/led22/led22.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led22;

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

// ------------------------------------------------------------------ esd
static void testEsdMath() {
    CHECK(parseDischargeModel("hbm") == DischargeModel::HumanBody);
    CHECK(parseDischargeModel("charged-device") ==
          DischargeModel::ChargedDevice);
    CHECK(!parseDischargeModel("lightning"));  // unknown never mapped
    CHECK(std::string(toString(DischargeModel::Machine)) == "machine");
    CHECK_NEAR(modelCapacitancePf(DischargeModel::HumanBody), 100, 1e-12);
    CHECK_NEAR(modelResistanceOhm(DischargeModel::HumanBody), 1500, 1e-12);
    CHECK(modelCapacitancePf(DischargeModel::Machine) >
          modelCapacitancePf(DischargeModel::ChargedDevice));

    CHECK_NEAR(chargeCoulomb(100, 2000), 2e-7, 1e-15);
    CHECK_NEAR(dischargeEnergyJ(100, 2000), 2e-4, 1e-12);
    CHECK_NEAR(dischargeEnergyJ(100, -2000), 2e-4, 1e-12);
    CHECK(chargeCoulomb(0, 2000) == 0.0);
    CHECK(dischargeEnergyJ(100, kNaN) == 0.0);
    CHECK_NEAR(peakCurrentA(2000, 1500), 1.333333, 1e-5);
    CHECK(peakCurrentA(2000, 0) == 0.0);

    CHECK_NEAR(timeConstantS(1e6, 100), 1e-4, 1e-12);
    CHECK_NEAR(*voltageAfterDecayV(1000, 0, 0.001), 1000, 1e-9);
    CHECK_NEAR(*voltageAfterDecayV(1000, 0.001, 0.001), 367.879, 1e-3);
    CHECK(!voltageAfterDecayV(1000, -1, 0.001));
    CHECK(!voltageAfterDecayV(kNaN, 0, 0.001));
    CHECK_NEAR(*decayTimeS(1000, 100, 0.001), 0.002302585, 1e-9);
    CHECK_NEAR(*decayTimeS(50, 100, 0.001), 0.0, 1e-12);
    CHECK(!decayTimeS(1000, 0, 0.001));  // never reaches exactly 0
    const auto rMax = maxResistanceForDecayOhm(1000, 100, 100, 0.01);
    CHECK_NEAR(*rMax, 4.342945e7, 1e3);
    CHECK_NEAR(timeConstantS(*rMax, 100), 0.01 / std::log(10.0), 1e-12);
    CHECK(!maxResistanceForDecayOhm(100, 1000, 100, 0.01));
    CHECK_NEAR(relaxationTimeS(3.0, 1e12), 26.5626, 1e-3);
    CHECK(relaxationTimeS(0, 1e12) == 0.0);

    CHECK(parseTriboMaterial("ptfe") == TriboMaterial::Ptfe);
    CHECK(!parseTriboMaterial("unobtainium"));
    CHECK_NEAR(triboSeparationIndex(TriboMaterial::Glass, TriboMaterial::Ptfe),
               1.0, 1e-12);
    CHECK_NEAR(triboSeparationIndex(TriboMaterial::Cotton,
                                    TriboMaterial::Cotton),
               0.0, 1e-12);
    CHECK_NEAR(*triboVoltageV(1.0, 15), 15000, 1e-9);
    CHECK_NEAR(*triboVoltageV(1.0, 65), 3346.95, 0.1);
    CHECK(*triboVoltageV(1.0, 65) < *triboVoltageV(1.0, 30));
    CHECK(!triboVoltageV(1.0, kNaN));  // unknown RH is not zero volts
    CHECK(!triboVoltageV(2.0, 50));

    CHECK(classifyResistance(1e3) == ResistanceClass::Conductive);
    CHECK(classifyResistance(1e4) == ResistanceClass::Dissipative);
    CHECK(classifyResistance(1e10) == ResistanceClass::Dissipative);
    CHECK(classifyResistance(1e11) == ResistanceClass::Insulative);
    CHECK(!classifyResistance(0));
    CHECK(!classifyResistance(kNaN));
    CHECK(wristStrapInBand(1e6) == true);
    CHECK(wristStrapInBand(100) == false);
    CHECK(wristStrapInBand(1e9) == false);
    CHECK(!wristStrapInBand(kNaN));
    CHECK(ionizerBalanced(20) == true);
    CHECK(ionizerBalanced(-50) == false);
    CHECK(!ionizerBalanced(kNaN));
}

static EsdInput goodEsd() {
    EsdInput in;
    in.id = "bench-1";
    in.bodyVoltageV = 500;
    in.deviceWithstandV = 2000;
    in.model = DischargeModel::HumanBody;
    in.worksurfaceOhm = 1e8;
    in.wristStrapOhm = 1e6;
    in.rhPercent = 45;
    return in;
}
static void testEsdAssess() {
    const EsdReport ok = assessEsd(goodEsd());
    CHECK(ok.verdict == EsdVerdict::WithinPlanningLimits);
    CHECK_NEAR(*ok.chargeMicroCoulomb, 0.05, 1e-9);
    CHECK_NEAR(*ok.energyMilliJoule, 0.0125, 1e-9);
    CHECK_NEAR(*ok.peakCurrentA, 0.333333, 1e-5);
    CHECK_NEAR(*ok.withstandMarginV, 1500, 1e-9);
    CHECK(ok.surfaceClass == ResistanceClass::Dissipative);
    CHECK(contains(esdReportJson(ok), "\"verdict\":\"within-planning-limits\""));
    CHECK(contains(esdReportsCsv({ok}), "bench-1,within-planning-limits"));

    EsdInput ctrl = goodEsd();
    ctrl.worksurfaceOhm = 1e12;
    ctrl.rhPercent = 20;
    ctrl.wristStrapOhm = 100;
    const EsdReport c = assessEsd(ctrl);
    CHECK(c.verdict == EsdVerdict::ControlsRequired);
    CHECK(hasCode(c.issues, "esd.insulative-surface"));
    CHECK(hasCode(c.issues, "esd.low-humidity"));
    CHECK(hasCode(c.issues, "esd.strap-out-of-band"));

    EsdInput over = goodEsd();
    over.bodyVoltageV = -5000;
    CHECK(assessEsd(over).verdict == EsdVerdict::ExceedsWithstand);

    EsdInput ion = goodEsd();
    ion.ionizerFitted = true;  // fitted but offset unknown
    const EsdReport ir = assessEsd(ion);
    CHECK(ir.verdict == EsdVerdict::Indeterminate);
    CHECK(hasCode(ir.issues, "esd.unknown-ionizer"));
    ion.ionizerOffsetV = 80;
    CHECK(assessEsd(ion).verdict == EsdVerdict::ControlsRequired);

    EsdInput unknown = goodEsd();
    unknown.deviceWithstandV.reset();  // unknown never safe
    const EsdReport u = assessEsd(unknown);
    CHECK(u.verdict == EsdVerdict::Indeterminate);
    CHECK(hasErrors(u.issues));
    EsdInput nan = goodEsd();
    nan.bodyVoltageV = kNaN;
    CHECK(assessEsd(nan).verdict == EsdVerdict::Indeterminate);
    CHECK(assessEsd(EsdInput{}).verdict == EsdVerdict::Indeterminate);

    const auto batch = assessEsdBatch({goodEsd(), over, unknown});
    CHECK(batch.size() == 3);
    CHECK(worstEsdVerdict(batch) == EsdVerdict::Indeterminate);
    CHECK(!worstEsdVerdict({}));
}

// ------------------------------------------------------------------ air
static void testAirMath() {
    CHECK_NEAR(*airChangesPerHour(600, 300), 2.0, 1e-12);
    CHECK_NEAR(*airflowForAchM3H(2, 300), 600, 1e-9);
    CHECK(!airChangesPerHour(600, 0));
    CHECK_NEAR(*effectiveAirflowM3H(600, 0.8), 480, 1e-9);
    CHECK(!effectiveAirflowM3H(600, 0));
    CHECK(!effectiveAirflowM3H(600, 1.5));

    CHECK_NEAR(*steadyStateMgM3(100, 500, 0.1, 300), 0.188679, 1e-5);
    CHECK(!steadyStateMgM3(100, 0, 0, 300));  // unbounded accumulation
    CHECK_NEAR(*steadyStateMgM3(0, 500, 0, 300), 0.0, 1e-12);
    CHECK_NEAR(*emissionForConcentrationMgH(0.188679, 500, 0.1, 300), 100,
               1e-3);
    CHECK_NEAR(*airflowForConcentrationM3H(100, 0.1, 0.1, 300), 970, 1e-9);
    CHECK_NEAR(*airflowForConcentrationM3H(1, 1.0, 0.1, 300), 0.0, 1e-12);
    CHECK(!airflowForConcentrationM3H(100, 0, 0.1, 300));

    CHECK_NEAR(*concentrationAtTimeMgM3(1.0, 100, 500, 0.1, 300, 0), 1.0,
               1e-9);
    const double late = *concentrationAtTimeMgM3(1.0, 100, 500, 0.1, 300, 50);
    CHECK_NEAR(late, *steadyStateMgM3(100, 500, 0.1, 300), 1e-6);
    CHECK(*concentrationAtTimeMgM3(1.0, 100, 500, 0.1, 300, 1) < 1.0);
    CHECK(!concentrationAtTimeMgM3(kNaN, 100, 500, 0.1, 300, 1));

    CHECK_NEAR(*purgeTimeH(1.0, 0.1, 2.0, 0), 1.151293, 1e-5);
    CHECK_NEAR(*purgeTimeH(0.05, 0.1, 2.0, 0), 0.0, 1e-12);
    CHECK(!purgeTimeH(1.0, 0.1, 0, 0));  // never purges

    CHECK_NEAR(*emissionAtDayMgH(100, 0.1, 0), 100, 1e-9);
    CHECK_NEAR(*emissionHalfLifeDays(0.1), 6.931472, 1e-5);
    CHECK_NEAR(*emissionAtDayMgH(100, 0.1, *emissionHalfLifeDays(0.1)), 50,
               1e-6);
    CHECK_NEAR(*daysToEmissionFraction(0.25, 0.1), 13.862944, 1e-5);
    CHECK(!daysToEmissionFraction(1.0, 0.1));
    CHECK(!emissionHalfLifeDays(0));
    CHECK_NEAR(*totalEmissionMgH({10, 20, 30}), 60, 1e-12);
    CHECK(!totalEmissionMgH({10, kNaN}));  // unknown source not dropped
    CHECK_NEAR(*totalEmissionMgH({}), 0.0, 1e-12);

    CHECK_NEAR(*steadyCo2Ppm(420, 0.052, 100), 940, 1e-9);
    CHECK(!steadyCo2Ppm(420, 0.052, 0));
    CHECK_NEAR(*airflowForCo2Ls(420, 1000, 0.052), 89.655172, 1e-5);
    CHECK(!airflowForCo2Ls(420, 420, 0.052));  // unreachable
    CHECK(maxOccupantsForCo2(420, 1000, 0.0052, 100) == 11);
    CHECK(!maxOccupantsForCo2(420, 400, 0.0052, 100));

    CHECK_NEAR(molarVolumeL(25, 101.325), 24.465, 0.01);
    CHECK_NEAR(ppmToMgM3(1.0, 30.03), 1.227, 0.01);  // formaldehyde
    CHECK_NEAR(mgM3ToPpm(ppmToMgM3(2.5, 30.03), 30.03), 2.5, 1e-9);
    CHECK(ppmToMgM3(kNaN, 30.03) == 0.0);
    CHECK(parsePollutant("co2") == Pollutant::CarbonDioxide);
    CHECK(!parsePollutant("radon"));
    CHECK(illustrativeLimit(Pollutant::CarbonDioxide) == 1000.0);
    CHECK(std::string(toString(Pollutant::Tvoc)) == "tvoc");
}

static AirInput goodAir() {
    AirInput in;
    in.id = "hall-a";
    in.volumeM3 = 300;
    in.airflowM3H = 1800;
    in.emissionMgH = 100;
    in.decayPerH = 0.1;
    in.vocLimitMgM3 = 0.5;
    in.outdoorCo2Ppm = 420;
    in.occupants = 10;
    in.co2PerPersonLs = kSedentaryCo2LsPerPerson;
    in.co2LimitPpm = 1000;
    return in;
}
static void testAirAssess() {
    const AirReport ok = assessIndoorAir(goodAir());
    CHECK(ok.verdict == AirVerdict::WithinPlanningLimits);
    CHECK_NEAR(*ok.ach, 6.0, 1e-9);
    CHECK_NEAR(*ok.vocMgM3, 100.0 / 1830.0, 1e-9);
    CHECK_NEAR(*ok.co2Ppm, 524, 1e-6);
    CHECK_NEAR(*ok.requiredAirflowM3H, 322.759, 0.01);  // CO2 governs
    CHECK(contains(airReportJson(ok), "\"verdict\":\"within-planning-limits\""));
    CHECK(contains(airReportsCsv({ok}), "hall-a,within-planning-limits"));

    AirInput stuffy = goodAir();
    stuffy.airflowM3H = 360;
    stuffy.occupants = 20;
    CHECK(assessIndoorAir(stuffy).verdict ==
          AirVerdict::VentilationRequired);
    AirInput packed = stuffy;
    packed.occupants = 40;
    CHECK(assessIndoorAir(packed).verdict ==
          AirVerdict::ExceedsPlanningLimits);

    AirInput sealed = goodAir();
    sealed.airflowM3H = 0;  // occupants, no ventilation: unbounded
    const AirReport sr = assessIndoorAir(sealed);
    CHECK(sr.verdict == AirVerdict::ExceedsPlanningLimits);
    CHECK(hasCode(sr.issues, "air.unbounded"));

    AirInput unknown = goodAir();
    unknown.emissionMgH.reset();  // unknown never clean air
    const AirReport u = assessIndoorAir(unknown);
    CHECK(u.verdict == AirVerdict::Indeterminate);
    CHECK(hasErrors(u.issues));
    AirInput badLimit = goodAir();
    badLimit.co2LimitPpm = 400;  // below outdoor: unreachable
    CHECK(assessIndoorAir(badLimit).verdict == AirVerdict::Indeterminate);
    CHECK(assessIndoorAir(AirInput{}).verdict == AirVerdict::Indeterminate);

    AirInput mixed = goodAir();
    mixed.mixingFactor = 0.5;
    CHECK_NEAR(*assessIndoorAir(mixed).ach, 3.0, 1e-9);

    const auto batch = assessIndoorAirBatch({goodAir(), packed, unknown});
    CHECK(batch.size() == 3);
    CHECK(worstAirVerdict(batch) == AirVerdict::Indeterminate);
    CHECK(!worstAirVerdict({}));
}

// ----------------------------------------------------------------- lift
static void testLiftMath() {
    CHECK_NEAR(*slingAngleFactor(90), 1.0, 1e-12);
    CHECK_NEAR(*slingAngleFactor(30), 2.0, 1e-12);
    CHECK(!slingAngleFactor(0));
    CHECK(!slingAngleFactor(120));
    CHECK_NEAR(*slingLegTensionKg(1000, 2, 60), 577.350, 1e-3);
    CHECK_NEAR(*slingLegTensionKg(1000, 4, 30), 500, 1e-9);
    CHECK(!slingLegTensionKg(1000, 0, 60));
    CHECK(!slingLegTensionKg(kNaN, 2, 60));
    CHECK_NEAR(*maxLoadForSlingsKg(1000, 2, 60), 1732.051, 1e-3);
    CHECK_NEAR(*minSlingAngleDeg(1000, 2, 600), 56.4427, 1e-3);
    CHECK(!minSlingAngleDeg(2000, 2, 600));  // overloaded even vertical
    CHECK_NEAR(*slingLegTensionKg(1000, 2, *minSlingAngleDeg(1000, 2, 600)),
               600, 1e-6);

    const auto sym = twoLegTensionsKg(1000, 60, 60);
    CHECK_NEAR(sym->first, 577.350, 1e-3);
    CHECK_NEAR(sym->second, 577.350, 1e-3);
    const auto asym = twoLegTensionsKg(1000, 90, 45);
    CHECK_NEAR(asym->first, 1000, 1e-6);
    CHECK_NEAR(asym->second, 0.0, 1e-6);
    CHECK(!twoLegTensionsKg(1000, 0, 45));
    CHECK_NEAR(*cogShareKg(1000, 4, 1), 750, 1e-9);
    CHECK_NEAR(*cogShareKg(1000, 4, 4), 0.0, 1e-12);
    CHECK(!cogShareKg(1000, 4, 5));  // CoG outside span

    CHECK(parseHitch("choker") == Hitch::Choker);
    CHECK(!parseHitch("magic"));
    CHECK_NEAR(hitchFactor(Hitch::Choker), 0.8, 1e-12);
    CHECK_NEAR(hitchFactor(Hitch::Basket), 2.0, 1e-12);
    CHECK(parseSlingMaterial("synthetic-web") ==
          SlingMaterial::SyntheticWeb);
    CHECK(!parseSlingMaterial("rope"));
    CHECK_NEAR(*temperatureFactor(SlingMaterial::WireRope, 20), 1.0, 1e-12);
    CHECK_NEAR(*temperatureFactor(SlingMaterial::WireRope, 200), 0.9, 1e-12);
    CHECK_NEAR(*temperatureFactor(SlingMaterial::WireRope, 150), 0.95, 1e-12);
    CHECK_NEAR(*temperatureFactor(SlingMaterial::SyntheticWeb, 90), 0.65,
               1e-12);
    CHECK_NEAR(*temperatureFactor(SlingMaterial::Chain, 250), 0.95, 1e-12);
    CHECK(!temperatureFactor(SlingMaterial::Chain, kNaN));
    CHECK_NEAR(*bendEfficiency(4), 0.80, 1e-12);
    CHECK_NEAR(*bendEfficiency(5), 0.84, 1e-12);
    CHECK_NEAR(*bendEfficiency(50), 1.0, 1e-12);
    CHECK(!bendEfficiency(0));
    CHECK_NEAR(*effectiveWllKg(1000, Hitch::Choker, SlingMaterial::WireRope,
                               20),
               800, 1e-9);
    CHECK_NEAR(*effectiveWllKg(1000, Hitch::Basket, SlingMaterial::WireRope,
                               20, 4.0),
               1600, 1e-9);
    CHECK(!effectiveWllKg(1000, Hitch::Vertical, SlingMaterial::WireRope,
                          kNaN));

    const std::vector<ChartPoint> chart{{5, 10000}, {10, 6000}, {20, 2500}};
    CHECK(chartValid(chart));
    CHECK(!chartValid({{10, 6000}, {5, 10000}}));  // radius not increasing
    CHECK(!chartValid({{5, 10000}}));
    CHECK_NEAR(*chartCapacityKg(chart, 5), 10000, 1e-9);
    CHECK_NEAR(*chartCapacityKg(chart, 7.5), 8000, 1e-9);
    CHECK(!chartCapacityKg(chart, 25));  // never extrapolated
    CHECK(!chartCapacityKg(chart, 3));
    CHECK_NEAR(*chartUtilisation(chart, 10, 4000), 0.666667, 1e-5);
    CHECK(!chartUtilisation(chart, 25, 4000));

    CHECK_NEAR(*dynamicLoadKg(1000, 0.0), 1000, 1e-9);
    CHECK_NEAR(*dynamicLoadKg(1000, 0.5), 1050.99, 0.01);
    CHECK(!dynamicLoadKg(1000, -20));
    CHECK_NEAR(*windOnLoadN(10, 10), 735, 1e-9);
    CHECK(!windOnLoadN(kNaN, 10));
    CHECK_NEAR(*hangAngleShiftDeg(735, 1000), 4.287, 0.01);
    CHECK(!hangAngleShiftDeg(735, 0));

    CHECK_NEAR(*bearingPressureKpa(10000, 1.0), 98.0665, 1e-4);
    CHECK_NEAR(*requiredPadAreaM2(10000, 50), 1.96133, 1e-4);
    CHECK_NEAR(*bearingPressureKpa(10000, *requiredPadAreaM2(10000, 50)), 50,
               1e-9);
    CHECK(!bearingPressureKpa(10000, 0));
    CHECK_NEAR(*worstPadLoadKg(20000, 30000, 5), 16000, 1e-9);
    CHECK(!worstPadLoadKg(20000, 30000, 0));
}

static LiftInput goodLift() {
    LiftInput in;
    in.id = "wall-lift-1";
    in.loadKg = 2000;
    in.legs = 4;
    in.slingAngleDeg = 60;
    in.legWllKg = 2000;
    in.hitch = Hitch::Vertical;
    in.material = SlingMaterial::WireRope;
    in.tempC = 20;
    in.chart = {{5, 10000}, {10, 6000}, {20, 2500}};
    in.radiusM = 10;
    in.padLoadKg = 10000;
    in.padAreaM2 = 2.0;
    in.groundAllowableKpa = 100;
    return in;
}
static void testLiftAssess() {
    const LiftReport ok = assessLift(goodLift());
    CHECK(ok.verdict == LiftVerdict::WithinPlanningLimits);
    CHECK_NEAR(*ok.legTensionKg, 577.350, 1e-3);
    CHECK_NEAR(*ok.effectiveWllKg, 2000, 1e-9);
    CHECK_NEAR(*ok.chartUtilisation, 1.0 / 3.0, 1e-9);
    CHECK_NEAR(*ok.bearingKpa, 49.03325, 1e-4);
    CHECK(contains(liftReportJson(ok), "\"verdict\":\"within-planning-limits\""));
    CHECK(contains(liftReportsCsv({ok}), "wall-lift-1,within-planning-limits"));

    LiftInput tight = goodLift();
    tight.loadKg = 5300;  // chart utilisation 0.883 > 0.85 threshold
    CHECK(assessLift(tight).verdict == LiftVerdict::MarginLow);
    LiftInput over = goodLift();
    over.loadKg = 7000;  // chart capacity 6000 at 10 m
    const LiftReport ov = assessLift(over);
    CHECK(ov.verdict == LiftVerdict::OverloadPlanning);
    CHECK(hasCode(ov.issues, "lift.overload"));
    LiftInput soft = goodLift();
    soft.groundAllowableKpa = 40;  // bearing 49 kPa over ground limit
    CHECK(assessLift(soft).verdict == LiftVerdict::OverloadPlanning);
    LiftInput shallow = goodLift();
    shallow.slingAngleDeg = 10;  // leg tension 2879 kg past 2000 WLL
    CHECK(assessLift(shallow).verdict == LiftVerdict::OverloadPlanning);

    LiftInput outside = goodLift();
    outside.radiusM = 25;  // outside chart: capacity unknown
    const LiftReport out = assessLift(outside);
    CHECK(out.verdict == LiftVerdict::Indeterminate);
    CHECK(hasCode(out.issues, "lift.radius-outside-chart"));
    LiftInput unknown = goodLift();
    unknown.groundAllowableKpa.reset();  // unknown never safe
    const LiftReport u = assessLift(unknown);
    CHECK(u.verdict == LiftVerdict::Indeterminate);
    CHECK(hasErrors(u.issues));
    LiftInput noChart = goodLift();
    noChart.chart.clear();
    CHECK(assessLift(noChart).verdict == LiftVerdict::Indeterminate);
    CHECK(assessLift(LiftInput{}).verdict == LiftVerdict::Indeterminate);

    const auto batch = assessLiftBatch({goodLift(), over, unknown});
    CHECK(batch.size() == 3);
    CHECK(worstLiftVerdict(batch) == LiftVerdict::Indeterminate);
    CHECK(!worstLiftVerdict({}));
}

static void testCommon() {
    IssueList issues;
    addIssue(issues, Severity::Warning, "x", "y");
    CHECK(!hasErrors(issues));
    CHECK(countSeverity(issues, Severity::Warning) == 1);
    CHECK(std::string(toString(Severity::Error)) == "error");
    CHECK_NEAR(medianOf({1, 3, 2}), 2, 1e-12);
    CHECK_NEAR(meanOf({2, 4}), 3, 1e-12);
    CHECK_NEAR(clamp01(2.0), 1.0, 1e-12);
    CHECK_NEAR(radToDeg(degToRad(45)), 45, 1e-12);
    CHECK(jsonEscape("a\"b") == "a\\\"b");
    CHECK(csvField("a,b") == "\"a,b\"");
    CHECK(num(2.5) == "2.5");
    CHECK(num(kNaN) == "0");
    // Indeterminate outranks every concrete verdict in all three areas.
    CHECK(esdVerdictRank(EsdVerdict::Indeterminate) >
          esdVerdictRank(EsdVerdict::ExceedsWithstand));
    CHECK(airVerdictRank(AirVerdict::Indeterminate) >
          airVerdictRank(AirVerdict::ExceedsPlanningLimits));
    CHECK(liftVerdictRank(LiftVerdict::Indeterminate) >
          liftVerdictRank(LiftVerdict::OverloadPlanning));
}

int main() {
    testEsdMath();
    testEsdAssess();
    testAirMath();
    testAirAssess();
    testLiftMath();
    testLiftAssess();
    testCommon();
    std::cout << "led22: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
