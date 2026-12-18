// LUMEN led4 tests: health/telemetry, show ops, rigging/thermal.
// Self-contained harness (no gtest), same style as tests/led3.
// Build: g++ -std=c++20 -Wall -Wextra -Iinclude src/led4/*.cpp
//        tests/led4/main.cpp -o /tmp/led4_tests
#include "lumen/led4/led4.hpp"

#include <cmath>
#include <iostream>
#include <limits>
#include <numeric>

using namespace lumen::led4;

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
static TelemetrySample sample(std::string id, double t, double temp,
                              double volts = 5.0) {
    TelemetrySample s;
    s.panelId = std::move(id); s.tSec = t; s.tempC = temp; s.voltageV = volts;
    return s;
}
static std::vector<TelemetrySample> series(const std::string& id, double temp,
                                           int n, double t0 = 0.0) {
    std::vector<TelemetrySample> out;
    for (int i = 0; i < n; ++i) out.push_back(sample(id, t0 + i * 10.0, temp));
    return out;
}

// ------------------------------------------------------------------ health
static void testTelemetryDebounceHysteresis() {
    AlarmThresholds th;  // warn 65, crit 80, hysteresis 3, debounce 3
    // Two hot samples must not raise (debounce), three must.
    auto two = evaluateTelemetry(series("P1", 70, 2), th, 20);
    CHECK(two.find("P1")->state == HealthState::Ok);
    auto three = evaluateTelemetry(series("P1", 70, 3), th, 30);
    CHECK(three.find("P1")->state == HealthState::Warning);
    CHECK(three.find("P1")->activeAlarms.size() == 1);
    // Hysteresis: 63 C is inside the band (clear needs < 62): stays warning.
    auto v = series("P1", 70, 3);
    auto cool = series("P1", 63, 5, 100);
    v.insert(v.end(), cool.begin(), cool.end());
    CHECK(evaluateTelemetry(v, th, 200).find("P1")->state == HealthState::Warning);
    // Properly cool for debounce samples: clears.
    auto cold = series("P1", 60, 3, 200);
    v.insert(v.end(), cold.begin(), cold.end());
    CHECK(evaluateTelemetry(v, th, 300).find("P1")->state == HealthState::Ok);
    // A single spike between normal samples never raises.
    auto spike = series("P1", 50, 3);
    spike.push_back(sample("P1", 100, 90));
    auto after = series("P1", 50, 3, 110);
    spike.insert(spike.end(), after.begin(), after.end());
    const auto spikeReport = evaluateTelemetry(spike, th, 200);
    CHECK(spikeReport.find("P1")->state == HealthState::Ok);
    CHECK_NEAR(spikeReport.find("P1")->peakTempC, 90.0, 1e-9);
}

static void testTelemetryStates() {
    AlarmThresholds th;
    std::vector<TelemetrySample> all;
    auto crit = series("CRIT", 85, 3);
    auto ok = series("OK", 45, 3);
    auto stale = series("STALE", 45, 3);           // last t=20, now=1000
    std::vector<TelemetrySample> volt;
    for (int i = 0; i < 3; ++i) volt.push_back(sample("VOLT", i * 10.0, 45, 4.0));
    std::vector<TelemetrySample> fan;
    for (int i = 0; i < 3; ++i) {
        auto s = sample("FAN", i * 10.0, 45);
        s.fanRpm = 100.0;
        fan.push_back(s);
    }
    std::vector<TelemetrySample> burst;
    for (int i = 0; i < 3; ++i) {
        auto s = sample("BURST", i * 10.0, 45);
        s.linkErrors = i == 2 ? 500 : 0;
        burst.push_back(s);
    }
    for (auto* v : {&crit, &ok, &stale, &volt, &fan, &burst})
        all.insert(all.end(), v->begin(), v->end());
    // Bad + duplicate samples are reported and skipped, not merged.
    all.push_back(sample("OK", 20, 45));  // duplicate timestamp
    auto nan = sample("OK", 30, std::numeric_limits<double>::quiet_NaN());
    all.push_back(nan);
    const auto r = evaluateTelemetry(all, th, 1000);
    CHECK(r.find("CRIT")->state == HealthState::Critical);
    CHECK(r.find("CRIT")->everCritical);
    CHECK(r.find("OK")->state == HealthState::Stale);  // also old by now=1000
    CHECK(r.find("OK")->samplesUsed == 3);
    CHECK(r.find("STALE")->state == HealthState::Stale);
    CHECK(hasCode(r.issues, "telemetry.duplicate-timestamp"));
    CHECK(hasCode(r.issues, "telemetry.bad-sample"));
    CHECK(hasCode(r.issues, "telemetry.temp-critical"));
    // Fresh evaluation: voltage/fan/burst alarms visible.
    const auto fresh = evaluateTelemetry(all, th, 30);
    CHECK(fresh.find("VOLT")->state == HealthState::Warning);
    CHECK(fresh.find("FAN")->state == HealthState::Warning);
    CHECK(fresh.find("BURST")->state == HealthState::Warning);
    CHECK(fresh.find("OK")->state == HealthState::Ok);
    CHECK(fresh.critical == 1 && fresh.ok == 2 && fresh.warning == 3);
    CHECK(fresh.find("NOPE") == nullptr);
    // Out-of-order arrival gives the same result.
    std::vector<TelemetrySample> shuffled(all.rbegin(), all.rend());
    CHECK(evaluateTelemetry(shuffled, th, 30).find("CRIT")->state ==
          HealthState::Critical);
    CHECK(telemetryCsv(fresh).find("panel,state") == 0);
}

static void testTrendForecast() {
    std::vector<double> t, y;
    for (int i = 0; i <= 10; ++i) { t.push_back(i * 60.0); y.push_back(50.0 + i); }
    const auto tr = linearTrend(t, y);
    CHECK(tr.valid);
    CHECK_NEAR(tr.slopePerSec, 1.0 / 60.0, 1e-9);
    CHECK_NEAR(tr.r2, 1.0, 1e-9);
    const auto f = forecastTimeToLimit(t, y, 65.0);  // last 60 C at t=600
    CHECK(f.valid && !f.alreadyOver);
    CHECK_NEAR(f.secondsToLimit, 300.0, 1e-6);
    CHECK_NEAR(f.slopePerMin, 1.0, 1e-9);
    CHECK(forecastTimeToLimit(t, y, 55.0).alreadyOver);
    // Falling / flat / noisy series refuse to forecast.
    std::vector<double> down(y.rbegin(), y.rend());
    CHECK(!forecastTimeToLimit(t, down, 90.0).valid);
    std::vector<double> flat(11, 50.0);
    CHECK(!forecastTimeToLimit(t, flat, 90.0).valid);
    std::vector<double> noisy = {50, 70, 51, 71, 52, 72, 53, 73, 54, 74, 55};
    CHECK(!forecastTimeToLimit(t, noisy, 90.0).valid);  // r2 too low
    CHECK(!linearTrend({1.0}, {2.0}).valid);
    CHECK(!linearTrend({1.0, 1.0}, {2.0, 3.0}).valid);  // zero time span
}

static void testDefects() {
    // 100x100 panel: 1 defect = 100 ppm.
    std::vector<PixelDefect> d = {{"P1", 5, 5, DefectKind::Dead, ""}};
    const auto r1 = analyseDefects(d, 100, 100);
    CHECK(r1.totalDefects == 1);
    CHECK_NEAR(r1.panels[0].ppm, 100.0, 1e-9);
    CHECK(r1.panels[0].replaceRecommended);  // >= 50 ppm default
    // With a lax ppm limit, an isolated dead pixel is fine...
    CHECK(!analyseDefects(d, 100, 100, 1000.0).panels[0].replaceRecommended);
    // ...but a 4-cluster or a stuck-on pair is not.
    std::vector<PixelDefect> cluster;
    for (int i = 0; i < 4; ++i)
        cluster.push_back({"P1", 10 + i, 10, DefectKind::Dead, ""});
    const auto rc = analyseDefects(cluster, 100, 100, 100000.0);
    CHECK(rc.panels[0].clusters == 1);
    CHECK(rc.panels[0].largestCluster == 4);
    CHECK(rc.panels[0].replaceRecommended);
    std::vector<PixelDefect> stuck = {{"P1", 1, 1, DefectKind::StuckOn, "R"},
                                      {"P1", 2, 1, DefectKind::StuckOn, "R"}};
    CHECK(analyseDefects(stuck, 100, 100, 100000.0).panels[0].replaceRecommended);
    // Diagonal neighbours are not 4-connected.
    std::vector<PixelDefect> diag = {{"P1", 1, 1, DefectKind::Dead, ""},
                                     {"P1", 2, 2, DefectKind::Dead, ""}};
    const auto rd = analyseDefects(diag, 100, 100, 100000.0);
    CHECK(rd.panels[0].clusters == 2 && rd.panels[0].largestCluster == 1);
    // Duplicates de-duplicated, out-of-bounds skipped, both reported.
    std::vector<PixelDefect> messy = {{"P1", 1, 1, DefectKind::Dead, ""},
                                      {"P1", 1, 1, DefectKind::Dead, ""},
                                      {"P1", 500, 1, DefectKind::Dead, ""},
                                      {"P2", 1, 1, DefectKind::StuckOn, ""}};
    const auto rm = analyseDefects(messy, 100, 100, 100000.0);
    CHECK(rm.totalDefects == 2);
    CHECK(hasCode(rm.issues, "defects.duplicate"));
    CHECK(hasCode(rm.issues, "defects.out-of-bounds"));
    CHECK(rm.panels[0].panelId == "P2");  // stuck-on outranks dead
    CHECK(hasErrors(analyseDefects(d, 0, 100).issues));
    CHECK(defectsCsv(rm).find("panel,total") == 0);
}

static void testSpares() {
    std::vector<SparePanel> spares = {
        {"S1", "B1", "1.2", true, 500},   // perfect match
        {"S2", "B2", "1.2", true, 0},     // wrong batch
        {"S3", "B1", "1.0", false, 0},    // wrong fw, uncalibrated
    };
    const auto plan = planSwaps({{"P9", "B1", "1.2"}}, spares);
    CHECK(plan.assignments.size() == 1);
    CHECK(plan.assignments[0].spareId == "S1");
    CHECK(plan.remainingSpares.size() == 2);
    CHECK_NEAR(plan.coverage(), 1.0, 1e-9);
    // Hard requirements can leave a request unfilled.
    SwapOptions hard;
    hard.requireSameBatch = hard.requireSameFirmware = hard.requireCalibrated = true;
    const auto plan2 = planSwaps({{"P9", "B1", "1.2"}, {"P8", "B1", "1.2"}},
                                 spares, hard);
    CHECK(plan2.assignments.size() == 1);
    CHECK(plan2.unfilled.size() == 1 && plan2.unfilled[0] == "P8");
    CHECK(hasCode(plan2.issues, "spares.unfilled"));
    CHECK_NEAR(plan2.coverage(), 0.5, 1e-9);
    // Soft mismatches are noted, not fatal.
    const auto plan3 = planSwaps({{"P9", "B9", "9.9"}}, {spares[1]});
    CHECK(plan3.assignments.size() == 1);
    CHECK(plan3.assignments[0].notes.size() >= 2);
    CHECK(planSwaps({}, spares).coverage() == 1.0);
    // Exact binomial spares.
    CHECK(sparesNeeded(100, 0.01, 0.95) == 3);
    CHECK(sparesNeeded(10, 0.5, 0.95) == 8);
    CHECK(sparesNeeded(100, 0.0) == 0);
    CHECK(sparesNeeded(0, 0.5) == 0);
    CHECK(sparesNeeded(50, 1.0) == 50);
    CHECK(sparesNeeded(-1, 0.1) == -1);
    CHECK(sparesNeeded(10, 1.5) == -1);
    CHECK(sparesNeeded(10, 0.1, 0.0) == -1);
    // More confidence / more panels never needs fewer spares.
    CHECK(sparesNeeded(200, 0.02, 0.99) >= sparesNeeded(200, 0.02, 0.90));
}

static void testMaintenanceAndScore() {
    std::vector<MaintenanceRecord> recs = {
        {"P1", 0, 0, 5000, 0},        // everything overdue at day 200
        {"P2", 190, 190, 100, 0},     // fresh
        {"P3", 100, 0, 100, 0},       // calibration overdue by 110 d
    };
    const auto due = maintenanceDue(recs, 200);
    CHECK(due.size() == 2);
    CHECK(due[0].panelId == "P1");    // most overdue first
    CHECK(due[0].reasons.size() == 3);
    CHECK(due[1].panelId == "P3");
    CHECK_NEAR(due[1].overdueDays, 110.0, 1e-9);
    // Perfect wall scores 100/A; a critical panel costs points + explains.
    TelemetryReport tel;
    tel.panels = {PanelHealth{}};
    tel.ok = 1;
    DefectReport def;
    const auto perfect = wallHealthScore(tel, def, 0);
    CHECK_NEAR(perfect.score, 100.0, 1e-9);
    CHECK(perfect.grade == "A");
    tel.ok = 0; tel.critical = 1;
    const auto hurt = wallHealthScore(tel, def, 3);
    CHECK(hurt.score < 80.0);
    CHECK(!hurt.deductions.empty());
    CHECK(healthJson(tel, def, hurt).find("\"grade\"") != std::string::npos);
    CHECK(explainHealth(tel, def, hurt).find("Action:") != std::string::npos);
}

// ---------------------------------------------------------------- show ops
static AmbientCurve testCurve() {
    AmbientCurve c;
    c.points = {{1, 20}, {100, 200}, {10000, 2000}};
    c.minNits = 10; c.maxNits = 5000;
    return c;
}
static void testAmbient() {
    const auto curve = testCurve();
    CHECK(validateAmbientCurve(curve).empty());
    CHECK_NEAR(targetNitsForLux(curve, 100), 200.0, 1e-9);
    CHECK_NEAR(targetNitsForLux(curve, 10), 110.0, 1e-9);   // log midpoint
    CHECK_NEAR(targetNitsForLux(curve, 0.01), 20.0, 1e-9);  // clamped low
    CHECK_NEAR(targetNitsForLux(curve, 1e6), 2000.0, 1e-9); // clamped high
    CHECK_NEAR(targetNitsForLux(curve, -5), 10.0, 1e-9);    // invalid -> min
    AmbientCurve bad;
    bad.points = {{100, 200}, {10, 100}};
    CHECK(hasCode(validateAmbientCurve(bad), "ambient.lux-not-ascending"));
    // Slew limiting: 100 nits/s toward a 2000-nit target.
    BrightnessController ctl(curve, 100.0, 5.0, 100.0);
    CHECK_NEAR(ctl.update(10000, 1.0), 200.0, 1e-9);
    CHECK_NEAR(ctl.update(10000, 1.0), 300.0, 1e-9);
    CHECK_NEAR(ctl.update(10000, 100.0), 2000.0, 1e-9);  // arrives, no overshoot
    // Deadband: a 4% target move is ignored, a big one is not.
    AmbientCurve gentle;
    gentle.points = {{1, 100}, {10, 104}, {100, 1000}};
    gentle.minNits = 10; gentle.maxNits = 5000;
    BrightnessController ctl2(gentle, 10000.0, 5.0, 100.0);
    CHECK_NEAR(ctl2.update(10, 1.0), 100.0, 1e-9);
    CHECK_NEAR(ctl2.update(100, 1.0), 1000.0, 1e-9);
    ctl2.reset(50);
    CHECK_NEAR(ctl2.currentNits(), 50.0, 1e-9);
    // Schedule caps incl. midnight wrap and tightest-wins.
    std::vector<BrightnessWindow> windows = {
        {22 * 60, 6 * 60, 100.0, "curfew"},
        {23 * 60, 23 * 60 + 30, 50.0, "strict"},
    };
    CHECK(validateBrightnessWindows(windows).empty());
    CHECK_NEAR(*brightnessCapAt(windows, 23 * 60 + 15), 50.0, 1e-9);
    CHECK_NEAR(*brightnessCapAt(windows, 5 * 60), 100.0, 1e-9);
    CHECK(!brightnessCapAt(windows, 12 * 60).has_value());
    CHECK(!brightnessCapAt(windows, 1440).has_value());
    CHECK(hasCode(validateBrightnessWindows({{0, 0, 100, "x"}}),
                  "brightness-window.empty"));
    CHECK(ambientCurveCsv(curve).find("lux,nits") == 0);
}

static void testHdrAndColour() {
    CHECK_NEAR(pqEotf(0.0), 0.0, 1e-9);
    CHECK_NEAR(pqEotf(1.0), 10000.0, 1.0);
    CHECK_NEAR(pqInverseEotf(10000.0), 1.0, 1e-9);
    for (double nits : {1.0, 100.0, 1000.0, 4000.0})
        CHECK_NEAR(pqEotf(pqInverseEotf(nits)), nits, nits * 0.001);
    CHECK(pqEotf(0.75) > pqEotf(0.5) && pqEotf(0.5) > pqEotf(0.25));
    CHECK_NEAR(pqInverseEotf(-10), 0.0, 1e-9);
    CHECK_NEAR(hlgOetf(1.0 / 12.0), 0.5, 1e-6);
    for (double v : {0.01, 0.1, 0.5, 1.0})
        CHECK_NEAR(hlgInverseOetf(hlgOetf(v)), v, 1e-6);
    // Tone mapping.
    CHECK_NEAR(toneMap(0.5, ToneMap::None), 0.5, 1e-9);
    CHECK_NEAR(toneMap(4.0, ToneMap::Reinhard, 4.0), 1.0, 1e-9);  // white point
    CHECK_NEAR(toneMap(1.0, ToneMap::Reinhard, 4.0), 0.53125, 1e-9);
    CHECK_NEAR(toneMap(0.0, ToneMap::AcesFitted), 0.0, 1e-9);
    CHECK(toneMap(1.0, ToneMap::AcesFitted) > 0.7 &&
          toneMap(1.0, ToneMap::AcesFitted) < 0.9);
    CHECK(toneMap(10.0, ToneMap::AcesFitted) <= 1.0);
    CHECK_NEAR(toneMap(-1.0, ToneMap::Reinhard), 0.0, 1e-9);
    // Gamut mapping.
    CHECK(inGamut({0.2, 0.3, 0.4}));
    CHECK(!inGamut({1.2, 0.3, 0.4}));
    const Rgb clamped = gamutMap({2.0, -0.5, 0.5}, GamutMap::Clamp);
    CHECK(clamped.r == 1.0 && clamped.g == 0.0 && clamped.b == 0.5);
    const Rgb desat = gamutMap({2.0, 0.0, 0.0}, GamutMap::DesaturateToLuma);
    CHECK(inGamut(desat));
    CHECK_NEAR(desat.r, 1.0, 1e-9);
    CHECK_NEAR(desat.g, desat.b, 1e-9);      // hue direction preserved
    CHECK(desat.g > 0.1);                    // desaturated, not clipped to 0
    const Rgb inside{0.2, 0.3, 0.4};
    CHECK(gamutMap(inside, GamutMap::DesaturateToLuma) == inside);
}

static void testDitherSyncFailover() {
    CHECK_NEAR(quantize(0.5, 8), 128.0 / 255.0, 1e-9);
    CHECK_NEAR(quantize(0.0, 8), 0.0, 1e-9);
    CHECK_NEAR(quantize(2.0, 8), 1.0, 1e-9);
    // Bayer average over a 4x4 tile approximates the true value.
    double sum = 0;
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) sum += ditherBayer(0.5, 1, x, y);
    CHECK_NEAR(sum / 16.0, 0.5, 0.04);
    CHECK(ditherBayer(0.0, 1, 0, 0) == 0.0);
    CHECK(ditherBayer(1.0, 1, 0, 0) == 1.0);
    // Floyd-Steinberg: constant mid-grey at 1 bit -> ~half pixels on.
    std::vector<double> img(16 * 16, 0.5);
    const auto fs = ditherFloydSteinberg(img, 16, 16, 1);
    CHECK(fs.size() == img.size());
    const double mean = std::accumulate(fs.begin(), fs.end(), 0.0) / fs.size();
    CHECK_NEAR(mean, 0.5, 0.02);
    CHECK(ditherFloydSteinberg(img, 8, 8, 1).empty());  // geometry mismatch
    CHECK(bandingRisk(8, 2.2, 1.0) == 0.0);
    CHECK(bandingRisk(4, 2.2, 0.1) > 0.9);
    CHECK(bandingRisk(0, 2.2, 1.0) == 1.0);
    // Sync drift.
    CHECK_NEAR(driftMsAfter(10.0, 3600.0), 36.0, 1e-9);
    CHECK_NEAR(*secondsToDriftBudget(10.0, 16.7), 1670.0, 1e-6);
    CHECK(!secondsToDriftBudget(0.0, 16.7).has_value());
    CHECK_NEAR(framePhaseMs(20.0, 60.0), 20.0 - 1000.0 / 60.0, 1e-9);
    CHECK_NEAR(framePhaseMs(-1.0, 60.0), 1000.0 / 60.0 - 1.0, 1e-9);
    CHECK_NEAR(*recommendedResyncSec(100.0, 60.0), 83.333, 0.01);
    CHECK(!recommendedResyncSec(0.0, 60.0).has_value());
    // Failover.
    std::vector<SignalPath> paths = {{"A", 0, true, 20.0},
                                     {"B", 1, true, 22.0},
                                     {"C", 2, true, 90.0}};
    const auto fo = simulateFailover(paths, "A");  // 100+50+200 ms @60fps
    CHECK(fo.possible && fo.toPath == "B");
    CHECK_NEAR(fo.blackMs, 350.0, 1e-9);
    CHECK(fo.blackFrames == 21);
    CHECK(fo.issues.empty());
    paths[1].healthy = false;
    const auto fo2 = simulateFailover(paths, "A");
    CHECK(fo2.toPath == "C");
    CHECK(hasCode(fo2.issues, "failover.latency-jump"));
    paths[2].healthy = false;
    const auto fo3 = simulateFailover(paths, "A");
    CHECK(!fo3.possible);
    CHECK(hasCode(fo3.issues, "failover.no-backup"));
    CHECK(hasCode(simulateFailover(paths, "ZZ").issues,
                  "failover.unknown-primary"));
    FailoverSpec slow;
    slow.relockMs = 5000;
    CHECK(hasCode(simulateFailover({{"A", 0, true, 0}, {"B", 1, true, 0}},
                                   "A", slow).issues,
                  "failover.black-over-budget"));
}

static void testRampsFlash() {
    const auto ramp = makeRamp(0.0, 1.0, 1.0, 60.0);
    CHECK(ramp.size() == 61);
    CHECK(ramp.front() == 0.0 && ramp.back() == 1.0);
    CHECK_NEAR(ramp[30], 0.5, 1e-9);  // smoothstep midpoint
    bool monotonic = true;
    for (std::size_t i = 1; i < ramp.size(); ++i)
        monotonic = monotonic && ramp[i] >= ramp[i - 1];
    CHECK(monotonic);
    const auto down = makeRamp(1.0, 0.0, 2.0, 30.0, RampCurve::Linear);
    CHECK(down.size() == 61 && down.front() == 1.0 && down.back() == 0.0);
    CHECK_NEAR(down[30], 0.5, 1e-9);
    CHECK(makeRamp(0, 1, 0, 60).empty());
    CHECK(makeRamp(0, 2, 1, 60).empty());
    // Flash rate: 30 Hz strobe flagged, 1 Hz and steady are not.
    std::vector<double> strobe(120), slow(240), steady(120, 0.8);
    for (std::size_t i = 0; i < strobe.size(); ++i) strobe[i] = i % 2 ? 1.0 : 0.0;
    for (std::size_t i = 0; i < slow.size(); ++i) slow[i] = (i / 30) % 2 ? 1.0 : 0.0;
    const auto fast = checkFlashRate(strobe, 60.0);
    CHECK(fast.exceedsLimit && fast.flashes > 3);
    CHECK(hasCode(fast.issues, "flash.rate-exceeded"));
    CHECK(!checkFlashRate(slow, 60.0).exceedsLimit);
    CHECK(checkFlashRate(steady, 60.0).flashes == 0);
    CHECK(hasCode(checkFlashRate({}, 60.0).issues, "flash.bad-input"));
    const auto curve = testCurve();
    CHECK(showOpsJson(curve, FailoverResult{}, fast).find("\"failover\"") !=
          std::string::npos);
    CHECK(explainShowOps(curve, FailoverResult{}, fast).find("Photosafety") !=
          std::string::npos);
}

// ---------------------------------------------------------- rigging/thermal
static void testRigging() {
    WallStructure wall;
    wall.cols = 10; wall.rows = 5;               // 5 x 2.5 m
    wall.panelWidthM = wall.panelHeightM = 0.5;
    wall.panelMassKg = 8.0;                      // 50 panels, 400 kg
    wall.hangingPointXM = {3.75, 1.25};          // unsorted on purpose
    wall.pointCapacityKg = 250.0;
    const auto r = analyseRigging(wall);
    CHECK(r.ok());
    CHECK_NEAR(r.totalMassKg, 400.0, 1e-9);
    CHECK_NEAR(r.areaM2, 12.5, 1e-9);
    CHECK_NEAR(r.massPerM2, 32.0, 1e-9);
    CHECK(r.points.size() == 2);
    CHECK_NEAR(r.points[0].xM, 1.25, 1e-9);      // sorted
    CHECK_NEAR(r.points[0].loadKg, 200.0, 1e-9); // tributary halves
    CHECK_NEAR(r.points[1].loadKg, 200.0, 1e-9);
    CHECK_NEAR(r.maxUtilisation, 0.8, 1e-9);
    CHECK_NEAR(r.imbalanceRatio, 1.0, 1e-9);
    // Extra mass at the left edge lands on the left point.
    wall.extraMassKg = 100.0;
    wall.extraMassXM = 0.1;
    const auto r2 = analyseRigging(wall);
    CHECK_NEAR(r2.points[0].loadKg, 300.0, 1e-9);
    CHECK(r2.points[0].overloaded);              // 300 > 250 capacity
    CHECK(hasCode(r2.issues, "rigging.point-overloaded"));
    // Safety factor counts toward utilisation.
    wall.extraMassKg = 0.0;
    wall.safetyFactor = 1.5;
    CHECK_NEAR(analyseRigging(wall).maxUtilisation, 1.2, 1e-9);
    wall.safetyFactor = 1.0;
    // Imbalanced points and CoM outside span.
    wall.hangingPointXM = {0.5, 1.0};
    CHECK(hasCode(analyseRigging(wall).issues, "rigging.imbalanced"));
    wall.hangingPointXM = {4.0, 4.5};
    wall.extraMassKg = 400.0;
    wall.extraMassXM = 0.0;
    CHECK(hasCode(analyseRigging(wall).issues, "rigging.com-outside-span"));
    wall.extraMassKg = 0.0;
    wall.hangingPointXM = {6.0};                 // outside 5 m wall
    CHECK(hasCode(analyseRigging(wall).issues, "rigging.point-outside-wall"));
    wall.hangingPointXM = {};
    CHECK(hasCode(analyseRigging(wall).issues, "rigging.no-points"));
    wall.cols = 0;
    CHECK(hasCode(analyseRigging(wall).issues, "rigging.bad-wall"));
    CHECK(riggingCsv(r).find("x_m,load_kg") == 0);
}

static void testWindThermalEnv() {
    CHECK_NEAR(windPressurePa(10.0), 61.25, 1e-9);
    CHECK_NEAR(windPressurePa(10.0, 1.5), 61.25 * 2.25, 1e-9);  // gust squared
    CHECK_NEAR(windForceN(10.0, 10.0, 1.2, 1.0), 735.0, 1e-9);
    CHECK_NEAR(windForceN(10.0, 10.0, 1.2, 0.5), 367.5, 1e-9);  // mesh porosity
    CHECK(beaufortScale(0.2) == 0);
    CHECK(beaufortScale(10.0) == 5);
    CHECK(beaufortScale(33.0) == 12);
    const auto wind = analyseWind(10.0, 10.0, 2.0, 1.0);
    CHECK_NEAR(wind.overturningMomentNm, 1470.0, 1e-9);
    CHECK_NEAR(wind.requiredBallastKg, 1470.0 * 1.5 / 9.80665, 1e-6);
    CHECK(hasCode(analyseWind(20.0, 10.0, 2.0, 1.0).issues, "wind.gale"));
    CHECK(hasCode(analyseWind(10.0, 10.0, 2.0, 0.0).issues, "wind.bad-geometry"));
    // Thermal.
    CHECK_NEAR(heatWatts(1000.0, 0.1), 900.0, 1e-9);
    CHECK_NEAR(btuPerHour(1000.0), 3412.14, 0.01);
    CHECK_NEAR(*requiredAirflowCfm(900.0, 5.0), 316.0, 1e-9);
    CHECK(!requiredAirflowCfm(900.0, 0.0).has_value());
    CHECK_NEAR(*roomTempRiseC(1000.0, 100.0, 1.0), 29.85, 0.01);  // sealed
    const double ventilated = *roomTempRiseC(1000.0, 100.0, 1.0, 6.0);
    CHECK(ventilated > 0 && ventilated < 29.85);
    CHECK(!roomTempRiseC(1000.0, 0.0, 1.0).has_value());
    CHECK_NEAR(panelTempEstimateC(25.0, 500.0), 45.0, 1e-9);
    CHECK_NEAR(thermalDerateFactor(60.0), 1.0, 1e-9);
    CHECK_NEAR(thermalDerateFactor(72.5), 0.7, 1e-9);
    CHECK_NEAR(thermalDerateFactor(90.0), 0.4, 1e-9);
    // Environment.
    CHECK_NEAR(*dewPointC(20.0, 50.0), 9.26, 0.05);
    CHECK_NEAR(*dewPointC(20.0, 100.0), 20.0, 1e-6);
    CHECK(!dewPointC(20.0, 0.0).has_value());
    CHECK(absoluteHumidityGM3(20.0, 50.0) > 8.0 &&
          absoluteHumidityGM3(20.0, 50.0) < 9.5);
    const auto cond = checkCondensation(20.0, 50.0, 5.0);
    CHECK(cond.risk);
    CHECK(hasCode(cond.issues, "condensation.active"));
    CHECK(!checkCondensation(20.0, 50.0, 15.0).risk);
    const auto ip65 = parseIpRating("IP65");
    CHECK(ip65.valid && ip65.solids == 6 && ip65.water == 5);
    const auto ipx4 = parseIpRating("IPX4");
    CHECK(ipx4.valid && ipx4.solids == -1 && ipx4.water == 4);
    CHECK(!parseIpRating("IP99").valid);
    CHECK(!parseIpRating("65").valid);
    EnvironmentSpec outdoor;
    outdoor.outdoor = outdoor.rainExposed = true;
    CHECK(hasCode(checkEnvironment(parseIpRating("IP20"), -10, 45, 90,
                                   outdoor, 0, 30, 80),
                  "env.water-rating"));
    CHECK(checkEnvironment(ip65, -10, 45, 90, outdoor, 0, 30, 80).empty());
    CHECK(hasCode(checkEnvironment(ip65, -10, 45, 90, outdoor, 0, 50, 80),
                  "env.too-hot"));
    EnvironmentSpec dusty;
    dusty.dusty = true;
    CHECK(hasCode(checkEnvironment(parseIpRating("IP44"), -10, 45, 90,
                                   dusty, 0, 30, 80),
                  "env.dust-rating"));
    // Exports.
    WallStructure wall;
    wall.cols = 4; wall.rows = 2; wall.hangingPointXM = {0.5, 1.5};
    const auto rig = analyseRigging(wall);
    CHECK(riggingThermalJson(rig, wind).find("\"wind\"") != std::string::npos);
    CHECK(riggingThermalReport(rig, wind).find("Advisory") != std::string::npos);
    CHECK(!explainRiggingThermal(rig, wind).empty());
}

int main() {
    testTelemetryDebounceHysteresis();
    testTelemetryStates();
    testTrendForecast();
    testDefects();
    testSpares();
    testMaintenanceAndScore();
    testAmbient();
    testHdrAndColour();
    testDitherSyncFailover();
    testRampsFlash();
    testRigging();
    testWindThermalEnv();
    std::cout << "led4 tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
