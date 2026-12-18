// LUMEN hal8 tests: RF planning, sync planning, thermal planning.
// Planning/arithmetic data only -- no radio, device, socket, fan, clock
// disciplining, transmit, or output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal8/hal8.hpp"

using namespace lumen::hal8;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

static RfLink sampleLink(const char* id) {
    RfLink l;
    l.id = id;
    return l;  // defaults: 2.4GHz 2437MHz, 30 m, sens -90
}

static void testRfArithmetic() {
    CHECK_NEAR(freeSpacePathLossDb(2437.0, 30.0), 69.72, 0.05);
    CHECK(std::isinf(freeSpacePathLossDb(0.0, 30.0)));
    CHECK(std::isinf(freeSpacePathLossDb(2437.0, 0.0)));
    // Doubling distance adds ~6.02 dB.
    CHECK_NEAR(freeSpacePathLossDb(2437.0, 60.0) - freeSpacePathLossDb(2437.0, 30.0),
               6.02, 0.01);
    CHECK_NEAR(fresnelRadiusM(2437.0, 15.0, 15.0), 0.96, 0.01);
    CHECK_NEAR(requiredClearanceM(2437.0, 15.0, 15.0),
               0.6 * fresnelRadiusM(2437.0, 15.0, 15.0), 1e-9);
    CHECK(fresnelRadiusM(2437.0, 0.0, 15.0) == 0.0);
    // maxRange inverts the budget: at that range margin == requested.
    const double range = maxRangeM(2437.0, 16.0, 2.0, 1.0, -90.0, 10.0);
    RfLink l = sampleLink("probe");
    l.distanceM = range;
    CHECK_NEAR(evaluateLink(l, RfRegion::Eu).fadeMarginDb, 10.0, 0.01);
    CHECK(maxRangeM(0.0, 16.0, 2.0, 1.0, -90.0, 10.0) == 0.0);
    CHECK(eirpCapDbm(RfBand::Ghz24, RfRegion::Eu) < eirpCapDbm(RfBand::Ghz24, RfRegion::Us));
    const auto [lo, hi] = rfBandRangeMHz(RfBand::Ghz24);
    CHECK(lo < 2437.0 && 2437.0 < hi);
    CHECK(std::string(rfBandName(RfBand::Ghz58)) == "5.8GHz");
    CHECK(std::string(linkVerdictName(LinkVerdict::Robust)) == "robust");
}

static void testLinkBudget() {
    const auto good = evaluateLink(sampleLink("foh"), RfRegion::Eu);
    CHECK(good.eirpDbm == 16.0);
    CHECK(good.fadeMarginDb > 15.0);
    CHECK(good.verdict == LinkVerdict::Robust);
    CHECK(good.issues.empty());

    RfLink far = sampleLink("far");
    far.distanceM = 5000.0;
    const auto farBudget = evaluateLink(far, RfRegion::Eu);
    CHECK(farBudget.verdict == LinkVerdict::Unusable);
    CHECK(hasIssue(farBudget.issues, "rf.no-fade-margin"));

    RfLink hot = sampleLink("hot");
    hot.txPowerDbm = 30.0;  // EIRP 32 > EU 20 cap, fine in US heuristic
    CHECK(hasIssue(evaluateLink(hot, RfRegion::Eu).issues, "rf.eirp-over-cap"));
    CHECK(!hasIssue(evaluateLink(hot, RfRegion::Us).issues, "rf.eirp-over-cap"));

    RfLink blocked = sampleLink("blocked");
    blocked.clearanceM = 0.05;  // crowd in the Fresnel zone
    const auto blockedBudget = evaluateLink(blocked, RfRegion::Eu);
    CHECK(hasIssue(blockedBudget.issues, "rf.fresnel-obstructed"));
    CHECK(blockedBudget.verdict == LinkVerdict::Fragile);  // downgraded two steps

    RfLink out = sampleLink("out");
    out.centreMHz = 2600.0;
    CHECK(hasIssue(evaluateLink(out, RfRegion::Eu).issues, "rf.centre-out-of-band"));
    RfLink edge = sampleLink("edge");
    edge.centreMHz = 2475.0;  // 20 MHz channel straddles 2483.5
    CHECK(hasIssue(evaluateLink(edge, RfRegion::Eu).issues,
                   "rf.channel-straddles-band-edge"));
}

static void testInterferenceAndCoordination() {
    RfLink a = sampleLink("a"), b = sampleLink("b"), c = sampleLink("c");
    CHECK_NEAR(channelOverlap(a, b), 1.0, 1e-9);
    b.centreMHz += 10.0;
    CHECK_NEAR(channelOverlap(a, b), 0.5, 1e-9);
    b.centreMHz += 15.0;  // 25 MHz apart, 20 MHz wide: disjoint
    CHECK(channelOverlap(a, b) == 0.0);
    b.band = RfBand::Ghz58;
    b.centreMHz = a.centreMHz;
    CHECK(channelOverlap(a, b) == 0.0);  // cross-band never overlaps

    CHECK_NEAR(spatialCoupling(a, c), 1.0, 1e-9);  // same spot
    c.txXM = 50.0;
    CHECK_NEAR(spatialCoupling(a, c), 0.5, 1e-9);
    CHECK(interferenceScore(a, sampleLink("x")) > 0.5);

    RfPlan plan;
    std::string err;
    CHECK(plan.addLink(sampleLink("a")));
    CHECK(plan.addLink(sampleLink("b")));
    CHECK(plan.addLink(sampleLink("c")));
    CHECK(!plan.addLink(sampleLink("a"), &err) && !err.empty());
    CHECK(!plan.addLink(sampleLink("Bad Id!")));
    CHECK(plan.totalInterference() > 0.0);
    CHECK(plan.interferencePairs(0.25).size() == 3);
    CHECK(hasIssue(plan.validate(RfRegion::Eu), "rf.strong-interference"));

    const auto assignment = plan.assignChannels({2412.0, 2437.0, 2462.0, 5800.0});
    CHECK(assignment.size() == 3);
    // Deterministic and interference-free with three disjoint channels.
    const auto again = plan.assignChannels({2412.0, 2437.0, 2462.0, 5800.0});
    for (std::size_t i = 0; i < assignment.size(); ++i)
        CHECK(assignment[i].linkId == again[i].linkId &&
              assignment[i].centreMHz == again[i].centreMHz);
    for (const auto& as : assignment) CHECK(as.residualInterference == 0.0);
    CHECK(plan.applyAssignment(assignment) == 3);
    CHECK_NEAR(plan.totalInterference(), 0.0, 1e-9);
    CHECK(!hasIssue(plan.validate(RfRegion::Eu), "rf.strong-interference"));
    CHECK(plan.removeLink("b"));
    CHECK(!plan.removeLink("b"));
    CHECK(plan.find("a") != nullptr && plan.find("b") == nullptr);
    CHECK(plan.summary(RfRegion::Eu).find("RF plan") != std::string::npos);
    CHECK(plan.toCsv(RfRegion::Eu).find("fade_margin_db") != std::string::npos);

    RfPlan empty;
    CHECK(hasIssue(empty.validate(RfRegion::Eu), "rf.empty-plan"));
    // No in-band candidate: link keeps its centre.
    RfPlan one;
    CHECK(one.addLink(sampleLink("only")));
    const auto kept = one.assignChannels({5800.0});
    CHECK(kept.size() == 1 && kept[0].centreMHz == 2437.0);
}

static ClockNode node(const char* id, int priority1) {
    ClockNode n;
    n.id = id;
    n.priority1 = priority1;
    n.grandmasterCandidate = true;
    return n;
}

static void testSyncArithmetic() {
    CHECK_NEAR(driftMs(10.0, 3600.0), 36.0, 1e-9);
    CHECK_NEAR(driftMs(-10.0, 3600.0), -36.0, 1e-9);
    CHECK(holdoverSec(10.0, 40.0) && std::fabs(*holdoverSec(10.0, 40.0) - 4000.0) < 1e-9);
    CHECK(!holdoverSec(0.0, 40.0));
    CHECK_NEAR(requiredPpm(36.0, 3600.0), 10.0, 1e-9);
    CHECK(requiredPpm(36.0, 0.0) == 0.0);
    CHECK(typicalOffsetNs(SyncKind::Ptp) < typicalOffsetNs(SyncKind::Ntp));
    CHECK(std::string(syncKindName(SyncKind::SacnSync)) == "sacn-sync");

    const auto budget = evaluateOffsetBudget({{"ptp", 3000}, {"node", 4000}}, 6000);
    CHECK(budget.worstCaseNs == 7000);
    CHECK(budget.rssNs == 5000);
    CHECK(budget.dominant == "node");
    CHECK(!budget.withinBudget);
    CHECK(evaluateOffsetBudget({}, 0).withinBudget);
}

static void testTimecode() {
    CHECK(isSupportedFps(25.0) && isSupportedFps(29.97) && !isSupportedFps(48.0));
    CHECK(timecodeToFrames(1, 0, 0, 0, 25.0) == 90000);
    CHECK(timecodeToFrames(0, 0, 0, 24, 25.0) == 24);
    CHECK(!timecodeToFrames(0, 0, 0, 25, 25.0));
    CHECK(!timecodeToFrames(24, 0, 0, 0, 25.0));
    // Drop-frame: labels 00:01:00:00/01 do not exist.
    CHECK(!timecodeToFrames(0, 1, 0, 0, 29.97));
    CHECK(!timecodeToFrames(0, 1, 0, 1, 29.97));
    CHECK(timecodeToFrames(0, 1, 0, 2, 29.97) == 1800);
    CHECK(timecodeToFrames(0, 10, 0, 0, 29.97) == 17982);
    CHECK(framesToTimecode(1800, 29.97) == std::optional<std::string>("00:01:00:02"));
    CHECK(framesToTimecode(17982, 29.97) == std::optional<std::string>("00:10:00:00"));
    CHECK(framesToTimecode(0, 25.0) == std::optional<std::string>("00:00:00:00"));
    CHECK(!framesToTimecode(-1, 25.0));
    // Round-trip sweep across an hour, both rates.
    for (std::int64_t f = 0; f < 108000; f += 997) {
        const auto tc = framesToTimecode(f, 29.97);
        CHECK(tc.has_value());
        int hh = 0, mm = 0, ss = 0, ff = 0;
        CHECK(std::sscanf(tc->c_str(), "%d:%d:%d:%d", &hh, &mm, &ss, &ff) == 4);
        CHECK(timecodeToFrames(hh, mm, ss, ff, 29.97) == f);
    }
    CHECK_NEAR(framesToMs(25, 25.0), 1000.0, 1e-9);
    CHECK_NEAR(framesToMs(30000, 29.97), 1001000.0, 1.0);
}

static void testElectionAndValidation() {
    SyncPlan plan;
    CHECK(plan.addNode(node("backup", 128)));
    CHECK(plan.addNode(node("master", 64)));
    ClockNode gps = node("gps", 64);
    gps.clockClass = 6;  // beats master on clockClass at equal priority1
    CHECK(plan.addNode(gps));
    ClockNode follower;
    follower.id = "node-1";  // not a candidate
    CHECK(plan.addNode(follower));
    CHECK(!plan.addNode(node("master", 1)));

    const auto election = plan.electGrandmaster(0);
    CHECK(election.grandmasterId == std::optional<std::string>("gps"));
    CHECK(election.ranking.size() == 3 && election.ranking[1] == "master");
    CHECK(plan.domains() == std::vector<int>{0});
    CHECK(plan.validate().empty());

    const auto noDomain = plan.electGrandmaster(7);
    CHECK(!noDomain.grandmasterId);
    CHECK(hasIssue(noDomain.issues, "sync.no-grandmaster-candidate"));

    // Tie on every BMCA field -> id decides, flagged.
    SyncPlan tied;
    CHECK(tied.addNode(node("bbb", 128)));
    CHECK(tied.addNode(node("aaa", 128)));
    const auto tie = tied.electGrandmaster(0);
    CHECK(tie.grandmasterId == std::optional<std::string>("aaa"));
    CHECK(hasIssue(tie.issues, "sync.election-tiebreak-by-id"));

    // Forced grandmasters: two pins = error; losing pin = warning.
    SyncPlan forced;
    ClockNode f1 = node("f1", 200); f1.forcedGrandmaster = true;
    ClockNode f2 = node("f2", 100); f2.forcedGrandmaster = true;
    CHECK(forced.addNode(f1));
    CHECK(forced.addNode(f2));
    CHECK(hasIssue(forced.validate(), "sync.multiple-forced-grandmasters"));
    CHECK(forced.removeNode("f2"));
    CHECK(hasIssue(forced.validate(), "sync.forced-would-lose-election") == false);
    ClockNode better = node("better", 10);
    CHECK(forced.addNode(better));
    CHECK(hasIssue(forced.validate(), "sync.forced-would-lose-election"));

    // sACN sync universe shared across domains + mixed fps + bad fields.
    SyncPlan messy;
    ClockNode s1 = node("s1", 64); s1.syncUniverse = 100; s1.timecodeFps = 25.0;
    ClockNode s2 = node("s2", 64); s2.domain = 1; s2.syncUniverse = 100;
    s2.timecodeFps = 30.0; s2.priority1 = 300; s2.syncUniverse = 100;
    CHECK(messy.addNode(s1));
    CHECK(messy.addNode(s2));
    const auto issues = messy.validate();
    CHECK(hasIssue(issues, "sync.sync-universe-shared-across-domains"));
    CHECK(hasIssue(issues, "sync.mixed-timecode-rates"));
    CHECK(hasIssue(issues, "sync.bad-priority"));
    CHECK(messy.summary().find("grandmaster") != std::string::npos);

    // Show holdover: 10 ppm over 2 h = 72 ms > 40 ms budget.
    SyncPlan show;
    ClockNode drift = node("drift", 64); drift.oscillatorPpm = 10.0;
    ClockNode tight = node("tight", 128); tight.oscillatorPpm = 0.5;
    CHECK(show.addNode(drift));
    CHECK(show.addNode(tight));
    const auto report = show.evaluateShow(7200.0, 40.0);
    CHECK(!report.withinBudget);
    CHECK(report.worstNodeId == "drift");
    CHECK_NEAR(report.worstDriftMs, 72.0, 1e-9);
    CHECK(hasIssue(report.issues, "sync.holdover-insufficient"));
    CHECK(show.evaluateShow(3600.0, 40.0).withinBudget);
    CHECK(!SyncPlan{}.evaluateShow(3600.0, 40.0).withinBudget);
}

static void testThermalArithmetic() {
    CHECK_NEAR(wattsToBtuPerHour(100.0), 341.2142, 0.01);
    CHECK_NEAR(airDensityFactor(0.0), 1.0, 1e-9);
    CHECK_NEAR(airDensityFactor(2000.0), 0.822, 0.005);
    CHECK_NEAR(requiredAirflowCfm(100.0, 10.0, 0.0), 17.6, 1e-9);
    CHECK(requiredAirflowCfm(100.0, 10.0, 2000.0) > requiredAirflowCfm(100.0, 10.0, 0.0));
    CHECK(std::isinf(requiredAirflowCfm(100.0, 0.0, 0.0)));
    CHECK_NEAR(temperatureRiseC(100.0, 17.6, 0.0), 10.0, 1e-9);
    CHECK(std::isinf(temperatureRiseC(100.0, 0.0, 0.0)));
    CHECK(temperatureRiseC(0.0, 0.0, 0.0) == 0.0);

    HeatSource s;
    s.id = "node";
    CHECK_NEAR(deratedCapacity(s, 40.0), 1.0, 1e-9);
    CHECK_NEAR(deratedCapacity(s, 50.0), 0.8, 1e-9);
    CHECK(deratedCapacity(s, 200.0) == 0.0);
    CHECK(std::string(thermalVerdictName(ThermalVerdict::Overheated)) == "overheated");
}

static ThermalPlan sampleRack() {
    ThermalPlan plan;
    HeatSource a; a.id = "node-a"; a.watts = 60.0;
    HeatSource b; b.id = "switch"; b.watts = 40.0; b.dutyCycle = 0.5;
    plan.addSource(a);
    plan.addSource(b);
    Enclosure e;
    e.ambientC = 25.0; e.fanCfmEach = 50.0; e.fanCount = 2; e.targetInternalC = 40.0;
    plan.setEnclosure(e);
    return plan;
}

static void testThermalPlan() {
    ThermalPlan plan = sampleRack();
    std::string err;
    HeatSource dup; dup.id = "node-a";
    CHECK(!plan.addSource(dup, &err) && !err.empty());
    CHECK_NEAR(plan.totalHeatW(), 80.0, 1e-9);
    CHECK_NEAR(plan.peakHeatW(), 100.0, 1e-9);
    const auto report = plan.evaluate();
    CHECK_NEAR(report.internalC, 25.0 + 1.76 * 80.0 / 100.0, 1e-9);
    CHECK(report.verdict == ThermalVerdict::Cool);
    CHECK(report.sources.size() == 2);
    CHECK(plan.validate().empty());
    CHECK(plan.summary().find("BTU/h") != std::string::npos);
    CHECK(plan.toCsv().find("capacity_fraction") != std::string::npos);

    // Hot venue, weak fan: over rating + derating + N-1 flags.
    ThermalPlan hot;
    HeatSource big; big.id = "amp-node"; big.watts = 400.0; big.maxAmbientC = 45.0;
    CHECK(hot.addSource(big));
    Enclosure e;
    e.ambientC = 35.0; e.fanCfmEach = 30.0; e.fanCount = 1; e.targetInternalC = 40.0;
    hot.setEnclosure(e);
    const auto hotReport = hot.evaluate();
    CHECK(hotReport.verdict == ThermalVerdict::Overheated);
    CHECK(hasIssue(hotReport.issues, "thermal.over-ambient-rating"));
    CHECK(hasIssue(hotReport.issues, "thermal.airflow-below-target"));
    CHECK(hasIssue(hot.validate(), "thermal.single-fan"));

    // Redundancy: fine with both fans, overheats on one.
    ThermalPlan redundant;
    HeatSource load; load.id = "load"; load.watts = 600.0; load.maxAmbientC = 45.0;
    load.derateStartC = 45.0;
    CHECK(redundant.addSource(load));
    Enclosure re;
    re.ambientC = 30.0; re.fanCfmEach = 60.0; re.fanCount = 2; re.targetInternalC = 45.0;
    redundant.setEnclosure(re);
    CHECK(redundant.evaluate().verdict != ThermalVerdict::Overheated);
    CHECK(redundant.evaluateWithFans(1).verdict == ThermalVerdict::Overheated);
    CHECK(hasIssue(redundant.validate(), "thermal.no-fan-redundancy"));

    // No airflow + unreachable target + bad fields.
    ThermalPlan broken;
    HeatSource bad; bad.id = "bad"; bad.watts = -5.0; bad.dutyCycle = 2.0;
    CHECK(broken.addSource(bad));
    Enclosure be;
    be.ambientC = 30.0; be.fanCount = 0; be.targetInternalC = 25.0;
    broken.setEnclosure(be);
    const auto brokenIssues = broken.validate();
    CHECK(hasIssue(brokenIssues, "thermal.bad-watts"));
    CHECK(hasIssue(brokenIssues, "thermal.bad-duty-cycle"));
    CHECK(hasIssue(brokenIssues, "thermal.target-below-ambient"));
    CHECK(hasIssue(ThermalPlan{}.validate(), "thermal.empty-plan"));
    CHECK(plan.removeSource("switch"));
    CHECK(!plan.removeSource("switch"));
}

int main() {
    testRfArithmetic();
    testLinkBudget();
    testInterferenceAndCoordination();
    testSyncArithmetic();
    testTimecode();
    testElectionAndValidation();
    testThermalArithmetic();
    testThermalPlan();
    std::printf("hal8: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
