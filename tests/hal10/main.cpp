// LUMEN hal10 tests: signal integrity, grounding/bonding, reliability.
// Planning/arithmetic data only -- no device, socket, earth test,
// transmit, or output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal10/hal10.hpp"

using namespace lumen::hal10;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// ---------------- signal integrity ----------------
static SignalSegment segment(const char* id, double lengthM, double termination) {
    SignalSegment s;
    s.id = id;
    s.lengthM = lengthM;
    s.terminationOhms = termination;
    return s;
}

static void testSignalArithmetic() {
    CHECK_NEAR(propagationDelayNs(100.0, 0.66), 505.4, 0.5);
    CHECK(propagationDelayNs(0.0, 0.66) == 0.0);
    CHECK(propagationDelayNs(-5.0, 0.66) == 0.0);
    CHECK_NEAR(propagationDelayNs(299.792458, 1.0), 1000.0, 1e-6);
    CHECK_NEAR(reflectionCoefficient(120.0, 120.0), 0.0, 1e-12);
    CHECK_NEAR(reflectionCoefficient(75.0, 120.0), -45.0 / 195.0, 1e-12);
    CHECK(reflectionCoefficient(0.0, 120.0) == -1.0);   // short
    CHECK(reflectionCoefficient(-1.0, 120.0) == 1.0);   // open/degenerate
    CHECK(reflectionCoefficient(120.0, 0.0) == 1.0);
    CHECK_NEAR(vswr(0.0), 1.0, 1e-12);
    CHECK_NEAR(vswr(0.5), 3.0, 1e-12);
    CHECK_NEAR(vswr(-0.5), 3.0, 1e-12);
    CHECK(std::isinf(vswr(1.0)));
    CHECK(std::isinf(returnLossDb(0.0)));
    CHECK_NEAR(returnLossDb(0.1), 20.0, 1e-9);
    CHECK(returnLossDb(1.0) == 0.0);
    CHECK_NEAR(stubLimitM(100.0, 0.66), 1.979, 0.01);
    CHECK(stubLimitM(0.0, 0.66) == 0.0);
    CHECK_NEAR(rcRiseTimeNs(60.0, 2250.0), 297.0, 1e-9);
    CHECK(rcRiseTimeNs(0.0, 2250.0) == 0.0);
    CHECK(std::string(signalVerdictName(SignalVerdict::Degraded)) == "degraded");
}

static void testSegmentEvaluation() {
    const auto clean = evaluateSegment(segment("main", 50.0, 120.0));
    CHECK(clean.verdict == SignalVerdict::Clean);
    CHECK(clean.issues.empty());
    CHECK_NEAR(clean.gamma, 0.0, 1e-12);
    CHECK_NEAR(clean.totalCapacitancePf, 2250.0, 1e-9);
    CHECK_NEAR(clean.bitPeriodNs, 4000.0, 1e-9);
    CHECK(clean.riseFraction < 0.1);
    CHECK_NEAR(clean.attenuationDb, 1.5, 1e-9);

    const auto mismatch = evaluateSegment(segment("mic-cable", 50.0, 75.0));
    CHECK(mismatch.verdict == SignalVerdict::Marginal);
    CHECK(hasIssue(mismatch.issues, "signal.mismatch"));

    const auto severe = evaluateSegment(segment("wrong", 50.0, 20.0));
    CHECK(severe.verdict == SignalVerdict::Unusable);
    CHECK(hasIssue(severe.issues, "signal.severe-mismatch"));

    const auto open = evaluateSegment(segment("open", 50.0, 0.0));
    CHECK(open.verdict == SignalVerdict::Unusable);
    CHECK(open.gamma == 1.0);
    CHECK(hasIssue(open.issues, "signal.unterminated"));

    auto stubby = segment("stub", 50.0, 120.0);
    stubby.stubM = 1.6;  // ~81% of the 1.98 m limit
    const auto nearStub = evaluateSegment(stubby);
    CHECK(nearStub.verdict == SignalVerdict::Marginal);
    CHECK(hasIssue(nearStub.issues, "signal.stub-near-limit"));
    stubby.stubM = 3.0;
    const auto overStub = evaluateSegment(stubby);
    CHECK(overStub.verdict == SignalVerdict::Degraded);
    CHECK(hasIssue(overStub.issues, "signal.stub-over-limit"));
    stubby.stubM = 5.0;
    const auto hugeStub = evaluateSegment(stubby);
    CHECK(hugeStub.verdict == SignalVerdict::Unusable);
    CHECK(hasIssue(hugeStub.issues, "signal.stub-too-long"));

    const auto longRun = evaluateSegment(segment("long", 1000.0, 120.0));
    CHECK(longRun.verdict == SignalVerdict::Unusable);
    CHECK(hasIssue(longRun.issues, "signal.rise-too-slow"));
    CHECK(hasIssue(longRun.issues, "signal.attenuation-high"));

    auto bad = segment("bad", -1.0, 120.0);
    bad.baud = 0.0;
    const auto badEv = evaluateSegment(bad);
    CHECK(hasIssue(badEv.issues, "signal.bad-length"));
    CHECK(hasIssue(badEv.issues, "signal.bad-baud"));
}

static void testSignalPlan() {
    SignalPlan plan;
    std::string err;
    CHECK(plan.addSegment(segment("seg-1", 50.0, 0.0)));
    CHECK(plan.addSegment(segment("seg-2", 30.0, 120.0)));
    CHECK(!plan.addSegment(segment("seg-1", 10.0, 120.0), &err));
    CHECK(!err.empty());
    CHECK(!plan.addSegment(segment("Bad Id!", 10.0, 120.0)));
    CHECK(plan.segments().size() == 2);
    CHECK(plan.findSegment("seg-2") != nullptr);
    CHECK(plan.findSegment("nope") == nullptr);
    CHECK_NEAR(plan.totalLengthM(), 80.0, 1e-9);
    CHECK(plan.totalDelayNs() > 400.0);
    CHECK(plan.terminatedCount() == 1);
    CHECK(plan.validate().empty());
    CHECK(plan.summary().find("2 segments") != std::string::npos);
    CHECK(plan.toCsv().find("seg-1,50.0") != std::string::npos);

    SignalPlan doubled;
    CHECK(doubled.addSegment(segment("a", 50.0, 120.0)));
    CHECK(doubled.addSegment(segment("b", 50.0, 120.0)));
    CHECK(hasIssue(doubled.validate(), "signal.double-termination"));
    const auto fixed = doubled.withProperTermination();
    CHECK(fixed.validate().empty());
    CHECK(doubled.terminatedCount() == 2);  // original unchanged
    CHECK(fixed.terminatedCount() == 1);

    SignalPlan open;
    CHECK(open.addSegment(segment("a", 50.0, 0.0)));
    CHECK(open.addSegment(segment("b", 50.0, 0.0)));
    CHECK(hasIssue(open.validate(), "signal.chain-unterminated"));

    SignalPlan misplaced;
    CHECK(misplaced.addSegment(segment("a", 50.0, 120.0)));
    CHECK(misplaced.addSegment(segment("b", 50.0, 0.0)));
    CHECK(hasIssue(misplaced.validate(), "signal.termination-not-at-end"));

    SignalPlan mixed;
    auto mic = segment("a", 50.0, 0.0);
    mic.characteristicOhms = 75.0;
    CHECK(mixed.addSegment(mic));
    CHECK(mixed.addSegment(segment("b", 50.0, 120.0)));
    CHECK(hasIssue(mixed.validate(), "signal.mixed-impedance"));

    SignalPlan empty;
    CHECK(hasIssue(empty.validate(), "signal.empty-plan"));
    CHECK(!empty.worstSegmentId().has_value());
    CHECK(plan.worstSegmentId().has_value());
    CHECK(plan.removeSegment("seg-1"));
    CHECK(!plan.removeSegment("seg-1"));
    CHECK(plan.segments().size() == 1);
}

// ---------------- grounding ----------------
static EarthNode node(const char* id, double ohms, bool bonded = true) {
    EarthNode n;
    n.id = id;
    n.resistanceOhms = ohms;
    n.bondedToMain = bonded;
    return n;
}

static void testGroundArithmetic() {
    CHECK_NEAR(parallelResistanceOhms({10.0, 10.0}), 5.0, 1e-12);
    CHECK_NEAR(parallelResistanceOhms({6.0, 3.0}), 2.0, 1e-12);
    CHECK(parallelResistanceOhms({}) == 0.0);
    CHECK(parallelResistanceOhms({0.0, -5.0}) == 0.0);
    CHECK_NEAR(parallelResistanceOhms({0.0, 10.0}), 10.0, 1e-12);
    CHECK_NEAR(rodResistanceOhms(100.0, 3.0, 16.0), 33.5, 0.2);
    CHECK(rodResistanceOhms(0.0, 3.0, 16.0) == 0.0);
    CHECK(rodResistanceOhms(100.0, 0.0, 16.0) == 0.0);
    // More rods in parallel / longer rod both lower the resistance.
    CHECK(rodResistanceOhms(100.0, 6.0, 16.0) < rodResistanceOhms(100.0, 3.0, 16.0));
    CHECK_NEAR(conductorResistanceOhms(10.0, 6.0), 0.0175 * 10.0 / 6.0, 1e-12);
    CHECK(conductorResistanceOhms(10.0, 0.0) == 0.0);
    CHECK_NEAR(adiabaticSectionMm2(1000.0, 0.4), 5.498, 0.01);
    CHECK(adiabaticSectionMm2(0.0, 0.4) == 0.0);
    CHECK_NEAR(prospectiveTouchVoltageV(20.0, 5.0, 0.9), 10.0, 1e-9);
    CHECK_NEAR(prospectiveTouchVoltageV(20.0, 5.0, 1.0), 0.0, 1e-12);
    CHECK_NEAR(prospectiveTouchVoltageV(20.0, 5.0, 2.0), 0.0, 1e-12);  // clamped
    CHECK_NEAR(loopCurrentA(0.5, 10.0), 0.05, 1e-12);
    CHECK(loopCurrentA(0.5, 0.0) == 0.0);
    CHECK(loopRisk(0.005) == LoopRisk::Negligible);
    CHECK(loopRisk(0.05) == LoopRisk::Low);
    CHECK(loopRisk(0.5) == LoopRisk::High);
    CHECK(loopRisk(5.0) == LoopRisk::Severe);
    CHECK(std::string(loopRiskName(LoopRisk::Severe)) == "severe");
    CHECK(std::string(groundVerdictName(GroundVerdict::Unsafe)) == "unsafe");

    const auto a = node("a", 2.0);
    const auto b = node("b", 22.0, false);
    CHECK_NEAR(pairPotentialDifferenceV(a, b, 0.5), 10.0, 1e-9);
    auto bBonded = b;
    bBonded.bondedToMain = true;
    CHECK_NEAR(pairPotentialDifferenceV(a, bBonded, 0.5), 1.0, 1e-9);
    auto bIsolated = b;
    bIsolated.isolatedInterface = true;
    CHECK(pairPotentialDifferenceV(a, bIsolated, 0.5) == 0.0);
}

static void testGroundPlan() {
    GroundPlan plan;
    std::string err;
    CHECK(plan.addNode(node("main", 10.0)));
    CHECK(plan.addNode(node("stage-left", 10.0)));
    CHECK(!plan.addNode(node("main", 5.0), &err));
    CHECK(!plan.addNode(node("Bad Id!", 5.0)));
    CHECK_NEAR(plan.equivalentResistanceOhms(), 5.0, 1e-12);
    CHECK(plan.worstNodeId().has_value());
    CHECK(plan.maxBondResistanceOhms() > 0.0);
    const auto sound = plan.evaluate();
    CHECK(sound.verdict == GroundVerdict::Sound);
    CHECK(sound.issues.empty());
    CHECK_NEAR(sound.touchVoltageV, 10.0, 1e-9);
    CHECK_NEAR(sound.bondedOhms, 5.0, 1e-12);
    CHECK(plan.summary().find("verdict sound") != std::string::npos);
    CHECK(plan.toCsv().find("main,10.00,1") != std::string::npos);

    GroundPlan marginal;
    CHECK(marginal.addNode(node("only", 15.0)));
    const auto margEv = marginal.evaluate();
    CHECK(margEv.verdict == GroundVerdict::Marginal);
    CHECK(hasIssue(margEv.issues, "ground.earth-above-target"));

    GroundPlan unsafe;
    auto big = node("only", 100.0);
    big.bondMm2 = 16.0;
    CHECK(unsafe.addNode(big));
    const auto unsafeEv = unsafe.evaluate();
    CHECK(unsafeEv.verdict == GroundVerdict::Unsafe);
    CHECK(hasIssue(unsafeEv.issues, "ground.touch-voltage"));
    CHECK(hasIssue(unsafeEv.issues, "ground.earth-high"));

    GroundPlan poor;
    auto crit = node("foh", 5.0, false);
    crit.critical = true;
    CHECK(poor.addNode(crit));
    const auto poorEv = poor.evaluate();
    CHECK(poorEv.verdict == GroundVerdict::Poor);
    CHECK(poorEv.unbondedCritical == 1);
    CHECK(hasIssue(poorEv.issues, "ground.unbonded-critical"));
    const auto bonded = poor.withAllBonded();
    CHECK(bonded.evaluate().unbondedCritical == 0);
    CHECK(poor.evaluate().unbondedCritical == 1);  // original unchanged

    GroundPlan loop;
    CHECK(loop.addNode(node("a", 2.0)));
    CHECK(loop.addNode(node("b", 22.0, false)));
    const auto loopEv = loop.evaluate();
    CHECK_NEAR(loopEv.maxLoopVoltageV, 10.0, 1e-9);
    CHECK(hasIssue(loopEv.issues, "ground.loop-voltage"));
    CHECK(hasIssue(loopEv.issues, "ground.unbonded"));

    GroundPlan undersized;
    auto thin = node("thin", 5.0);
    thin.bondMm2 = 1.5;  // below the 5.5 mm2 adiabatic minimum
    CHECK(undersized.addNode(thin));
    CHECK(hasIssue(undersized.validate(), "ground.bond-undersized"));

    GroundPlan bad;
    CHECK(bad.addNode(node("zero", 0.0)));
    CHECK(hasIssue(bad.validate(), "ground.bad-resistance"));

    GroundPlan empty;
    CHECK(empty.evaluate().verdict == GroundVerdict::Poor);
    CHECK(hasIssue(empty.validate(), "ground.empty-plan"));
    CHECK(!empty.worstNodeId().has_value());
    CHECK(plan.removeNode("main"));
    CHECK(!plan.removeNode("main"));
    CHECK(plan.findNode("stage-left") != nullptr);
}

// ---------------- reliability ----------------
static ReliabilityComponent component(const char* id, double mtbf, int spares = 1) {
    ReliabilityComponent c;
    c.id = id;
    c.mtbfHours = mtbf;
    c.spares = spares;
    return c;
}

static void testReliabilityArithmetic() {
    CHECK_NEAR(availability(9900.0, 100.0), 0.99, 1e-12);
    CHECK(availability(0.0, 100.0) == 0.0);
    CHECK(availability(1000.0, 0.0) == 1.0);
    CHECK_NEAR(failureRatePerHour(1000.0), 0.001, 1e-12);
    CHECK(failureRatePerHour(0.0) == 0.0);
    CHECK_NEAR(missionReliability(50000.0, 4.0), std::exp(-4.0 / 50000.0), 1e-12);
    CHECK(missionReliability(50000.0, 0.0) == 1.0);
    CHECK(missionReliability(0.0, 4.0) == 0.0);
    CHECK_NEAR(expectedFailures(10, 100.0, 1000.0), 1.0, 1e-12);
    CHECK(expectedFailures(0, 100.0, 1000.0) == 0.0);
    CHECK_NEAR(downtimeHoursPerYear(0.99), 87.6, 1e-9);
    CHECK_NEAR(downtimeHoursPerYear(1.0), 0.0, 1e-12);

    CHECK_NEAR(seriesReliability({0.9, 0.9}), 0.81, 1e-12);
    CHECK(seriesReliability({}) == 1.0);
    CHECK_NEAR(parallelReliability({0.9, 0.9}), 0.99, 1e-12);
    CHECK(parallelReliability({}) == 0.0);
    CHECK_NEAR(kOutOfNReliability(2, {0.9, 0.9, 0.9}), 0.972, 1e-12);
    CHECK_NEAR(kOutOfNReliability(3, {0.9, 0.9, 0.9}), 0.729, 1e-12);
    CHECK_NEAR(kOutOfNReliability(1, {0.9, 0.9, 0.9}), 0.999, 1e-12);
    CHECK(kOutOfNReliability(0, {0.1}) == 1.0);
    CHECK(kOutOfNReliability(4, {0.9, 0.9}) == 0.0);
    // Heterogeneous: P(>=1 of {1, 0}) = 1, P(>=2) = 0.
    CHECK_NEAR(kOutOfNReliability(1, {1.0, 0.0}), 1.0, 1e-12);
    CHECK_NEAR(kOutOfNReliability(2, {1.0, 0.0}), 0.0, 1e-12);
    CHECK_NEAR(redundantPairReliability(0.9, 0.9, 1.0), 0.99, 1e-12);
    CHECK_NEAR(redundantPairReliability(0.9, 0.9, 0.8), 0.972, 1e-12);
    CHECK_NEAR(redundantPairReliability(0.9, 0.9, 0.0), 0.9, 1e-12);

    CHECK_NEAR(poissonCdf(0, 1.0), std::exp(-1.0), 1e-12);
    CHECK_NEAR(poissonCdf(2, 1.0), 0.9197, 1e-4);
    CHECK(poissonCdf(-1, 1.0) == 0.0);
    CHECK(poissonCdf(0, 0.0) == 1.0);
    CHECK_NEAR(stockoutProbability(2.0, 0), 1.0 - std::exp(-2.0), 1e-12);
    CHECK(stockoutProbability(0.0, 0) == 0.0);
    CHECK(requiredSpares(0.0) == 0);
    CHECK(requiredSpares(1.0, 0.95) == 3);
    CHECK(requiredSpares(1.0, 0.50) == 1);
    CHECK(requiredSpares(10.0, 0.95) > requiredSpares(1.0, 0.95));
    CHECK(std::string(reliabilityVerdictName(ReliabilityVerdict::Fragile)) == "fragile");
}

static void testReliabilityPlan() {
    ReliabilityPlan plan;
    std::string err;
    CHECK(plan.addComponent(component("console", 50000.0)));
    auto nodes = component("node", 20000.0);
    nodes.quantity = 2;
    CHECK(plan.addComponent(nodes));
    CHECK(!plan.addComponent(component("console", 1000.0), &err));
    CHECK(!plan.addComponent(component("Bad Id!", 1000.0)));
    const auto ev = plan.evaluate(4.0);
    CHECK(ev.verdict == ReliabilityVerdict::Robust);
    CHECK_NEAR(ev.missionReliability, std::exp(-0.00048), 1e-9);
    CHECK(ev.weakestComponentId.value_or("") == "node");
    CHECK(ev.expectedFailures > 0.0);
    CHECK(ev.downtimeHoursPerYear > 0.0);
    CHECK(plan.summary().find("verdict robust") != std::string::npos);
    CHECK(plan.toCsv().find("console,50000") != std::string::npos);
    CHECK(plan.validate().empty());

    // Non-critical components do not enter the series composition.
    auto terrible = component("decoration", 10.0, 0);
    terrible.critical = false;
    CHECK(plan.addComponent(terrible));
    CHECK_NEAR(plan.evaluate(4.0).missionReliability, ev.missionReliability, 1e-12);
    CHECK(plan.removeComponent("decoration"));
    CHECK(!plan.removeComponent("decoration"));

    // No spare -> restock wait inflates effective MTTR and downtime.
    const auto withSpare = component("x", 10000.0, 1);
    const auto noSpare = component("x", 10000.0, 0);
    CHECK_NEAR(ReliabilityPlan::effectiveMttrHours(withSpare), 4.0, 1e-12);
    CHECK_NEAR(ReliabilityPlan::effectiveMttrHours(noSpare), 76.0, 1e-12);
    ReliabilityPlan bare;
    CHECK(bare.addComponent(noSpare));
    CHECK(hasIssue(bare.validate(), "reliability.no-spare"));
    CHECK(hasIssue(bare.evaluate(4.0).issues,
                   "reliability.availability-below-target"));

    ReliabilityPlan fragile;
    CHECK(fragile.addComponent(component("old-dimmer", 40.0, 0)));
    const auto fragileEv = fragile.evaluate(4.0);
    CHECK(fragileEv.verdict == ReliabilityVerdict::Fragile);
    CHECK(hasIssue(fragileEv.issues, "reliability.low-mtbf"));

    ReliabilityPlan doomed;
    CHECK(doomed.addComponent(component("dying", 10.0)));
    const auto doomedEv = doomed.evaluate(4.0);
    CHECK(doomedEv.verdict == ReliabilityVerdict::Unacceptable);
    CHECK(hasIssue(doomedEv.issues, "reliability.mission-risk"));

    // Spares: 10 units, MTBF 1000 h, 100 h window -> mean 1 failure.
    ReliabilityPlan fleet;
    auto fixtures = component("wash", 1000.0, 0);
    fixtures.quantity = 10;
    CHECK(fleet.addComponent(fixtures));
    const auto recs = fleet.recommendSpares(100.0, 0.95);
    CHECK(recs.size() == 1);
    CHECK_NEAR(recs[0].meanFailures, 1.0, 1e-12);
    CHECK(recs[0].recommendedSpares == 3);
    CHECK(recs[0].stockoutNow > 0.6);
    CHECK(recs[0].stockoutRecommended < 0.05);
    CHECK(fleet.applySpareRecommendations(recs) == 1);
    CHECK(fleet.findComponent("wash")->spares == 3);
    CHECK(fleet.applySpareRecommendations(recs) == 0);

    const auto scaled = plan.withMtbfScale(2.0);
    CHECK(scaled.evaluate(4.0).missionReliability > ev.missionReliability);
    CHECK_NEAR(plan.evaluate(4.0).missionReliability, ev.missionReliability, 1e-12);

    ReliabilityPlan bad;
    auto badC = component("bad", -5.0, -1);
    badC.quantity = 0;
    CHECK(bad.addComponent(badC));
    const auto badIssues = bad.validate();
    CHECK(hasIssue(badIssues, "reliability.bad-mtbf"));
    CHECK(hasIssue(badIssues, "reliability.bad-quantity"));
    CHECK(hasIssue(badIssues, "reliability.bad-spares"));

    ReliabilityPlan empty;
    const auto emptyEv = empty.evaluate(4.0);
    CHECK(emptyEv.missionReliability == 1.0);
    CHECK(hasIssue(emptyEv.issues, "reliability.empty-plan"));
    CHECK(!emptyEv.weakestComponentId.has_value());
}

int main() {
    testSignalArithmetic();
    testSegmentEvaluation();
    testSignalPlan();
    testGroundArithmetic();
    testGroundPlan();
    testReliabilityArithmetic();
    testReliabilityPlan();
    std::printf("hal10: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
