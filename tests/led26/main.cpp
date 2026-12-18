// LUMEN led26 tests: excavation trench, hot work, MEWP access.
// Self-contained harness (no gtest), led25 style.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/led26/*.cpp
//        tests/led26/main.cpp -o /tmp/led26_tests
#include "lumen/led26/led26.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led26;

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
static const double kInf = std::numeric_limits<double>::infinity();

// ------------------------------------------------------------ trench
static void testTrenchMath() {
    CHECK_NEAR(*trenchTopWidthM(1, 2, 0.5), 3.0, 1e-12);
    CHECK_NEAR(*trenchTopWidthM(1, 2, 0), 1.0, 1e-12);
    CHECK(!trenchTopWidthM(0, 2, 0.5));
    CHECK(!trenchTopWidthM(1, kNaN, 0.5));
    CHECK(!trenchTopWidthM(1, 2, -0.5));
    CHECK_NEAR(*trenchCrossSectionM2(1, 2, 0.5), 4.0, 1e-12);  // (1+3)/2*2
    CHECK_NEAR(*excavationBankVolumeM3(10, 1, 2, 0.5), 40.0, 1e-12);
    CHECK(!excavationBankVolumeM3(0, 1, 2, 0.5));
    CHECK_NEAR(*spoilLooseVolumeM3(40, 0.25), 50.0, 1e-12);
    CHECK_NEAR(*spoilLooseVolumeM3(40, 0), 40.0, 1e-12);
    CHECK(!spoilLooseVolumeM3(40, -0.1));
    CHECK_NEAR(*spoilHeapHeightM(50, 10, 5), 2.0, 1e-12);
    CHECK(!spoilHeapHeightM(50, 0, 5));
    CHECK_NEAR(*batterRunM(2, 0.5), 1.0, 1e-12);
    CHECK_NEAR(*depthFractionOfLimit(2.4, 1.2), 2.0, 1e-12);
    CHECK(!depthFractionOfLimit(2, 0));
    CHECK_NEAR(*setbackFractionOfMinimum(0.5, 1), 0.5, 1e-12);
    CHECK_NEAR(*setbackFractionOfMinimum(0, 1), 0.0, 1e-12);
    CHECK_NEAR(*surchargePressureKPa(1000, 2), 1000 * 9.80665 / 2 / 1000, 1e-12);
    CHECK(!surchargePressureKPa(1000, 0));
    CHECK(*dewateringPumpCount(0, 10) == 0);
    CHECK(*dewateringPumpCount(25, 10) == 3);
    CHECK(*dewateringPumpCount(20, 10) == 2);
    CHECK(!dewateringPumpCount(25, 0));
    CHECK(!dewateringPumpCount(-1, 10));
    CHECK(*trenchEgressCount(30, 15) == 2);
    CHECK(*trenchEgressCount(31, 15) == 3);
    CHECK(*trenchEgressCount(5, 15) == 1);
    CHECK(!trenchEgressCount(5, 0));
}

static TrenchInput trenchBase() {
    TrenchInput in;
    in.id = "duct-1";
    in.lengthM = 10; in.bottomWidthM = 1; in.depthM = 1.0;
    in.sideSlopeHPerV = 0; in.spoilSetbackM = 1.5;
    in.supportInstalled = false; in.soilAssessed = true;
    in.maxUnsupportedDepthM = 1.2; in.minBatterSlopeHPerV = 0.5;
    in.minSpoilSetbackM = 1.0;
    return in;
}
static void testTrenchVerdicts() {
    auto ok = assessTrench(trenchBase());
    CHECK(ok.verdict == TrenchVerdict::WithinCallerLimitsPlanning);
    CHECK_NEAR(*ok.bankVolumeM3, 10.0, 1e-12);
    CHECK_NEAR(*ok.topWidthM, 1.0, 1e-12);

    auto deep = trenchBase(); deep.depthM = 2.0;  // unsupported, vertical
    auto rd = assessTrench(deep);
    CHECK(rd.verdict == TrenchVerdict::ExceedsCallerLimitsPlanning);
    CHECK(hasCode(rd.issues, "trench.depth-over-limit"));

    auto supported = deep; supported.supportInstalled = true;
    CHECK(assessTrench(supported).verdict ==
          TrenchVerdict::WithinCallerLimitsPlanning);
    auto battered = deep; battered.sideSlopeHPerV = 0.5;
    auto rb = assessTrench(battered);
    CHECK(rb.verdict == TrenchVerdict::WithinCallerLimitsPlanning);
    CHECK_NEAR(*rb.topWidthM, 3.0, 1e-12);
    CHECK_NEAR(*rb.bankVolumeM3, 40.0, 1e-12);
    auto shallowBatter = deep; shallowBatter.sideSlopeHPerV = 0.4;
    CHECK(assessTrench(shallowBatter).verdict ==
          TrenchVerdict::ExceedsCallerLimitsPlanning);

    auto setback = trenchBase(); setback.spoilSetbackM = 0.5;
    auto rs = assessTrench(setback);
    CHECK(rs.verdict == TrenchVerdict::ExceedsCallerLimitsPlanning);
    CHECK(hasCode(rs.issues, "trench.setback-short"));

    auto unassessed = trenchBase(); unassessed.soilAssessed = false;
    CHECK(assessTrench(unassessed).verdict ==
          TrenchVerdict::AssessmentIncompletePlanning);
    // Exceeds outranks incomplete, both recorded.
    auto both = setback; both.soilAssessed = false;
    auto rboth = assessTrench(both);
    CHECK(rboth.verdict == TrenchVerdict::ExceedsCallerLimitsPlanning);
    CHECK(hasCode(rboth.issues, "trench.soil-unassessed"));

    // Unknowns are indeterminate, never within limits.
    for (int k = 0; k < 8; ++k) {
        auto in = trenchBase();
        switch (k) {
            case 0: in.depthM.reset(); break;
            case 1: in.supportInstalled.reset(); break;
            case 2: in.soilAssessed.reset(); break;
            case 3: in.maxUnsupportedDepthM.reset(); break;
            case 4: in.minSpoilSetbackM.reset(); break;
            case 5: in.spoilSetbackM.reset(); break;
            case 6: in.depthM = kNaN; break;
            default: in.uncertaintyFraction = 1.0; break;
        }
        CHECK(assessTrench(in).verdict == TrenchVerdict::Indeterminate);
    }

    // Uncertainty straddle on depth and on setback.
    auto strad = trenchBase();
    strad.depthM = 1.15; strad.uncertaintyFraction = 0.1;  // crosses 1.2
    CHECK(assessTrench(strad).verdict == TrenchVerdict::ConditionalStraddle);
    auto strad2 = trenchBase();
    strad2.spoilSetbackM = 1.05; strad2.uncertaintyFraction = 0.1;
    CHECK(assessTrench(strad2).verdict == TrenchVerdict::ConditionalStraddle);
    // Wholly over even with uncertainty stays exceeds.
    auto over = trenchBase();
    over.depthM = 2.0; over.uncertaintyFraction = 0.1;
    CHECK(assessTrench(over).verdict == TrenchVerdict::ExceedsCallerLimitsPlanning);

    // Context reported, never credited: pumps do not fix a deep cut.
    auto ctx = deep;
    ctx.bulkingFraction = 0.25; ctx.inflowM3H = 25; ctx.pumpRateM3H = 10;
    ctx.egressMaxSpacingM = 15;
    auto rc = assessTrench(ctx);
    CHECK(rc.verdict == TrenchVerdict::ExceedsCallerLimitsPlanning);
    CHECK_NEAR(*rc.looseSpoilVolumeM3, 25.0, 1e-12);  // bank 20 * 1.25
    CHECK(*rc.pumpCount == 3);
    CHECK(*rc.egressCount == 1);

    auto batch = assessTrenchBatch({trenchBase(), deep, unassessed});
    CHECK(batch.size() == 3);
    CHECK(*worstTrenchVerdict(batch) == TrenchVerdict::ExceedsCallerLimitsPlanning);
    CHECK(!worstTrenchVerdict({}));
    CHECK(trenchVerdictRank(TrenchVerdict::Indeterminate) == 0);
    CHECK(contains(trenchReportJson(ok), "\"verdict\":\"within-caller-limits-planning\""));
    CHECK(contains(trenchReportsCsv(batch), "duct-1,within-caller-limits-planning"));
    auto esc = trenchBase(); esc.id = "a,\"b\"";
    CHECK(contains(trenchReportJson(assessTrench(esc)), "a,\\\"b\\\""));
    CHECK(contains(trenchReportsCsv({assessTrench(esc)}), "\"a,\"\"b\"\"\""));
}

// ----------------------------------------------------------- hot work
static void testHotWorkMath() {
    CHECK_NEAR(*clearanceFractionOfMinimum(5, 10), 0.5, 1e-12);
    CHECK(!clearanceFractionOfMinimum(5, 0));
    // f=1, P=4*pi kW at 1 m -> 1 kW/m2.
    CHECK_NEAR(*radiantHeatFluxKwM2(4 * kPi, 1, 1), 1.0, 1e-12);
    CHECK_NEAR(*radiantHeatFluxKwM2(4 * kPi, 2, 1), 0.25, 1e-12);
    CHECK_NEAR(*radiantHeatFluxKwM2(10, 2, 0), 0.0, 1e-12);
    CHECK(!radiantHeatFluxKwM2(10, 0, 0.5));
    CHECK(!radiantHeatFluxKwM2(10, 2, 1.5));
    CHECK_NEAR(*distanceForHeatFluxM(4 * kPi, 0.25, 1), 2.0, 1e-12);
    CHECK(!distanceForHeatFluxM(10, 1, 0));  // no radiant power
    CHECK(!distanceForHeatFluxM(0, 1, 0.5));
    // 20V*100A*0.8*60/(200*1000) = 0.48 kJ/mm.
    CHECK_NEAR(*weldHeatInputKjMm(20, 100, 0.8, 200), 0.48, 1e-12);
    CHECK(!weldHeatInputKjMm(20, 100, 0, 200));
    CHECK(!weldHeatInputKjMm(20, 100, 0.8, 0));
    CHECK_NEAR(*fuelGasUsedLitres(5, 30), 150.0, 1e-12);
    CHECK_NEAR(*fuelGasMinutes(150, 5), 30.0, 1e-12);
    CHECK(!fuelGasMinutes(150, 0));
    CHECK(*extinguisherCount(0, 100) == 0);
    CHECK(*extinguisherCount(250, 100) == 3);
    CHECK(!extinguisherCount(250, 0));
    CHECK_NEAR(*fumeCaptureAirflowM3H(0.5, 2), 3600.0, 1e-12);
    // tau=10, (220-20)/(70-20)=4 -> 10*ln4.
    CHECK_NEAR(*coolingTimeMinutes(220, 70, 20, 10), 10 * std::log(4.0), 1e-12);
    CHECK_NEAR(*coolingTimeMinutes(70, 70, 20, 10), 0.0, 1e-12);
    CHECK(!coolingTimeMinutes(220, 20, 20, 10));   // ambient never reached
    CHECK(!coolingTimeMinutes(220, 300, 20, 10));  // above start
    CHECK_NEAR(*fireWatchShortfallMinutes(30, 60), 30.0, 1e-12);
    CHECK_NEAR(*fireWatchShortfallMinutes(90, 60), 0.0, 1e-12);
    CHECK(!fireWatchShortfallMinutes(-1, 60));
}

static HotWorkInput hotBase() {
    HotWorkInput in;
    in.id = "weld-1";
    in.clearanceM = 12; in.sourcePowerKw = 4 * kPi; in.radiantFraction = 1;
    in.combustibleDistanceM = 2;  // flux 0.25
    in.windMps = 3; in.fireWatchPlannedMinutes = 60;
    in.flammablesRemovedOrCovered = true;
    in.extinguisherPresent = true; in.fireWatchAssigned = true;
    in.minClearanceM = 10; in.maxHeatFluxKwM2 = 1;
    in.maxWindMps = 8; in.minFireWatchMinutes = 60;
    return in;
}
static void testHotWorkVerdicts() {
    auto ok = assessHotWork(hotBase());
    CHECK(ok.verdict == HotWorkVerdict::WithinCallerLimitsPlanning);
    CHECK_NEAR(*ok.heatFluxKwM2, 0.25, 1e-12);
    CHECK_NEAR(*ok.fireWatchShortfallMinutes, 0.0, 1e-12);

    auto close = hotBase(); close.clearanceM = 5;
    auto rc = assessHotWork(close);
    CHECK(rc.verdict == HotWorkVerdict::ExceedsCallerLimitsPlanning);
    CHECK(hasCode(rc.issues, "hotwork.clearance-short"));
    auto flux = hotBase(); flux.combustibleDistanceM = 0.5;  // flux 4
    CHECK(assessHotWork(flux).verdict == HotWorkVerdict::ExceedsCallerLimitsPlanning);
    auto windy = hotBase(); windy.windMps = 12;
    auto rw = assessHotWork(windy);
    CHECK(rw.verdict == HotWorkVerdict::ExceedsCallerLimitsPlanning);
    CHECK(hasCode(rw.issues, "hotwork.wind-over-limit"));

    // Permit elements known-absent / short fire watch: incomplete,
    // and they never credit clearance (close + no extinguisher stays exceeds).
    auto noExt = hotBase(); noExt.extinguisherPresent = false;
    CHECK(assessHotWork(noExt).verdict == HotWorkVerdict::PermitIncompletePlanning);
    auto shortWatch = hotBase(); shortWatch.fireWatchPlannedMinutes = 30;
    auto rsw = assessHotWork(shortWatch);
    CHECK(rsw.verdict == HotWorkVerdict::PermitIncompletePlanning);
    CHECK_NEAR(*rsw.fireWatchShortfallMinutes, 30.0, 1e-12);
    auto both = close; both.extinguisherPresent = false;
    CHECK(assessHotWork(both).verdict == HotWorkVerdict::ExceedsCallerLimitsPlanning);

    for (int k = 0; k < 9; ++k) {
        auto in = hotBase();
        switch (k) {
            case 0: in.clearanceM.reset(); break;
            case 1: in.radiantFraction.reset(); break;
            case 2: in.flammablesRemovedOrCovered.reset(); break;
            case 3: in.extinguisherPresent.reset(); break;
            case 4: in.fireWatchAssigned.reset(); break;
            case 5: in.minClearanceM.reset(); break;
            case 6: in.maxHeatFluxKwM2.reset(); break;
            case 7: in.windMps = kInf; break;
            default: in.minFireWatchMinutes.reset(); break;
        }
        CHECK(assessHotWork(in).verdict == HotWorkVerdict::Indeterminate);
    }

    auto strad = hotBase();
    strad.clearanceM = 10.5; strad.uncertaintyFraction = 0.1;
    CHECK(assessHotWork(strad).verdict == HotWorkVerdict::ConditionalStraddle);
    auto stradWind = hotBase();
    stradWind.windMps = 7.5; stradWind.uncertaintyFraction = 0.1;
    CHECK(assessHotWork(stradWind).verdict == HotWorkVerdict::ConditionalStraddle);

    auto batch = assessHotWorkBatch({hotBase(), noExt});
    CHECK(*worstHotWorkVerdict(batch) == HotWorkVerdict::PermitIncompletePlanning);
    CHECK(!worstHotWorkVerdict({}));
    CHECK(contains(hotWorkReportJson(ok), "\"heatFluxKwM2\":0.25"));
    CHECK(contains(hotWorkReportsCsv(batch), "weld-1,within-caller-limits-planning"));
}

// --------------------------------------------------------------- MEWP
static void testMewpMath() {
    CHECK_NEAR(*platformLoadKg(2, 80, 20, 50), 230.0, 1e-12);
    CHECK_NEAR(*platformLoadKg(0, 0, 20, 50), 70.0, 1e-12);
    CHECK(!platformLoadKg(2, 0, 20, 50));  // crew with zero caller mass
    CHECK(!platformLoadKg(-1, 80, 0, 0));
    CHECK_NEAR(*loadFractionOfRated(230, 230), 1.0, 1e-12);
    CHECK(!loadFractionOfRated(230, 0));
    // 4000 kg on 4 x 0.25 m2: 4000*9.80665/1/1000 kPa.
    CHECK_NEAR(*groundPressureKPa(4000, 4, 0.25), 39.2266, 1e-9);
    CHECK(!groundPressureKPa(4000, 0, 0.25));
    CHECK_NEAR(*requiredPadAreaM2(4000, 4, 39.2266), 0.25, 1e-9);
    CHECK(!requiredPadAreaM2(4000, 4, 0));
    // 0.5*1.225*100*2*1 = 122.5 N at 10 m/s.
    CHECK_NEAR(*windSailForceN(10, 2, 1, 1.225), 122.5, 1e-12);
    CHECK_NEAR(*windSailForceN(0, 2, 1, 1.225), 0.0, 1e-12);
    CHECK(!windSailForceN(10, 2, 1, 0));
    CHECK_NEAR(*overturningMomentNm(122.5, 8), 980.0, 1e-12);
    CHECK_NEAR(*restoringMomentNm(4000, 1), 39226.6, 1e-9);
    CHECK_NEAR(*stabilityRatio(980, 980), 1.0, 1e-12);
    CHECK(!stabilityRatio(980, 0));  // unbounded, never invented
    CHECK_NEAR(*boomHeightM(10, 30), 5.0, 1e-12);
    CHECK_NEAR(*boomOutreachM(10, 60), 5.0, 1e-12);
    CHECK_NEAR(*boomHeightM(10, 90), 10.0, 1e-12);
    CHECK(!boomHeightM(10, 91));
    CHECK(!boomOutreachM(10, -1));
    CHECK_NEAR(*workingHeightM(8, 2), 10.0, 1e-12);
    CHECK_NEAR(*slopePercent(0.3, 10), 3.0, 1e-12);
    CHECK(!slopePercent(0.3, 0));
    CHECK_NEAR(*batteryRuntimeHours(10000, 0.8, 1000), 8.0, 1e-12);
    CHECK(!batteryRuntimeHours(10000, 0, 1000));
    CHECK(!batteryRuntimeHours(10000, 0.8, 0));
}

static MewpInput mewpBase() {
    MewpInput in;
    in.id = "boom-1";
    in.platformLoadKg = 200; in.totalMassKg = 4000;
    in.padCount = 4; in.padAreaM2 = 0.25;  // 39.2266 kPa
    in.windMps = 6; in.slopePercent = 2; in.overheadClearanceM = 3;
    in.groundAssessed = true; in.operatorAuthorised = true;
    in.ratedCapacityKg = 250; in.groundLimitKPa = 50;
    in.maxWindMps = 12; in.maxSlopePercent = 5;
    in.minOverheadClearanceM = 2;
    return in;
}
static void testMewpVerdicts() {
    auto ok = assessMewp(mewpBase());
    CHECK(ok.verdict == MewpVerdict::WithinCallerLimitsPlanning);
    CHECK_NEAR(*ok.loadFractionOfRated, 0.8, 1e-12);
    CHECK_NEAR(*ok.groundPressureKPa, 39.2266, 1e-9);
    CHECK(!ok.stabilityRatio);  // no sail context supplied

    auto heavy = mewpBase(); heavy.platformLoadKg = 300;
    auto rh = assessMewp(heavy);
    CHECK(rh.verdict == MewpVerdict::ExceedsCallerLimitsPlanning);
    CHECK(hasCode(rh.issues, "mewp.load-over-rated"));
    auto soft = mewpBase(); soft.groundLimitKPa = 30;
    CHECK(assessMewp(soft).verdict == MewpVerdict::ExceedsCallerLimitsPlanning);
    auto windy = mewpBase(); windy.windMps = 15;
    CHECK(assessMewp(windy).verdict == MewpVerdict::ExceedsCallerLimitsPlanning);
    auto steep = mewpBase(); steep.slopePercent = 6;
    CHECK(assessMewp(steep).verdict == MewpVerdict::ExceedsCallerLimitsPlanning);
    auto low = mewpBase(); low.overheadClearanceM = 1;
    CHECK(assessMewp(low).verdict == MewpVerdict::ExceedsCallerLimitsPlanning);

    auto unassessed = mewpBase(); unassessed.groundAssessed = false;
    CHECK(assessMewp(unassessed).verdict ==
          MewpVerdict::AssessmentIncompletePlanning);
    auto unauth = mewpBase(); unauth.operatorAuthorised = false;
    CHECK(assessMewp(unauth).verdict == MewpVerdict::AssessmentIncompletePlanning);

    for (int k = 0; k < 10; ++k) {
        auto in = mewpBase();
        switch (k) {
            case 0: in.platformLoadKg.reset(); break;
            case 1: in.groundLimitKPa.reset(); break;
            case 2: in.ratedCapacityKg.reset(); break;
            case 3: in.windMps.reset(); break;
            case 4: in.groundAssessed.reset(); break;
            case 5: in.operatorAuthorised.reset(); break;
            case 6: in.padCount.reset(); break;
            case 7: in.maxWindMps.reset(); break;
            case 8: in.slopePercent = kNaN; break;
            default: in.minOverheadClearanceM.reset(); break;
        }
        CHECK(assessMewp(in).verdict == MewpVerdict::Indeterminate);
    }

    auto strad = mewpBase();
    strad.platformLoadKg = 240; strad.uncertaintyFraction = 0.1;
    CHECK(assessMewp(strad).verdict == MewpVerdict::ConditionalStraddle);
    auto stradClear = mewpBase();
    stradClear.overheadClearanceM = 2.1; stradClear.uncertaintyFraction = 0.1;
    CHECK(assessMewp(stradClear).verdict == MewpVerdict::ConditionalStraddle);

    // Sail context reported, never credited: huge stability does not
    // rescue an overload; zero wind flags unbounded, ratio absent.
    auto sail = heavy;
    sail.sailAreaM2 = 2; sail.dragCoefficient = 1; sail.airDensityKgM3 = 1.225;
    sail.sailHeightM = 8; sail.halfBaseM = 1;
    auto rsail = assessMewp(sail);
    CHECK(rsail.verdict == MewpVerdict::ExceedsCallerLimitsPlanning);
    CHECK(rsail.windSailForceN.has_value());
    CHECK(rsail.stabilityRatio.has_value() && *rsail.stabilityRatio > 1.0);
    auto calm = sail; calm.platformLoadKg = 200; calm.windMps = 0;
    auto rcalm = assessMewp(calm);
    CHECK(rcalm.verdict == MewpVerdict::WithinCallerLimitsPlanning);
    CHECK(!rcalm.stabilityRatio);
    CHECK(hasCode(rcalm.issues, "mewp.stability-unbounded"));
    auto partial = mewpBase(); partial.sailAreaM2 = 2;
    auto rp = assessMewp(partial);
    CHECK(rp.verdict == MewpVerdict::WithinCallerLimitsPlanning);
    CHECK(hasCode(rp.issues, "mewp.sail-context-partial"));
    CHECK(!rp.windSailForceN);

    auto batch = assessMewpBatch({mewpBase(), unassessed, heavy});
    CHECK(*worstMewpVerdict(batch) == MewpVerdict::ExceedsCallerLimitsPlanning);
    CHECK(!worstMewpVerdict({}));
    CHECK(mewpVerdictRank(MewpVerdict::WithinCallerLimitsPlanning) == 4);
    CHECK(contains(mewpReportJson(ok), "\"verdict\":\"within-caller-limits-planning\""));
    CHECK(contains(mewpReportsCsv(batch), "boom-1,within-caller-limits-planning"));
}

int main() {
    testTrenchMath();
    testTrenchVerdicts();
    testHotWorkMath();
    testHotWorkVerdicts();
    testMewpMath();
    testMewpVerdicts();
    std::cout << "led26 tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
