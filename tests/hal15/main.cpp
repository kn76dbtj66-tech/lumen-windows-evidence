// LUMEN hal15 tests: cable-ramp, battery/charger and spares planning.
// Planning/arithmetic data only -- no ramp laid, nothing charged or
// ordered, no device/socket, no transmit, no output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal15/hal15.hpp"

using namespace lumen::hal15;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// ---------------- Ramp ----------------
static void testRampArithmetic() {
    CHECK_NEAR(rampSlopePercent(45.0, 540.0), 8.3333, 0.001);
    CHECK(rampSlopePercent(45.0, 0.0) == 0.0);
    CHECK_NEAR(rampAngleDeg(100.0, 100.0), 45.0, 1e-9);
    CHECK_NEAR(channelAreaMm2(60.0, 30.0), 1800.0, 1e-12);
    CHECK_NEAR(cableAreaMm2(20.0), 314.159, 0.001);
    CHECK(cableAreaMm2(0.0) == 0.0);
    CHECK_NEAR(channelFillFraction({20.0, 20.0}, 60.0, 30.0), 0.349, 0.001);
    CHECK(channelFillFraction({20.0}, 0.0, 30.0) == 0.0);
    CHECK(requiredRampSections(2.7, 0.9) == 3);
    CHECK(requiredRampSections(2.71, 0.9) == 4);
    CHECK(requiredRampSections(0.0, 0.9) == 0);
    CHECK_NEAR(wheelLoadKg(2000.0, 2), 1000.0, 1e-12);
    CHECK(wheelLoadKg(2000.0, 0) == 0.0);
    CHECK_NEAR(dynamicLoadKg(2000.0, 1.25), 2500.0, 1e-12);
    CHECK_NEAR(dynamicLoadKg(2000.0, 0.5), 2000.0, 1e-12);  // never derates
    CHECK_NEAR(dynamicLoadKg(2000.0, 9.0), 6000.0, 1e-12);  // clamped
    CHECK(std::string(rampVerdictName(RampVerdict::Unsafe)) == "unsafe");
}

static RampPlan goodRamp() {
    RampPlan plan;
    RampSpec r;
    r.id = "ramp5";
    r.channels = 3;
    r.channelWidthMm = 60.0;
    r.channelHeightMm = 30.0;
    r.sectionLengthM = 0.9;
    r.heightMm = 45.0;
    r.runMm = 540.0;  // exactly 1:12
    r.maxAxleKg = 5000.0;
    r.maxWheelKg = 3000.0;
    plan.setRamp(r);
    CrossingSpec x;
    x.widthM = 2.7;
    x.sectionsAvailable = 3;
    x.expectedAxleKg = 2000.0;
    x.wheelchairRoute = true;
    plan.setCrossing(x);
    RampCable feeder; feeder.id = "feeder"; feeder.diameterMm = 25.0;
    feeder.channel = 0;
    RampCable dmx; dmx.id = "dmx"; dmx.diameterMm = 7.0; dmx.count = 4;
    dmx.channel = 1;
    plan.addCable(feeder);
    plan.addCable(dmx);
    return plan;
}

static void testRampPlan() {
    RampPlan plan = goodRamp();
    const RampEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == RampVerdict::Ready);
    CHECK(ev.totalCables == 5);
    CHECK(ev.requiredSections == 3);
    CHECK_NEAR(ev.coverageM, 2.7, 1e-12);
    CHECK_NEAR(ev.dynamicAxleKg, 2500.0, 1e-12);
    CHECK_NEAR(ev.dynamicWheelKg, 1250.0, 1e-12);
    CHECK(ev.largestCableId == "feeder");
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("feeder,25.0,1,0") != std::string::npos);

    RampPlan overfull = goodRamp();
    RampCable extra; extra.id = "extra"; extra.diameterMm = 25.0;
    extra.count = 3; extra.channel = 0;
    overfull.addCable(extra);
    CHECK(hasIssue(overfull.evaluate().issues, "ramp.channel-overfull"));
    CHECK(overfull.evaluate().verdict == RampVerdict::Overloaded);
    CHECK(!hasIssue(overfull.withoutCable("extra").evaluate().issues,
                    "ramp.channel-overfull"));

    RampPlan big = goodRamp();
    RampCable fat; fat.id = "fat"; fat.diameterMm = 35.0; fat.channel = 2;
    big.addCable(fat);
    CHECK(hasIssue(big.evaluate().issues, "ramp.cable-too-big"));

    RampPlan shortSections = goodRamp();
    CrossingSpec x = shortSections.crossing();
    x.sectionsAvailable = 2;
    shortSections.setCrossing(x);
    CHECK(hasIssue(shortSections.evaluate().issues, "ramp.sections-short"));
    CHECK(shortSections.withFullSections().evaluate().verdict ==
          RampVerdict::Ready);

    RampPlan heavy = goodRamp();
    x = heavy.crossing(); x.expectedAxleKg = 5000.0; heavy.setCrossing(x);
    CHECK(hasIssue(heavy.evaluate().issues, "ramp.axle-overload"));
    CHECK(heavy.evaluate().verdict == RampVerdict::Unsafe);

    RampPlan unrated = goodRamp();
    RampSpec r = unrated.ramp(); r.maxAxleKg = 0.0; unrated.setRamp(r);
    CHECK(hasIssue(unrated.evaluate().issues, "ramp.axle-rating-unknown"));

    RampPlan fragile = goodRamp();
    RampCable fibre; fibre.id = "fibre"; fibre.diameterMm = 5.0;
    fibre.channel = 2; fibre.fragile = true;
    fragile.addCable(fibre);
    CHECK(hasIssue(fragile.evaluate().issues, "ramp.fragile-under-vehicles"));
    CHECK(fragile.evaluate().verdict == RampVerdict::Unsafe);

    RampPlan steep = goodRamp();
    r = steep.ramp(); r.runMm = 300.0; steep.setRamp(r);
    CHECK(hasIssue(steep.evaluate().issues, "ramp.slope-steep"));
    CHECK(steep.evaluate().verdict == RampVerdict::Unsafe);

    RampPlan loose = goodRamp();
    RampCable stray; stray.id = "stray"; stray.diameterMm = 10.0;
    loose.addCable(stray);  // channel -1
    CHECK(hasIssue(loose.evaluate().issues, "ramp.cable-unassigned"));
    CHECK(loose.evaluate().verdict == RampVerdict::Tight);

    RampPlan wrongChannel = goodRamp();
    RampCable lost; lost.id = "lost"; lost.diameterMm = 10.0; lost.channel = 7;
    wrongChannel.addCable(lost);
    CHECK(hasIssue(wrongChannel.evaluate().issues, "ramp.channel-missing"));
    CHECK(wrongChannel.withExtraChannel().ramp().channels == 4);

    std::string err;
    RampCable bad; bad.id = "Bad Id";
    CHECK(!plan.addCable(bad, &err) && !err.empty());
    CHECK(!plan.addCable(goodRamp().cables().front()));  // duplicate feeder
    CHECK(plan.removeCable("dmx"));
    CHECK(!plan.removeCable("dmx"));
    CHECK(plan.findCable("feeder") != nullptr);
    CHECK(plan.findCable("nope") == nullptr);
    CHECK(RampPlan().evaluate().verdict != RampVerdict::Ready);
}

// ---------------- Charge ----------------
static void testChargeArithmetic() {
    CHECK_NEAR(batteryTempFactor(20.0), 1.0, 1e-12);
    CHECK_NEAR(batteryTempFactor(15.0), 1.0, 1e-12);
    CHECK_NEAR(batteryTempFactor(5.0), 0.88, 1e-12);
    CHECK_NEAR(batteryTempFactor(-100.0), 0.50, 1e-12);
    CHECK(batteryTempFactor(std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK_NEAR(usableCapacityWh(100.0, 0.9, 5.0), 79.2, 1e-9);
    CHECK(usableCapacityWh(100.0, 1.2) == 0.0);
    CHECK_NEAR(packRuntimeH(80.0, 10.0, 0.2), 6.4, 1e-12);
    CHECK(packRuntimeH(80.0, 0.0) == 0.0);
    CHECK_NEAR(chargeTimeH(100.0, 20.0, 0.85, 0.2), 5.4118, 0.001);
    CHECK(chargeTimeH(100.0, 20.0, 0.85, 1.0) == 0.0);
    CHECK(packsPerPosition(9.0, 4.0) == 3);
    CHECK(packsPerPosition(8.0, 4.0) == 2);
    CHECK(packsPerPosition(9.0, 0.0) == 0);
    CHECK(chargerSlotsNeeded(10, 2.0, 6.0) == 4);
    CHECK(chargerSlotsNeeded(0, 2.0, 6.0) == 0);
    CHECK_NEAR(showEnergyWh(4, 5.0, 3.0), 60.0, 1e-12);
    CHECK(std::string(chargeVerdictName(ChargeVerdict::Critical)) == "critical");
}

static ChargePlan goodCharge() {
    ChargePlan plan;
    ShowSpec s;
    s.id = "gala";
    s.showHours = 3.0;
    s.turnaroundWindowH = 6.0;
    plan.setShow(s);
    ChargeGroup intercom;
    intercom.id = "intercom"; intercom.positions = 4;
    intercom.packsAvailable = 5; intercom.nominalWh = 20.0;
    intercom.loadW = 4.0; intercom.chargerSlots = 2;
    intercom.chargerW = 10.0; intercom.critical = true;
    ChargeGroup wireless;
    wireless.id = "wireless"; wireless.positions = 8;
    wireless.packsAvailable = 9; wireless.nominalWh = 30.0;
    wireless.loadW = 5.0; wireless.chargerSlots = 3;
    wireless.chargerW = 15.0;
    plan.addGroup(intercom);
    plan.addGroup(wireless);
    return plan;
}

static void testChargePlan() {
    ChargePlan plan = goodCharge();
    const ChargeEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == ChargeVerdict::Ready);
    CHECK(ev.totalPositions == 12);
    CHECK(ev.totalPacksRequired == 12);
    CHECK(ev.totalPacksAvailable == 14);
    CHECK(ev.totalChargerSlotsRequired == 5);
    CHECK_NEAR(ev.worstRuntimeH, 4.0, 1e-12);
    CHECK(ev.worstGroupId == "intercom");
    CHECK_NEAR(ev.totalShowEnergyWh, 168.0, 1e-12);
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("intercom,4,5,4") != std::string::npos);

    // Longer show: swaps needed and critical packs run short.
    ChargePlan longShow = plan.withShowHours(9.0);
    CHECK(hasIssue(longShow.evaluate().issues, "charge.swap-needed"));
    CHECK(hasIssue(longShow.evaluate().issues, "charge.packs-short"));
    CHECK(longShow.evaluate().verdict == ChargeVerdict::Critical);
    CHECK(!hasIssue(longShow.withExtraPacks("intercom", 20)
                        .withExtraPacks("wireless", 20)
                        .evaluate().issues,
                    "charge.packs-short"));

    ChargePlan cold = goodCharge();
    ShowSpec s = cold.show(); s.ambientC = -10.0; cold.setShow(s);
    CHECK(hasIssue(cold.evaluate().issues, "charge.cold-derate"));
    CHECK_NEAR(cold.evaluate().tempFactor, 0.70, 1e-12);

    ChargePlan aged = goodCharge();
    ChargeGroup worn; worn.id = "worn"; worn.positions = 1;
    worn.packsAvailable = 2; worn.nominalWh = 20.0; worn.loadW = 2.0;
    worn.healthFraction = 0.5; worn.chargerSlots = 1; worn.chargerW = 10.0;
    aged.addGroup(worn);
    CHECK(hasIssue(aged.evaluate().issues, "charge.health-critical"));
    CHECK(aged.evaluate().verdict == ChargeVerdict::Critical);

    ChargePlan noChargers = goodCharge().withExtraChargerSlots(-10);
    CHECK(hasIssue(noChargers.evaluate().issues, "charge.charger-short"));
    CHECK(noChargers.evaluate().verdict == ChargeVerdict::Short);

    ChargePlan rushed = goodCharge();
    s = rushed.show(); s.turnaroundWindowH = 1.0; rushed.setShow(s);
    CHECK(hasIssue(rushed.evaluate().issues, "charge.turnaround-short"));

    ChargePlan unknown = goodCharge();
    ChargeGroup mystery; mystery.id = "mystery"; mystery.positions = 2;
    mystery.critical = true;
    unknown.addGroup(mystery);
    CHECK(hasIssue(unknown.evaluate().issues, "charge.runtime-unknown"));
    CHECK(unknown.evaluate().verdict == ChargeVerdict::Critical);

    std::string err;
    ChargeGroup bad; bad.id = "Bad Id";
    CHECK(!plan.addGroup(bad, &err) && !err.empty());
    ChargeGroup badHealth; badHealth.id = "ok"; badHealth.healthFraction = 1.5;
    CHECK(!plan.addGroup(badHealth));
    CHECK(plan.removeGroup("wireless"));
    CHECK(!plan.removeGroup("wireless"));
    CHECK(plan.findGroup("intercom") != nullptr);
    CHECK(ChargePlan().evaluate().verdict != ChargeVerdict::Ready);
}

// ---------------- Spares ----------------
static void testSparesArithmetic() {
    CHECK_NEAR(expectedFailures(20, 200.0, 2000.0), 2.0, 1e-12);
    CHECK(expectedFailures(20, 200.0, 0.0) == 0.0);
    CHECK_NEAR(poissonStockoutProbability(0.0, 0), 0.0, 1e-12);
    CHECK_NEAR(poissonStockoutProbability(1.0, 0), 0.6321, 0.001);
    CHECK_NEAR(poissonStockoutProbability(1.0, 1), 0.2642, 0.001);
    CHECK_NEAR(poissonStockoutProbability(2.0, 5), 0.0166, 0.001);
    CHECK(poissonStockoutProbability(-1.0, 2) == 1.0);
    CHECK(requiredSpares(2.0, 0.95) == 5);
    CHECK(requiredSpares(0.2, 0.95) == 1);
    CHECK(requiredSpares(0.0, 0.95) == 0);
    CHECK(requiredSpares(2.0, 1.0) == -1);
    CHECK(requiredSpares(-1.0, 0.95) == -1);
    CHECK_NEAR(availability(99.0, 1.0), 0.99, 1e-12);
    CHECK(availability(0.0, 1.0) == 0.0);
    CHECK(std::string(sparesVerdictName(SparesVerdict::Short)) == "short");
}

static SparesPlan goodSpares() {
    SparesPlan plan;
    SparesSpec s;
    s.id = "tour";
    s.tourHours = 200.0;
    s.budget = 10000.0;
    s.maxWeightKg = 50.0;
    s.resupplyWindowDays = 7.0;
    plan.setSpec(s);
    SpareItem node; node.id = "node"; node.unitsInRig = 20;
    node.mtbfH = 2000.0; node.sparesCarried = 5; node.unitCost = 100.0;
    node.unitWeightKg = 0.5; node.leadTimeDays = 3.0; node.critical = true;
    SpareItem lamp; lamp.id = "lamp"; lamp.unitsInRig = 50;
    lamp.mtbfH = 5000.0; lamp.sparesCarried = 5; lamp.unitCost = 50.0;
    lamp.unitWeightKg = 1.0; lamp.leadTimeDays = 5.0;
    SpareItem psu; psu.id = "psu"; psu.unitsInRig = 4;
    psu.mtbfH = 4000.0; psu.sparesCarried = 1; psu.unitCost = 300.0;
    psu.unitWeightKg = 2.0; psu.leadTimeDays = 2.0; psu.critical = true;
    plan.addItem(node);
    plan.addItem(lamp);
    plan.addItem(psu);
    return plan;
}

static void testSparesPlan() {
    SparesPlan plan = goodSpares();
    const SparesEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == SparesVerdict::Ready);
    CHECK_NEAR(ev.totalExpectedFailures, 4.2, 1e-12);
    CHECK(ev.totalSparesRequired == 11);
    CHECK(ev.totalSparesCarried == 11);
    CHECK_NEAR(ev.totalCost, 1050.0, 1e-12);
    CHECK_NEAR(ev.totalWeightKg, 9.5, 1e-12);
    CHECK(ev.itemsShort == 0);
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("node,20,2000,2.000,5,5") != std::string::npos);

    SparesPlan shortCritical = goodSpares();
    shortCritical.removeItem("node");
    SpareItem node = *goodSpares().findItem("node");
    node.sparesCarried = 2;
    node.leadTimeDays = 14.0;
    shortCritical.addItem(node);
    CHECK(hasIssue(shortCritical.evaluate().issues, "spares.spares-short"));
    CHECK(hasIssue(shortCritical.evaluate().issues, "spares.stockout-risk"));
    CHECK(hasIssue(shortCritical.evaluate().issues, "spares.lead-time-long"));
    CHECK(shortCritical.evaluate().verdict == SparesVerdict::Critical);
    CHECK(shortCritical.withRequiredSpares().evaluate().verdict ==
          SparesVerdict::Ready);
    CHECK(shortCritical.withExtraSpare("node").findItem("node")->sparesCarried == 3);
    CHECK(shortCritical.withoutItem("node").findItem("node") == nullptr);

    SparesPlan shortLamp = goodSpares();
    shortLamp.removeItem("lamp");
    SpareItem lamp = *goodSpares().findItem("lamp");
    lamp.sparesCarried = 2;
    shortLamp.addItem(lamp);
    CHECK(shortLamp.evaluate().verdict == SparesVerdict::Tight);

    SparesPlan bare = goodSpares();
    SpareItem desk; desk.id = "desk"; desk.unitsInRig = 1;
    desk.mtbfH = 8000.0; desk.critical = true;
    bare.addItem(desk);
    CHECK(hasIssue(bare.evaluate().issues, "spares.no-spare-critical"));
    CHECK(bare.evaluate().verdict == SparesVerdict::Critical);

    SparesPlan unknown = goodSpares();
    SpareItem mystery; mystery.id = "mystery"; mystery.unitsInRig = 3;
    mystery.sparesCarried = 1; mystery.critical = true;
    unknown.addItem(mystery);
    CHECK(hasIssue(unknown.evaluate().issues, "spares.mtbf-unknown"));

    SparesPlan pricey = goodSpares();
    SparesSpec s = pricey.spec(); s.budget = 500.0; pricey.setSpec(s);
    CHECK(hasIssue(pricey.evaluate().issues, "spares.budget-exceeded"));
    CHECK(pricey.evaluate().verdict == SparesVerdict::Short);

    SparesPlan heavy = goodSpares();
    s = heavy.spec(); s.maxWeightKg = 5.0; heavy.setSpec(s);
    CHECK(hasIssue(heavy.evaluate().issues, "spares.weight-exceeded"));

    std::string err;
    SpareItem bad; bad.id = "Bad Id";
    CHECK(!plan.addItem(bad, &err) && !err.empty());
    CHECK(!plan.addItem(goodSpares().items().front()));  // duplicate node
    CHECK(plan.removeItem("lamp"));
    CHECK(!plan.removeItem("lamp"));
    CHECK(plan.findItem("node") != nullptr);
    CHECK(SparesPlan().evaluate().verdict != SparesVerdict::Ready);
}

int main() {
    testRampArithmetic();
    testRampPlan();
    testChargeArithmetic();
    testChargePlan();
    testSparesArithmetic();
    testSparesPlan();
    std::printf("hal15: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
