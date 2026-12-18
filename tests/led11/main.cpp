// LUMEN led11 tests: thermal airflow, signal integrity, power quality.
// Self-contained harness (no gtest), same style as tests/led10.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led11/*.cpp
//        tests/led11/main.cpp -o /tmp/led11_tests
#include "lumen/led11/led11.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::led11;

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

// ----------------------------------------------------------------- thermal
static void testAirAndHeat() {
    CHECK_NEAR(airDensityKgM3(0.0), 1.225, 1e-12);
    CHECK_NEAR(airDensityKgM3(8500.0), 1.225 / std::exp(1.0), 1e-9);
    CHECK(airDensityKgM3(20000.0) == 0.0);
    CHECK(airDensityKgM3(kNaN) == 0.0);
    CHECK_NEAR(heatWatts(1000.0, 0.92), 920.0, 1e-9);
    CHECK(heatWatts(1000.0, 1.5) == 0.0);
    // P = rho*cp*Q*dT: 1.225*1005*1*10 = 12311.25 W at 1 m3/s, 10 K.
    CHECK_NEAR(requiredAirflowM3s(12311.25, 10.0), 1.0, 1e-9);
    CHECK_NEAR(airDeltaTK(12311.25, 1.0), 10.0, 1e-9);
    // Altitude: half-ish density needs proportionally more volume flow.
    CHECK(requiredAirflowM3s(12311.25, 10.0, 8500.0) >
          requiredAirflowM3s(12311.25, 10.0, 0.0) * 2.7);
    CHECK(requiredAirflowM3s(100.0, 0.0) == 0.0);
    CHECK_NEAR(m3sToCfm(1.0), 2118.88, 0.01);
    CHECK_NEAR(cfmToM3s(m3sToCfm(0.37)), 0.37, 1e-12);
    CHECK_NEAR(coolingTons(3516.8528420666677), 1.0, 1e-9);
    CHECK_NEAR(btuPerHour(1000.0), 3412.14, 0.01);
}

static void testFan() {
    FanSpec fan;  // 0.5 m3/s free air, 120 Pa shutoff
    CHECK(validateFan(fan).empty());
    CHECK_NEAR(fanPressurePa(fan, 0.0), 120.0, 1e-9);
    CHECK_NEAR(fanPressurePa(fan, 0.25), 90.0, 1e-9);   // 120*(1-0.25)
    CHECK(fanPressurePa(fan, 0.5) == 0.0);
    // Operating point vs k=400: sqrt(120/(400+480)) = sqrt(120/880).
    const double q = fanOperatingFlowM3s(fan, 400.0);
    CHECK_NEAR(q, std::sqrt(120.0 / 880.0), 1e-12);
    CHECK_NEAR(fanPressurePa(fan, q), 400.0 * q * q, 1e-6);  // curves cross
    CHECK_NEAR(fanOperatingFlowM3s(fan, 0.0), 0.5, 1e-12);
    CHECK_NEAR(resistanceK(0.5, 100.0), 400.0, 1e-9);
    // Parallel: flow endpoint adds; series: pressure endpoint adds.
    FanSpec par = fan; par.count = 4;
    CHECK_NEAR(fanFreeAirM3s(par), 2.0, 1e-12);
    CHECK_NEAR(fanShutoffPa(par), 120.0, 1e-12);
    CHECK_NEAR(fanOperatingFlowM3s(par, 400.0), std::sqrt(120.0 / 430.0), 1e-12);
    FanSpec ser = fan; ser.count = 2; ser.series = true;
    CHECK_NEAR(fanFreeAirM3s(ser), 0.5, 1e-12);
    CHECK_NEAR(fanShutoffPa(ser), 240.0, 1e-12);
    CHECK(fanOperatingFlowM3s(ser, 400.0) > q);  // series helps vs resistance
    FanSpec bad = fan; bad.count = 0;
    CHECK(hasCode(validateFan(bad), "thermal.fan_count"));
    CHECK(fanOperatingFlowM3s(bad, 400.0) == 0.0);
    // Clogging: 50% clog quadruples resistance; fully blocked refused.
    CHECK_NEAR(*cloggedResistanceK(400.0, 0.5), 1600.0, 1e-9);
    CHECK_NEAR(*cloggedResistanceK(400.0, 0.0), 400.0, 1e-9);
    CHECK(!cloggedResistanceK(400.0, 1.0));
    CHECK(fanOperatingFlowM3s(fan, *cloggedResistanceK(400.0, 0.5)) < q);
    CHECK_NEAR(*daysToClog(0.1, 0.01, 0.5), 40.0, 1e-9);
    CHECK_NEAR(*daysToClog(0.6, 0.01, 0.5), 0.0, 1e-12);
    CHECK(!daysToClog(0.1, 0.0, 0.5));
    // Min parallel fans vs k=40 for 1.0 m3/s: 2 give 0.866, 3 give 1.134.
    CHECK(*minParallelFans(fan, 40.0, 1.0) == 3);
    // Against k=400 flow asymptotes to sqrt(120/400)=0.548: 1.12 unreachable.
    CHECK(!minParallelFans(fan, 400.0, 1.12));
}

static void testThermalPlan() {
    ThermalSpec spec;  // 40 x 450 W, 92% heat, dT 12 K, k=400, 1 fan
    const auto plan = planThermal(spec);
    CHECK(plan.ok);
    CHECK_NEAR(plan.totalHeatW, 16560.0, 1e-9);
    CHECK_NEAR(plan.requiredM3s, 16560.0 / (1.225 * 1005.0 * 12.0), 1e-9);
    CHECK_NEAR(plan.requiredCfm, plan.requiredM3s * 2118.88, 0.1);
    CHECK(!plan.sufficient);  // one 0.5 m3/s fan cannot do 1.12 m3/s
    CHECK(hasCode(plan.issues, "thermal.insufficient_airflow"));
    CHECK(plan.flowMargin01 < 0.0);
    CHECK_NEAR(plan.outletC, spec.inletC + plan.actualDeltaTK, 1e-9);
    CHECK(plan.actualDeltaTK > spec.maxDeltaTK);
    // Enough parallel fans through a low-resistance path -> sufficient.
    ThermalSpec ok = spec;
    ok.resistanceK = 40.0;
    ok.fan.count = 3;
    const auto okPlan = planThermal(ok);
    CHECK(okPlan.ok && okPlan.sufficient);
    CHECK(okPlan.actualDeltaTK <= spec.maxDeltaTK);
    // Clogged filter flips a marginal plan and warns.
    ThermalSpec clogged = ok;
    clogged.clog01 = 0.6;
    const auto clogPlan = planThermal(clogged);
    CHECK(clogPlan.fanFlowM3s < okPlan.fanFlowM3s);
    CHECK(hasCode(clogPlan.issues, "thermal.filter_clogged"));
    // Max inlet: dT=10 K at 1 m3/s, hotspot factor 1.5, limit 70 -> 55 C.
    CHECK_NEAR(*maxInletC(70.0, 12311.25, 1.0, 1.5), 55.0, 1e-9);
    CHECK(!maxInletC(70.0, 100.0, 0.0, 1.0));
    ThermalSpec bad = spec; bad.heatFraction01 = 2.0;
    CHECK(!planThermal(bad).ok);
    CHECK(hasCode(planThermal(bad).issues, "thermal.heat_fraction"));
}

// ------------------------------------------------------------------ signal
static void testLinkBudget() {
    LinkSpec link;  // 300 m, 0.35 dB/km, 4x0.5 + 2x0.1 fixed, -2/-14 dBm
    link.id = "FOH-A";
    const auto b = analyzeLink(link);
    CHECK(b.ok && b.meetsMargin);
    CHECK_NEAR(b.fiberLossDb, 0.105, 1e-12);
    CHECK_NEAR(b.fixedLossDb, 2.2, 1e-12);
    CHECK_NEAR(b.receivedDbm, -4.305, 1e-9);
    CHECK_NEAR(b.marginDb, 9.695, 1e-9);
    CHECK_NEAR(b.spareDb, 6.695, 1e-9);
    // Max length holds exactly the required margin.
    const double maxLen = *maxLinkLengthM(link);
    CHECK_NEAR(maxLen, 6.8 / 0.35 * 1000.0, 1e-6);
    LinkSpec atMax = link; atMax.lengthM = maxLen;
    CHECK_NEAR(analyzeLink(atMax).spareDb, 0.0, 1e-6);
    // Fixed losses alone bust the budget -> no length works.
    LinkSpec bust = link; bust.connectors = 40;
    CHECK(!maxLinkLengthM(bust));
    CHECK(!analyzeLink(bust).meetsMargin);
    // Below sensitivity is an error, margin-short only a warning.
    LinkSpec dead = link; dead.lengthM = 100000.0;
    CHECK(hasCode(analyzeLink(dead).issues, "signal.below_sensitivity"));
    LinkSpec tight = link; tight.lengthM = 25000.0;  // margin ~1.05 dB
    const auto tightB = analyzeLink(tight);
    CHECK(tightB.marginDb > 0.0 && !tightB.meetsMargin);
    CHECK(hasCode(tightB.issues, "signal.margin_short"));
    LinkSpec bad = link; bad.lengthM = -1.0;
    CHECK(!analyzeLink(bad).ok);
    CHECK_NEAR(dbmToMw(0.0), 1.0, 1e-12);
    CHECK_NEAR(dbmToMw(10.0), 10.0, 1e-9);
    CHECK_NEAR(mwToDbm(100.0), 20.0, 1e-9);
    CHECK_NEAR(mwToDbm(dbmToMw(-7.5)), -7.5, 1e-9);
    CHECK(mwToDbm(0.0) == -300.0);
}

static void testJitterBer() {
    JitterSpec spec;
    spec.bitrateGbps = 10.0;             // UI = 100 ps
    spec.randomPs = {3.0, 4.0};          // RSS = 5 ps
    spec.deterministicPs = {6.0, 4.0};   // sum = 10 ps
    spec.berQ = 7.0;                     // TJ = 10 + 2*7*5 = 80 ps
    const auto j = analyzeJitter(spec);
    CHECK(j.ok);
    CHECK_NEAR(j.unitIntervalPs, 100.0, 1e-9);
    CHECK_NEAR(j.randomRmsPs, 5.0, 1e-12);
    CHECK_NEAR(j.totalPpPs, 80.0, 1e-9);
    CHECK_NEAR(j.eyeOpening01, 0.2, 1e-12);
    CHECK(hasCode(j.issues, "signal.eye_narrow"));
    JitterSpec closed = spec; closed.deterministicPs = {40.0};
    CHECK(hasCode(analyzeJitter(closed).issues, "signal.eye_closed"));
    JitterSpec dirty = spec; dirty.randomPs = {3.0, kNaN, -1.0};
    const auto dirtyJ = analyzeJitter(dirty);
    CHECK(hasCode(dirtyJ.issues, "signal.jitter_dropped"));
    CHECK_NEAR(dirtyJ.randomRmsPs, 3.0, 1e-12);
    // 80 ps TJ with >=50% eye needs UI >= 160 ps -> <= 6.25 Gbps.
    CHECK_NEAR(*maxBitrateGbps(80.0, 0.5), 6.25, 1e-12);
    CHECK(!maxBitrateGbps(80.0, 1.0));
    // BER/Q: known pairs Q=3.0902 -> 1e-3, Q=7.034 -> 1e-12.
    CHECK_NEAR(berForQ(0.0), 0.5, 1e-12);
    CHECK_NEAR(berForQ(3.0902), 1e-3, 1e-6);
    CHECK(berForQ(7.034) > 0.9e-12 && berForQ(7.034) < 1.1e-12);
    CHECK_NEAR(*qForBer(1e-12), 7.034, 0.002);
    CHECK_NEAR(*qForBer(1e-3), 3.0902, 0.001);
    CHECK_NEAR(berForQ(*qForBer(1e-9)), 1e-9, 1e-11);
    CHECK(!qForBer(0.5));
    CHECK(!qForBer(0.0));
}

static void testRepeatersDiversity() {
    const auto p = planRepeaters(1000.0, 300.0);
    CHECK(p.ok && p.segments == 4 && p.repeaters == 3);
    CHECK_NEAR(p.segmentLengthM, 250.0, 1e-9);
    CHECK(p.positionsM.size() == 3);
    CHECK_NEAR(p.positionsM[0], 250.0, 1e-9);
    CHECK_NEAR(p.positionsM[2], 750.0, 1e-9);
    const auto exact = planRepeaters(900.0, 300.0);  // no off-by-one
    CHECK(exact.segments == 3 && exact.repeaters == 2);
    const auto none = planRepeaters(200.0, 300.0);
    CHECK(none.segments == 1 && none.repeaters == 0 && none.positionsM.empty());
    CHECK(!planRepeaters(100.0, 0.0).ok);

    PathPair pair;
    pair.primary.id = "A"; pair.secondary.id = "B";
    pair.primary.lengthM = 300.0; pair.secondary.lengthM = 500.0;
    pair.sharedLengthM = 100.0;
    const auto d = analyzeDiversity(pair);
    CHECK(d.ok && d.bothMeetMargin);
    CHECK_NEAR(d.disjoint01, 1.0 - 100.0 / 300.0, 1e-12);
    CHECK_NEAR(d.worstMarginDb, d.secondary.marginDb, 1e-12);
    CHECK(hasCode(d.issues, "signal.shared_route_present"));
    PathPair disjoint = pair; disjoint.sharedLengthM = 0.0;
    CHECK_NEAR(analyzeDiversity(disjoint).disjoint01, 1.0, 1e-12);
    PathPair impossible = pair; impossible.sharedLengthM = 400.0;
    CHECK(!analyzeDiversity(impossible).ok);
}

// ------------------------------------------------------------------- power
static void testHarmonics() {
    const std::vector<Harmonic> h = {{1, 100.0}, {3, 30.0}, {5, 20.0}, {9, 10.0}};
    const auto r = analyzeHarmonics(h);
    CHECK(r.ok);
    CHECK_NEAR(r.thd01, std::sqrt(1400.0) / 100.0, 1e-12);
    CHECK_NEAR(r.rmsA, std::sqrt(11400.0), 1e-9);
    CHECK_NEAR(r.triplenRmsA, std::sqrt(1000.0), 1e-9);   // orders 3 and 9
    CHECK_NEAR(r.neutralA, 3.0 * std::sqrt(1000.0), 1e-9);
    CHECK_NEAR(r.distortionPf01, 1.0 / std::sqrt(1.14), 1e-12);
    CHECK(hasCode(r.issues, "power.thd_high"));
    // Pure triplen overloads the neutral beyond phase RMS.
    const auto trip = analyzeHarmonics({{1, 50.0}, {3, 40.0}});
    CHECK_NEAR(trip.neutralA, 120.0, 1e-9);
    CHECK(hasCode(trip.issues, "power.neutral_overload"));
    // Clean sine: no THD, no neutral.
    const auto clean = analyzeHarmonics({{1, 80.0}});
    CHECK(clean.ok && clean.thd01 == 0.0 && clean.neutralA == 0.0);
    // Duplicates/invalid excluded and counted; no fundamental -> error.
    const auto dirty = analyzeHarmonics({{1, 100.0}, {1, 50.0}, {3, kNaN}});
    CHECK(dirty.ok);
    CHECK_NEAR(dirty.fundamentalA, 100.0, 1e-12);
    CHECK(hasCode(dirty.issues, "power.harmonics_dropped"));
    CHECK(!analyzeHarmonics({{3, 10.0}}).ok);
    CHECK_NEAR(truePowerFactor(0.95, r.thd01), 0.95 / std::sqrt(1.14), 1e-12);
    CHECK(truePowerFactor(0.95, 0.0) == 0.95);
    // Three-phase: sqrt(3)*400*100 = 69.282 kVA; pf 0.9 -> 62.354 kW.
    CHECK_NEAR(threePhaseKva(400.0, 100.0), 69.28203230275509, 1e-9);
    CHECK_NEAR(threePhaseKw(400.0, 100.0, 0.9), 62.35382907247958, 1e-9);
    CHECK_NEAR(threePhaseAmps(threePhaseKw(400.0, 100.0, 0.9), 400.0, 0.9),
               100.0, 1e-9);
    CHECK(threePhaseAmps(10.0, 400.0, 0.0) == 0.0);
}

static void testInrush() {
    InrushSpec spec;  // 60 A peak, 400 A limit, 40 cabinets, tau 5 ms
    const auto p = planInrush(spec);
    CHECK(p.ok && !p.singleCabinetExceeds);
    CHECK(p.maxSimultaneous == 6);            // floor(400/60)
    CHECK(p.staggerGroups == 7);              // ceil(40/6)
    CHECK_NEAR(p.groupPeakAmps, 360.0, 1e-9);
    CHECK_NEAR(p.i2tPerCabinet, 9.0, 1e-9);   // 60^2 * 0.005/2
    CHECK(hasCode(p.issues, "power.inrush_stagger"));
    InrushSpec few = spec; few.cabinets = 6;
    CHECK(planInrush(few).staggerGroups == 1);
    InrushSpec bust = spec; bust.peakAmpsPerCabinet = 500.0;
    const auto bustP = planInrush(bust);
    CHECK(bustP.singleCabinetExceeds && bustP.maxSimultaneous == 0);
    CHECK(hasCode(bustP.issues, "power.inrush_single_exceeds"));
    // Decay to 1% residual: tau*ln(100) = 5*4.6052.
    CHECK_NEAR(staggerDelayMs(5.0, 0.01), 5.0 * std::log(100.0), 1e-9);
    CHECK(staggerDelayMs(5.0, 1.0) == 0.0);
}

static void testUpsGenerator() {
    UpsSpec ups;  // 10 kWh, DoD 0.8, eff 0.92, load 5 kW
    CHECK(validateUps(ups).empty());
    CHECK_NEAR(upsUsableWh(ups), 7360.0, 1e-9);
    CHECK_NEAR(upsRuntimeHours(ups), 1.472, 1e-12);
    CHECK_NEAR(*upsBatteryWhForRuntime(ups, 2.0), 10000.0 / 0.736, 1e-6);
    UpsSpec bigger = ups;
    bigger.batteryWh = *upsBatteryWhForRuntime(ups, 2.0);
    CHECK_NEAR(upsRuntimeHours(bigger), 2.0, 1e-9);
    CHECK(*batteryBlocksInSeries(48.0, 12.0) == 4);
    CHECK(*batteryBlocksInSeries(50.0, 12.0) == 5);
    UpsSpec bad = ups; bad.depthOfDischarge01 = 0.0;
    CHECK(hasCode(validateUps(bad), "power.ups_dod"));
    CHECK(upsRuntimeHours(bad) == 0.0);

    GeneratorSpec gen;  // 80 kW, pf 0.9, loading 0.8, 0.27 L/kWh, 200 L
    const auto g = planGenerator(gen);
    CHECK(g.ok);
    CHECK_NEAR(g.loadKva, 80.0 / 0.9, 1e-9);
    CHECK_NEAR(g.requiredNameplateKva, 80.0 / 0.9 / 0.8, 1e-9);
    CHECK_NEAR(g.fuelLitresPerHour, 21.6, 1e-9);
    CHECK_NEAR(g.runtimeHours, 200.0 / 21.6, 1e-9);
    GeneratorSpec derated = gen;
    derated.altitudeDerate01 = 0.94;
    derated.temperatureDerate01 = 0.95;
    CHECK_NEAR(planGenerator(derated).requiredNameplateKva,
               80.0 / 0.9 / (0.8 * 0.94 * 0.95), 1e-9);
    CHECK_NEAR(fuelForShowLitres(gen, 4.0, 0.25), 108.0, 1e-9);
    GeneratorSpec badGen = gen; badGen.loadPf01 = 1.2;
    CHECK(!planGenerator(badGen).ok);
}

// ----------------------------------------------------------------- exports
static void testExports() {
    ThermalSpec tspec;
    const auto tplan = planThermal(tspec);
    CHECK(contains(thermalCsv(tspec, tplan), "total_heat_w,16560"));
    CHECK(contains(thermalJson(tspec, tplan), "\"sufficient\":false"));
    CHECK(contains(thermalReport(tspec, tplan), "INSUFFICIENT"));
    CHECK(contains(explainThermalAI(tplan), "Suggestion only"));

    LinkSpec link; link.id = "FOH \"A\", main";
    const auto budget = analyzeLink(link);
    JitterSpec jspec; jspec.randomPs = {1.0};
    const auto jitter = analyzeJitter(jspec);
    CHECK(contains(linkCsv({link}), "\"FOH \"\"A\"\", main\""));
    CHECK(contains(signalJson(link, budget, jitter), "FOH \\\"A\\\", main"));
    CHECK(contains(signalReport(link, budget, jitter, planRepeaters(1000, 300)),
                   "Repeaters: 3"));
    CHECK(contains(explainSignalAI(budget, jitter), "margin"));

    const std::vector<Harmonic> h = {{1, 100.0}, {3, 30.0}};
    const auto harm = analyzeHarmonics(h);
    const auto inrush = planInrush(InrushSpec{});
    UpsSpec ups;
    const auto gen = planGenerator(GeneratorSpec{});
    CHECK(contains(harmonicsCsv(h), "3,30"));
    CHECK(contains(powerJson(harm, inrush, ups, gen), "\"staggerGroups\":7"));
    CHECK(contains(powerReport(harm, inrush, ups, gen), "UPS runtime"));
    CHECK(contains(explainPowerAI(harm, inrush, gen), "staggered"));
}

int main() {
    testAirAndHeat();
    testFan();
    testThermalPlan();
    testLinkBudget();
    testJitterBer();
    testRepeatersDiversity();
    testHarmonics();
    testInrush();
    testUpsGenerator();
    testExports();
    std::cout << "led11: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}
