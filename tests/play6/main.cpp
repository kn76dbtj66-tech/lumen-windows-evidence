// LUMEN play6 tests: audit, transition trajectory, provenance,
// shadowing, duration fit, tracking cleanup.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play6/play6.cpp
//        tests/play6/main.cpp -o /tmp/play6_tests
#include "lumen/play6/play6.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::play6;
namespace pb = lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v, const std::string& name = "") {
    Cue c; c.number = n; c.values = std::move(v); c.name = name; return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static ParamValue pan(double v) { return {v, AttrClass::Position}; }

static Sequence cleanSeq() {
    Sequence s; s.name = "Main"; s.tracking = true;
    auto c1 = cue(1, {{100, dim(1)}, {101, pan(0.2)}}, "open");
    c1.timing.fadeIn = 2;
    auto c2 = cue(2, {{101, pan(0.8)}, {200, dim(0.5)}}, "move");
    c2.timing.fadeIn = 4;
    auto c3 = cue(3, {{100, dim(0)}, {200, dim(0)}}, "blackout");
    c3.timing.fadeIn = 1;
    s.cues = {c1, c2, c3};
    return s;
}

static void testAudit() {
    auto clean = auditSequence(cleanSeq());
    CHECK(clean.errors == 0);
    CHECK(clean.score == 100);
    CHECK(clean.clean());

    Sequence bad; bad.tracking = true;
    auto b1 = cue(2, {{100, dim(1.5)}}, "dup");
    b1.timing.fadeIn = -1;
    auto b2 = cue(1, {{100, dim(0)}}, "dup");  // unsorted + dup name
    b2.timing.trigger = pb::TriggerMode::Follow;  // no follow time
    auto b3 = cue(1, {}, "");                     // duplicate number
    b3.timing.trigger = pb::TriggerMode::Timecode;  // no timecode
    auto b4 = cue(4, {{100, dim(std::numeric_limits<double>::quiet_NaN())}},
                  "nan");
    b4.timing.fadeIn = 60;  // long fade
    bad.cues = {b1, b2, b3, b4};
    auto rep = auditSequence(bad);
    CHECK(rep.count(AuditCode::DuplicateCueNumber) == 1);
    CHECK(rep.count(AuditCode::UnsortedCues) == 1);
    CHECK(rep.count(AuditCode::DuplicateName) == 1);
    CHECK(rep.count(AuditCode::ValueOutOfRange) == 2);  // 1.5 and NaN
    CHECK(rep.count(AuditCode::NegativeTiming) == 1);
    CHECK(rep.count(AuditCode::FollowWithoutTime) == 1);
    CHECK(rep.count(AuditCode::TimecodeWithoutTime) == 1);
    CHECK(rep.count(AuditCode::LongFade) == 1);
    CHECK(rep.errors >= 5);
    CHECK(rep.score < 50);
    CHECK(!rep.clean());
    // Errors sorted first.
    CHECK(rep.findings.front().severity == Severity::Error);
    CHECK(rep.describe().find("audit score") != std::string::npos);

    // Redundant + snap + block-empty + empty sequence.
    Sequence r; r.tracking = true;
    auto r1 = cue(1, {{100, dim(1)}}, "a"); r1.timing.fadeIn = 2;
    auto r2 = cue(2, {{100, dim(1)}}, "b"); r2.timing.fadeIn = 2;
    auto r3 = cue(3, {{100, dim(0)}}, "c");  // snap 1 -> 0, no fade
    auto r4 = cue(4, {}, "block"); r4.block = true;
    r.cues = {r1, r2, r3, r4};
    auto rr = auditSequence(r);
    CHECK(rr.count(AuditCode::RedundantCue) == 1);
    CHECK(rr.count(AuditCode::SnapJump) == 1);
    CHECK(rr.count(AuditCode::BlockWithoutValues) == 1);

    // Per-class fade suppresses the snap finding for that class.
    Sequence pc = r;
    pb::ClassTiming ct; ct.fadeIn = 3.0;
    pc.cues[2].timing.perClass[AttrClass::Intensity] = ct;
    CHECK(auditSequence(pc).count(AuditCode::SnapJump) == 0);

    Sequence empty;
    auto er = auditSequence(empty);
    CHECK(er.count(AuditCode::EmptySequence) == 1);

    // Long follow chain (threshold 3, chain of 5).
    Sequence chain; chain.tracking = true;
    for (int i = 1; i <= 6; ++i) {
        auto c = cue(i, {{100, dim(i / 10.0)}}, "c" + std::to_string(i));
        c.timing.fadeIn = 1;
        if (i <= 5) {
            c.timing.trigger = pb::TriggerMode::Follow;
            c.timing.followTime = 1;
        }
        chain.cues.push_back(c);
    }
    AuditOptions opts; opts.followChainWarn = 3;
    CHECK(auditSequence(chain, opts).count(AuditCode::LongFollowChain) == 1);

    // Timecode out of order.
    Sequence tc; tc.tracking = true;
    auto t1 = cue(1, {{100, dim(1)}}, "a");
    t1.timing.trigger = pb::TriggerMode::Timecode; t1.timing.timecodeSec = 60;
    t1.timing.fadeIn = 1;
    auto t2 = cue(2, {{100, dim(0)}}, "b");
    t2.timing.trigger = pb::TriggerMode::Timecode; t2.timing.timecodeSec = 30;
    t2.timing.fadeIn = 1;
    tc.cues = {t1, t2};
    CHECK(auditSequence(tc).count(AuditCode::TimecodeOutOfOrder) == 1);
}

static void testTrajectory() {
    Sequence s = cleanSeq();
    // Blackout -> cue1: fade 2s, dim 0->1, pan 0->0.2.
    auto tr = sampleTransition(s, -1, 0);
    CHECK(tr.valid);
    CHECK(!tr.fromCue.has_value());
    CHECK_NEAR(tr.durationSec, 2.0, 1e-9);
    CHECK_NEAR(tr.samples.front().values.at(100).value, 0.0, 1e-9);
    CHECK_NEAR(tr.samples.back().values.at(100).value, 1.0, 1e-9);
    CHECK_NEAR(tr.samples.back().t, 2.0, 1e-9);
    CHECK_NEAR(tr.peakVelocity, 0.5, 0.03);  // linear 1.0 over 2s
    CHECK(tr.peakVelocityParam == 100);
    CHECK(tr.snapParams == 0);
    CHECK(tr.visibleMoves == 1);  // pan moves while dim comes up
    CHECK(tr.dipRatio == 1.0);    // dark endpoint: no dip concept

    // Cue1 -> cue2: pan moves lit, dim B fades in; duration 4s.
    auto tr2 = sampleTransition(s, 0, 1);
    CHECK_NEAR(tr2.durationSec, 4.0, 1e-9);
    CHECK_NEAR(tr2.startIntensity, 1.0, 1e-9);
    CHECK_NEAR(tr2.endIntensity, 1.5, 1e-9);
    CHECK(tr2.visibleMoves == 1);
    CHECK(tr2.dipRatio > 0.99);  // intensity only rises
    bool sawMoving = false;
    for (const auto& smp : tr2.samples)
        if (smp.movingParams > 0) sawMoving = true;
    CHECK(sawMoving);

    // Dip: crossfade where out is fast, in is slow (per-class same class,
    // so use delay on the incoming cue: both dims fade but incoming
    // delayed via a second cue... model: cue-only, dim A leaves with
    // fadeOut 1s, dim B enters delayIn 2 + fadeIn 1).
    Sequence dip; dip.tracking = false;
    auto d1 = cue(1, {{100, dim(1)}}, "a");
    auto d2 = cue(2, {{200, dim(1)}}, "b");
    d2.timing.delayIn = 2; d2.timing.fadeIn = 1;
    d2.timing.fadeOut = 1;
    dip.cues = {d1, d2};
    auto dr = sampleTransition(dip, 0, 1);
    CHECK_NEAR(dr.durationSec, 3.0, 1e-9);
    CHECK(dr.minIntensity < 0.05);       // fully dark in the middle
    CHECK(dr.dipRatio < 0.1);
    CHECK(!dr.warnings.empty());

    // Snap + dark move: pan moves with everything dark, zero fade.
    Sequence dark; dark.tracking = true;
    auto k1 = cue(1, {{100, dim(0)}, {101, pan(0.1)}}, "preset");
    k1.timing.fadeIn = 1;
    auto k2 = cue(2, {{101, pan(0.9)}}, "move dark");  // no fade
    dark.cues = {k1, k2};
    auto kr = sampleTransition(dark, 0, 1);
    CHECK(kr.snapParams == 1);
    CHECK(kr.darkMoves == 1);
    CHECK(kr.visibleMoves == 0);
    CHECK_NEAR(kr.durationSec, 0.0, 1e-9);
    CHECK(kr.samples.size() == 2);  // t=0 and t=duration(0) endpoints

    // Per-class timing override lengthens only that class.
    Sequence pc; pc.tracking = true;
    auto p1 = cue(1, {{100, dim(0)}, {101, pan(0)}}, "a");
    auto p2 = cue(2, {{100, dim(1)}, {101, pan(1)}}, "b");
    p2.timing.fadeIn = 1;
    pb::ClassTiming ct; ct.delayIn = 1; ct.fadeIn = 4;
    p2.timing.perClass[AttrClass::Position] = ct;
    pc.cues = {p1, p2};
    auto pr = sampleTransition(pc, 0, 1);
    CHECK_NEAR(pr.durationSec, 5.0, 1e-9);
    // At t=1 dim done, pan not started.
    bool checkedMid = false;
    for (const auto& smp : pr.samples) {
        if (std::abs(smp.t - 1.0) < 1e-9) {
            CHECK_NEAR(smp.values.at(100).value, 1.0, 1e-9);
            CHECK_NEAR(smp.values.at(101).value, 0.0, 1e-9);
            checkedMid = true;
        }
    }
    CHECK(checkedMid);

    // Invalid indices + sample cap.
    CHECK(!sampleTransition(s, 0, 99).valid);
    CHECK(!sampleTransition(s, -2, 0).valid);
    TrajectoryOptions cap; cap.sampleHz = 1000; cap.maxSamples = 11;
    auto capped = sampleTransition(s, 0, 1, cap);
    CHECK(capped.samples.size() <= 11);
    CHECK(capped.describe().find("transition") != std::string::npos);
}

static void testProvenance() {
    Sequence s = cleanSeq();
    auto rep = trackedProvenance(s, 2);
    CHECK(rep.cues.size() == 3);
    // Cue2 settled: 100 (from cue1, age1), 101 (stored), 200 (stored).
    const auto& c2 = rep.cues[1];
    CHECK(c2.entries.size() == 3);
    for (const auto& e : c2.entries) {
        if (e.param == 100) {
            CHECK_NEAR(e.originCue, 1, 1e-9);
            CHECK(e.ageCues == 1);
            CHECK(!e.storedHere);
            CHECK_NEAR(e.value, 1.0, 1e-9);
        }
        if (e.param == 101) CHECK(e.storedHere && e.ageCues == 0);
    }
    // Cue3: pan still tracking from cue2 (age1), dims stored.
    CHECK(rep.maxAgeCues == 1);
    CHECK(rep.staleAtEnd.empty());

    // Stale: pan set in cue1, untouched for 5 more cues.
    Sequence st; st.tracking = true;
    st.cues.push_back(cue(1, {{101, pan(0.3)}, {100, dim(1)}}, "a"));
    for (int i = 2; i <= 6; ++i)
        st.cues.push_back(cue(i, {{100, dim(i / 10.0)}},
                              "c" + std::to_string(i)));
    auto sr = trackedProvenance(st, 3);
    CHECK(sr.maxAgeCues == 5);
    CHECK(sr.staleAtEnd.size() == 1 && sr.staleAtEnd[0] == 101);
    CHECK(!sr.warnings.empty());

    // Block resets; cue-only resets every cue.
    Sequence bl; bl.tracking = true;
    bl.cues.push_back(cue(1, {{100, dim(1)}, {101, pan(0.5)}}, "a"));
    auto blk = cue(2, {{200, dim(0.7)}}, "block"); blk.block = true;
    bl.cues.push_back(blk);
    auto br = trackedProvenance(bl);
    CHECK(br.cues[1].entries.size() == 1);
    CHECK(br.cues[1].entries[0].param == 200);

    Sequence co = cleanSeq(); co.tracking = false;
    auto cor = trackedProvenance(co);
    CHECK(cor.cues[1].entries.size() == 2);  // only stored values
    CHECK(cor.maxAgeCues == 0);
    CHECK(cor.describe().find("provenance") != std::string::npos);
}

static void testShadowing() {
    auto seqA = cleanSeq();  // cue2: 100=1, 101=0.8, 200=0.5
    Sequence seqB; seqB.tracking = true;
    seqB.cues = {cue(1, {{100, dim(0.4)}, {101, pan(0.1)}}, "b1")};
    Sequence seqC; seqC.tracking = true;
    seqC.cues = {cue(1, {{100, dim(0)}, {300, dim(0.9)}}, "c1")};

    ExecutorAssignment a; a.name = "main"; a.sequence = seqA; a.cueIndex = 1;
    a.priority = 0; a.assertionOrder = 1;
    ExecutorAssignment b; b.name = "fill"; b.sequence = seqB; b.cueIndex = 0;
    b.priority = 0; b.assertionOrder = 5;  // asserted later: wins LTP
    auto rep = analyzeShadowing({a, b});
    // 100 intensity HTP: main 1.0 beats fill 0.4.
    CHECK(rep.params.at(100).winner == 0);
    CHECK(rep.params.at(100).rule == "HTP");
    CHECK_NEAR(rep.params.at(100).winningValue, 1.0, 1e-9);
    // 101 position LTP: fill asserted later.
    CHECK(rep.params.at(101).winner == 1);
    CHECK(rep.params.at(101).rule == "LTP");
    // 200 only on main.
    CHECK(rep.params.at(200).rule == "only");
    CHECK(rep.fullyShadowed.empty());
    CHECK(rep.partiallyShadowed.size() == 2);

    // Master scaling flips HTP.
    ExecutorAssignment aDim = a; aDim.master = 0.2;  // 100 -> 0.2 < 0.4
    auto rep2 = analyzeShadowing({aDim, b});
    CHECK(rep2.params.at(100).winner == 1);
    CHECK_NEAR(rep2.params.at(100).winningValue, 0.4, 1e-9);

    // Higher priority zero blocks lit lower tier.
    ExecutorAssignment c; c.name = "inhibit-ish"; c.sequence = seqC;
    c.cueIndex = 0; c.priority = 10;
    auto rep3 = analyzeShadowing({a, c});
    CHECK(rep3.params.at(100).winner == 1);
    CHECK(rep3.params.at(100).blockedByZero);
    CHECK(rep3.params.at(100).rule == "priority");
    CHECK(!rep3.warnings.empty());

    // Fully shadowed: same params, lower priority everywhere.
    ExecutorAssignment low = b; low.priority = -1; low.name = "low";
    ExecutorAssignment high = a; high.priority = 5;
    auto rep4 = analyzeShadowing({high, low});
    CHECK(rep4.fullyShadowed.size() == 1 && rep4.fullyShadowed[0] == 1);

    // Off / disabled executors contribute nothing.
    ExecutorAssignment off = a; off.cueIndex = -1;
    ExecutorAssignment dis = b; dis.enabled = false;
    auto rep5 = analyzeShadowing({off, dis});
    CHECK(rep5.params.empty());
    CHECK(rep5.describe().find("shadowing") != std::string::npos);
}

static void testFit() {
    Sequence s; s.tracking = true;
    auto c1 = cue(1, {{100, dim(1)}}, "a");
    c1.timing.fadeIn = 2;
    c1.timing.trigger = pb::TriggerMode::Follow;
    c1.timing.followTime = 3;
    auto c2 = cue(2, {{100, dim(0.5)}}, "b");
    c2.timing.fadeIn = 4;  // manual next: dwell 5
    auto c3 = cue(3, {{100, dim(0)}}, "c");
    c3.timing.fadeIn = 1;
    s.cues = {c1, c2, c3};
    // Timeline: c1 0-2, follow 3 -> c2 5-9, dwell 5 -> c3 14-15.
    CHECK_NEAR(estimateDurationSec(s, 5), 15.0, 1e-9);

    // Fit to 30s: everything scales 2x.
    auto plan = fitDuration(s, 30);
    CHECK(plan.feasible);
    CHECK_NEAR(plan.scale, 2.0, 0.01);
    CHECK_NEAR(plan.achievedSec, 30.0, 0.3);
    CHECK_NEAR(plan.scaled.cues[0].timing.fadeIn, 4.0, 0.05);
    CHECK_NEAR(plan.scaled.cues[0].timing.followTime, 6.0, 0.05);
    // Values untouched.
    CHECK_NEAR(plan.scaled.cues[1].values.at(100).value, 0.5, 1e-9);

    // Fit to 7.5s: scale 0.5.
    auto half = fitDuration(s, 7.5);
    CHECK(half.feasible);
    CHECK_NEAR(half.scale, 0.5, 0.01);

    // Infeasible: target below min-scale duration (15*0.25=3.75).
    auto tiny = fitDuration(s, 1.0);
    CHECK(!tiny.feasible);
    CHECK_NEAR(tiny.scale, 0.25, 1e-9);
    CHECK_NEAR(tiny.achievedSec, 3.75, 0.05);
    CHECK(!tiny.warnings.empty());

    // Timecode anchor does not scale.
    Sequence tc = s;
    tc.cues[2].timing.trigger = pb::TriggerMode::Timecode;
    tc.cues[2].timing.timecodeSec = 60;
    CHECK_NEAR(estimateDurationSec(tc, 5), 61.0, 1e-9);
    auto tcPlan = fitDuration(tc, 30);  // anchor at 60 makes 30 impossible
    CHECK(!tcPlan.feasible);
    bool warnedTc = false;
    for (const auto& w : tcPlan.warnings)
        if (w.find("timecode") != std::string::npos) warnedTc = true;
    CHECK(warnedTc);

    // Min fade floor.
    FitOptions fo; fo.minFadeSec = 1.5;
    auto floored = fitDuration(s, 7.5, fo);
    for (const auto& c : floored.scaled.cues)
        if (c.timing.fadeIn > 0) CHECK(c.timing.fadeIn >= 1.5 - 1e-9);

    // Degenerate inputs.
    CHECK(!fitDuration(Sequence{}, 10).feasible);
    CHECK(!fitDuration(s, 0).feasible);
    CHECK_NEAR(estimateDurationSec(Sequence{}), 0.0, 1e-9);
    CHECK(plan.describe().find("fit") != std::string::npos);
}

static void testCleanup() {
    Sequence s; s.tracking = true;
    s.cues = {cue(1, {{100, dim(1)}, {101, pan(0.2)}}, "a"),
              cue(2, {{100, dim(1)}, {101, pan(0.8)}}, "b"),  // 100 redundant
              cue(3, {{101, pan(0.8)}, {200, dim(0.5)}}, "c"),  // 101 redundant
              cue(4, {{200, dim(0.5)}}, "d")};  // all redundant -> empty
    auto res = cleanupTracking(s);
    CHECK(res.removedValues == 3);
    CHECK(res.verified);
    CHECK(res.sequence.cues.size() == 4);  // empty cue kept by default
    CHECK(res.sequence.cues[3].values.empty());
    // Settled states identical cue by cue.
    for (std::size_t i = 0; i < 4; ++i) {
        auto a = s.trackedValues(i), b = res.sequence.trackedValues(i);
        CHECK(a.size() == b.size());
        for (const auto& [k, v] : a) CHECK_NEAR(b.at(k).value, v.value, 1e-9);
    }

    // Drop empty cues, but never follow/timecode triggers.
    CleanupOptions drop; drop.dropEmptyCues = true;
    auto dropped = cleanupTracking(s, drop);
    CHECK(dropped.removedCues == 1);
    CHECK(dropped.sequence.cues.size() == 3);
    CHECK(dropped.verified);
    Sequence trig = s;
    trig.cues[3].timing.trigger = pb::TriggerMode::Follow;
    trig.cues[3].timing.followTime = 2;
    auto keptTrig = cleanupTracking(trig, drop);
    CHECK(keptTrig.removedCues == 0);

    // Block cue values are never redundant.
    Sequence bl; bl.tracking = true;
    auto blk = cue(2, {{100, dim(1)}}, "block"); blk.block = true;
    bl.cues = {cue(1, {{100, dim(1)}}, "a"), blk};
    auto blRes = cleanupTracking(bl);
    CHECK(blRes.removedValues == 0);
    CHECK(blRes.verified);

    // Cue-only: no redundancy removal.
    Sequence co = s; co.tracking = false;
    auto coRes = cleanupTracking(co);
    CHECK(coRes.removedValues == 0);
    CHECK(coRes.verified);

    // Snapping near 0/1.
    Sequence sn; sn.tracking = true;
    sn.cues = {cue(1, {{100, dim(0.99)}, {200, dim(0.01)},
                       {101, pan(0.5)}}, "a")};
    CleanupOptions snap; snap.snapThreshold = 0.02;
    auto snRes = cleanupTracking(sn, snap);
    CHECK(snRes.snappedValues == 2);
    CHECK_NEAR(snRes.sequence.cues[0].values.at(100).value, 1.0, 1e-9);
    CHECK_NEAR(snRes.sequence.cues[0].values.at(200).value, 0.0, 1e-9);
    CHECK_NEAR(snRes.sequence.cues[0].values.at(101).value, 0.5, 1e-9);
    CHECK(snRes.verified);
    CHECK(snRes.describe().find("cleanup") != std::string::npos);
}

static void testPerf() {
    Sequence big; big.tracking = true;
    for (int i = 1; i <= 500; ++i) {
        ValueMap v;
        for (int p = 0; p < 20; ++p)
            v[p * 100] = {(i % 10) / 10.0,
                          p % 2 ? AttrClass::Position : AttrClass::Intensity};
        auto c = cue(i, v, "cue" + std::to_string(i));
        c.timing.fadeIn = 2;
        if (i % 3 == 0) {
            c.timing.trigger = pb::TriggerMode::Follow;
            c.timing.followTime = 1;
        }
        big.cues.push_back(c);
    }
    const auto t0 = std::chrono::steady_clock::now();
    for (int rep = 0; rep < 5; ++rep) {
        (void)auditSequence(big);
        (void)trackedProvenance(big);
        (void)cleanupTracking(big);
        (void)fitDuration(big, 900);
        (void)sampleTransition(big, 250, 251);
    }
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0)
                          .count();
    std::cout << "play6 perf: 5x (audit+provenance+cleanup+fit+trajectory) "
                 "on 500 cues x 20 params in "
              << ms << " ms\n";
    CHECK(ms < 1000.0);
}

int main() {
    testAudit();
    testTrajectory();
    testProvenance();
    testShadowing();
    testFit();
    testCleanup();
    testPerf();
    std::cout << "play6: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
