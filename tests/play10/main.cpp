// LUMEN play10 tests: param remap, fingerprint/library dedup, GO
// schedule workload, utilization/travel, cue thinning, fade
// synthesis, recovery planning.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play10/play10.cpp
//        tests/play10/main.cpp -o /tmp/play10_tests
#include "lumen/play10/play10.hpp"

#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::play10;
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
static ParamValue col(double v) { return {v, AttrClass::Color}; }

// Tracking: 1 open, 2 move, 3 blackout, 10 reopen.
static Sequence showSeq() {
    Sequence s; s.id = 7; s.name = "Main"; s.tracking = true;
    s.cues = {cue(1, {{100, dim(1)}, {101, pan(0.2)}, {200, dim(0.5)}}, "Open"),
              cue(2.5, {{101, pan(0.8)}}, "Move"),
              cue(3, {{100, dim(0)}, {200, dim(0)}}, "Blackout"),
              cue(10, {{100, dim(0.8)}}, "Reopen")};
    return s;
}

static void testRemap() {
    Sequence s = showSeq();
    // Swap fixture 100<->200 ids, move pan 101->301, unused 999.
    auto r = remapParams(s, {{100, 200}, {200, 100}, {101, 301}, {999, 1}});
    CHECK(r.valid && r.verified);
    CHECK(r.remapped == 7 && r.kept == 0 && r.collisionCount == 0);
    CHECK(r.unusedMappings.size() == 1 && r.unusedMappings[0] == 999);
    CHECK_NEAR(r.sequence.cues[0].values.at(200).value, 1.0, 1e-9);
    CHECK_NEAR(r.sequence.cues[0].values.at(100).value, 0.5, 1e-9);
    CHECK(r.sequence.cues[1].values.count(301));
    CHECK(r.describe().find("verified=yes") != std::string::npos);

    // Unmapped keep / drop / error.
    auto keep = remapParams(s, {{100, 500}});
    CHECK(keep.valid && keep.kept == 4);  // 101 x2 + 200 x2
    RemapOptions drop; drop.unmapped = UnmappedPolicy::Drop;
    auto dropped = remapParams(s, {{100, 500}}, drop);
    CHECK(dropped.valid && dropped.dropped == keep.kept && dropped.verified);
    CHECK(dropped.sequence.cues[0].values.size() == 1);
    RemapOptions err; err.unmapped = UnmappedPolicy::Error;
    CHECK(!remapParams(s, {{100, 500}}, err).valid);

    // Collision: 100 and 200 both -> 900 in cue 1 (and cue 3).
    std::map<ParamId, ParamId> collide{{100, 900}, {200, 900}};
    CHECK(!remapParams(s, collide).valid);  // Error policy default
    RemapOptions htp; htp.collisions = CollisionPolicy::HtpIntensityElseLast;
    auto h = remapParams(s, collide, htp);
    CHECK(h.valid && h.collisionCount == 2 && !h.verified);
    CHECK_NEAR(h.sequence.cues[0].values.at(900).value, 1.0, 1e-9);
    RemapOptions avg; avg.collisions = CollisionPolicy::Average;
    CHECK_NEAR(remapParams(s, collide, avg)
                   .sequence.cues[0].values.at(900).value, 0.75, 1e-9);
    RemapOptions first; first.collisions = CollisionPolicy::KeepFirst;
    CHECK_NEAR(remapParams(s, collide, first)
                   .sequence.cues[0].values.at(900).value, 1.0, 1e-9);
    RemapOptions last; last.collisions = CollisionPolicy::KeepLast;
    CHECK_NEAR(remapParams(s, collide, last)
                   .sequence.cues[0].values.at(900).value, 0.5, 1e-9);

    // Kept unmapped colliding with a remapped target.
    auto kc = remapParams(s, {{100, 200}}, htp);
    CHECK(kc.valid && kc.collisionCount == 2);
    CHECK_NEAR(kc.sequence.cues[0].values.at(200).value, 1.0, 1e-9);

    // Identity + non-finite.
    auto id = remapParams(s, {{100, 100}});
    CHECK(id.valid && id.identity == 3 && id.verified);
    Sequence bad = s;
    bad.cues[0].values[100].value =
        std::numeric_limits<double>::quiet_NaN();
    CHECK(!remapParams(bad, {}).valid);
    CHECK(remapParams(Sequence{}, {{1, 2}}).valid);
}

static void testFingerprintLibrary() {
    Sequence a = showSeq();
    Sequence b = a; b.id = 8; b.name = "Copy";
    auto fa = fingerprintSequence(a), fb = fingerprintSequence(b);
    CHECK(fa.hex == fb.hex && fa.hex.size() == 16);  // names ignored
    CHECK(fa.cues == 4 && fa.params == 3);
    FingerprintOptions names; names.includeNames = true;
    CHECK(fingerprintSequence(a, names).hex !=
          fingerprintSequence(b, names).hex);
    Sequence c = a; c.cues[0].values[100] = dim(0.9);
    CHECK(fingerprintSequence(c).hex != fa.hex);
    // Sub-quantum change is invisible; timing change is not (default).
    Sequence d = a; d.cues[0].values[100] = dim(0.9996);
    CHECK(fingerprintSequence(d).hex == fa.hex);
    Sequence e = a; e.cues[0].timing.fadeIn = 3.0;
    CHECK(fingerprintSequence(e).hex != fa.hex);
    FingerprintOptions noTiming; noTiming.includeTiming = false;
    CHECK(fingerprintSequence(e, noTiming).hex ==
          fingerprintSequence(a, noTiming).hex);

    CHECK_NEAR(sequenceSimilarity(a, a).score, 1.0, 1e-9);
    CHECK_NEAR(sequenceSimilarity(Sequence{}, Sequence{}).score, 1.0, 1e-9);
    CHECK_NEAR(sequenceSimilarity(a, Sequence{}).score, 0.0, 1e-9);
    Sequence half = a; half.cues.erase(half.cues.begin() + 2,
                                       half.cues.end());
    auto sim = sequenceSimilarity(a, half);
    CHECK(sim.commonCues == 2);
    CHECK_NEAR(sim.cueJaccard, 0.5, 1e-9);
    CHECK_NEAR(sim.valueScore, 1.0, 1e-9);
    CHECK_NEAR(sim.score, 0.75, 1e-9);

    // Library: a, exact copy b, near copy c (one value off), other.
    Sequence other; other.id = 9; other.name = "Other";
    other.cues = {cue(1, {{700, dim(1)}}), cue(2, {{700, dim(0)}})};
    auto lib = analyzeLibrary({a, b, c, other}, 0.9);
    CHECK(lib.entries.size() == 4 && lib.pairsCompared == 6);
    CHECK(lib.groups.size() == 1);
    CHECK(lib.groups[0].indices.size() == 3);
    CHECK(!lib.groups[0].exact);  // c differs
    CHECK(lib.groups[0].minSimilarity >= 0.9);
    auto exactOnly = analyzeLibrary({a, b, other}, 0.999);
    CHECK(exactOnly.groups.size() == 1 && exactOnly.groups[0].exact);
    CHECK(analyzeLibrary({}, 0.9).groups.empty());
    CHECK(lib.describe().find("duplicate group") != std::string::npos);
}

static void testGoSchedule() {
    std::vector<GoEvent> ev = {
        {0.0, 1, 1, 3.0, "open"}, {0.1, 2, 1, 2.0, "wash"},
        {5.0, 1, 2, 1.0, ""},     {5.2, 1, 3, 1.0, "early"},
        {20.0, 3, 1, 0.0, "snap"}};
    auto r = analyzeGoSchedule(ev);
    CHECK(r.valid && r.sorted.size() == 5);
    CHECK(r.collisions.size() == 2);  // (0,0.1) and (5,5.2)
    bool sameExec = false;
    for (auto& c : r.collisions) sameExec |= c.sameExecutor;
    CHECK(sameExec);
    CHECK(r.peakConcurrentFades == 2);
    CHECK(r.peakGoInWindow == 4);  // 0..5.2 inside 10 s
    CHECK_NEAR(r.suggestedTimes[0], 0.0, 1e-9);
    CHECK_NEAR(r.suggestedTimes[1], 0.35, 1e-9);
    CHECK_NEAR(r.suggestedTimes[3], 5.35, 1e-9);
    CHECK_NEAR(r.totalStaggerDelaySec, 0.4, 1e-9);
    for (std::size_t i = 1; i < r.suggestedTimes.size(); ++i)
        CHECK(r.suggestedTimes[i] - r.suggestedTimes[i - 1] >= 0.35 - 1e-9);

    // Unsorted input, fade overlap peak, warnings.
    std::vector<GoEvent> many;
    for (int i = 0; i < 6; ++i)
        many.push_back({10.0 - i, i + 1, 1, 10.0, ""});
    GoScheduleOptions o; o.maxConcurrentFades = 4;
    auto m = analyzeGoSchedule(many, o);
    CHECK(m.sorted[0].timeSec == 5.0);
    CHECK(m.peakConcurrentFades == 6);
    CHECK(!m.warnings.empty());

    CHECK(analyzeGoSchedule({}).valid);
    CHECK(!analyzeGoSchedule({{-1, 1, 1, 0, ""}}).valid);
    CHECK(!analyzeGoSchedule({{0, 1, 1, -2, ""}}).valid);
    GoScheduleOptions bad; bad.reactionSec = -1;
    CHECK(!analyzeGoSchedule(ev, bad).valid);
}

static void testUtilization() {
    Sequence s = showSeq();
    // Follow timing on cue 1: dwell = 0+1+2 = 3; others manual 5.
    s.cues[0].timing.trigger = pb::TriggerMode::Follow;
    s.cues[0].timing.fadeIn = 1.0;
    s.cues[0].timing.followTime = 2.0;
    auto r = paramUtilization(s);
    CHECK(r.params.size() == 3);
    CHECK_NEAR(r.totalDwellSec, 18.0, 1e-9);
    const ParamUtil* p100 = nullptr;
    const ParamUtil* p101 = nullptr;
    for (auto& u : r.params) {
        if (u.param == 100) p100 = &u;
        if (u.param == 101) p101 = &u;
    }
    CHECK(p100 && p101);
    // 100 settled: 1,1,0,0.8 -> travel 1.8, moves 2, reversal 1.
    CHECK_NEAR(p100->travel, 1.8, 1e-9);
    CHECK(p100->moves == 2 && p100->reversals == 1);
    CHECK(p100->cuesPresent == 4 && p100->cuesStored == 3);
    CHECK_NEAR(p100->meanValue, (3 + 5 + 0 + 4) / 18.0, 1e-9);
    CHECK_NEAR(p100->activeFraction, 13.0 / 18.0, 1e-9);
    CHECK_NEAR(p100->saturatedFraction, 8.0 / 18.0, 1e-9);
    CHECK(!p100->neverLit && !p100->alwaysOn);
    // 101 pan: 0.2,0.8,0.8,0.8 -> travel 0.6.
    CHECK_NEAR(p101->travel, 0.6, 1e-9);
    CHECK(r.params[0].param == 100);  // most travel first

    // Never-lit + always-on.
    Sequence t; t.cues = {cue(1, {{1, dim(0)}, {2, dim(1)}}),
                          cue(2, {{1, dim(0.01)}})};
    auto u = paramUtilization(t);
    CHECK(u.neverLit.size() == 1 && u.neverLit[0] == 1);
    CHECK(u.alwaysOn.size() == 1 && u.alwaysOn[0] == 2);
    CHECK(paramUtilization(Sequence{}).params.empty());
    CHECK(r.describe().find("utilization") != std::string::npos);
}

static void testThin() {
    Sequence s;
    s.tracking = true;
    for (int i = 1; i <= 8; ++i)
        s.cues.push_back(cue(i, {{100, dim(i / 10.0)},
                                 {101, pan(i / 20.0)}}));
    ThinOptions o; o.keepEvery = 2;
    auto r = thinSequence(s, o);
    CHECK(r.valid && r.settledPreserved);
    CHECK(r.keptCues.size() == 5);   // 1,3,5,7 + last 8
    CHECK(r.removedCues.size() == 3);
    CHECK(r.sequence.cues[0].block);  // materialised settled state
    CHECK_NEAR(r.sequence.trackedValues(1).at(100).value, 0.3, 1e-9);
    CHECK(r.maxRemovedDeviation > 0);

    // Block + follow cues survive regardless of stride.
    Sequence t = s;
    t.cues[1].block = true;
    t.cues[3].timing.trigger = pb::TriggerMode::Follow;
    t.cues[3].timing.followTime = 1.0;
    auto rt = thinSequence(t, o);
    bool kept2 = false, kept4 = false;
    for (double n : rt.keptCues) { kept2 |= n == 2; kept4 |= n == 4; }
    CHECK(kept2 && kept4 && rt.settledPreserved);

    // Follow dwell absorption: kept follow cue 1 (follow 1s), removed
    // cue 2 (fade 2 + follow 3) -> follow becomes 1+0+2+3 = 6.
    Sequence f; f.tracking = true;
    f.cues = {cue(1, {{100, dim(1)}}), cue(2, {{100, dim(0.5)}}),
              cue(3, {{100, dim(0)}})};
    f.cues[0].timing.trigger = pb::TriggerMode::Follow;
    f.cues[0].timing.followTime = 1.0;
    f.cues[1].timing.fadeIn = 2.0;
    f.cues[1].timing.followTime = 3.0;
    ThinOptions fo; fo.keepEvery = 2; fo.keepAutoTrigger = false;
    auto rf = thinSequence(f, fo);
    CHECK(rf.keptCues.size() == 2);
    CHECK_NEAR(rf.sequence.cues[0].timing.followTime, 6.0, 1e-9);

    // Cue-only: stored values untouched, no block inflation.
    Sequence co; co.tracking = false; co.cues = s.cues;
    auto rc = thinSequence(co, o);
    CHECK(rc.settledPreserved && !rc.sequence.cues[0].block);

    ThinOptions bad; bad.keepEvery = 1;
    CHECK(!thinSequence(s, bad).valid);
    CHECK(thinSequence(Sequence{}, o).valid);
}

static void testFadeSynth() {
    ValueMap from{{100, dim(1)}, {101, pan(0.2)}, {102, col(0)}};
    ValueMap to{{100, dim(0)}, {101, pan(0.8)}, {102, col(0.5)}};
    FadeSynthOptions o;
    o.maxVelocity = 0.5;      // intensity delta 1 -> 2 s fade
    o.deadlineSec = 10.0;
    auto r = synthesizeFade(from, to, o);
    CHECK(r.valid && r.feasible);
    CHECK(r.classes.size() == 3);
    CHECK(r.classes[0].cls == AttrClass::Intensity);
    CHECK_NEAR(r.classes[0].fadeSec, 2.0, 1e-9);
    // Dimming: position/color delayed until intensity done (2 s).
    CHECK_NEAR(r.classes[1].delaySec, 2.0, 1e-9);
    CHECK_NEAR(r.classes[1].fadeSec, 1.2, 1e-9);  // 0.6/0.5 grid 0.1
    CHECK_NEAR(r.settleSec, 3.2, 1e-9);
    CHECK_NEAR(r.intensityDip, 0.0, 1e-9);
    CHECK(r.timing.perClass.count(AttrClass::Position));
    CHECK_NEAR(r.timing.fadeIn, 2.0, 1e-9);  // slowest class

    // Tight deadline: stagger skipped, then infeasible settle.
    FadeSynthOptions tight = o; tight.deadlineSec = 2.5;
    auto rt = synthesizeFade(from, to, tight);
    CHECK(rt.valid && rt.feasible);  // no stagger: settle 2.0
    CHECK_NEAR(rt.classes[1].delaySec, 0.0, 1e-9);
    FadeSynthOptions impossible = o; impossible.deadlineSec = 1.0;
    auto ri = synthesizeFade(from, to, impossible);
    CHECK(ri.valid && !ri.feasible && !ri.warnings.empty());

    // Per-class cap + max fade clamp infeasibility.
    FadeSynthOptions capped = o;
    capped.classVelocity[AttrClass::Position] = 0.05;  // needs 12 s
    capped.maxFadeSec = 5.0;
    auto rc = synthesizeFade(from, to, capped);
    CHECK(!rc.feasible);
    for (auto& c : rc.classes)
        if (c.cls == AttrClass::Position) CHECK_NEAR(c.fadeSec, 5.0, 1e-9);

    // No change / brightening (no stagger) / invalid.
    auto none = synthesizeFade(from, from, o);
    CHECK(none.valid && none.classes.empty() && none.settleSec == 0);
    auto up = synthesizeFade(to, from, o);
    CHECK_NEAR(up.classes[1].delaySec, 0.0, 1e-9);
    FadeSynthOptions bad; bad.maxVelocity = 0;
    CHECK(!synthesizeFade(from, to, bad).valid);
    CHECK(r.describe().find("fade-synth") != std::string::npos);
}

static void testRecovery() {
    Sequence s = showSeq();
    // Stage look = cue 2.5 settled exactly; failure at cue 2.5.
    ValueMap current = s.trackedValues(1);
    auto r = planRecovery(s, current, 2.5);
    CHECK(r.valid && r.hasRecommendation && r.feasible);
    CHECK(r.recommended.cueNumber == 2.5);
    CHECK_NEAR(r.recommended.jump, 0.0, 1e-9);
    CHECK_NEAR(r.suggestedFadeSec, 0.0, 1e-9);
    CHECK(r.candidates.size() == 5);  // 4 cues + blackout
    for (std::size_t i = 1; i < r.candidates.size(); ++i)
        CHECK(r.candidates[i].score >= r.candidates[i - 1].score);

    // Dark stage, failure late: blackout / blackout cue wins, fade > 0
    // when the best jump is non-trivial.
    ValueMap dark{{100, dim(0)}, {101, pan(0.8)}, {200, dim(0)}};
    auto rd = planRecovery(s, dark, 10);
    CHECK(rd.recommended.cueNumber == 3 || rd.recommended.blackout);
    CHECK_NEAR(rd.recommended.jump, 0.0, 1e-9);

    ValueMap weird{{100, dim(0.37)}, {101, pan(0.5)}, {200, dim(0.11)}};
    RecoveryOptions capped; capped.maxJump = 0.01;
    auto rw = planRecovery(s, weird, 1, capped);
    CHECK(rw.valid && !rw.feasible && !rw.warnings.empty());
    CHECK(rw.suggestedFadeSec >= 0.5 && rw.suggestedFadeSec <= 5.0);

    RecoveryOptions noDark; noDark.allowBlackout = false;
    CHECK(planRecovery(s, current, 1, noDark).candidates.size() == 4);
    CHECK(!planRecovery(Sequence{}, current, 1, noDark).valid);
    CHECK(planRecovery(Sequence{}, current, 1).hasRecommendation);
    CHECK(r.describe().find("recovery") != std::string::npos);
}

static void testPerf() {
    Sequence s; s.tracking = true;
    for (int i = 1; i <= 500; ++i) {
        ValueMap v;
        for (int p = 0; p < 20; ++p)
            v[100 + p] = {(i * (p + 3) % 97) / 97.0,
                          p % 4 == 0 ? AttrClass::Intensity
                                     : AttrClass::Position};
        Cue c = cue(i, v);
        c.timing.fadeIn = 1.0;
        if (i % 3 == 0) {
            c.timing.trigger = pb::TriggerMode::Follow;
            c.timing.followTime = 0.5;
        }
        s.cues.push_back(c);
    }
    std::vector<GoEvent> ev;
    for (int i = 0; i < 500; ++i)
        ev.push_back({i * 0.7, 1 + i % 8, i + 1.0, 2.0, ""});
    std::vector<Sequence> lib(12, s);
    auto t0 = std::chrono::steady_clock::now();
    std::map<ParamId, ParamId> mapping;
    for (int p = 0; p < 20; ++p) mapping[100 + p] = 500 + p;
    auto remap = remapParams(s, mapping);
    auto fp = fingerprintSequence(s);
    auto libR = analyzeLibrary(lib, 0.95);
    auto sched = analyzeGoSchedule(ev);
    auto util = paramUtilization(s);
    auto thin = thinSequence(s);
    auto fade = synthesizeFade(s.trackedValues(0), s.trackedValues(499));
    auto rec = planRecovery(s, s.trackedValues(250), 251);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "perf: play10 500-cue x 20-param suite in " << ms
              << " ms (budget 2000 ms)\n";
    CHECK(remap.valid && remap.verified);
    CHECK(fp.cues == 500);
    CHECK(libR.groups.size() == 1);
    CHECK(sched.valid && util.params.size() == 20);
    CHECK(thin.settledPreserved && fade.valid && rec.valid);
    CHECK(ms < 2000);
}

int main() {
    testRemap();
    testFingerprintLibrary();
    testGoSchedule();
    testUtilization();
    testThin();
    testFadeSynth();
    testRecovery();
    testPerf();
    std::cout << "play10: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}
