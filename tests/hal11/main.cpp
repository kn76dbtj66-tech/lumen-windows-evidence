// LUMEN hal11 tests: EMC segregation, fibre links, power quality.
// Planning/arithmetic data only -- no device, socket, transceiver,
// mains measurement, transmit, or output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal11/hal11.hpp"

using namespace lumen::hal11;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// ---------------- EMC ----------------
static void testEmcArithmetic() {
    CHECK_NEAR(separationAttenuationDb(1.0), 0.0, 1e-12);
    CHECK_NEAR(separationAttenuationDb(10.0), 20.0, 1e-9);
    CHECK_NEAR(separationAttenuationDb(0.1), -20.0, 1e-9);
    CHECK(separationAttenuationDb(0.0) == 0.0);
    CHECK(separationAttenuationDb(-1.0) == 0.0);
    CHECK_NEAR(requiredSeparationM(20.0), 10.0, 1e-9);
    CHECK_NEAR(requiredSeparationM(0.0), 1.0, 1e-12);
    CHECK_NEAR(separationAttenuationDb(requiredSeparationM(13.0)), 13.0, 1e-9);
    CHECK(shieldEffectivenessDb(0.0) == 0.0);
    CHECK_NEAR(shieldEffectivenessDb(0.9), 20.0, 1e-9);
    CHECK_NEAR(shieldEffectivenessDb(0.99), 40.0, 1e-9);
    CHECK_NEAR(shieldEffectivenessDb(0.999), 60.0, 1e-9);
    CHECK(shieldEffectivenessDb(1.0) <= 120.0);
    CHECK(ferriteInsertionLossDb(0.0) == 0.0);
    CHECK_NEAR(ferriteInsertionLossDb(300.0), 12.0412, 1e-3);  // 400/100
    CHECK_NEAR(ferriteInsertionLossDb(100.0), 6.0206, 1e-3);
    CHECK_NEAR(commonModeVoltageV(5.0, 0.02), 0.1, 1e-12);
    CHECK_NEAR(commonModeVoltageV(5.0, 2.0), 5.0, 1e-12);  // clamped
    CHECK(commonModeVoltageV(5.0, std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK(parallelRunPenaltyDb(10.0) == 0.0);
    CHECK(parallelRunPenaltyDb(5.0) == 0.0);
    CHECK_NEAR(parallelRunPenaltyDb(100.0), 10.0, 1e-9);
    CHECK(std::string(cableRoleName(CableRole::Dmx)) == "dmx");
    CHECK_NEAR(recommendedSeparationM(CableRole::Power, CableRole::Dmx), 0.30, 1e-12);
    CHECK_NEAR(recommendedSeparationM(CableRole::Power, CableRole::Network), 0.20, 1e-12);
    CHECK(recommendedSeparationM(CableRole::Dmx, CableRole::Dmx) <
          recommendedSeparationM(CableRole::Power, CableRole::Dmx));
    CHECK(std::string(emcVerdictName(EmcVerdict::Hostile)) == "hostile");
}

static EmcRun goodRun(const char* id) {
    EmcRun r;
    r.id = id;
    r.separationM = 2.0;
    r.shieldCoverage = 0.99;
    r.shieldBondedBothEnds = true;
    r.ferriteOhms = 300.0;
    return r;
}

static void testEmcEvaluation() {
    const auto good = evaluateRun(goodRun("foh-dmx"));
    CHECK(good.verdict == EmcVerdict::Quiet);
    CHECK(good.marginDb >= 10.0);
    CHECK(good.issues.empty());
    CHECK_NEAR(good.shieldDb, 40.0, 1e-9);
    CHECK_NEAR(good.twistDb, 20.0, 1e-12);

    EmcRun bare;  // defaults: 0.3 m from 16 A power, unshielded
    bare.id = "bare";
    const auto bareEv = evaluateRun(bare);
    CHECK(bareEv.verdict == EmcVerdict::Hostile);
    CHECK(hasIssue(bareEv.issues, "emc.hostile-margin"));
    CHECK(!hasIssue(bareEv.issues, "emc.separation-low"));  // exactly at 0.30 m

    auto close = goodRun("close");
    close.separationM = 0.05;
    close.critical = true;
    const auto closeEv = evaluateRun(close);
    CHECK(hasIssue(closeEv.issues, "emc.separation-low"));
    CHECK(closeEv.marginDb < good.marginDb);

    auto oneEnd = goodRun("one-end");
    oneEnd.shieldBondedBothEnds = false;
    const auto oneEndEv = evaluateRun(oneEnd);
    CHECK_NEAR(oneEndEv.shieldDb, 20.0, 1e-9);
    CHECK(hasIssue(oneEndEv.issues, "emc.shield-one-end"));

    auto untwisted = goodRun("untwisted");
    untwisted.twistedPair = false;
    const auto untwistedEv = evaluateRun(untwisted);
    CHECK(untwistedEv.twistDb == 0.0);
    CHECK(hasIssue(untwistedEv.issues, "emc.untwisted-pair"));

    auto longParallel = bare;
    longParallel.id = "long";
    longParallel.parallelLengthM = 50.0;
    CHECK(hasIssue(evaluateRun(longParallel).issues, "emc.unshielded-long-parallel"));
    CHECK(evaluateRun(longParallel).parallelPenaltyDb > 0.0);

    auto bad = goodRun("bad");
    bad.separationM = -1.0;
    CHECK(hasIssue(evaluateRun(bad).issues, "emc.bad-separation"));

    // Relaxing the required margin moves the same run up the verdict scale.
    EmcTargets lax;
    lax.requiredMarginDb = -30.0;
    CHECK(evaluateRun(bare, lax).verdict == EmcVerdict::Quiet);
}

static void testEmcPlan() {
    EmcPlan plan;
    std::string err;
    CHECK(plan.addRun(goodRun("run-a")));
    EmcRun bare;
    bare.id = "run-b";
    CHECK(plan.addRun(bare));
    CHECK(!plan.addRun(goodRun("run-a"), &err));
    CHECK(!err.empty());
    CHECK(!plan.addRun(goodRun("Bad Id!")));
    CHECK(plan.runs().size() == 2);
    CHECK(plan.findRun("run-b") != nullptr);
    CHECK(plan.findRun("nope") == nullptr);
    CHECK(plan.worstRunId() == "run-b");
    CHECK(plan.countVerdict(EmcVerdict::Hostile) == 1);
    CHECK(plan.countVerdict(EmcVerdict::Quiet) == 1);
    CHECK(plan.validate().empty());

    const auto shielded = plan.withShielding();
    CHECK(shielded.countVerdict(EmcVerdict::Hostile) == 0);
    CHECK(plan.countVerdict(EmcVerdict::Hostile) == 1);  // original unchanged
    const auto rerouted = plan.withMinSeparation(5.0);
    CHECK(rerouted.findRun("run-b")->separationM == 5.0);
    CHECK(plan.findRun("run-b")->separationM == 0.3);

    CHECK(plan.summary().find("run-b") != std::string::npos);
    CHECK(plan.toCsv().find("id,victim,aggressor") == 0);
    CHECK(plan.toCsv().find("run-a,dmx,power") != std::string::npos);
    CHECK(plan.removeRun("run-b"));
    CHECK(!plan.removeRun("run-b"));
    CHECK(EmcPlan().worstRunId().empty());

    EmcPlan invalid;
    auto bad = goodRun("bad");
    bad.shieldCoverage = 1.5;
    bad.parallelLengthM = 0.0;
    CHECK(invalid.addRun(bad));
    CHECK(hasIssue(invalid.validate(), "emc.bad-shield-coverage"));
    CHECK(hasIssue(invalid.validate(), "emc.bad-parallel-length"));
}

// ---------------- fibre ----------------
static void testFibreArithmetic() {
    CHECK(std::string(fibreKindName(FibreKind::Os2)) == "os2");
    CHECK(isMultimode(FibreKind::Om4));
    CHECK(!isMultimode(FibreKind::Os2));
    CHECK_NEAR(attenuationDbPerKm(FibreKind::Om4, 850), 3.0, 1e-12);
    CHECK_NEAR(attenuationDbPerKm(FibreKind::Om4, 1300), 1.0, 1e-12);
    CHECK_NEAR(attenuationDbPerKm(FibreKind::Os2, 1310), 0.35, 1e-12);
    CHECK_NEAR(attenuationDbPerKm(FibreKind::Os2, 1550), 0.22, 1e-12);
    CHECK(attenuationDbPerKm(FibreKind::Os2, 850) > attenuationDbPerKm(FibreKind::Os2, 1310));
    CHECK_NEAR(modalBandwidthMhzKm(FibreKind::Om3), 2000.0, 1e-9);
    CHECK(modalBandwidthMhzKm(FibreKind::Os2) == 0.0);
    CHECK_NEAR(linkLossDb(FibreKind::Om4, 850, 100.0, 2, 0), 1.3, 1e-9);
    CHECK_NEAR(linkLossDb(FibreKind::Om4, 850, 100.0, 2, 0, true), 4.3, 1e-9);
    CHECK_NEAR(linkLossDb(FibreKind::Os2, 1310, 1000.0, 2, 4), 0.35 + 1.0 + 0.4, 1e-9);
    CHECK(linkLossDb(FibreKind::Om4, 850, -5.0, -1, -1) == 0.0);
    CHECK_NEAR(opticalMarginDb(-4.0, 1.3, -14.0), 8.7, 1e-9);
    // 10 dB budget, 1 dB fixed, OM4@850 3 dB/km -> 3 km.
    CHECK_NEAR(maxLengthM(FibreKind::Om4, 850, 10.0, 2, 0), 3000.0, 1e-6);
    CHECK(maxLengthM(FibreKind::Om4, 850, 0.5, 2, 0) == 0.0);  // fixed loss busts it
    CHECK(maxLengthM(FibreKind::Os2, 1310, 10.0, 2, 0) >
          maxLengthM(FibreKind::Om4, 850, 10.0, 2, 0));
    CHECK_NEAR(propagationDelayNs(100.0), 490.3, 0.5);
    CHECK(propagationDelayNs(0.0) == 0.0);
    CHECK_NEAR(dispersionSpreadPs(FibreKind::Os2, 1550, 10000.0), 170.0, 1e-9);
    CHECK(dispersionSpreadPs(FibreKind::Os2, 1310, 10000.0) <
          dispersionSpreadPs(FibreKind::Os2, 1550, 10000.0));
    CHECK_NEAR(availableBandwidthMhz(FibreKind::Om4, 100.0), 47000.0, 1e-6);
    CHECK(std::isinf(availableBandwidthMhz(FibreKind::Os2, 100.0)));
    CHECK(std::string(fibreVerdictName(FibreVerdict::Blind)) == "blind");
}

static void testFibreEvaluation() {
    FibreLink link;
    link.id = "foh-fibre";
    const auto healthy = evaluateLink(link);
    CHECK(healthy.verdict == FibreVerdict::Healthy);
    CHECK(healthy.issues.empty());
    CHECK_NEAR(healthy.lossDb, 1.3, 1e-9);
    CHECK_NEAR(healthy.receivedDbm, -5.3, 1e-9);
    CHECK_NEAR(healthy.marginDb, 8.7, 1e-9);
    CHECK(healthy.overloadHeadroomDb > 0.0);

    auto dirty = link;
    dirty.id = "dirty";
    dirty.dirtyConnectors = true;
    dirty.lengthM = 400.0;
    const auto dirtyEv = evaluateLink(dirty);
    CHECK(hasIssue(dirtyEv.issues, "fibre.dirty-connectors"));
    CHECK(dirtyEv.marginDb < healthy.marginDb);

    auto thin = link;
    thin.id = "thin";
    thin.lengthM = 2500.0;  // loss 7.5+1, margin 1.5 dB
    const auto thinEv = evaluateLink(thin);
    CHECK(thinEv.verdict == FibreVerdict::Tight);
    CHECK(hasIssue(thinEv.issues, "fibre.margin-thin"));

    auto blind = link;
    blind.id = "blind";
    blind.kind = FibreKind::Os2;
    blind.wavelengthNm = 1310;
    blind.lengthM = 50000.0;
    const auto blindEv = evaluateLink(blind);
    CHECK(blindEv.verdict == FibreVerdict::Blind);
    CHECK(hasIssue(blindEv.issues, "fibre.blind"));

    auto overloaded = link;
    overloaded.id = "hot";
    overloaded.lengthM = 10.0;
    overloaded.txPowerDbm = 2.0;
    const auto hotEv = evaluateLink(overloaded);
    CHECK(hotEv.verdict == FibreVerdict::Failing);
    CHECK(hasIssue(hotEv.issues, "fibre.receiver-overload"));

    auto bwShort = link;
    bwShort.id = "bw";
    bwShort.kind = FibreKind::Om3;
    bwShort.lengthM = 500.0;
    bwShort.dataRateGbps = 10.0;
    const auto bwEv = evaluateLink(bwShort);
    CHECK(bwEv.verdict == FibreVerdict::Failing);
    CHECK(hasIssue(bwEv.issues, "fibre.bandwidth-short"));
    CHECK_NEAR(bwEv.requiredBandwidthMhz, 7000.0, 1e-9);

    auto offWindow = link;
    offWindow.id = "off";
    offWindow.kind = FibreKind::Os2;
    offWindow.wavelengthNm = 850;
    CHECK(hasIssue(evaluateLink(offWindow).issues, "fibre.off-window"));

    auto bad = link;
    bad.id = "bad";
    bad.lengthM = 0.0;
    CHECK(hasIssue(evaluateLink(bad).issues, "fibre.bad-length"));
}

static void testFibrePlan() {
    FibrePlan plan;
    std::string err;
    FibreLink a;
    a.id = "link-a";
    FibreLink b;
    b.id = "link-b";
    b.lengthM = 50000.0;
    b.kind = FibreKind::Os2;
    b.wavelengthNm = 1310;
    b.dirtyConnectors = true;
    CHECK(plan.addLink(a));
    CHECK(plan.addLink(b));
    CHECK(!plan.addLink(a, &err));
    FibreLink badId; badId.id = "Bad Id!";
    CHECK(!plan.addLink(badId));
    CHECK(plan.findLink("link-a") != nullptr);
    CHECK(plan.worstLinkId() == "link-b");
    CHECK_NEAR(plan.totalLengthM(), 50100.0, 1e-9);
    CHECK(plan.countVerdict(FibreVerdict::Healthy) == 1);
    CHECK(plan.countVerdict(FibreVerdict::Blind) == 1);
    CHECK(plan.validate().empty());

    const auto cleaned = plan.withCleanConnectors();
    CHECK(cleaned.evaluateAll()[1].marginDb > plan.evaluateAll()[1].marginDb);
    CHECK(plan.findLink("link-b")->dirtyConnectors);  // original unchanged
    const auto singleMode = plan.withKind(FibreKind::Os2);
    CHECK(singleMode.findLink("link-a")->wavelengthNm == 1310);
    const auto multiMode = plan.withKind(FibreKind::Om4);
    CHECK(multiMode.findLink("link-b")->wavelengthNm == 850);

    CHECK(plan.summary().find("link-b") != std::string::npos);
    CHECK(plan.toCsv().find("id,kind,wavelength_nm") == 0);
    CHECK(plan.toCsv().find("link-a,om4,850") != std::string::npos);
    CHECK(plan.removeLink("link-b"));
    CHECK(!plan.removeLink("link-b"));
    CHECK(FibrePlan().worstLinkId().empty());

    FibrePlan invalid;
    FibreLink bad;
    bad.id = "bad";
    bad.connectors = -1;
    bad.rxOverloadDbm = -20.0;
    CHECK(invalid.addLink(bad));
    CHECK(hasIssue(invalid.validate(), "fibre.bad-counts"));
    CHECK(hasIssue(invalid.validate(), "fibre.bad-receiver-range"));
}

// ---------------- power quality ----------------
static void testPqArithmetic() {
    const std::vector<Harmonic> h{{3, 0.30}, {5, 0.20}};
    CHECK_NEAR(thdFraction(h), std::sqrt(0.13), 1e-12);
    CHECK_NEAR(thdPercent(h), 36.0555, 1e-3);
    CHECK(thdFraction({}) == 0.0);
    CHECK(thdFraction({{1, 0.5}, {3, -0.2}}) == 0.0);  // invalid ignored
    CHECK_NEAR(distortionPowerFactor(0.0), 1.0, 1e-12);
    CHECK_NEAR(distortionPowerFactor(0.75), 0.8, 1e-12);  // 1/1.25
    CHECK_NEAR(truePowerFactor(0.95, 0.0), 0.95, 1e-12);
    CHECK(truePowerFactor(0.95, thdFraction(h)) < 0.95);
    CHECK_NEAR(rmsCurrentA(16.0, h), 16.0 * std::sqrt(1.13), 1e-9);
    CHECK(rmsCurrentA(0.0, h) == 0.0);
    CHECK_NEAR(triplenFraction(h), 0.30, 1e-12);
    CHECK_NEAR(triplenFraction({{9, 0.1}, {5, 0.4}, {15, 0.05}}),
               std::sqrt(0.0125), 1e-12);
    CHECK(triplenFraction({{6, 0.5}}) == 0.0);  // even multiple: not triplen
    // Balanced 3-phase: neutral = 3 * 16 * 0.30 = 14.4 A.
    CHECK_NEAR(neutralCurrentA(16.0, h, 3), 14.4, 1e-9);
    CHECK(neutralCurrentA(16.0, h, 3, 0.2) > 14.4);
    CHECK_NEAR(neutralCurrentA(16.0, h, 1), rmsCurrentA(16.0, h), 1e-12);
    CHECK_NEAR(crestFactor(22.627, 16.0), 1.4142, 1e-3);
    CHECK(crestFactor(10.0, 0.0) == 0.0);
    CHECK_NEAR(inrushPeakA(230.0, 1.0), 325.27, 0.01);
    CHECK(inrushPeakA(230.0, 0.0) == 0.0);
    CHECK_NEAR(sagRetainedPercent(230.0, 161.0), 70.0, 1e-9);
    CHECK_NEAR(correctionKvar(100.0, 0.8, 0.95), 42.13, 0.05);
    CHECK(correctionKvar(100.0, 0.95, 0.9) == 0.0);
    CHECK(correctionKvar(100.0, 0.95, 0.95) == 0.0);
    CHECK_NEAR(apparentKva(80.0, 0.8), 100.0, 1e-9);
    CHECK_NEAR(currentPenaltyFraction(0.8), 0.25, 1e-12);
    CHECK(std::string(pqVerdictName(PqVerdict::Dirty)) == "dirty");
}

static PqLoad dirtyLoad(const char* id) {
    PqLoad l;
    l.id = id;
    l.harmonics = {{3, 0.30}, {5, 0.20}};
    return l;
}

static void testPqEvaluation() {
    PqLoad clean;
    clean.id = "clean";
    clean.harmonics = {{5, 0.05}};
    clean.displacementPf = 0.99;
    const auto cleanEv = evaluateLoad(clean);
    CHECK(cleanEv.verdict == PqVerdict::Clean);
    CHECK(cleanEv.issues.empty());
    CHECK_NEAR(cleanEv.thdPercent, 5.0, 1e-9);
    CHECK_NEAR(cleanEv.crest, std::sqrt(2.0), 1e-9);

    const auto dirtyEv = evaluateLoad(dirtyLoad("dimmer-rack"));
    CHECK(dirtyEv.verdict == PqVerdict::Hostile);  // THD 36% > 2x target
    CHECK(hasIssue(dirtyEv.issues, "pq.thd-high"));
    CHECK(hasIssue(dirtyEv.issues, "pq.pf-low"));
    CHECK_NEAR(dirtyEv.neutralA, 14.4, 1e-9);
    CHECK(dirtyEv.neutralRatio < 1.0);

    PqLoad triplen;
    triplen.id = "led-wall";
    triplen.harmonics = {{3, 0.50}};
    const auto triplenEv = evaluateLoad(triplen);
    CHECK_NEAR(triplenEv.neutralA, 24.0, 1e-9);
    CHECK(triplenEv.neutralRatio > 1.0);
    CHECK(hasIssue(triplenEv.issues, "pq.neutral-overload"));

    PqLoad spiky = clean;
    spiky.id = "spiky";
    spiky.peakCurrentA = 48.0;
    spiky.inrushMultiple = 20.0;
    const auto spikyEv = evaluateLoad(spiky);
    CHECK(spikyEv.crest > 2.0);
    CHECK(hasIssue(spikyEv.issues, "pq.crest-high"));
    CHECK(hasIssue(spikyEv.issues, "pq.inrush-high"));
    CHECK_NEAR(spikyEv.inrushPeakA, 16.0 * std::sqrt(2.0) * 20.0, 1e-9);

    PqLoad bad;
    bad.id = "bad";
    bad.fundamentalA = 0.0;
    bad.phases = 2;
    const auto badEv = evaluateLoad(bad);
    CHECK(hasIssue(badEv.issues, "pq.bad-fundamental"));
    CHECK(hasIssue(badEv.issues, "pq.bad-phases"));
}

static void testPqPlan() {
    PowerQualityPlan plan;
    std::string err;
    PqLoad clean;
    clean.id = "clean";
    clean.harmonics = {{5, 0.05}};
    clean.displacementPf = 0.99;
    clean.imbalanceFraction = 0.1;
    CHECK(plan.addLoad(clean));
    CHECK(plan.addLoad(dirtyLoad("dirty")));
    CHECK(!plan.addLoad(clean, &err));
    PqLoad badId; badId.id = "Bad Id!";
    CHECK(!plan.addLoad(badId));
    CHECK(plan.findLoad("dirty") != nullptr);
    CHECK(plan.findLoad("nope") == nullptr);
    CHECK(plan.validate().empty());
    CHECK(plan.countVerdict(PqVerdict::Clean) == 1);
    CHECK(plan.countVerdict(PqVerdict::Hostile) == 1);

    const auto agg = plan.aggregate();
    CHECK_NEAR(agg.totalFundamentalA, 32.0, 1e-9);
    CHECK(agg.aggregateThdPercent > 5.0 && agg.aggregateThdPercent < 36.1);
    CHECK(agg.totalNeutralA > 14.4);
    CHECK(agg.dirtiestLoadId == "dirty");
    CHECK(agg.worstTruePf < 0.9);
    CHECK(plan.planCorrectionKvar(100.0) > 0.0);
    CHECK(PowerQualityPlan().aggregate().dirtiestLoadId.empty());

    const auto filtered = plan.withFilters(0.2);
    CHECK(filtered.countVerdict(PqVerdict::Hostile) == 0);
    CHECK(filtered.aggregate().aggregateThdPercent < agg.aggregateThdPercent);
    CHECK(plan.countVerdict(PqVerdict::Hostile) == 1);  // original unchanged

    CHECK(plan.summary().find("dirty") != std::string::npos);
    CHECK(plan.toCsv().find("id,phases,fundamental_a") == 0);
    CHECK(plan.toCsv().find("clean,3,16.00") != std::string::npos);
    CHECK(plan.removeLoad("dirty"));
    CHECK(!plan.removeLoad("dirty"));

    PowerQualityPlan invalid;
    PqLoad bad;
    bad.id = "bad";
    bad.displacementPf = 1.5;
    bad.harmonics = {{1, 0.5}};
    CHECK(invalid.addLoad(bad));
    CHECK(hasIssue(invalid.validate(), "pq.bad-displacement-pf"));
    CHECK(hasIssue(invalid.validate(), "pq.bad-harmonic"));
}

int main() {
    testEmcArithmetic();
    testEmcEvaluation();
    testEmcPlan();
    testFibreArithmetic();
    testFibreEvaluation();
    testFibrePlan();
    testPqArithmetic();
    testPqEvaluation();
    testPqPlan();
    std::printf("hal11: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
