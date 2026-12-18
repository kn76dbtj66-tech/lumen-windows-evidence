// LUMEN hal20 tests: corrosion/galvanic life, column buckling and
// SDOF vibration isolation planning. Planning/arithmetic data only
// -- nothing coated/isolated/braced/mounted/shaken, no device or
// socket, no transmit, no output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal20/hal20.hpp"

using namespace lumen::hal20;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v,
                     const char* code) {
    for (const auto& i : v)
        if (i.code == code) return true;
    return false;
}
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

// ---------------- Corrosion ----------------
static void testCorrosionArithmetic() {
    CHECK_NEAR(galvanicPotentialV(Metal::Zinc), -1.03, 1e-12);
    CHECK_NEAR(galvanicPotentialV(Metal::Graphite), 0.20, 1e-12);
    CHECK(std::string(metalName(Metal::StainlessSteel)) == "stainless-steel");
    // Aluminium anode against passive stainless: 0.71 V driving.
    CHECK_NEAR(galvanicDeltaV(Metal::Aluminium, Metal::StainlessSteel), 0.71,
               1e-12);
    CHECK_NEAR(galvanicDeltaV(Metal::Copper, Metal::Steel), -0.25, 1e-12);
    CHECK(galvanicDeltaV(Metal::Steel, Metal::Steel) == 0.0);
    CHECK_NEAR(galvanicCurrentA(0.42, 10.0), 0.042, 1e-12);
    CHECK(galvanicCurrentA(0.42, 0.0) == 0.0);
    CHECK_NEAR(areaRatio(1.0, 0.01), 100.0, 1e-9);
    CHECK(areaRatio(1.0, 0.0) == 0.0);  // unknown anode area
    CHECK_NEAR(corrosivityRateUmPerYear(Corrosivity::C1), 1.0, 1e-12);
    CHECK_NEAR(corrosivityRateUmPerYear(Corrosivity::C4), 65.0, 1e-12);
    CHECK_NEAR(corrosivityRateUmPerYear(Corrosivity::CX), 450.0, 1e-12);
    CHECK(std::string(corrosivityName(Corrosivity::C5)) == "C5");
    CHECK_NEAR(coatingLifeYears(200.0, 65.0), 3.0769, 0.001);
    CHECK_NEAR(coatingLifeYears(200.0, 65.0, 0.5), 1.5385, 0.001);
    CHECK(coatingLifeYears(200.0, 65.0, 1.5) == 0.0);
    CHECK_NEAR(wallLossMm(65.0, 10.0, 2.0), 1.3, 1e-12);
    CHECK(wallLossMm(65.0, 10.0, 0.5) == 0.0);  // pitting factor < 1
    CHECK_NEAR(remainingLifeYears(2.0, 65.0, 2.0), 15.3846, 0.001);
    CHECK(remainingLifeYears(0.0, 65.0) == 0.0);  // unknown allowance
    CHECK_NEAR(anodeLifeYears(10.0, 0.5, 780.0), 1.5137, 0.001);
    CHECK_NEAR(anodeMassRequiredKg(0.5, 5.0, 780.0), 33.0317, 0.001);
    CHECK(anodeLifeYears(10.0, 0.0, 780.0) == 0.0);  // unknown current
    CHECK_NEAR(inspectionIntervalYears(40.0), 5.0, 1e-12);   // capped
    CHECK_NEAR(inspectionIntervalYears(8.0), 2.0, 1e-12);
    CHECK(inspectionIntervalYears(kNaN) == 0.0);
    CHECK(std::string(corrosionVerdictName(CorrosionVerdict::Sound)) ==
          "sound");
    CHECK(std::string(corrosionVerdictName(CorrosionVerdict::Unsafe)) ==
          "unsafe");
}

static CorrosionPlan goodCorrosion() {
    CorrosionPlan plan;
    CorrosionSpec s;
    s.id = "site-corrosion";
    s.corrosivity = Corrosivity::C3;
    plan.setSpec(s);
    CorrosionItem i;
    i.id = "tower-leg";
    i.anodeMetal = Metal::Steel;
    i.cathodeMetal = Metal::Steel;
    i.anodeAreaM2 = 2.0;
    i.cathodeAreaM2 = 2.0;
    i.coated = true;
    i.coatingThicknessUm = 300.0;   // 300/37 = 8.1 y
    i.corrosionAllowanceMm = 2.0;   // 2000/37 = 54.1 y
    plan.addItem(i);
    return plan;
}

static void testCorrosionPlan() {
    CorrosionPlan plan = goodCorrosion();
    const CorrosionEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == CorrosionVerdict::Sound);
    CHECK(ev.issues.empty());
    CHECK(ev.items == 1);
    CHECK_NEAR(ev.minCoatingLifeYears, 8.108, 0.001);
    CHECK_NEAR(ev.worstRemainingYears, 62.162, 0.001);
    CHECK(ev.maxDeltaV == 0.0);
    CHECK(plan.validate().empty());
    CHECK(plan.summary().find("sound") != std::string::npos);
    CHECK(plan.toCsv().find("tower-leg,steel,steel") != std::string::npos);
    CHECK(plan.findItem("tower-leg") != nullptr);
    CHECK(plan.findItem("nope") == nullptr);

    // Duplicate / invalid adds are rejected, removal works.
    std::string err;
    CorrosionItem dup = *plan.findItem("tower-leg");
    CHECK(!plan.addItem(dup, &err));
    CHECK(!err.empty());
    CorrosionItem bad;
    bad.id = "Bad Id!";
    CHECK(!plan.addItem(bad));
    CorrosionItem neg;
    neg.id = "neg";
    neg.pittingFactor = 0.5;
    CHECK(!plan.addItem(neg));
    CorrosionPlan copy = plan;
    CHECK(copy.removeItem("tower-leg"));
    CHECK(!copy.removeItem("tower-leg"));
    CHECK(copy.evaluate().verdict == CorrosionVerdict::Unsafe);
    CHECK(hasIssue(copy.evaluate().issues, "no-corrosion-items"));

    // Bonded aluminium against stainless, tiny anode: degraded, and
    // isolating the couple in a what-if restores sound.
    CorrosionPlan galv = goodCorrosion();
    CorrosionItem clamp;
    clamp.id = "alu-clamp";
    clamp.anodeMetal = Metal::Aluminium;
    clamp.cathodeMetal = Metal::StainlessSteel;
    clamp.anodeAreaM2 = 0.01;
    clamp.cathodeAreaM2 = 1.0;
    clamp.coated = true;
    clamp.coatingThicknessUm = 300.0;
    clamp.corrosionAllowanceMm = 2.0;
    CHECK(galv.addItem(clamp));
    const CorrosionEvaluation gev = galv.evaluate();
    CHECK(gev.verdict == CorrosionVerdict::Degraded);
    CHECK(hasIssue(gev.issues, "galvanic-delta-high"));
    CHECK(hasIssue(gev.issues, "area-ratio-extreme"));
    CHECK_NEAR(gev.maxDeltaV, 0.71, 1e-12);
    CHECK_NEAR(gev.maxAreaRatio, 100.0, 1e-9);
    CHECK(galv.withIsolated().evaluate().verdict ==
          CorrosionVerdict::Sound);
    CHECK(galv.evaluate().verdict == CorrosionVerdict::Degraded);

    // Swapped anode/cathode naming warns.
    CorrosionPlan swapped = goodCorrosion();
    CorrosionItem sw;
    sw.id = "swapped";
    sw.anodeMetal = Metal::Copper;
    sw.cathodeMetal = Metal::Steel;
    sw.anodeAreaM2 = 1.0;
    sw.cathodeAreaM2 = 1.0;
    sw.coated = true;
    sw.coatingThicknessUm = 300.0;
    sw.corrosionAllowanceMm = 2.0;
    CHECK(swapped.addItem(sw));
    CHECK(hasIssue(swapped.evaluate().issues, "anode-cathode-swapped"));
    CHECK(swapped.evaluate().verdict == CorrosionVerdict::Tight);

    // Unknowns never pass: areas, allowance, coating, anode current.
    CorrosionPlan unknownAreas = goodCorrosion();
    CorrosionItem ua = clamp;
    ua.id = "unknown-areas";
    ua.anodeAreaM2 = 0.0;
    CHECK(unknownAreas.addItem(ua));
    CHECK(unknownAreas.evaluate().verdict == CorrosionVerdict::Unsafe);
    CHECK(hasIssue(unknownAreas.evaluate().issues, "unknown-galvanic-areas"));

    CorrosionPlan unknownAllowance = goodCorrosion();
    CorrosionItem un = *unknownAllowance.findItem("tower-leg");
    CHECK(unknownAllowance.removeItem("tower-leg"));
    un.corrosionAllowanceMm = 0.0;
    CHECK(unknownAllowance.addItem(un));
    CHECK(unknownAllowance.evaluate().verdict == CorrosionVerdict::Unsafe);
    CHECK(hasIssue(unknownAllowance.evaluate().issues,
                   "unknown-corrosion-allowance"));
    CHECK(unknownAllowance.withAddedAllowanceMm(2.0).evaluate().verdict ==
          CorrosionVerdict::Sound);

    CorrosionPlan unknownCoating = goodCorrosion();
    CorrosionItem uc = *unknownCoating.findItem("tower-leg");
    CHECK(unknownCoating.removeItem("tower-leg"));
    uc.coatingThicknessUm = 0.0;
    CHECK(unknownCoating.addItem(uc));
    CHECK(hasIssue(unknownCoating.evaluate().issues,
                   "unknown-coating-thickness"));
    CHECK(unknownCoating.evaluate().verdict == CorrosionVerdict::Unsafe);

    // Consumed allowance on a load-bearing part is unsafe; a merely
    // short remaining life is degraded.
    CorrosionPlan consumed = goodCorrosion();
    CorrosionItem old = *consumed.findItem("tower-leg");
    CHECK(consumed.removeItem("tower-leg"));
    old.ageYears = 100.0;
    old.loadBearing = true;
    CHECK(consumed.addItem(old));
    CHECK(consumed.evaluate().verdict == CorrosionVerdict::Unsafe);
    CHECK(hasIssue(consumed.evaluate().issues, "allowance-consumed"));
    CHECK(consumed.evaluate().worstRemainingYears < 0.0);

    CorrosionPlan shortLife = goodCorrosion();
    CorrosionItem thin = *shortLife.findItem("tower-leg");
    CHECK(shortLife.removeItem("tower-leg"));
    thin.coated = false;
    thin.coatingThicknessUm = 0.0;
    thin.corrosionAllowanceMm = 0.1;  // 100/37 = 2.7 y < 5 y required
    CHECK(shortLife.addItem(thin));
    CHECK(shortLife.evaluate().verdict == CorrosionVerdict::Degraded);
    CHECK(hasIssue(shortLife.evaluate().issues, "remaining-life-short"));
    // Harsher environment shortens the good plan's coating life.
    CHECK(hasIssue(goodCorrosion().withCorrosivity(Corrosivity::CX)
                       .evaluate()
                       .issues,
                   "coating-life-short"));
    CHECK(goodCorrosion().withCoatingScale(2.0).evaluate().verdict ==
          CorrosionVerdict::Sound);

    // Sacrificial anode: unknown current unsafe, short life degraded,
    // scaling the anode in a what-if fixes it.
    CorrosionPlan anode = goodCorrosion();
    CorrosionItem an = *anode.findItem("tower-leg");
    CHECK(anode.removeItem("tower-leg"));
    an.anodeMassKg = 1.0;
    CHECK(anode.addItem(an));
    CHECK(anode.evaluate().verdict == CorrosionVerdict::Unsafe);
    CHECK(hasIssue(anode.evaluate().issues, "unknown-protection-current"));
    CorrosionPlan anode2 = goodCorrosion();
    an.protectionCurrentA = 0.5;  // 1 kg zinc lasts ~0.15 y
    CHECK(anode2.removeItem("tower-leg"));
    CHECK(anode2.addItem(an));
    CHECK(anode2.evaluate().verdict == CorrosionVerdict::Degraded);
    CHECK(hasIssue(anode2.evaluate().issues, "anode-life-short"));
    CHECK(anode2.withAnodeScale(100.0).evaluate().verdict ==
          CorrosionVerdict::Sound);

    // Uncoated in a harsh category warns.
    CorrosionPlan harsh = shortLife.withCorrosivity(Corrosivity::C5);
    CHECK(hasIssue(harsh.evaluate().issues, "uncoated-harsh-site"));
}

// ---------------- Buckling ----------------
static void testBucklingArithmetic() {
    CHECK_NEAR(materialModulusGPa(BucklingMaterial::Steel), 200.0, 1e-12);
    CHECK_NEAR(materialYieldMPa(BucklingMaterial::Aluminium), 240.0, 1e-12);
    CHECK(std::string(bucklingMaterialName(BucklingMaterial::Timber)) ==
          "timber");
    CHECK_NEAR(endConditionK(EndCondition::PinnedPinned), 1.0, 1e-12);
    CHECK_NEAR(endConditionK(EndCondition::FixedPinned), 0.7, 1e-12);
    CHECK_NEAR(endConditionK(EndCondition::FixedFixed), 0.5, 1e-12);
    CHECK_NEAR(endConditionK(EndCondition::FixedFree), 2.0, 1e-12);
    CHECK(std::string(endConditionName(EndCondition::FixedFree)) ==
          "fixed-free");
    CHECK_NEAR(radiusOfGyrationM(2e-6, 0.001), 0.044721, 1e-6);
    CHECK(radiusOfGyrationM(0.0, 0.001) == 0.0);
    CHECK_NEAR(effectiveLengthM(2.0, 3.0), 6.0, 1e-12);
    CHECK_NEAR(effectiveLengthM(1.0, 6.0, true), 3.0, 1e-12);
    CHECK_NEAR(slendernessRatio(6.0, 0.044721), 134.16, 0.01);
    CHECK_NEAR(eulerCriticalLoadN(200.0, 8e-6, 3.0), 1754596.0, 1.0);
    CHECK(eulerCriticalLoadN(200.0, 8e-6, kNaN) == 0.0);
    CHECK_NEAR(criticalStressMPa(109662.0, 0.001), 109.662, 0.001);
    CHECK_NEAR(transitionSlenderness(355.0, 200.0), 105.455, 0.001);
    CHECK_NEAR(johnsonCriticalStressMPa(355.0, 50.0, 200.0), 315.097, 0.001);
    CHECK_NEAR(johnsonCriticalStressMPa(355.0, 0.0, 200.0), 355.0, 1e-12);
    // Governing: Johnson below transition, Euler above, capped at yield.
    CHECK_NEAR(governingCriticalStressMPa(355.0, 50.0, 200.0), 315.097,
               0.001);
    CHECK_NEAR(governingCriticalStressMPa(355.0, 150.0, 200.0), 87.730,
               0.001);
    CHECK(governingCriticalStressMPa(355.0, 1.0, 200.0) <= 355.0);
    CHECK(governingCriticalStressMPa(355.0, 0.0, 200.0) == 0.0);
    CHECK_NEAR(criticalLoadFromStressN(109.662, 0.001), 109662.0, 1.0);
    CHECK_NEAR(allowableLoadN(109662.0, 3.0), 36554.0, 1.0);
    CHECK_NEAR(bucklingUtilisation(20000.0, 36554.0), 0.5471, 0.001);
    CHECK_NEAR(requiredInertiaM4(20000.0, 3.0, 200.0, 3.0), 2.7357e-7,
               1e-11);
    CHECK_NEAR(maxEffectiveLengthM(20000.0, 3.0, 200.0, 8e-6), 16.223,
               0.001);
    CHECK(std::string(bucklingVerdictName(BucklingVerdict::Stable)) ==
          "stable");
    CHECK(std::string(bucklingVerdictName(BucklingVerdict::Buckling)) ==
          "buckling");
}

static BucklingPlan goodBuckling() {
    BucklingPlan plan;
    BucklingSpec s;
    s.id = "tower-legs";
    plan.setSpec(s);
    BucklingMember m;
    m.id = "leg-a";
    m.material = BucklingMaterial::Steel;
    m.lengthM = 6.0;
    m.areaM2 = 0.001;
    m.inertiaM4 = 2e-6;  // lambda 134, critical ~109.7 kN
    m.appliedLoadN = 20000.0;
    plan.addMember(m);
    return plan;
}

static void testBucklingPlan() {
    BucklingPlan plan = goodBuckling();
    const BucklingEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == BucklingVerdict::Stable);
    CHECK(ev.issues.empty());
    CHECK(ev.members == 1);
    CHECK_NEAR(ev.totalAppliedLoadN, 20000.0, 1e-9);
    CHECK_NEAR(ev.maxSlenderness, 134.16, 0.01);
    CHECK_NEAR(ev.minCriticalLoadN, 109662.0, 5.0);
    CHECK_NEAR(ev.maxUtilisation, 0.5471, 0.001);
    CHECK(plan.validate().empty());
    CHECK(plan.summary().find("stable") != std::string::npos);
    CHECK(plan.toCsv().find("leg-a,steel") != std::string::npos);
    CHECK(plan.findMember("leg-a") != nullptr);
    CHECK(plan.findMember("nope") == nullptr);

    std::string err;
    CHECK(!plan.addMember(*plan.findMember("leg-a"), &err));
    CHECK(!err.empty());
    BucklingMember bad;
    bad.id = "Bad Id!";
    CHECK(!plan.addMember(bad));
    BucklingPlan copy = plan;
    CHECK(copy.removeMember("leg-a"));
    CHECK(!copy.removeMember("leg-a"));
    CHECK(copy.evaluate().verdict == BucklingVerdict::Unsafe);
    CHECK(hasIssue(copy.evaluate().issues, "no-buckling-members"));

    // Over allowable but under critical: buckling verdict.
    const BucklingEvaluation over = plan.withLoadScale(3.0).evaluate();
    CHECK(over.verdict == BucklingVerdict::Buckling);
    CHECK(hasIssue(over.issues, "utilisation-above-one"));
    // Past critical over the public: unsafe.
    BucklingPlan pub = goodBuckling();
    BucklingMember pm = *pub.findMember("leg-a");
    CHECK(pub.removeMember("leg-a"));
    pm.overPublic = true;
    CHECK(pub.addMember(pm));
    CHECK(pub.withLoadScale(6.0).evaluate().verdict ==
          BucklingVerdict::Unsafe);
    const BucklingEvaluation crit = plan.withLoadScale(6.0).evaluate();
    CHECK(crit.verdict == BucklingVerdict::Buckling);
    CHECK(hasIssue(crit.issues, "load-above-critical"));
    CHECK(plan.withSafetyFactor(10.0).evaluate().verdict ==
          BucklingVerdict::Buckling);
    CHECK(plan.withLengthScale(0.5).evaluate().verdict ==
          BucklingVerdict::Stable);
    CHECK(plan.evaluate().verdict == BucklingVerdict::Stable);

    // A too-slender member is fixed by mid-point bracing what-if.
    BucklingPlan slender = goodBuckling();
    BucklingMember sm = *slender.findMember("leg-a");
    CHECK(slender.removeMember("leg-a"));
    sm.lengthM = 12.0;  // lambda 268 > 200 ceiling
    CHECK(slender.addMember(sm));
    CHECK(slender.evaluate().verdict == BucklingVerdict::Buckling);
    CHECK(hasIssue(slender.evaluate().issues, "slenderness-above-ceiling"));
    CHECK(slender.withBracing().evaluate().verdict ==
          BucklingVerdict::Stable);

    // Unknown load / section never pass.
    BucklingPlan unknownLoad = goodBuckling();
    BucklingMember um = *unknownLoad.findMember("leg-a");
    CHECK(unknownLoad.removeMember("leg-a"));
    um.appliedLoadN = 0.0;
    CHECK(unknownLoad.addMember(um));
    CHECK(unknownLoad.evaluate().verdict == BucklingVerdict::Unsafe);
    CHECK(hasIssue(unknownLoad.evaluate().issues, "unknown-applied-load"));

    BucklingPlan unknownSection = goodBuckling();
    BucklingMember us = *unknownSection.findMember("leg-a");
    CHECK(unknownSection.removeMember("leg-a"));
    us.inertiaM4 = 0.0;
    CHECK(unknownSection.addMember(us));
    CHECK(unknownSection.evaluate().verdict == BucklingVerdict::Unsafe);
    CHECK(hasIssue(unknownSection.evaluate().issues, "unknown-member-section"));
    // Supplying radius of gyration instead of inertia works.
    BucklingPlan byRadius = goodBuckling();
    BucklingMember br = *byRadius.findMember("leg-a");
    CHECK(byRadius.removeMember("leg-a"));
    br.inertiaM4 = 0.0;
    br.radiusGyrationM = 0.044721;
    CHECK(byRadius.addMember(br));
    CHECK(byRadius.evaluate().verdict == BucklingVerdict::Stable);

    // Stocky member warns about yielding; cantilever and eccentric
    // members warn too.
    BucklingPlan stocky = goodBuckling();
    BucklingMember st = *stocky.findMember("leg-a");
    CHECK(stocky.removeMember("leg-a"));
    st.lengthM = 0.5;
    st.areaM2 = 0.01;
    st.inertiaM4 = 8e-6;
    CHECK(stocky.addMember(st));
    CHECK(hasIssue(stocky.evaluate().issues, "stocky-member-yielding"));
    CHECK(stocky.evaluate().verdict == BucklingVerdict::Tight);

    BucklingPlan cantilever = goodBuckling();
    BucklingMember cm = *cantilever.findMember("leg-a");
    CHECK(cantilever.removeMember("leg-a"));
    cm.endCondition = EndCondition::FixedFree;
    cm.lengthM = 3.0;  // effective 6 m, same lambda as the good plan
    cm.eccentricityMm = 100.0;
    CHECK(cantilever.addMember(cm));
    CHECK(hasIssue(cantilever.evaluate().issues, "cantilever-member"));
    CHECK(hasIssue(cantilever.evaluate().issues,
                   "eccentricity-not-modelled"));
    CHECK(cantilever.evaluate().verdict == BucklingVerdict::Tight);
}

// ---------------- Vibration ----------------
static void testVibrationArithmetic() {
    // 100 kg on 98.7 kN/m sits at 5 Hz with ~9.94 mm static sag.
    CHECK_NEAR(naturalFrequencyHz(98696.0, 100.0), 5.0, 0.001);
    CHECK_NEAR(stiffnessForFrequencyNPerM(5.0, 100.0), 98696.0, 1.0);
    CHECK_NEAR(staticDeflectionMm(100.0, 98696.0), 9.936, 0.001);
    CHECK_NEAR(frequencyFromDeflectionHz(9.936), 5.0, 0.001);
    CHECK(naturalFrequencyHz(0.0, 100.0) == 0.0);
    CHECK_NEAR(frequencyRatio(15.0, 5.0), 3.0, 1e-12);
    CHECK_NEAR(transmissibility(3.0, 0.05), 0.13041, 0.0001);
    CHECK_NEAR(transmissibility(1.0, 0.05), 10.0499, 0.001);
    CHECK_NEAR(transmissibility(0.5, 0.05), 1.33204, 0.0001);
    CHECK(transmissibility(1.0, 0.0) == 0.0);  // undamped singularity
    CHECK(transmissibility(3.0, 1.0) == 0.0);  // zeta >= 1 invalid
    CHECK_NEAR(isolationEfficiencyPercent(0.13041), 86.959, 0.001);
    CHECK(isolationEfficiencyPercent(1.5) < 0.0);
    CHECK_NEAR(qualityFactor(0.05), 10.0, 1e-12);
    CHECK_NEAR(criticalDampingNsPerM(98696.0, 100.0), 6283.19, 0.01);
    CHECK_NEAR(dampingRatioFromCoefficient(314.16, 98696.0, 100.0), 0.05,
               0.001);
    CHECK_NEAR(velocityAmplitudeMmS(0.5, 25.0), 78.54, 0.01);
    CHECK_NEAR(accelerationAmplitudeMS2(0.5, 25.0), 12.337, 0.001);
    CHECK_NEAR(accelerationAmplitudeG(0.5, 25.0), 1.258, 0.001);
    CHECK_NEAR(requiredNaturalFrequencyHz(25.0, 0.1), 7.5378, 0.001);
    CHECK(requiredNaturalFrequencyHz(25.0, 1.0) == 0.0);
    CHECK(std::string(vibrationVerdictName(VibrationVerdict::Isolated)) ==
          "isolated");
    CHECK(std::string(vibrationVerdictName(VibrationVerdict::Amplified)) ==
          "amplified");
}

static VibrationPlan goodVibration() {
    VibrationPlan plan;
    VibrationSpec s;
    s.id = "projector-mount";
    plan.setSpec(s);
    VibrationItem i;
    i.id = "projector";
    i.massKg = 100.0;
    i.isolatorStiffnessNPerM = 98696.0;  // fn = 5 Hz
    i.isolatorCount = 4;
    i.dampingRatio = 0.05;
    i.excitationHz = 15.0;               // ratio 3, T ~ 0.13
    i.excitationDisplacementMm = 0.1;
    i.isolatorTravelMm = 50.0;  // sag 9.94 mm; softer what-ifs sag 39.7 mm
    i.sensitiveEquipment = true;
    plan.addItem(i);
    return plan;
}

static void testVibrationPlan() {
    VibrationPlan plan = goodVibration();
    const VibrationEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == VibrationVerdict::Isolated);
    CHECK(ev.issues.empty());
    CHECK(ev.items == 1);
    CHECK_NEAR(ev.maxTransmissibility, 0.13041, 0.0001);
    CHECK_NEAR(ev.minIsolationEfficiencyPercent, 86.959, 0.001);
    CHECK_NEAR(ev.closestRatioToResonance, 3.0, 0.001);
    CHECK(ev.maxAccelerationG < 0.05);
    CHECK(plan.validate().empty());
    CHECK(plan.summary().find("isolated") != std::string::npos);
    CHECK(plan.toCsv().find("projector,100.0") != std::string::npos);
    CHECK(plan.findItem("projector") != nullptr);
    CHECK(plan.findItem("nope") == nullptr);

    std::string err;
    CHECK(!plan.addItem(*plan.findItem("projector"), &err));
    CHECK(!err.empty());
    VibrationItem bad;
    bad.id = "Bad Id!";
    CHECK(!plan.addItem(bad));
    VibrationItem badZeta;
    badZeta.id = "bad-zeta";
    badZeta.dampingRatio = 1.5;
    CHECK(!plan.addItem(badZeta));
    VibrationPlan copy = plan;
    CHECK(copy.removeItem("projector"));
    CHECK(!copy.removeItem("projector"));
    CHECK(copy.evaluate().verdict == VibrationVerdict::Unsafe);
    CHECK(hasIssue(copy.evaluate().issues, "no-vibration-items"));

    // Excitation on the natural frequency: sensitive kit -> unsafe.
    const VibrationEvaluation res = plan.withExcitationHz(5.0).evaluate();
    CHECK(res.verdict == VibrationVerdict::Unsafe);
    CHECK(hasIssue(res.issues, "resonance-band"));
    CHECK_NEAR(res.maxTransmissibility, 10.0499, 0.001);
    // Stiffening 9x also lands fn on the 15 Hz excitation.
    CHECK(plan.withStiffnessScale(9.0).evaluate().verdict ==
          VibrationVerdict::Unsafe);
    // Softer mounts / heavier mass isolate better.
    CHECK(plan.withStiffnessScale(0.25).evaluate().verdict ==
          VibrationVerdict::Isolated);
    CHECK(plan.withMassScale(4.0).evaluate().verdict ==
          VibrationVerdict::Isolated);
    CHECK(plan.evaluate().verdict == VibrationVerdict::Isolated);

    // Non-sensitive resonance is amplified, not unsafe.
    VibrationPlan robust = goodVibration();
    VibrationItem ri = *robust.findItem("projector");
    CHECK(robust.removeItem("projector"));
    ri.sensitiveEquipment = false;
    ri.excitationDisplacementMm = 0.0;
    CHECK(robust.addItem(ri));
    CHECK(robust.withExcitationHz(5.0).evaluate().verdict ==
          VibrationVerdict::Amplified);

    // Unknown damping: warning off-resonance, unsafe on it; the
    // damping what-if bounds it again.
    VibrationPlan noDamping = goodVibration();
    VibrationItem nd = *noDamping.findItem("projector");
    CHECK(noDamping.removeItem("projector"));
    nd.dampingRatio = 0.0;
    CHECK(noDamping.addItem(nd));
    CHECK(noDamping.evaluate().verdict == VibrationVerdict::Tight);
    CHECK(hasIssue(noDamping.evaluate().issues, "unknown-damping"));
    const VibrationEvaluation ndRes = noDamping.withExcitationHz(5.0).evaluate();
    CHECK(ndRes.verdict == VibrationVerdict::Unsafe);
    CHECK(hasIssue(ndRes.issues, "unknown-damping-at-resonance"));
    CHECK(noDamping.withDampingRatio(0.05).evaluate().verdict ==
          VibrationVerdict::Isolated);

    // Below sqrt(2) the mounts amplify; ratio 2 misses the target.
    const VibrationEvaluation amp = plan.withExcitationHz(2.5).evaluate();
    CHECK(amp.verdict == VibrationVerdict::Amplified);
    CHECK(hasIssue(amp.issues, "amplification"));
    CHECK(hasIssue(amp.issues, "below-isolation-onset"));
    const VibrationEvaluation missed = plan.withExcitationHz(10.0).evaluate();
    CHECK(missed.verdict == VibrationVerdict::Tight);
    CHECK(hasIssue(missed.issues, "isolation-target-missed"));

    // Unknown inputs never pass.
    VibrationPlan unknown = goodVibration();
    VibrationItem ui = *unknown.findItem("projector");
    CHECK(unknown.removeItem("projector"));
    ui.massKg = 0.0;
    CHECK(unknown.addItem(ui));
    CHECK(unknown.evaluate().verdict == VibrationVerdict::Unsafe);
    CHECK(hasIssue(unknown.evaluate().issues, "unknown-vibration-input"));

    // Bottoming isolators and rigid mounts.
    VibrationPlan bottoming = goodVibration();
    VibrationItem bi = *bottoming.findItem("projector");
    CHECK(bottoming.removeItem("projector"));
    bi.isolatorTravelMm = 5.0;  // static sag is 9.94 mm
    CHECK(bottoming.addItem(bi));
    CHECK(bottoming.evaluate().verdict == VibrationVerdict::Amplified);
    CHECK(hasIssue(bottoming.evaluate().issues, "isolator-bottoming"));

    VibrationPlan rigid = goodVibration();
    VibrationItem gi = *rigid.findItem("projector");
    CHECK(rigid.removeItem("projector"));
    gi.rigidlyMounted = true;
    CHECK(rigid.addItem(gi));
    CHECK(rigid.evaluate().verdict == VibrationVerdict::Amplified);
    CHECK(hasIssue(rigid.evaluate().issues, "rigidly-mounted"));
    CHECK_NEAR(rigid.evaluate().maxTransmissibility, 1.0, 1e-12);
}

int main() {
    testCorrosionArithmetic();
    testCorrosionPlan();
    testBucklingArithmetic();
    testBucklingPlan();
    testVibrationArithmetic();
    testVibrationPlan();
    std::printf("hal20: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
