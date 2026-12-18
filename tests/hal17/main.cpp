// LUMEN hal17 tests: ballast/wind stability, cable-span catenary
// and instrument calibration planning. Planning/arithmetic data
// only -- no structure erected, no span rigged, nothing calibrated,
// no device/socket, no transmit, no output enabling.
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

#include "lumen/hal17/hal17.hpp"

using namespace lumen::hal17;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasIssue(const std::vector<lumen::hal2::Issue>& v, const char* code) {
    for (const auto& i : v) if (i.code == code) return true;
    return false;
}

// ---------------- Ballast ----------------
static void testBallastArithmetic() {
    CHECK_NEAR(windPressurePa(10.0), 61.3, 1e-9);
    CHECK(windPressurePa(0.0) == 0.0);
    CHECK(windPressurePa(-5.0) == 0.0);
    CHECK(windPressurePa(std::numeric_limits<double>::quiet_NaN()) == 0.0);
    CHECK_NEAR(windForceN(18.0, 12.0, 1.2), 2860.01, 0.01);
    CHECK(windForceN(18.0, 0.0) == 0.0);
    CHECK(windForceN(18.0, 12.0, 0.0) == 0.0);
    CHECK(windForceN(18.0, 12.0, 4.0) == 0.0);  // drag ceiling
    CHECK_NEAR(overturningMomentNm(2860.0128, 6.0), 17160.08, 0.01);
    CHECK(overturningMomentNm(100.0, 0.0) == 0.0);
    CHECK_NEAR(restoringMomentNm(1800.0, 4.0), 35303.94, 0.01);
    CHECK(restoringMomentNm(1800.0, 0.0) == 0.0);
    CHECK_NEAR(requiredBallastForOverturnKg(17160.0768, 800.0, 4.0),
               512.38, 0.01);
    // Already heavy enough: never negative.
    CHECK(requiredBallastForOverturnKg(100.0, 800.0, 4.0) == 0.0);
    CHECK(requiredBallastForOverturnKg(17160.0, 800.0, 0.0) == 0.0);
    CHECK_NEAR(requiredBallastForSlidingKg(2860.0128, 0.5, 800.0), 74.92, 0.01);
    CHECK(requiredBallastForSlidingKg(2860.0, 0.0, 800.0) == 0.0);
    CHECK_NEAR(groundPressureKPa(1800.0, 16.0), 1.103, 0.001);
    CHECK(groundPressureKPa(1800.0, 0.0) == 0.0);
    CHECK(ballastBlocksNeeded(512.38, 250.0) == 3);
    CHECK(ballastBlocksNeeded(500.0, 250.0) == 2);  // exact fit, no spare
    CHECK(ballastBlocksNeeded(0.0, 250.0) == 0);
    CHECK(ballastBlocksNeeded(500.0, 0.0) == 0);
    CHECK(std::string(ballastVerdictName(BallastVerdict::Stable)) == "stable");
    CHECK(std::string(ballastVerdictName(BallastVerdict::Unsafe)) == "unsafe");
}

static BallastPlan goodBallast() {
    BallastPlan plan;
    StructureSpec s;
    s.id = "delay-tower";
    s.structureMassKg = 800.0;
    s.sailAreaM2 = 12.0;
    s.centreHeightM = 6.0;
    s.baseWidthM = 4.0;
    s.footprintM2 = 16.0;
    s.designWindMs = 15.0;
    s.gustFactor = 1.2;
    s.dragCoefficient = 1.2;
    s.frictionCoefficient = 0.5;
    s.targetSafetyFactor = 1.5;
    s.maxGroundPressureKPa = 50.0;
    plan.setStructure(s);
    BallastItem blocks;
    blocks.id = "blocks";
    blocks.massKg = 250.0;
    blocks.count = 4;
    blocks.secured = true;
    plan.addItem(blocks);
    return plan;
}

static void testBallastPlan() {
    BallastPlan plan = goodBallast();
    const BallastEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == BallastVerdict::Stable);
    CHECK(ev.issues.empty());
    CHECK_NEAR(ev.ballastMassKg, 1000.0, 1e-12);
    CHECK_NEAR(ev.totalMassKg, 1800.0, 1e-12);
    CHECK_NEAR(ev.effectiveWindMs, 18.0, 1e-12);
    CHECK_NEAR(ev.windPressurePa, 198.612, 1e-9);
    CHECK_NEAR(ev.windForceN, 2860.01, 0.01);
    CHECK_NEAR(ev.overturnSafetyFactor, 2.057, 0.001);
    CHECK_NEAR(ev.slidingSafetyFactor, 3.086, 0.001);
    CHECK_NEAR(ev.requiredBallastKg, 512.38, 0.01);
    CHECK_NEAR(ev.groundPressureKPa, 1.103, 0.001);
    CHECK(plan.summary().find("stable") != std::string::npos);
    CHECK(plan.toCsv().find("blocks,250.0,4,1") != std::string::npos);
    CHECK(plan.validate().empty());

    // Too little ballast: unstable, not unsafe (SF still above 1).
    BallastPlan light = goodBallast();
    light.removeItem("blocks");
    BallastItem one; one.id = "one"; one.massKg = 250.0; one.secured = true;
    light.addItem(one);  // total 1050 kg, SF ~1.20
    CHECK(hasIssue(light.evaluate().issues, "ballast.overturn-low"));
    CHECK(hasIssue(light.evaluate().issues, "ballast.short"));
    CHECK(light.evaluate().verdict == BallastVerdict::Unstable);
    // What-if: enough extra ballast restores stability.
    CHECK(light.withExtraBallastKg(500.0).evaluate().verdict ==
          BallastVerdict::Stable);
    CHECK(light.withExtraBallastKg(0.0).evaluate().verdict ==
          BallastVerdict::Unstable);
    // Wider base also fixes it without more mass.
    CHECK(light.withBaseWidthM(6.0).evaluate().verdict ==
          BallastVerdict::Stable);

    // Storm wind: it goes over.
    BallastPlan storm = goodBallast().withDesignWindMs(30.0);
    CHECK(hasIssue(storm.evaluate().issues, "ballast.overturns"));
    CHECK(storm.evaluate().verdict == BallastVerdict::Unsafe);
    CHECK(hasIssue(storm.evaluate().issues, "ballast.wind-high"));
    // Dropping the sail (scrims off) is the classic save.
    CHECK(storm.withSailAreaM2(3.0).evaluate().overturnSafetyFactor > 1.5);

    // Slippery ground: sliding governs the required ballast.
    BallastPlan slippery = goodBallast();
    StructureSpec ss = slippery.structure();
    ss.frictionCoefficient = 0.1;
    slippery.setStructure(ss);
    CHECK(hasIssue(slippery.evaluate().issues, "ballast.slides"));
    CHECK(slippery.evaluate().verdict == BallastVerdict::Unsafe);
    CHECK_NEAR(slippery.evaluate().requiredBallastKg, 3574.6, 0.1);

    // Unknowns never pass silently.
    BallastPlan unknown = goodBallast();
    StructureSpec us = unknown.structure();
    us.sailAreaM2 = 0.0;
    unknown.setStructure(us);
    CHECK(hasIssue(unknown.evaluate().issues, "ballast.sail-unknown"));
    CHECK(unknown.evaluate().verdict == BallastVerdict::Unsafe);
    us = goodBallast().structure();
    us.frictionCoefficient = 0.0;
    unknown.setStructure(us);
    CHECK(hasIssue(unknown.evaluate().issues, "ballast.friction-unknown"));
    CHECK(unknown.evaluate().verdict == BallastVerdict::Unsafe);
    BallastItem mystery; mystery.id = "mystery"; mystery.secured = true;
    unknown.setStructure(goodBallast().structure());
    unknown.addItem(mystery);  // mass 0
    CHECK(hasIssue(unknown.evaluate().issues, "ballast.mass-unknown"));
    CHECK(unknown.evaluate().verdict == BallastVerdict::Unsafe);

    // Unsecured ballast: warning backstage, error in a public area.
    BallastPlan loose = goodBallast();
    loose.removeItem("blocks");
    BallastItem l = *goodBallast().findItem("blocks");
    l.secured = false;
    loose.addItem(l);
    CHECK(hasIssue(loose.evaluate().issues, "ballast.unsecured"));
    CHECK(loose.evaluate().verdict == BallastVerdict::Tight);
    StructureSpec ps = loose.structure();
    ps.publicArea = true;
    loose.setStructure(ps);
    CHECK(loose.evaluate().verdict == BallastVerdict::Unsafe);

    // Soft ground limit exceeded / unknown.
    BallastPlan soft = goodBallast();
    StructureSpec gs = soft.structure();
    gs.maxGroundPressureKPa = 1.0;  // plan puts down 1.10 kPa
    soft.setStructure(gs);
    CHECK(hasIssue(soft.evaluate().issues, "ballast.ground-pressure-over"));
    CHECK(soft.evaluate().verdict == BallastVerdict::Unsafe);
    gs.maxGroundPressureKPa = 0.0;
    soft.setStructure(gs);
    CHECK(hasIssue(soft.evaluate().issues, "ballast.ground-limit-unknown"));
    CHECK(soft.evaluate().verdict == BallastVerdict::Tight);

    // No ballast at all, but some is required.
    BallastPlan bare = goodBallast();
    bare.removeItem("blocks");
    CHECK(hasIssue(bare.evaluate().issues, "ballast.none"));
    // Structure alone: SF 0.91 < 1, so it overturns -- unsafe.
    CHECK(hasIssue(bare.evaluate().issues, "ballast.overturns"));
    CHECK(bare.evaluate().verdict == BallastVerdict::Unsafe);

    std::string err;
    BallastItem bad; bad.id = "Bad Id";
    CHECK(!plan.addItem(bad, &err) && !err.empty());
    CHECK(!plan.addItem(*goodBallast().findItem("blocks"), &err));  // dup
    BallastItem neg; neg.id = "neg"; neg.massKg = -1.0;
    CHECK(!plan.addItem(neg, &err));
    BallastItem zero; zero.id = "zero"; zero.massKg = 10.0; zero.count = 0;
    CHECK(!plan.addItem(zero, &err));
    CHECK(!plan.removeItem("nope"));
    CHECK(plan.findItem("nope") == nullptr);
}

// ---------------- Span ----------------
static void testSpanArithmetic() {
    CHECK_NEAR(spanCableMassKg(20.0, 0.5, 4), 40.0, 1e-12);
    CHECK(spanCableMassKg(20.0, 0.0, 4) == 0.0);
    CHECK(spanCableMassKg(20.0, 0.5, 0) == 0.0);
    CHECK_NEAR(spanWeightNPerM(0.5, 4), 19.6133, 1e-9);
    CHECK_NEAR(effectiveLoadNPerM(3.0, 4.0), 5.0, 1e-12);
    CHECK(effectiveLoadNPerM(0.0, 4.0) == 0.0);
    CHECK_NEAR(spanTensionN(19.6133, 20.0, 1.0), 980.665, 0.001);
    CHECK(spanTensionN(19.6133, 20.0, 0.0) == 0.0);  // bar-tight
    // More sag, less tension (inverse law).
    CHECK_NEAR(spanTensionN(19.6133, 20.0, 2.0), 490.33, 0.01);
    CHECK_NEAR(sagForTensionM(19.6133, 20.0, 2000.0), 0.4903, 0.0001);
    CHECK(sagForTensionM(19.6133, 20.0, 0.0) == 0.0);
    // Round trip tension -> sag -> tension.
    CHECK_NEAR(spanTensionN(19.6133, 20.0,
                            sagForTensionM(19.6133, 20.0, 750.0)),
               750.0, 1e-9);
    CHECK_NEAR(sagRatio(1.0, 20.0), 0.05, 1e-12);
    CHECK(sagRatio(1.0, 0.0) == 0.0);
    CHECK_NEAR(midspanHeightM(8.0, 1.0), 7.0, 1e-12);
    CHECK(midspanHeightM(8.0, 9.0) == 0.0);  // clamped at ground
    CHECK_NEAR(supportResultantN(980.665, 19.6133, 20.0), 1000.09, 0.01);
    CHECK(supportResultantN(980.0, 0.0, 20.0) == 0.0);
    CHECK_NEAR(maxSpanForTensionM(19.6133, 0.05, 4000.0), 81.58, 0.01);
    CHECK(maxSpanForTensionM(19.6133, 1.0, 4000.0) == 0.0);
    CHECK(std::string(spanVerdictName(SpanVerdict::Ready)) == "ready");
    CHECK(std::string(spanVerdictName(SpanVerdict::Overloaded)) ==
          "overloaded");
}

static SpanPlan goodSpan() {
    SpanPlan plan;
    SpanSpec spec;
    spec.id = "foh-loom";
    plan.setSpec(spec);
    SpanRun r;
    r.id = "main";
    r.lengthM = 20.0;
    r.cableKgPerM = 0.5;
    r.cableCount = 4;
    r.attachHeightM = 8.0;
    r.sagM = 1.0;
    r.tensionRatingN = 4000.0;
    r.requiredClearanceM = 5.0;
    r.critical = true;
    r.safetyBond = true;
    plan.addRun(r);
    return plan;
}

static void testSpanPlan() {
    SpanPlan plan = goodSpan();
    const SpanEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == SpanVerdict::Ready);
    CHECK(ev.issues.empty());
    CHECK_NEAR(ev.totalCableMassKg, 40.0, 1e-12);
    CHECK_NEAR(ev.maxTensionN, 980.665, 0.001);
    CHECK_NEAR(ev.worstTensionUtilization, 0.245, 0.001);
    CHECK_NEAR(ev.worstSagRatio, 0.05, 1e-12);
    CHECK_NEAR(ev.lowestClearanceM, 7.0, 1e-12);
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("main,20.0,0.50,4") != std::string::npos);

    // Pull it tighter: tension climbs past the allowable fraction.
    SpanPlan tight = goodSpan().withSagForRun("main", 0.3);
    CHECK(hasIssue(tight.evaluate().issues, "span.tension-high"));
    CHECK(tight.evaluate().verdict == SpanVerdict::Overloaded);
    // Bar-tight-ish: past the rating itself.
    SpanPlan snapped = goodSpan().withSagForRun("main", 0.2);
    CHECK(hasIssue(snapped.evaluate().issues, "span.tension-overload"));
    CHECK(snapped.evaluate().verdict == SpanVerdict::Unsafe);
    // Relaxing the allowable fraction is an explicit planning choice.
    CHECK(tight.withAllowableTensionFraction(0.9).evaluate().verdict ==
          SpanVerdict::Ready);

    // Sagging into the clearance envelope.
    SpanPlan droopy = goodSpan().withSagForRun("main", 3.5);
    CHECK(hasIssue(droopy.evaluate().issues, "span.clearance-low"));
    CHECK(hasIssue(droopy.evaluate().issues, "span.sag-excessive"));
    CHECK(droopy.evaluate().verdict == SpanVerdict::Unsafe);
    CHECK_NEAR(droopy.evaluate().lowestClearanceM, 4.5, 1e-12);

    // Unknowns never pass silently.
    SpanPlan unknown = goodSpan();
    SpanRun u; u.id = "mystery"; u.lengthM = 10.0;
    unknown.addRun(u);  // mass/attach/sag/rating all unknown
    CHECK(hasIssue(unknown.evaluate().issues, "span.cable-mass-unknown"));
    CHECK(hasIssue(unknown.evaluate().issues, "span.sag-unknown"));
    CHECK(hasIssue(unknown.evaluate().issues, "span.rating-unknown"));
    CHECK(hasIssue(unknown.evaluate().issues, "span.attach-unknown"));
    CHECK(unknown.evaluate().verdict == SpanVerdict::Unsafe);
    CHECK(unknown.withoutRun("mystery").evaluate().verdict ==
          SpanVerdict::Ready);

    // Critical span without secondary retention: tight, fixable.
    SpanPlan unbonded = goodSpan();
    unbonded.removeRun("main");
    SpanRun r = *goodSpan().findRun("main");
    r.safetyBond = false;
    unbonded.addRun(r);
    CHECK(hasIssue(unbonded.evaluate().issues, "span.no-safety-bond"));
    CHECK(unbonded.evaluate().verdict == SpanVerdict::Tight);
    CHECK(unbonded.withSafetyBonds().evaluate().verdict == SpanVerdict::Ready);

    // Unstated clearance is a warning, not a pass.
    SpanPlan unstated = goodSpan();
    unstated.removeRun("main");
    r = *goodSpan().findRun("main");
    r.requiredClearanceM = 0.0;
    unstated.addRun(r);
    CHECK(hasIssue(unstated.evaluate().issues, "span.clearance-unstated"));
    CHECK(unstated.evaluate().verdict == SpanVerdict::Tight);

    // Lateral wind raises effective load and tension.
    SpanPlan windy = goodSpan();
    windy.removeRun("main");
    r = *goodSpan().findRun("main");
    r.windNPerM = 19.6133;  // equal to weight: load x sqrt(2)
    windy.addRun(r);
    CHECK_NEAR(windy.evaluate().maxTensionN, 980.665 * std::sqrt(2.0), 0.01);

    // Empty plan and invalid figures.
    SpanPlan empty;
    CHECK(hasIssue(empty.evaluate().issues, "span.no-runs"));
    CHECK(empty.evaluate().verdict == SpanVerdict::Unsafe);
    CHECK(empty.evaluate().lowestClearanceM == 0.0);
    SpanPlan badSpec = goodSpan();
    SpanSpec bs = badSpec.spec();
    bs.allowableTensionFraction = 1.5;
    badSpec.setSpec(bs);
    CHECK(hasIssue(badSpec.evaluate().issues, "span.figures-invalid"));
    CHECK(badSpec.evaluate().verdict == SpanVerdict::Unsafe);

    std::string err;
    SpanRun bad; bad.id = "Bad Id";
    CHECK(!plan.addRun(bad, &err) && !err.empty());
    CHECK(!plan.addRun(*goodSpan().findRun("main"), &err));  // dup
    SpanRun neg; neg.id = "neg"; neg.sagM = -1.0;
    CHECK(!plan.addRun(neg, &err));
    SpanRun zero; zero.id = "zero"; zero.cableCount = 0;
    CHECK(!plan.addRun(zero, &err));
    CHECK(!plan.removeRun("nope"));
    CHECK(plan.findRun("nope") == nullptr);
}

// ---------------- Calib ----------------
static void testCalibArithmetic() {
    CHECK_NEAR(rssUncertainty(3.0, 4.0), 5.0, 1e-12);
    CHECK_NEAR(rssUncertainty(0.3, 0.4, 0.0), 0.5, 1e-12);
    CHECK(rssUncertainty(-1.0, 4.0) == 0.0);
    CHECK_NEAR(expandedUncertainty(0.1), 0.2, 1e-12);
    CHECK_NEAR(expandedUncertainty(0.1, 3.0), 0.3, 1e-12);
    CHECK(expandedUncertainty(0.1, 0.0) == 0.0);
    CHECK(daysUntilDue(900, 365, 1000) == 265);
    CHECK(daysUntilDue(900, 365, 1300) == -35);  // overdue
    CHECK(daysUntilDue(900, 0, 1000) == 0);      // unknown interval
    CHECK_NEAR(driftPerDay(0.0, 0.365, 365), 0.001, 1e-12);
    CHECK(driftPerDay(0.0, 1.0, 0) == 0.0);
    CHECK_NEAR(projectedError(0.1, 0.001, 100), 0.2, 1e-12);
    CHECK(projectedError(0.1, 0.001, -5) == 0.0);
    // Guard band: measured + U must stay under the limit.
    CHECK_NEAR(guardBandMargin(9.7, 10.0, 0.2), 0.1, 1e-12);
    CHECK(guardBandedPass(9.7, 10.0, 0.2));
    CHECK(!guardBandedPass(9.9, 10.0, 0.2));   // raw pass, guard fail
    CHECK(!guardBandedPass(10.1, 10.0, 0.2));
    CHECK(guardBandedPass(9.8, 10.0, 0.2));    // exactly at the bound
    // Lower limit (e.g. minimum lux): measured - U above the limit.
    CHECK(guardBandedPass(10.3, 10.0, 0.2, false));
    CHECK(!guardBandedPass(10.1, 10.0, 0.2, false));
    CHECK(!guardBandedPass(std::numeric_limits<double>::quiet_NaN(), 10.0, 0.2));
    CHECK(std::string(calibVerdictName(CalibVerdict::Ready)) == "ready");
    CHECK(std::string(calibVerdictName(CalibVerdict::Critical)) == "critical");
}

static Instrument goodInstrument(const std::string& id, bool critical) {
    Instrument inst;
    inst.id = id;
    inst.kind = "dmx-tester";
    inst.hasCalRecord = true;
    inst.lastCalDay = 900;
    inst.intervalDays = 365;
    inst.standardUncertainty = 0.1;
    inst.resolution = 0.01;
    inst.driftError = 0.05;
    inst.tolerance = 1.0;
    inst.critical = critical;
    inst.hasBackup = true;
    inst.certificateId = "cert-1";
    return inst;
}

static CalibPlan goodCalib() {
    CalibPlan plan;
    CalibSpec spec;
    spec.id = "test-kit";
    spec.todayDay = 1000;
    plan.setSpec(spec);
    plan.addInstrument(goodInstrument("tester", true));
    plan.addInstrument(goodInstrument("clamp", false));
    return plan;
}

static void testCalibPlan() {
    CalibPlan plan = goodCalib();
    const CalibEvaluation ev = plan.evaluate();
    CHECK(ev.verdict == CalibVerdict::Ready);
    CHECK(ev.issues.empty());
    CHECK(ev.instruments == 2);
    CHECK(ev.overdueCount == 0);
    CHECK(ev.worstDaysUntilDue == 265);
    CHECK_NEAR(ev.maxExpandedUncertainty, 0.2, 1e-12);
    CHECK(plan.summary().find("ready") != std::string::npos);
    CHECK(plan.toCsv().find("tester,dmx-tester,900,365") !=
          std::string::npos);

    // Non-critical overdue: overdue verdict; recalibration fixes it.
    CalibPlan overdue = goodCalib();
    overdue.removeInstrument("clamp");
    Instrument old = goodInstrument("clamp", false);
    old.lastCalDay = 500;  // due day 865, today 1000
    overdue.addInstrument(old);
    CHECK(hasIssue(overdue.evaluate().issues, "calib.overdue"));
    CHECK(overdue.evaluate().overdueCount == 1);
    CHECK(overdue.evaluate().worstDaysUntilDue == -135);
    CHECK(overdue.evaluate().verdict == CalibVerdict::Overdue);
    CHECK(overdue.recalibrated("clamp").evaluate().verdict ==
          CalibVerdict::Ready);
    CHECK(overdue.recalibrateOverdue().evaluate().verdict ==
          CalibVerdict::Ready);
    CHECK(overdue.withoutInstrument("clamp").evaluate().verdict ==
          CalibVerdict::Ready);

    // Critical overdue is critical, not merely overdue.
    CalibPlan critOverdue = goodCalib();
    critOverdue.removeInstrument("tester");
    Instrument ct = goodInstrument("tester", true);
    ct.lastCalDay = 500;
    critOverdue.addInstrument(ct);
    CHECK(critOverdue.evaluate().verdict == CalibVerdict::Critical);

    // Due soon: warning horizon from the spec.
    CalibPlan soon = goodCalib();
    soon.removeInstrument("clamp");
    Instrument s = goodInstrument("clamp", false);
    s.lastCalDay = 650;  // due 1015, 15 days out
    soon.addInstrument(s);
    CHECK(hasIssue(soon.evaluate().issues, "calib.due-soon"));
    CHECK(soon.evaluate().dueSoonCount == 1);
    CHECK(soon.evaluate().verdict == CalibVerdict::Tight);

    // Unknowns never pass silently.
    CalibPlan unknown = goodCalib();
    Instrument u; u.id = "mystery";
    unknown.addInstrument(u);
    CHECK(hasIssue(unknown.evaluate().issues, "calib.no-record"));
    CHECK(hasIssue(unknown.evaluate().issues, "calib.interval-unknown"));
    CHECK(hasIssue(unknown.evaluate().issues, "calib.uncertainty-unknown"));
    CHECK(hasIssue(unknown.evaluate().issues, "calib.tolerance-unknown"));
    CHECK(hasIssue(unknown.evaluate().issues, "calib.certificate-missing"));
    CHECK(unknown.evaluate().verdict == CalibVerdict::Overdue);

    // Critical instrument: missing certificate / no backup.
    CalibPlan bare = goodCalib();
    bare.removeInstrument("tester");
    Instrument b = goodInstrument("tester", true);
    b.certificateId.clear();
    b.hasBackup = false;
    bare.addInstrument(b);
    CHECK(hasIssue(bare.evaluate().issues, "calib.certificate-missing"));
    CHECK(hasIssue(bare.evaluate().issues, "calib.critical-no-backup"));
    CHECK(bare.evaluate().verdict == CalibVerdict::Critical);
    CHECK(!hasIssue(bare.withBackupsForCritical().evaluate().issues,
                    "calib.critical-no-backup"));

    // Drift + uncertainty beyond tolerance; near it is tight.
    CalibPlan drifted = goodCalib();
    drifted.removeInstrument("clamp");
    Instrument d = goodInstrument("clamp", false);
    d.driftError = 0.9;  // + U 0.2 > tolerance 1.0
    drifted.addInstrument(d);
    CHECK(hasIssue(drifted.evaluate().issues, "calib.out-of-tolerance"));
    CHECK(drifted.evaluate().verdict == CalibVerdict::Overdue);
    d.driftError = 0.65;  // 0.85 of tolerance
    drifted.removeInstrument("clamp");
    drifted.addInstrument(d);
    CHECK(hasIssue(drifted.evaluate().issues, "calib.tolerance-tight"));
    CHECK(drifted.evaluate().verdict == CalibVerdict::Tight);
    // Recalibration resets drift.
    CHECK(!hasIssue(drifted.recalibrated("clamp").evaluate().issues,
                    "calib.tolerance-tight"));

    // Coarse display resolution vs uncertainty.
    CalibPlan coarse = goodCalib();
    coarse.removeInstrument("clamp");
    Instrument c = goodInstrument("clamp", false);
    c.resolution = 0.5;  // U is 0.2
    coarse.addInstrument(c);
    CHECK(hasIssue(coarse.evaluate().issues, "calib.resolution-coarse"));
    CHECK(coarse.evaluate().verdict == CalibVerdict::Tight);

    // Empty plan / invalid spec.
    CalibPlan empty;
    CHECK(hasIssue(empty.evaluate().issues, "calib.no-instruments"));
    CHECK(empty.evaluate().verdict == CalibVerdict::Critical);
    CalibPlan badSpec = goodCalib();
    CalibSpec bs = badSpec.spec();
    bs.coverageFactor = 0.0;
    badSpec.setSpec(bs);
    CHECK(hasIssue(badSpec.evaluate().issues, "calib.figures-invalid"));
    CHECK(badSpec.evaluate().verdict == CalibVerdict::Critical);

    std::string err;
    Instrument bad; bad.id = "Bad Id";
    CHECK(!plan.addInstrument(bad, &err) && !err.empty());
    CHECK(!plan.addInstrument(goodInstrument("tester", true), &err));  // dup
    Instrument neg; neg.id = "neg"; neg.standardUncertainty = -1.0;
    CHECK(!plan.addInstrument(neg, &err));
    Instrument negInt; negInt.id = "negint"; negInt.intervalDays = -1;
    CHECK(!plan.addInstrument(negInt, &err));
    CHECK(!plan.removeInstrument("nope"));
    CHECK(plan.findInstrument("nope") == nullptr);
    CHECK(plan.instruments().size() == 2);
}

int main() {
    testBallastArithmetic();
    testBallastPlan();
    testSpanArithmetic();
    testSpanPlan();
    testCalibArithmetic();
    testCalibPlan();
    std::printf("hal17: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
