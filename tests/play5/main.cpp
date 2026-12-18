// LUMEN play5 tests: show timeline, blind merge, output limiter, standby,
// section repeats, take compare.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play5/play5.cpp
//        tests/play5/main.cpp -o /tmp/play5_tests
#include "lumen/play5/play5.hpp"

#include <chrono>
#include <cmath>
#include <iostream>

using namespace lumen::play5;
namespace pb = lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v, const std::string& name = "") {
    Cue c; c.number = n; c.values = std::move(v); c.name = name; return c;
}
// Params: 100 dim A, 101 pan A, 200 dim B, 201 pan B.
static Sequence showSeq() {
    Sequence s; s.id = 1; s.name = "Main"; s.tracking = true;
    auto c1 = cue(1, {{100, {1.0, AttrClass::Intensity}},
                      {101, {0.2, AttrClass::Position}}}, "open");
    c1.timing.fadeIn = 2.0;
    c1.timing.trigger = pb::TriggerMode::Follow;
    c1.timing.followTime = 3.0;
    auto c2 = cue(2, {{101, {0.8, AttrClass::Position}},
                      {200, {0.5, AttrClass::Intensity}}}, "move");
    c2.timing.fadeIn = 4.0;  // manual GO after this
    auto c3 = cue(3, {{100, {0.0, AttrClass::Intensity}},
                      {200, {0.0, AttrClass::Intensity}}}, "blackout");
    c3.timing.fadeIn = 1.0;
    c3.timing.trigger = pb::TriggerMode::Timecode;
    c3.timing.timecodeSec = 60.0;
    s.cues = {c1, c2, c3};
    return s;
}

static void testTimeline() {
    auto seq = showSeq();
    TimelineOptions opts; opts.manualDwellSec = 5.0;
    auto tl = simulateShow(seq, opts);
    CHECK(tl.events.size() == 3);
    // cue1 at 0, settles 2; follow 3 -> cue2 at 5, settles 9;
    // cue3 is timecode at 60 (manual dwell does not apply).
    CHECK_NEAR(tl.events[0].startSec, 0, 1e-9);
    CHECK_NEAR(tl.events[0].settleSec, 2, 1e-9);
    CHECK_NEAR(tl.events[1].startSec, 5, 1e-9);
    CHECK(!tl.events[1].assumedManual);
    CHECK_NEAR(tl.events[2].startSec, 60, 1e-9);
    CHECK_NEAR(tl.totalSec, 61, 1e-9);
    CHECK(tl.followCues == 1 && tl.timecodeCues == 1 && tl.manualCues == 1);
    CHECK(tl.peakConcurrentFades == 1);
    CHECK(tl.events[0].changedParams == 2);
    CHECK(tl.activity.at(101).changes == 2);   // cues 1 and 2
    CHECK_NEAR(tl.activity.at(101).firstChangeSec, 0, 1e-9);
    CHECK_NEAR(tl.activity.at(101).lastChangeSec, 5, 1e-9);
    CHECK(tl.describe().find("3 cues") != std::string::npos);

    // Manual assumption + rate scaling.
    Sequence man; man.tracking = true;
    auto m1 = cue(1, {{100, {1, AttrClass::Intensity}}});
    m1.timing.fadeIn = 2.0;
    auto m2 = cue(2, {{100, {0, AttrClass::Intensity}}});
    m2.timing.fadeIn = 2.0;
    man.cues = {m1, m2};
    TimelineOptions mo; mo.manualDwellSec = 4.0; mo.rate = 2.0;
    auto mt = simulateShow(man, mo);
    CHECK(mt.events[1].assumedManual);
    CHECK_NEAR(mt.events[1].startSec, 1.0 + 2.0, 1e-9);  // settle/rate + dwell/rate
    CHECK_NEAR(mt.totalSec, 4.0, 1e-9);

    // Overlap: timecode cue starts during the previous fade.
    Sequence ov = man;
    ov.cues[1].timing.trigger = pb::TriggerMode::Timecode;
    ov.cues[1].timing.timecodeSec = 1.0;  // cue1 fade is 2s
    auto ot = simulateShow(ov);
    CHECK_NEAR(ot.events[0].overlapSec, 1.0, 1e-9);
    CHECK(ot.peakConcurrentFades == 2);
    bool warned = false;
    for (auto& w : ot.warnings) if (w.find("overlap") != std::string::npos) warned = true;
    CHECK(warned);

    // Out-of-order timecode clamps + warns; redundant cue warns;
    // long blackout warns; invalid rate falls back.
    Sequence bad; bad.tracking = true;
    auto b1 = cue(1, {{100, {0, AttrClass::Intensity}}});
    b1.timing.trigger = pb::TriggerMode::Timecode; b1.timing.timecodeSec = 100;
    auto b2 = cue(2, {{100, {0, AttrClass::Intensity}}});  // changes nothing
    b2.timing.trigger = pb::TriggerMode::Timecode; b2.timing.timecodeSec = 50;
    bad.cues = {b1, b2};
    TimelineOptions bo; bo.rate = 0.0; bo.blackoutWarnSec = 1.0;
    auto bt = simulateShow(bad, bo);
    CHECK_NEAR(bt.events[1].startSec, 100, 1e-9);
    CHECK(bt.warnings.size() >= 3);
    CHECK(simulateShow(Sequence{}).events.empty());

    // settleSeconds honours per-class overrides.
    Cue pc = cue(1, {});
    pc.timing.fadeIn = 1.0;
    pc.timing.perClass[AttrClass::Position].delayIn = 2.0;
    pc.timing.perClass[AttrClass::Position].fadeIn = 3.0;
    CHECK_NEAR(settleSeconds(pc), 5.0, 1e-9);
}

static void testBlind() {
    ValueMap live{{100, {0.5, AttrClass::Intensity}},
                  {101, {0.2, AttrClass::Position}},
                  {102, {0.3, AttrClass::Color}}};
    BlindSession bs;
    CHECK(!bs.active());
    bs.set(100, {0.9, AttrClass::Intensity});  // inactive: no-op
    bs.begin(live);
    CHECK(bs.active() && !bs.dirty());
    bs.set(100, {0.9, AttrClass::Intensity});   // blind edit
    bs.erase(102);                               // blind erase
    bs.set(103, {1.0, AttrClass::Beam});         // blind add
    CHECK(bs.dirty());
    CHECK(bs.editedParams() == std::vector<ParamId>({100, 102, 103}));

    // Live moves on: 101 changes (kept), 100 also changes (conflict).
    ValueMap live2 = live;
    live2[100] = {0.7, AttrClass::Intensity};
    live2[101] = {0.6, AttrClass::Position};

    auto flag = bs.preview(live2, MergePolicy::FlagOnly);
    CHECK(!flag.clean());
    CHECK(flag.conflicts.size() == 1 && flag.conflicts[0].param == 100);
    CHECK_NEAR(flag.merged.at(100).value, 0.7, 1e-9);   // live kept
    CHECK_NEAR(flag.merged.at(101).value, 0.6, 1e-9);   // live-only kept
    CHECK(flag.merged.count(102) == 0);                  // blind erase landed
    CHECK_NEAR(flag.merged.at(103).value, 1.0, 1e-9);   // blind add landed
    CHECK(flag.keptLive == std::vector<ParamId>({101}));
    CHECK(flag.describe().find("conflict") != std::string::npos);

    auto pref = bs.preview(live2, MergePolicy::PreferBlind);
    CHECK_NEAR(pref.merged.at(100).value, 0.9, 1e-9);
    CHECK(pref.conflicts.size() == 1);  // still reported

    // Both sides making the same change is not a conflict.
    ValueMap live3 = live;
    live3[100] = {0.9, AttrClass::Intensity};
    auto same = bs.preview(live3, MergePolicy::FlagOnly);
    CHECK(same.clean());
    CHECK_NEAR(same.merged.at(100).value, 0.9, 1e-9);

    // Erase-vs-edit conflicts; undo restores edits step by step.
    ValueMap live4 = live;
    live4[102] = {0.8, AttrClass::Color};
    auto ev = bs.preview(live4, MergePolicy::FlagOnly);
    CHECK(ev.conflicts.size() == 1 && ev.conflicts[0].param == 102);
    CHECK(!ev.conflicts[0].blind.has_value());
    CHECK(bs.undo());  // undo add 103
    CHECK(bs.editedParams() == std::vector<ParamId>({100, 102}));
    bs.accept(flag);
    CHECK(!bs.dirty() && !bs.canUndo());
    CHECK_NEAR(bs.base().at(100).value, 0.7, 1e-9);
    bs.cancel();
    CHECK(!bs.active());
    // Clamping on edit.
    bs.begin(live);
    bs.set(100, {2.5, AttrClass::Intensity});
    CHECK_NEAR(bs.blind().at(100).value, 1.0, 1e-9);
}

static void testLimiter() {
    OutputLimiter lim;
    LimitRule global; global.maxValue = 0.8;
    CHECK(lim.setGlobalRule(global));
    LimitRule bad; bad.minValue = 0.9; bad.maxValue = 0.1;
    CHECK(!lim.setGlobalRule(bad));
    LimitRule slew; slew.maxSlewPerSec = 0.5;
    CHECK(lim.setParamRule(100, slew));
    LimitRule pos; pos.minValue = 0.1; pos.maxValue = 0.6;
    CHECK(lim.setClassRule(AttrClass::Position, pos));
    // Effective rule intersects layers.
    auto eff = lim.effectiveRule(101, AttrClass::Position);
    CHECK_NEAR(eff.minValue.value_or(-1), 0.1, 1e-9);
    CHECK_NEAR(eff.maxValue.value_or(-1), 0.6, 1e-9);

    ValueMap in{{100, {1.0, AttrClass::Intensity}},
                {101, {0.0, AttrClass::Position}}};
    auto out1 = lim.apply(in, 0.0);  // first call: capped, not slew-limited
    CHECK_NEAR(out1.at(100).value, 0.8, 1e-9);
    CHECK_NEAR(out1.at(101).value, 0.1, 1e-9);  // class min
    CHECK(lim.stats().clampedParams == 2);

    in[100] = {0.0, AttrClass::Intensity};
    auto out2 = lim.apply(in, 1.0);  // slew 0.5/s: 0.8 -> 0.3
    CHECK_NEAR(out2.at(100).value, 0.3, 1e-9);
    CHECK(lim.stats().slewLimitedParams == 1);
    CHECK(lim.stats().lastClamped == std::vector<ParamId>({100, 101}));  // slew + class-min clamp
    auto out3 = lim.apply(in, 2.0);  // reaches 0
    CHECK_NEAR(out3.at(100).value, 0.0, 1e-9);

    // Freeze holds; bypass skips and re-engage does not jump.
    in[100] = {0.8, AttrClass::Intensity};
    lim.freeze(true);
    CHECK_NEAR(lim.apply(in, 3.0).at(100).value, 0.0, 1e-9);
    lim.freeze(false);
    lim.bypassUntil(10.0);
    in[100] = {1.0, AttrClass::Intensity};
    CHECK_NEAR(lim.apply(in, 4.0).at(100).value, 1.0, 1e-9);  // uncapped
    CHECK(lim.bypassed(9.0) && !lim.bypassed(10.0));
    auto out4 = lim.apply(in, 11.0);  // capped again, slew from bypass state
    CHECK_NEAR(out4.at(100).value, 0.8, 1e-9);

    // Clock going backwards is counted, dt treated as 0.
    lim.apply(in, 5.0);
    CHECK(lim.stats().clockAnomalies == 1);

    // Disappearing param drops state: reappearing is capped, not slewed.
    lim.apply({}, 12.0);
    in[100] = {0.0, AttrClass::Intensity};
    CHECK_NEAR(lim.apply(in, 12.1).at(100).value, 0.0, 1e-9);

    // Persistence round trip + atomic failure.
    std::string text = lim.serialize();
    OutputLimiter lim2;
    CHECK(lim2.deserialize(text));
    CHECK(lim2.effectiveRule(100, AttrClass::Intensity).maxSlewPerSec == 0.5);
    CHECK_NEAR(lim2.effectiveRule(101, AttrClass::Position).maxValue.value_or(-1),
               0.6, 1e-9);
    CHECK(!lim2.deserialize("nonsense"));
    CHECK(!lim2.deserialize("lumen-play5-limiter 1\nparam x min=0.5\n"));
    CHECK(lim2.effectiveRule(100, AttrClass::Intensity).maxSlewPerSec == 0.5);
    lim2.resetState();
    CHECK(lim2.stats().calls == 0);
    lim2.clearAllRules();
    CHECK(!lim2.effectiveRule(100, AttrClass::Intensity).maxValue.has_value());
}

static void testStandby() {
    auto seq = showSeq();
    StandbyOptions opts;
    opts.intensityOf = {{101, 100}, {201, 200}};
    auto pv = previewNext(seq, 0, opts);  // cue1 -> cue2
    CHECK(pv.valid && pv.cueNumber == 2.0);
    CHECK_NEAR(pv.settleSec, 4.0, 1e-9);
    // Changes: pan A 0.2->0.8 (lit: visible risk), dim B 0->0.5.
    CHECK(pv.changes.size() == 2);
    CHECK(pv.changes[0].param == 101);  // biggest |delta| first
    CHECK(pv.changes[0].visibleRisk);
    CHECK(pv.visibleRisks() == 1);
    CHECK(pv.changesByClass.at(AttrClass::Position) == 1);
    CHECK(pv.describe().find("standby cue 2") != std::string::npos);

    auto first = previewNext(seq, -1, opts);
    CHECK(first.valid && first.cueNumber == 1.0);
    CHECK(first.changes.size() == 2);
    auto none = previewNext(seq, 2, opts);
    CHECK(!none.valid);

    // Big intensity jump warns.
    auto jump = previewNext(seq, 1, opts);  // cue2 -> blackout
    bool warned = false;
    for (auto& w : jump.warnings)
        if (w.find("jumps") != std::string::npos) warned = true;
    CHECK(warned);  // dim A 1.0 -> 0

    // Standby clock lifecycle.
    StandbyClock clock;
    CHECK(clock.poll(0) == StandbyState::Idle);
    clock.arm(3.0, 100.0, 10.0, 2.0);
    CHECK(clock.poll(50) == StandbyState::Waiting);
    CHECK(clock.poll(95) == StandbyState::Standby);
    CHECK(clock.poll(100) == StandbyState::Due);
    CHECK(clock.poll(103) == StandbyState::Overdue);
    CHECK_NEAR(clock.remaining(95), 5.0, 1e-9);
    clock.snooze(5.0);
    CHECK(clock.poll(103) == StandbyState::Standby);
    CHECK_NEAR(clock.markFired(106.0), 1.0, 1e-9);  // 1s late vs snoozed
    CHECK(clock.poll(106) == StandbyState::Idle);
    clock.arm(4.0, 200.0, 10.0);
    CHECK_NEAR(clock.markFired(197.0), -3.0, 1e-9);
    CHECK(clock.firedCount() == 2);
    CHECK_NEAR(clock.meanAbsDeviation(), 2.0, 1e-9);
    clock.arm(5.0, 300.0, 10.0);
    clock.cancel();
    CHECK(clock.poll(300) == StandbyState::Idle);
}

static void testRepeats() {
    Sequence s; s.tracking = true;
    for (int i = 1; i <= 4; ++i)
        s.cues.push_back(cue(i, {{100, {0.1 * i, AttrClass::Intensity}}}));
    s.cues[0].timing.fadeIn = 1.0;

    auto plain = expandRepeats(s, {});
    CHECK(plain.ok && plain.order == std::vector<double>({1, 2, 3, 4}));

    // Section 2..3 played twice.
    auto rep = expandRepeats(s, {{3, 2, 1}});
    CHECK(rep.ok);
    CHECK(rep.order == std::vector<double>({1, 2, 3, 2, 3, 4}));
    CHECK(rep.plays.at(2) == 2 && rep.plays.at(1) == 1);
    CHECK_NEAR(expansionDurationSec(s, rep, 2.0),
               1.0 + 2.0 * 5, 1e-9);  // cue1 fade + dwell between 6 steps

    // Nested: inner 1..2 x2 total, outer 1..3 twice; inner resets.
    auto nested = expandRepeats(s, {{2, 1, 1}, {3, 1, 1}});
    CHECK(nested.ok);
    CHECK(nested.order ==
          std::vector<double>({1, 2, 1, 2, 3, 1, 2, 1, 2, 3, 4}));

    // times=0 is a no-op mark; invalid marks fail cleanly.
    CHECK(expandRepeats(s, {{3, 2, 0}}).order.size() == 4);
    CHECK(!expandRepeats(s, {{3, 9, 1}}).ok);
    CHECK(!expandRepeats(s, {{2, 3, 1}}).ok);        // forward jump
    CHECK(!expandRepeats(s, {{3, 2, -1}}).ok);
    CHECK(!expandRepeats(s, {{3, 2, 1}, {3, 1, 1}}).ok);  // duplicate atCue
    auto capped = expandRepeats(s, {{4, 1, 100000}}, 50);
    CHECK(!capped.ok && capped.order.size() == 50);
    CHECK(capped.describe().find("incomplete") != std::string::npos);

    // Persistence round trip + atomic failure.
    std::vector<RepeatMark> marks{{3, 2, 1}, {4.5, 1, 2}};
    std::vector<RepeatMark> back;
    CHECK(parseMarks(serializeMarks(marks), back));
    CHECK(back == marks);
    CHECK(!parseMarks("lumen-play5-marks 1\nmark at=3 to=2\n", back));
    CHECK(back == marks);  // untouched
    CHECK(!parseMarks("junk", back));
}

static void testDiff() {
    Sequence a = showSeq();
    Sequence b = showSeq();
    b.cues[1].values[101] = {0.9, AttrClass::Position};  // changed value
    b.cues[1].timing.fadeIn = 6.0;                       // changed timing
    b.cues[2].name = "finale";                           // changed name
    b.cues.push_back(cue(4, {{100, {1, AttrClass::Intensity}}}, "encore"));
    auto diff = diffSequences(a, b);
    CHECK(diff.unchanged == 1 && diff.changed == 2 && diff.added == 1 &&
          diff.removed == 0);
    CHECK_NEAR(diff.similarity, 0.25, 1e-9);
    const auto& c2 = diff.cues[1];
    CHECK(c2.kind == CueDiffKind::Changed && c2.timingChanged);
    CHECK(c2.values.size() == 1 && c2.values[0].param == 101);
    CHECK(diff.cues[2].nameChanged);
    CHECK(diff.cues[3].kind == CueDiffKind::Added);
    CHECK(diff.describe().find("similarity") != std::string::npos);

    auto rev = diffSequences(b, a);
    CHECK(rev.removed == 1 && rev.added == 0);
    CHECK_NEAR(diffSequences(a, a).similarity, 1.0, 1e-9);
    CHECK_NEAR(diffSequences(Sequence{}, Sequence{}).similarity, 1.0, 1e-9);

    // Merge takes: cue2 from B, cue4 only exists in B (default A picks it
    // up via fallback), bogus pick warns.
    auto merged = mergeTakes(a, b, {{2, TakeChoice::B}, {99, TakeChoice::B}});
    CHECK(merged.sequence.cues.size() == 4);
    CHECK_NEAR(merged.sequence.cue(2)->values.at(101).value, 0.9, 1e-9);
    CHECK(merged.sequence.cue(4) != nullptr);
    CHECK(merged.sequence.name == a.name);
    CHECK(merged.warnings.size() == 1);
    auto allA = mergeTakes(a, b, {});
    CHECK_NEAR(allA.sequence.cue(2)->values.at(101).value, 0.8, 1e-9);
}

static void testPerf() {
    Sequence big; big.tracking = true;
    for (int i = 1; i <= 500; ++i) {
        auto c = cue(i, {{100, {(i % 10) / 10.0, AttrClass::Intensity}},
                         {101, {(i % 7) / 7.0, AttrClass::Position}}});
        c.timing.fadeIn = 1.0;
        if (i % 3 == 0) {
            c.timing.trigger = pb::TriggerMode::Follow;
            c.timing.followTime = 0.5;
        }
        big.cues.push_back(c);
    }
    OutputLimiter lim;
    LimitRule r; r.maxValue = 0.9; r.maxSlewPerSec = 2.0;
    lim.setGlobalRule(r);
    ValueMap in;
    for (int p = 0; p < 200; ++p) in[p] = {0.5, AttrClass::Intensity};

    auto t0 = std::chrono::steady_clock::now();
    std::size_t sink = 0;
    for (int i = 0; i < 5; ++i) sink += simulateShow(big).events.size();
    for (int i = 0; i < 1000; ++i) sink += lim.apply(in, i * 0.04).size();
    sink += expandRepeats(big, {{250, 1, 3}, {500, 251, 2}}).order.size();
    sink += diffSequences(big, big).cues.size();
    auto t1 = std::chrono::steady_clock::now();
    double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "play5 perf: " << ms << " ms (sink " << sink << ")\n";
    CHECK(ms < 1000.0);
}

int main() {
    testTimeline();
    testBlind();
    testLimiter();
    testStandby();
    testRepeats();
    testDiff();
    testPerf();
    std::cout << "play5 tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
