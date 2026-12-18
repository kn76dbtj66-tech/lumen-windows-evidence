// LUMEN hal16 tests: hoist/rigging, UPS ride-through and firmware
// rollout planning. Planning/arithmetic data only -- no hoist driven,
// no UPS switched, nothing flashed, no device/socket, no transmit,
// no output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal16/hal16.hpp"

using namespace lumen::hal16;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// ---------------- Hoist ----------------
static void testHoistArithmetic() {
    CHECK_NEAR(bridleLegTensionKg(1000.0, 2, 30.0), 1000.0, 1e-9);
    CHECK_NEAR(bridleLegTensionKg(1000.0, 1, 90.0), 1000.0, 1e-9);
    CHECK_NEAR(bridleLegTensionKg(1000.0, 2, 60.0), 577.35, 0.01);
    CHECK(bridleLegTensionKg(1000.0, 2, 0.0) == 0.0);
    CHECK(bridleLegTensionKg(1000.0, 0, 60.0) == 0.0);
    CHECK_NEAR(hoistUtilization(275.0, 500.0), 0.55, 1e-12);
    CHECK(hoistUtilization(275.0, 0.0) == 0.0);
    CHECK_NEAR(deratedCapacityKg(500.0, 0.2), 400.0, 1e-12);
    CHECK(deratedCapacityKg(500.0, 0.9) == 0.0);
    CHECK(requiredHoists(1100.0, 500.0, 0.8) == 3);
    CHECK(requiredHoists(400.0, 500.0, 0.8) == 1);
    CHECK(requiredHoists(1100.0, 0.0) == 0);
    CHECK_NEAR(hoistDynamicLoadKg(1000.0, 1.1), 1100.0, 1e-9);
    CHECK_NEAR(hoistDynamicLoadKg(1000.0, 0.5), 1000.0, 1e-12);  // never derates
    CHECK_NEAR(hoistDynamicLoadKg(1000.0, 9.0), 3000.0, 1e-12);  // clamped
    CHECK_NEAR(pointLoadKg(800.0, 200.0, 4), 250.0, 1e-12);
    CHECK(pointLoadKg(800.0, 200.0, 0) == 0.0);
    CHECK_NEAR(twoPointLeftShareKg(1000.0, 2.0, 8.0), 750.0, 1e-12);
    CHECK_NEAR(twoPointLeftShareKg(1000.0, 99.0, 8.0), 0.0, 1e-12);  // clamped
    CHECK(std::string(hoistVerdictName(HoistVerdict::Unsafe)) == "unsafe");
}

static HoistPlan goodHoist() {
    HoistPlan plan;
    RigSpec r;
    r.id = "main-truss";
    r.payloadKg = 800.0;
    r.riggingKg = 200.0;
    r.redundancyRequired = true;
    plan.setRig(r);
    for (int i = 1; i <= 4; ++i) {
        HoistPoint p;
        p.id = "p" + std::to_string(i);
        p.capacityKg = 500.0;
        p.assignedLoadKg = 250.0;
        p.bridleLegs = 2;
        p.bridleAngleDeg = 60.0;
        p.slingCapacityKg = 300.0;
        p.critical = i <= 2;
        plan.addPoint(p);
    }
    return plan;
}

static void testHoistPlan() {
    HoistPlan plan = goodHoist();
    const HoistEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == HoistVerdict::Ready);
    CHECK_NEAR(ev.totalStaticKg, 1000.0, 1e-12);
    CHECK_NEAR(ev.totalDynamicKg, 1100.0, 1e-9);
    CHECK_NEAR(ev.totalAssignedKg, 1000.0, 1e-12);
    CHECK_NEAR(ev.totalDeratedCapacityKg, 2000.0, 1e-12);
    CHECK_NEAR(ev.worstUtilization, 0.55, 1e-12);
    CHECK_NEAR(ev.worstLegTensionKg, 158.77, 0.01);
    CHECK(ev.requiredHoistsAtWorstCapacity == 3);
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("p1,500,250") != std::string::npos);

    HoistPlan overloaded = goodHoist();
    overloaded.removePoint("p4");
    HoistPoint heavy = *goodHoist().findPoint("p4");
    heavy.assignedLoadKg = 600.0;
    heavy.slingCapacityKg = 500.0;  // isolate hoist overload from sling
    overloaded.addPoint(heavy);
    CHECK(hasIssue(overloaded.evaluate().issues, "hoist.overload"));
    CHECK(overloaded.evaluate().verdict == HoistVerdict::Overloaded);

    HoistPlan unrated = goodHoist();
    HoistPoint spare; spare.id = "spare"; spare.assignedLoadKg = 100.0;
    unrated.addPoint(spare);  // capacity 0 = unknown
    CHECK(hasIssue(unrated.evaluate().issues, "hoist.capacity-unknown"));
    CHECK(unrated.evaluate().verdict == HoistVerdict::Unsafe);

    HoistPlan shallow = goodHoist();
    shallow.removePoint("p1");
    HoistPoint flat = *goodHoist().findPoint("p1");
    flat.bridleAngleDeg = 20.0;
    flat.slingCapacityKg = 1000.0;  // isolate angle warning from sling
    shallow.addPoint(flat);
    CHECK(hasIssue(shallow.evaluate().issues, "hoist.bridle-angle-low"));
    CHECK(shallow.evaluate().verdict == HoistVerdict::Tight);
    CHECK(!hasIssue(shallow.withMinBridleAngle(60.0).evaluate().issues,
                    "hoist.bridle-angle-low"));

    HoistPlan criticalAngle = goodHoist();
    criticalAngle.removePoint("p1");
    flat.bridleAngleDeg = 10.0;
    criticalAngle.addPoint(flat);
    CHECK(hasIssue(criticalAngle.evaluate().issues,
                   "hoist.bridle-angle-critical"));
    CHECK(criticalAngle.evaluate().verdict == HoistVerdict::Unsafe);

    HoistPlan weakSling = goodHoist();
    weakSling.removePoint("p1");
    HoistPoint weak = *goodHoist().findPoint("p1");
    weak.slingCapacityKg = 100.0;  // leg tension is ~159 kg
    weakSling.addPoint(weak);
    CHECK(hasIssue(weakSling.evaluate().issues,
                   "hoist.bridle-tension-overload"));
    CHECK(weakSling.evaluate().verdict == HoistVerdict::Unsafe);

    HoistPlan heavier = goodHoist().withPayloadKg(1200.0);
    CHECK(hasIssue(heavier.evaluate().issues, "rig.load-unassigned"));
    CHECK(goodHoist().withExtraPoint(500.0).points().size() == 5);
    CHECK(goodHoist().withExtraPoint(500.0).evaluate().verdict ==
          HoistVerdict::Ready);
    CHECK(goodHoist().withoutPoint("p4").findPoint("p4") == nullptr);
    // Losing a point breaks the N-1 requirement (1500-500 < 1100).
    CHECK(hasIssue(goodHoist().withoutPoint("p4").evaluate().issues,
                   "rig.redundancy-short"));

    std::string err;
    HoistPoint bad; bad.id = "Bad Id";
    CHECK(!plan.addPoint(bad, &err) && !err.empty());
    CHECK(!plan.addPoint(goodHoist().points().front()));  // duplicate p1
    HoistPoint badAngle; badAngle.id = "ok"; badAngle.bridleAngleDeg = 0.0;
    CHECK(!plan.addPoint(badAngle));
    CHECK(plan.removePoint("p4"));
    CHECK(!plan.removePoint("p4"));
    CHECK(HoistPlan().evaluate().verdict == HoistVerdict::Unsafe);
}

// ---------------- UPS ----------------
static void testUpsArithmetic() {
    CHECK_NEAR(upsLoadFraction(600.0, 1000.0), 0.6, 1e-12);
    CHECK(upsLoadFraction(600.0, 0.0) == 0.0);
    CHECK_NEAR(apparentPowerVA(900.0, 0.9), 1000.0, 1e-9);
    CHECK(apparentPowerVA(900.0, 1.2) == 0.0);
    CHECK_NEAR(upsRuntimeMin(2000.0, 600.0), 144.0, 1e-9);
    CHECK(upsRuntimeMin(0.0, 600.0) == 0.0);
    CHECK_NEAR(requiredBatteryWh(600.0, 30.0), 416.667, 0.001);
    CHECK_NEAR(upsRuntimeMin(requiredBatteryWh(600.0, 30.0), 600.0), 30.0, 1e-9);
    CHECK_NEAR(upsRechargeTimeH(2000.0, 500.0, 0.9), 4.4444, 0.001);
    CHECK(std::string(upsVerdictName(UpsVerdict::Critical)) == "critical");
}

static UpsPlan goodUps() {
    UpsPlan plan;
    UpsSpec u;
    u.id = "foh-ups";
    u.ratedWPerUnit = 1000.0;
    u.ratedVAPerUnit = 1500.0;
    u.units = 2;
    u.nPlusOne = true;
    u.batteryWh = 2000.0;
    u.requiredRuntimeMin = 30.0;
    u.chargerW = 500.0;
    u.rechargeWindowH = 8.0;
    plan.setUps(u);
    UpsLoad console; console.id = "console"; console.loadW = 300.0;
    console.critical = true;
    UpsLoad nodes; nodes.id = "nodes"; nodes.loadW = 100.0;
    nodes.critical = true;
    UpsLoad work; work.id = "worklight"; work.loadW = 200.0;
    work.sheddable = true;
    plan.addLoad(console);
    plan.addLoad(nodes);
    plan.addLoad(work);
    return plan;
}

static void testUpsPlan() {
    UpsPlan plan = goodUps();
    const UpsEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == UpsVerdict::Ready);
    CHECK_NEAR(ev.totalLoadW, 600.0, 1e-12);
    CHECK_NEAR(ev.criticalLoadW, 400.0, 1e-12);
    CHECK_NEAR(ev.sheddableLoadW, 200.0, 1e-12);
    CHECK_NEAR(ev.effectiveRatedW, 1000.0, 1e-12);  // N+1: one unit lost
    CHECK_NEAR(ev.loadFraction, 0.6, 1e-12);
    CHECK_NEAR(ev.apparentVA, 666.667, 0.001);
    CHECK_NEAR(ev.runtimeMin, 144.0, 1e-9);
    CHECK_NEAR(ev.criticalRuntimeMin, 216.0, 1e-9);
    CHECK_NEAR(ev.requiredBatteryWh, 416.667, 0.001);
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("console,300,1,0") != std::string::npos);

    UpsPlan overloaded = goodUps();
    UpsLoad extra; extra.id = "extra"; extra.loadW = 500.0; extra.critical = true;
    overloaded.addLoad(extra);
    CHECK(hasIssue(overloaded.evaluate().issues, "ups.overload"));
    CHECK(overloaded.evaluate().verdict == UpsVerdict::Critical);

    UpsPlan vaShort = goodUps();
    UpsSpec u = vaShort.ups(); u.ratedVAPerUnit = 600.0; vaShort.setUps(u);
    CHECK(hasIssue(vaShort.evaluate().issues, "ups.va-overload"));

    // 200 min autonomy: only reachable after shedding the worklight.
    UpsPlan longAutonomy = goodUps().withRequiredRuntimeMin(200.0);
    CHECK(hasIssue(longAutonomy.evaluate().issues,
                   "ups.runtime-short-shed-needed"));
    CHECK(longAutonomy.evaluate().verdict == UpsVerdict::Tight);
    CHECK(!hasIssue(longAutonomy.shedNonCritical().evaluate().issues,
                    "ups.runtime-short-shed-needed"));
    CHECK(longAutonomy.shedNonCritical().loads().size() == 2);

    UpsPlan impossible = goodUps().withRequiredRuntimeMin(300.0);
    CHECK(hasIssue(impossible.evaluate().issues, "ups.runtime-short"));
    CHECK(impossible.evaluate().verdict == UpsVerdict::Critical);
    CHECK(!hasIssue(impossible.withExtraBatteryWh(2000.0).evaluate().issues,
                    "ups.runtime-short"));

    UpsPlan single = goodUps();
    u = single.ups(); u.units = 1; single.setUps(u);
    CHECK(hasIssue(single.evaluate().issues, "ups.no-redundancy"));
    CHECK(single.withExtraUnit().evaluate().verdict == UpsVerdict::Ready);

    UpsPlan unknown = goodUps();
    UpsLoad mystery; mystery.id = "mystery"; mystery.critical = true;
    unknown.addLoad(mystery);  // loadW 0 = unknown
    CHECK(hasIssue(unknown.evaluate().issues, "ups.load-unknown"));
    CHECK(unknown.evaluate().verdict == UpsVerdict::Critical);

    UpsPlan rushed = goodUps();
    u = rushed.ups(); u.rechargeWindowH = 2.0; rushed.setUps(u);
    CHECK(hasIssue(rushed.evaluate().issues, "ups.recharge-short"));
    CHECK(rushed.evaluate().verdict == UpsVerdict::Short);

    std::string err;
    UpsLoad bad; bad.id = "Bad Id";
    CHECK(!plan.addLoad(bad, &err) && !err.empty());
    CHECK(!plan.addLoad(goodUps().loads().front()));  // duplicate console
    CHECK(plan.removeLoad("worklight"));
    CHECK(!plan.removeLoad("worklight"));
    CHECK(plan.findLoad("console") != nullptr);
    CHECK(UpsPlan().evaluate().verdict == UpsVerdict::Critical);
}

// ---------------- Firmware ----------------
static void testFirmwareArithmetic() {
    CHECK(parseVersion("1.10.2") == std::vector<int>({1, 10, 2}));
    CHECK(parseVersion("").empty());
    CHECK(parseVersion("1.x").empty());
    CHECK(parseVersion("1..2").empty());
    CHECK(parseVersion("-1.0").empty());
    CHECK(compareVersions("1.10", "1.9") == 1);
    CHECK(compareVersions("1.2", "1.2.0") == 0);
    CHECK(compareVersions("1.2", "1.3") == -1);
    CHECK(compareVersions("1.x", "1.3") == -2);
    CHECK_NEAR(updateTimeMin(500.0, 10.0, 20, 2), 66.6667, 0.001);
    CHECK(updateTimeMin(500.0, 0.0, 20) == 0.0);
    CHECK(rolloutBatches(22, 10) == 3);
    CHECK(rolloutBatches(0, 10) == 0);
    CHECK_NEAR(successRatePercent(9, 10), 90.0, 1e-12);
    CHECK(successRatePercent(11, 10) == 0.0);
    CHECK(std::string(firmwareVerdictName(FirmwareVerdict::Blocked)) == "blocked");
}

static FirmwareGroup fwGroup(const char* id, int devices, const char* cur,
                             const char* target, double packageMB,
                             bool critical) {
    FirmwareGroup g;
    g.id = id;
    g.devices = devices;
    g.currentVersion = cur;
    g.targetVersion = target;
    g.packageMB = packageMB;
    g.critical = critical;
    g.backupAvailable = true;
    g.rollbackAvailable = true;
    g.benchTested = true;
    return g;
}

static FirmwarePlan goodFirmware() {
    FirmwarePlan plan;
    RolloutSpec s;
    s.id = "spring-update";
    s.windowMin = 120.0;
    s.throughputMbps = 10.0;
    s.parallelDevices = 2;
    s.batchSize = 10;
    s.pilotDevices = 5;
    plan.setSpec(s);
    plan.addGroup(fwGroup("node", 20, "1.2.0", "1.3.0", 500.0, true));
    plan.addGroup(fwGroup("desk", 2, "2.0.1", "2.1.0", 1000.0, true));
    plan.addGroup(fwGroup("switch", 4, "3.0", "3.0", 100.0, false));
    return plan;
}

static void testFirmwarePlan() {
    FirmwarePlan plan = goodFirmware();
    const FirmwareEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == FirmwareVerdict::Ready);
    CHECK(ev.totalDevices == 26);
    CHECK(ev.devicesToUpdate == 22);
    CHECK(ev.devicesCurrent == 4);
    CHECK(ev.devicesDowngrade == 0);
    CHECK(ev.batches == 3);
    CHECK_NEAR(ev.estimatedMinutes, 80.0, 1e-9);
    CHECK_NEAR(ev.windowFraction, 80.0 / 120.0, 1e-12);
    CHECK(ev.largestGroupId == "node");
    CHECK(hasIssue(ev.issues, "fw.already-current"));
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("node,20,1.2.0,1.3.0,500") != std::string::npos);

    FirmwarePlan shortWindow = goodFirmware().withWindowMin(60.0);
    CHECK(hasIssue(shortWindow.evaluate().issues, "fw.window-short"));
    CHECK(shortWindow.evaluate().verdict == FirmwareVerdict::Blocked);
    CHECK(shortWindow.withParallelDevices(4).evaluate().verdict ==
          FirmwareVerdict::Ready);

    FirmwarePlan noNets = goodFirmware();
    FirmwareGroup amp = fwGroup("amp", 6, "4.0", "4.1", 100.0, false);
    amp.backupAvailable = false;
    amp.rollbackAvailable = false;
    amp.benchTested = false;
    noNets.addGroup(amp);
    CHECK(hasIssue(noNets.evaluate().issues, "fw.no-backup"));
    CHECK(hasIssue(noNets.evaluate().issues, "fw.no-rollback"));
    CHECK(noNets.evaluate().verdict == FirmwareVerdict::Blocked);
    CHECK(noNets.withSafetyNets().evaluate().verdict == FirmwareVerdict::Ready);

    FirmwarePlan downgrade = goodFirmware();
    downgrade.addGroup(fwGroup("legacy", 3, "2.0", "1.9", 50.0, false));
    CHECK(hasIssue(downgrade.evaluate().issues, "fw.downgrade"));
    CHECK(downgrade.evaluate().devicesDowngrade == 3);
    CHECK(downgrade.evaluate().verdict == FirmwareVerdict::Risky);
    FirmwarePlan criticalDowngrade = goodFirmware();
    criticalDowngrade.addGroup(fwGroup("legacy", 3, "2.0", "1.9", 50.0, true));
    CHECK(criticalDowngrade.evaluate().verdict == FirmwareVerdict::Blocked);

    FirmwarePlan noPilot = goodFirmware().withPilotDevices(0);
    CHECK(hasIssue(noPilot.evaluate().issues, "fw.no-pilot"));
    CHECK(noPilot.evaluate().verdict == FirmwareVerdict::Risky);
    CHECK(!hasIssue(noPilot.withPilotDevices(2).evaluate().issues, "fw.no-pilot"));

    FirmwarePlan unknown = goodFirmware();
    FirmwareGroup mystery = fwGroup("mystery", 2, "", "1.0", 100.0, false);
    unknown.addGroup(mystery);
    CHECK(hasIssue(unknown.evaluate().issues, "fw.version-invalid"));
    CHECK(unknown.evaluate().verdict == FirmwareVerdict::Blocked);
    CHECK(unknown.withoutGroup("mystery").findGroup("mystery") == nullptr);

    std::string err;
    FirmwareGroup bad; bad.id = "Bad Id";
    CHECK(!plan.addGroup(bad, &err) && !err.empty());
    CHECK(!plan.addGroup(goodFirmware().groups().front()));  // duplicate node
    CHECK(plan.removeGroup("switch"));
    CHECK(!plan.removeGroup("switch"));
    CHECK(plan.findGroup("node") != nullptr);
    CHECK(FirmwarePlan().evaluate().verdict == FirmwareVerdict::Blocked);
    CHECK(std::isfinite(plan.evaluate().estimatedMinutes));
}

int main() {
    testHoistArithmetic();
    testHoistPlan();
    testUpsArithmetic();
    testUpsPlan();
    testFirmwareArithmetic();
    testFirmwarePlan();
    std::printf("hal16: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
