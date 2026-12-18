// LUMEN playback2 executor/playback depth tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/playback2/playback2.cpp
//        tests/playback2/main.cpp -o /tmp/playback2_tests && /tmp/playback2_tests
#include "lumen/playback2/playback2.hpp"

#include <chrono>
#include <cmath>
#include <iostream>

using namespace lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static ParamValue pan(double v) { return {v, AttrClass::Position}; }
static ParamValue red(double v) { return {v, AttrClass::Color}; }

static Cue cue(double n, ValueMap values, double fade = 0.0) {
    Cue c; c.number = n; c.name = "Cue " + std::to_string(n);
    c.values = std::move(values); c.timing.fadeIn = fade;
    return c;
}
// Sequence 1: cue1 dim100 pan.2 red.1, cue2 dim50 pan.8 (red tracks),
// cue3 dim0. Sequence 2: cue1 dim80 pan.5 red.9, cue2 dim30.
static PlaybackEngine makeEngine() {
    PlaybackEngine e;
    Sequence s1; s1.id = 1; s1.name = "Main"; s1.tracking = true;
    s1.cues = {cue(1, {{100, dim(1.0)}, {101, pan(0.2)}, {102, red(0.1)}}),
               cue(2, {{100, dim(0.5)}, {101, pan(0.8)}}),
               cue(3, {{100, dim(0.0)}})};
    CHECK(e.addSequence(s1));
    Sequence s2; s2.id = 2; s2.name = "Bump"; s2.tracking = false;
    s2.cues = {cue(1, {{100, dim(0.8)}, {101, pan(0.5)}, {102, red(0.9)}}),
               cue(2, {{100, dim(0.3)}})};
    CHECK(e.addSequence(s2));
    ExecutorConfig a; a.id = {1, 1}; a.name = "Main"; a.sequenceId = 1;
    CHECK(e.assign(a));
    ExecutorConfig b; b.id = {1, 2}; b.name = "Bump"; b.sequenceId = 2;
    CHECK(e.assign(b));
    return e;
}
static double val(const ValueMap& m, ParamId p, double fallback = -1.0) {
    auto it = m.find(p);
    return it == m.end() ? fallback : it->second.value;
}

static void testCurves() {
    CHECK_NEAR(Curve::linear().sample(0.3), 0.3, 1e-9);
    Curve in; in.kind = CurveKind::EaseIn;
    CHECK_NEAR(in.sample(0.5), 0.25, 1e-9);
    Curve out; out.kind = CurveKind::EaseOut;
    CHECK_NEAR(out.sample(0.5), 0.75, 1e-9);
    CHECK_NEAR(Curve::easeInOut().sample(0.5), 0.5, 1e-9);
    Curve sine; sine.kind = CurveKind::Sine;
    CHECK_NEAR(sine.sample(0.5), 0.5, 1e-9);
    CHECK(sine.sample(0.25) < 0.25);  // slow start
    Curve snap; snap.kind = CurveKind::SnapEnd;
    CHECK(snap.sample(0.99) == 0.0 && snap.sample(1.0) == 1.0);
    Curve snapStart; snapStart.kind = CurveKind::SnapStart;
    CHECK(snapStart.sample(0.01) == 1.0 && snapStart.sample(0.0) == 0.0);
    Curve bez = Curve::bezier(0.42, 0, 0.58, 1);
    CHECK_NEAR(bez.sample(0.0), 0.0, 1e-9);
    CHECK_NEAR(bez.sample(0.5), 0.5, 1e-6);
    CHECK_NEAR(bez.sample(1.0), 1.0, 1e-9);
    CHECK(bez.sample(0.25) < 0.25 && bez.sample(0.75) > 0.75);
    CHECK(!Curve::bezier(1.5, 0, 0.5, 1).valid());
    Curve expo; expo.kind = CurveKind::Exponential;
    Curve logc; logc.kind = CurveKind::Logarithmic;
    CHECK(expo.sample(0.5) < 0.5 && logc.sample(0.5) > 0.5);
    CHECK_NEAR(Curve::linear().sample(-1), 0.0, 1e-9);  // clamped
    CHECK_NEAR(Curve::linear().sample(2), 1.0, 1e-9);
}

static void testBasicPlaybackAndTracking() {
    auto e = makeEngine();
    CHECK(e.setFader({1, 1}, 1.0, 0.0));       // auto-start cue 1
    auto out = e.evaluate(0.0);
    CHECK_NEAR(val(out, 100), 1.0, 1e-9);
    CHECK_NEAR(val(out, 101), 0.2, 1e-9);
    CHECK(e.go({1, 1}, 1.0));
    out = e.evaluate(1.0);
    CHECK_NEAR(val(out, 100), 0.5, 1e-9);
    CHECK_NEAR(val(out, 101), 0.8, 1e-9);
    CHECK_NEAR(val(out, 102), 0.1, 1e-9);      // red tracked forward
    CHECK(e.go({1, 1}, 2.0));
    CHECK(!e.go({1, 1}, 3.0));                 // last cue, no loop
    CHECK(e.goBack({1, 1}, 4.0));
    CHECK_NEAR(val(e.evaluate(4.0), 100), 0.5, 1e-9);
    CHECK(e.gotoCue({1, 1}, 1, 5.0));
    CHECK(!e.gotoCue({1, 1}, 99, 5.0));
    auto v = e.view({1, 1}, 5.0);
    CHECK(v && v->currentCue == 1 && v->nextCue == 2 && v->state == ExecState::Active);
    // Fader scales intensity only; colour/position still assert.
    CHECK(e.setFader({1, 1}, 0.5, 6.0));
    out = e.evaluate(6.0);
    CHECK_NEAR(val(out, 100), 0.5, 1e-9);
    CHECK_NEAR(val(out, 102), 0.1, 1e-9);
    // Fader to zero auto-stops (with release fade).
    CHECK(e.setFader({1, 1}, 0.0, 7.0));
    CHECK(e.view({1, 1}, 7.0)->state == ExecState::Releasing);
    CHECK_NEAR(val(e.evaluate(7.5), 100), 0.25, 0.02);  // mid release fade
    e.tick(9.0);
    CHECK(e.view({1, 1}, 9.0)->state == ExecState::Off);
    CHECK(e.evaluate(9.0).empty());
}

static void testCueOnlyBlockAndFractional() {
    PlaybackEngine e;
    Sequence s; s.id = 1; s.tracking = true;
    Cue c15 = cue(1.5, {{100, dim(0.4)}});
    Cue block = cue(2, {{101, pan(0.7)}}); block.block = true;
    s.cues = {cue(1, {{100, dim(1.0)}, {102, red(0.3)}}), c15, block};
    CHECK(e.addSequence(s));
    ExecutorConfig a; a.id = {1, 1}; a.sequenceId = 1; a.autoStop = false;
    CHECK(e.assign(a));
    CHECK(e.gotoCue({1, 1}, 1.5, 0.0));
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    auto out = e.evaluate(0.0);
    CHECK_NEAR(val(out, 100), 0.4, 1e-9);
    CHECK_NEAR(val(out, 102), 0.3, 1e-9);   // tracked through 1.5
    CHECK(e.go({1, 1}, 1.0));               // block cue
    out = e.evaluate(1.0);
    CHECK(out.find(100) == out.end());      // tracking blocked: dimmer gone
    CHECK_NEAR(val(out, 101), 0.7, 1e-9);
    // Cue-only sequence does not track.
    auto e2 = makeEngine();
    CHECK(e2.setFader({1, 2}, 1.0, 0.0));
    CHECK(e2.go({1, 2}, 1.0));
    out = e2.evaluate(1.0);
    CHECK_NEAR(val(out, 100), 0.3, 1e-9);
    CHECK(out.find(101) == out.end());
}

static void testTimingCurvesDelayPerClass() {
    PlaybackEngine e;
    Sequence s; s.id = 1;
    Cue c1 = cue(1, {{100, dim(0.0)}, {101, pan(0.0)}}, 0.0);
    Cue c2 = cue(2, {{100, dim(1.0)}, {101, pan(1.0)}}, 2.0);
    c2.timing.delayIn = 1.0;
    c2.timing.curveIn.kind = CurveKind::EaseIn;
    ClassTiming ct; ct.fadeIn = 4.0; ct.delayIn = 0.0;
    ct.curveIn = Curve::linear();
    c2.timing.perClass[AttrClass::Position] = ct;
    s.cues = {c1, c2};
    CHECK(e.addSequence(s));
    ExecutorConfig a; a.id = {1, 1}; a.sequenceId = 1;
    CHECK(e.assign(a));
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    CHECK(e.go({1, 1}, 0.0));
    auto out = e.evaluate(0.5);  // dimmer still in delay, pan moving
    CHECK_NEAR(val(out, 100), 0.0, 1e-9);
    CHECK_NEAR(val(out, 101), 0.125, 1e-9);
    out = e.evaluate(2.0);       // dimmer halfway through ease-in fade
    CHECK_NEAR(val(out, 100), 0.25, 1e-9);
    CHECK_NEAR(val(out, 101), 0.5, 1e-9);
    out = e.evaluate(3.0);
    CHECK_NEAR(val(out, 100), 1.0, 1e-9);
    CHECK_NEAR(val(out, 101), 0.75, 1e-9);
    // Interrupting a fade captures current values (no jump).
    CHECK(e.goBack({1, 1}, 3.0, 2.0));  // 2s back-fade
    out = e.evaluate(3.0);
    CHECK_NEAR(val(out, 101), 0.75, 1e-9);
    // Fade override on GO.
    auto e2 = makeEngine();
    CHECK(e2.setFader({1, 1}, 1.0, 0.0));
    CHECK(e2.go({1, 1}, 0.0, 10.0));  // 10s fade to dim 0.5
    CHECK_NEAR(val(e2.evaluate(5.0), 100), 0.75, 1e-9);
}

static void testFollowAndTimecode() {
    PlaybackEngine e;
    Sequence s; s.id = 1;
    Cue c1 = cue(1, {{100, dim(1.0)}}, 1.0);
    c1.timing.trigger = TriggerMode::Follow; c1.timing.followTime = 2.0;
    Cue c2 = cue(2, {{100, dim(0.5)}}, 0.0);
    c2.timing.trigger = TriggerMode::Follow; c2.timing.followTime = 0.0;
    Cue c3 = cue(3, {{100, dim(0.25)}}, 0.0);
    s.cues = {c1, c2, c3};
    CHECK(e.addSequence(s));
    ExecutorConfig a; a.id = {1, 1}; a.sequenceId = 1;
    CHECK(e.assign(a));
    CHECK(e.setFader({1, 1}, 1.0, 0.0));  // cue1 fade 1s + follow 2s
    CHECK_NEAR(val(e.evaluate(2.9), 100), 1.0, 1e-9);
    CHECK_NEAR(val(e.evaluate(3.0), 100), 0.25, 1e-9);  // follow chain to cue3
    CHECK(e.view({1, 1}, 3.0)->currentCue == 3);

    PlaybackEngine tc;
    Sequence ts; ts.id = 1;
    Cue t1 = cue(1, {{100, dim(1.0)}});
    t1.timing.trigger = TriggerMode::Timecode; t1.timing.timecodeSec = 10;
    Cue t2 = cue(2, {{100, dim(0.5)}});
    t2.timing.trigger = TriggerMode::Timecode; t2.timing.timecodeSec = 20;
    Cue t3 = cue(3, {{100, dim(0.2)}});
    t3.timing.trigger = TriggerMode::Timecode; t3.timing.timecodeSec = 30;
    ts.cues = {t1, t2, t3};
    CHECK(tc.addSequence(ts));
    CHECK(tc.assign(a));
    CHECK(tc.setFader({1, 1}, 1.0, 0.0));  // starts cue1 manually
    tc.tickTimecode(5, 0.0);
    CHECK(tc.view({1, 1}, 0.0)->currentCue == 1);
    tc.tickTimecode(25, 1.0);               // jump: latest due wins
    CHECK(tc.view({1, 1}, 1.0)->currentCue == 2);
    tc.tickTimecode(31, 2.0);
    CHECK(tc.view({1, 1}, 2.0)->currentCue == 3);
    tc.tickTimecode(5, 3.0);                // seek back re-arms, no fire
    CHECK(tc.view({1, 1}, 3.0)->currentCue == 3);
    tc.tickTimecode(10, 4.0);
    CHECK(tc.view({1, 1}, 4.0)->currentCue == 1);
}

static void testArbitrationPriorityHtpLtp() {
    auto e = makeEngine();
    CHECK(e.setFader({1, 1}, 1.0, 0.0));   // dim 1.0 pan .2 red .1
    CHECK(e.setFader({1, 2}, 0.5, 0.0));   // dim .8*.5=.4 pan .5 red .9
    auto out = e.evaluate(0.0);
    CHECK_NEAR(val(out, 100), 1.0, 1e-9);  // HTP same tier
    CHECK_NEAR(val(out, 101), 0.5, 1e-9);  // LTP: executor 2 asserted last
    CHECK_NEAR(val(out, 102), 0.9, 1e-9);
    auto ex = e.explain(101, 0.0);
    CHECK(ex.present && ex.winner && ex.winner->slot == 2);
    CHECK(ex.candidates.size() == 2);
    CHECK(!ex.reason.empty());
    // Assert re-wins LTP without changing values.
    CHECK(e.assertCue({1, 1}, 1.0));
    out = e.evaluate(1.0);
    CHECK_NEAR(val(out, 101), 0.2, 1e-9);
    CHECK_NEAR(val(out, 100), 1.0, 1e-9);
    // Higher priority wins outright, even holding dimmer lower.
    ExecutorConfig hi; hi.id = {1, 3}; hi.sequenceId = 2; hi.priority = kPriorityHigh;
    CHECK(e.assign(hi));
    CHECK(e.setFader({1, 3}, 0.25, 2.0));  // dim .8*.25=.2 at high priority
    out = e.evaluate(2.0);
    CHECK_NEAR(val(out, 100), 0.2, 1e-9);  // blocks the 1.0 below
    CHECK_NEAR(val(out, 101), 0.5, 1e-9);
    ex = e.explain(100, 2.0);
    CHECK(ex.winner && ex.winner->slot == 3 && ex.candidates.size() == 3);
    // Releasing the high executor unblocks lower tiers.
    CHECK(e.release({1, 3}, 3.0, ReleaseMode::Instant));
    CHECK_NEAR(val(e.evaluate(3.0), 100), 1.0, 1e-9);
    // Low priority never blocks normal.
    ExecutorConfig lo; lo.id = {1, 4}; lo.sequenceId = 2; lo.priority = kPriorityLow;
    CHECK(e.assign(lo));
    CHECK(e.setFader({1, 4}, 1.0, 4.0));
    CHECK_NEAR(val(e.evaluate(4.0), 100), 1.0, 1e-9);
    CHECK(e.diagnostics(4.0).conflictedParams >= 3);
}

static void testInhibitSwapFlashTempToggle() {
    auto e = makeEngine();
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    ExecutorConfig inh; inh.id = {1, 5}; inh.faderMode = FaderMode::Inhibit;
    inh.priority = kPriorityHigh; inh.name = "Inhibit Front";
    CHECK(e.assign(inh));
    CHECK(e.setFader({1, 5}, 1.0, 0.0));
    CHECK_NEAR(val(e.evaluate(0.0), 100), 1.0, 1e-9);
    CHECK(e.setFader({1, 5}, 0.3, 0.0));   // limit to 30%
    CHECK_NEAR(val(e.evaluate(0.0), 100), 0.3, 1e-9);
    CHECK_NEAR(e.explain(100, 0.0).inhibitFactor, 0.3, 1e-9);
    CHECK(e.setFader({1, 5}, 0.0, 0.0));
    CHECK_NEAR(val(e.evaluate(0.0), 100), 0.0, 1e-9);
    CHECK(e.setFader({1, 5}, 1.0, 0.0));
    // Flash from off, then release of flash returns to off.
    CHECK(e.setFlash({1, 2}, true, 1.0));
    CHECK_NEAR(val(e.evaluate(1.0), 102), 0.9, 1e-9);  // LTP red from flash
    CHECK(e.setFlash({1, 2}, false, 1.0));
    CHECK(e.view({1, 2}, 1.0)->state == ExecState::Off);
    CHECK_NEAR(val(e.evaluate(1.0), 102), 0.1, 1e-9);
    // Swap solos: main intensity suppressed while bump swapped.
    CHECK(e.setSwap({1, 2}, true, 2.0));
    auto out = e.evaluate(2.0);
    CHECK_NEAR(val(out, 100), 0.8, 1e-9);  // only swap executor's dimmer
    CHECK(e.explain(100, 2.0).swapSuppressed);
    CHECK(e.setSwap({1, 2}, false, 2.0));
    CHECK_NEAR(val(e.evaluate(2.0), 100), 1.0, 1e-9);
    // Temp button ramps in/out over releaseFade (1s default).
    ExecutorConfig t; t.id = {1, 6}; t.sequenceId = 2; t.buttonMode = ButtonMode::Temp;
    t.releaseFade = 2.0;
    CHECK(e.assign(t));
    CHECK(e.button({1, 6}, true, 10.0));
    CHECK_NEAR(val(e.contribution({1, 6}, 11.0), 100), 0.4, 1e-9);  // half of .8
    CHECK_NEAR(val(e.contribution({1, 6}, 12.0), 100), 0.8, 1e-9);
    CHECK(e.button({1, 6}, false, 12.0));
    CHECK_NEAR(val(e.contribution({1, 6}, 13.0), 100), 0.4, 1e-9);
    e.tick(14.1);
    CHECK(e.view({1, 6}, 14.1)->state == ExecState::Off);
    // Toggle button.
    ExecutorConfig tg; tg.id = {1, 7}; tg.sequenceId = 2; tg.buttonMode = ButtonMode::Toggle;
    tg.releaseMode = ReleaseMode::Instant;
    CHECK(e.assign(tg));
    CHECK(e.button({1, 7}, true, 20.0));
    CHECK(e.view({1, 7}, 20.0)->state == ExecState::Active);
    CHECK_NEAR(e.view({1, 7}, 20.0)->level, 1.0, 1e-9);
    CHECK(e.button({1, 7}, false, 20.0));   // release edge ignored
    CHECK(e.view({1, 7}, 20.0)->state == ExecState::Active);
    CHECK(e.button({1, 7}, true, 21.0));
    CHECK(e.view({1, 7}, 21.0)->state == ExecState::Off);
}

static void testFaderModes() {
    // Crossfade fader: GO arms, fader blends, full commits.
    auto e = makeEngine();
    ExecutorConfig xf; xf.id = {1, 3}; xf.sequenceId = 1; xf.faderMode = FaderMode::Crossfade;
    CHECK(e.assign(xf));
    CHECK(e.go({1, 3}, 0.0));               // start cue1
    CHECK_NEAR(val(e.contribution({1, 3}, 0.0), 100), 1.0, 1e-9);
    CHECK(e.go({1, 3}, 1.0));               // arm cue2
    CHECK(e.setFader({1, 3}, 0.5, 1.0));
    auto c = e.contribution({1, 3}, 1.0);
    CHECK_NEAR(val(c, 100), 0.75, 1e-9);    // 1.0 -> 0.5 halfway
    CHECK_NEAR(val(c, 101), 0.5, 1e-9);     // pan .2 -> .8
    CHECK(e.setFader({1, 3}, 1.0, 2.0));    // commit
    CHECK(e.view({1, 3}, 2.0)->currentCue == 2);
    CHECK_NEAR(e.view({1, 3}, 2.0)->fader, 0.0, 1e-9);
    CHECK_NEAR(val(e.contribution({1, 3}, 2.0), 100), 0.5, 1e-9);
    // Temp fader blends proportionally.
    ExecutorConfig tf; tf.id = {1, 4}; tf.sequenceId = 2; tf.faderMode = FaderMode::Temp;
    CHECK(e.assign(tf));
    CHECK(e.setFader({1, 4}, 0.5, 3.0));
    c = e.contribution({1, 4}, 3.0);
    CHECK_NEAR(val(c, 100), 0.4, 1e-9);
    CHECK_NEAR(val(c, 101), 0.25, 1e-9);    // pan blends from absent/0
    // Grand master fader + blackout fade.
    ExecutorConfig gm; gm.id = {1, 8}; gm.faderMode = FaderMode::GrandMaster;
    CHECK(e.assign(gm));
    CHECK(e.setFader({1, 8}, 0.5, 4.0));
    CHECK_NEAR(e.grandMaster(), 0.5, 1e-9);
    CHECK_NEAR(val(e.evaluate(4.0), 100), 0.25, 1e-9);  // HTP .5 * GM .5
    e.setBlackout(true, 5.0, 2.0);
    CHECK_NEAR(val(e.evaluate(6.0), 100), 0.125, 1e-9);
    CHECK_NEAR(val(e.evaluate(7.0), 100), 0.0, 1e-9);
    e.setBlackout(false, 7.0, 0.0);
    CHECK_NEAR(val(e.evaluate(7.0), 100), 0.25, 1e-9);
    // Rate fader: 0.5 = 1x, 1 = 4x (follow timing scales).
    ExecutorConfig rt; rt.id = {1, 9}; rt.sequenceId = 1; rt.faderMode = FaderMode::Rate;
    CHECK(e.assign(rt));
    CHECK(e.setFader({1, 9}, 0.5, 8.0));
    CHECK_NEAR(e.view({1, 9}, 8.0)->rate, 1.0, 1e-9);
    CHECK(e.setFader({1, 9}, 1.0, 8.0));
    CHECK_NEAR(e.view({1, 9}, 8.0)->rate, 4.0, 1e-9);
}

static void testPagesPickupFixed() {
    auto e = makeEngine();
    CHECK(e.addPage({2, "Songs"}));
    ExecutorConfig p2; p2.id = {2, 1}; p2.sequenceId = 2; p2.name = "Page2 Main";
    CHECK(e.assign(p2));
    ExecutorConfig fixed; fixed.id = {1, 8}; fixed.sequenceId = 2; fixed.fixed = true;
    fixed.name = "Fixed Bump";
    CHECK(e.assign(fixed));
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    CHECK(e.setFader({1, 8}, 0.5, 0.0));
    // KeepActive: page change does not stop playback; fixed resolves.
    CHECK(e.setPage(2, 1.0));
    CHECK(e.currentPage() == 2);
    CHECK(e.view({1, 1}, 1.0)->state == ExecState::Active);
    auto resolved = e.resolveSlot(8);
    CHECK(resolved && resolved->page == 1);
    resolved = e.resolveSlot(1);
    CHECK(resolved && resolved->page == 2);
    // ReleaseNonFixed on the way back releases page-2 executor, keeps fixed.
    CHECK(e.setFader({2, 1}, 1.0, 2.0));
    CHECK(e.setPage(1, 3.0, PageChangeMode::ReleaseNonFixed));
    e.tick(5.0);
    CHECK(e.view({2, 1}, 5.0)->state == ExecState::Off);
    CHECK(e.view({1, 8}, 5.0)->state == ExecState::Active);
    // Copy page + move/swap.
    CHECK(e.copyPage(1, 3));
    CHECK(e.view({3, 1}, 5.0).has_value());
    CHECK(!e.copyPage(1, 3));               // occupied, no overwrite
    CHECK(e.copyPage(1, 3, true));
    CHECK(e.moveExecutor({3, 2}, {3, 9}));
    CHECK(e.view({3, 9}, 5.0).has_value());
    CHECK(e.swapExecutors({3, 1}, {3, 9}));
    CHECK(e.view({3, 1}, 5.0)->config.sequenceId == 2);
    CHECK(!e.removePage(1));                // current page
    CHECK(e.nextPage(6.0));
    CHECK(e.currentPage() == 2);
    CHECK(e.prevPage(6.0));
    CHECK(e.currentPage() == 1);

    // Pickup takeover: physical fader must catch the logical value.
    PlaybackEngine pk = makeEngine();
    ExecutorConfig cfg; cfg.id = {1, 1}; cfg.sequenceId = 1; cfg.pickup = PickupMode::Pickup;
    CHECK(pk.assign(cfg));
    CHECK(pk.addPage({2, "Two"}));
    ExecutorConfig other; other.id = {2, 1}; other.sequenceId = 2;
    CHECK(pk.assign(other));
    CHECK(pk.setFader({1, 1}, 0.8, 0.0));   // logical .8, playing
    CHECK(pk.setPage(2, 1.0));
    CHECK(pk.setFader({2, 1}, 0.1, 1.0));   // surface fader now at .1
    CHECK(pk.setPage(1, 2.0));               // back: pickup armed (.1 vs .8)
    CHECK(pk.setFaderPhysical({1, 1}, 0.4, 2.0));
    CHECK_NEAR(pk.view({1, 1}, 2.0)->fader, 0.8, 1e-9);  // no jump
    CHECK(pk.setFaderPhysical({1, 1}, 0.85, 2.0));       // crossed .8: caught
    CHECK_NEAR(pk.view({1, 1}, 2.0)->fader, 0.85, 1e-9);
    // Scale takeover maps remaining travel.
    ExecutorConfig sc; sc.id = {1, 2}; sc.sequenceId = 2; sc.pickup = PickupMode::Scale;
    CHECK(pk.assign(sc));
    CHECK(pk.setFader({1, 2}, 0.5, 3.0));
    CHECK(pk.setPage(2, 4.0));
    ExecutorConfig other2; other2.id = {2, 2}; other2.sequenceId = 1;
    CHECK(pk.assign(other2));
    CHECK(pk.setFader({2, 2}, 0.0, 4.0));
    CHECK(pk.setPage(1, 5.0));               // physical 0, logical .5, armed
    CHECK(pk.setFaderPhysical({1, 2}, 0.5, 5.0));
    CHECK_NEAR(pk.view({1, 2}, 5.0)->fader, 0.75, 1e-9);  // halfway of remaining
    CHECK(pk.setFaderPhysical({1, 2}, 1.0, 5.0));
    CHECK_NEAR(pk.view({1, 2}, 5.0)->fader, 1.0, 1e-9);
}

static void testReleaseModesAndGroups() {
    auto e = makeEngine();
    // Instant
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    CHECK(e.release({1, 1}, 0.0, ReleaseMode::Instant));
    CHECK(e.view({1, 1}, 0.0)->state == ExecState::Off);
    // CueTiming release uses cue fadeOut.
    PlaybackEngine e2;
    Sequence s; s.id = 1;
    Cue c1 = cue(1, {{100, dim(1.0)}});
    c1.timing.fadeOut = 4.0;
    s.cues = {c1};
    CHECK(e2.addSequence(s));
    ExecutorConfig a; a.id = {1, 1}; a.sequenceId = 1; a.releaseMode = ReleaseMode::CueTiming;
    CHECK(e2.assign(a));
    CHECK(e2.setFader({1, 1}, 1.0, 0.0));
    CHECK(e2.release({1, 1}, 0.0));
    CHECK_NEAR(val(e2.evaluate(2.0), 100), 0.5, 1e-9);
    e2.tick(4.1);
    CHECK(e2.view({1, 1}, 4.1)->state == ExecState::Off);
    // FaderZero release waits for the fader.
    ExecutorConfig fz; fz.id = {1, 2}; fz.sequenceId = 2;
    fz.releaseMode = ReleaseMode::FaderZero; fz.autoStop = false; fz.releaseFade = 0.0;
    CHECK(e.assign(fz));
    CHECK(e.setFader({1, 2}, 0.8, 10.0));
    CHECK(e.release({1, 2}, 10.0));
    CHECK(e.view({1, 2}, 10.0)->state == ExecState::Active);  // pending
    CHECK(e.setFader({1, 2}, 0.0, 11.0));
    e.tick(11.1);
    CHECK(e.view({1, 2}, 11.1)->state == ExecState::Off);
    // Exclusive group + kill protection.
    PlaybackEngine g = makeEngine();
    ExecutorConfig g1; g1.id = {1, 1}; g1.sequenceId = 1; g1.exclusiveGroup = 7;
    g1.releaseMode = ReleaseMode::Instant;
    ExecutorConfig g2; g2.id = {1, 2}; g2.sequenceId = 2; g2.exclusiveGroup = 7;
    g2.releaseMode = ReleaseMode::Instant;
    CHECK(g.assign(g1)); CHECK(g.assign(g2));
    CHECK(g.setFader({1, 1}, 1.0, 0.0));
    CHECK(g.setFader({1, 2}, 1.0, 1.0));    // releases peer
    CHECK(g.view({1, 1}, 1.0)->state == ExecState::Off);
    CHECK(g.view({1, 2}, 1.0)->state == ExecState::Active);
    ExecutorConfig prot; prot.id = {1, 3}; prot.sequenceId = 1; prot.killProtect = true;
    prot.exclusiveGroup = 7; prot.releaseMode = ReleaseMode::Instant;
    CHECK(g.assign(prot));
    CHECK(g.setFader({1, 3}, 1.0, 2.0));    // releases g2
    CHECK(g.view({1, 2}, 2.0)->state == ExecState::Off);
    CHECK(g.setFader({1, 1}, 1.0, 3.0));    // protected peer survives
    CHECK(g.view({1, 3}, 3.0)->state == ExecState::Active);
    // Kill others respects priority + protection.
    CHECK(g.killOthers({1, 1}, 4.0));
    CHECK(g.view({1, 3}, 4.0)->state == ExecState::Active);
    // ReleaseAll options.
    ReleaseAllOptions opts; opts.includeProtected = true;
    opts.mode = ReleaseMode::Instant;
    CHECK(g.releaseAll(5.0, opts) >= 2);
    CHECK(g.view({1, 1}, 5.0)->state == ExecState::Off);
    CHECK(g.view({1, 3}, 5.0)->state == ExecState::Off);
}

static PlaybackEngine chaseEngine(ChaseConfig chase, int cues = 4) {
    PlaybackEngine e;
    Sequence s; s.id = 1; s.tracking = false; s.chase = chase;
    for (int i = 0; i < cues; ++i)
        s.cues.push_back(cue(i + 1, {{100 + i, dim(1.0)}}));
    e.addSequence(s);
    ExecutorConfig a; a.id = {1, 1}; a.sequenceId = 1;
    e.assign(a);
    return e;
}

static void testChase() {
    ChaseConfig chase; chase.enabled = true; chase.bpm = 120;  // step .5s
    chase.fadeRatio = 0.0;
    auto e = chaseEngine(chase);
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    CHECK(e.view({1, 1}, 0.0)->chaseRunning);
    CHECK_NEAR(val(e.evaluate(0.0), 100), 1.0, 1e-9);
    CHECK_NEAR(val(e.evaluate(0.5), 101), 1.0, 1e-9);
    CHECK_NEAR(val(e.evaluate(1.0), 102), 1.0, 1e-9);
    CHECK_NEAR(val(e.evaluate(2.0), 100), 1.0, 1e-9);  // wrapped
    // Fade ratio crossfades steps.
    chase.fadeRatio = 1.0;
    auto e2 = chaseEngine(chase);
    CHECK(e2.setFader({1, 1}, 1.0, 0.0));
    auto out = e2.evaluate(1.25);  // halfway 101 -> 102
    CHECK_NEAR(val(out, 101), 0.5, 1e-9);
    CHECK_NEAR(val(out, 102), 0.5, 1e-9);
    // Beat division 2: step .25s.
    chase.fadeRatio = 0.0; chase.beatDivision = 2.0;
    auto e3 = chaseEngine(chase);
    CHECK(e3.setFader({1, 1}, 1.0, 0.0));
    CHECK_NEAR(val(e3.evaluate(0.25), 101), 1.0, 1e-9);
    // Reverse starts at the last cue and walks down.
    chase.beatDivision = 1.0; chase.direction = ChaseDirection::Reverse;
    auto e4 = chaseEngine(chase);
    CHECK(e4.setFader({1, 1}, 1.0, 0.0));
    CHECK_NEAR(val(e4.evaluate(0.0), 103), 1.0, 1e-9);
    CHECK_NEAR(val(e4.evaluate(0.5), 102), 1.0, 1e-9);
    // Bounce: 1 2 3 4 3 2 1 2 ...
    chase.direction = ChaseDirection::Bounce;
    auto e5 = chaseEngine(chase);
    CHECK(e5.setFader({1, 1}, 1.0, 0.0));
    const int expect[] = {100, 101, 102, 103, 102, 101, 100, 101};
    for (int i = 0; i < 8; ++i)
        CHECK_NEAR(val(e5.evaluate(i * 0.5), expect[i]), 1.0, 1e-9);
    // Random: deterministic per seed, never repeats.
    chase.direction = ChaseDirection::Random; chase.seed = 42;
    auto e6 = chaseEngine(chase);
    auto e7 = chaseEngine(chase);
    CHECK(e6.setFader({1, 1}, 1.0, 0.0));
    CHECK(e7.setFader({1, 1}, 1.0, 0.0));
    int prev = -1;
    for (int i = 0; i < 12; ++i) {
        auto o6 = e6.evaluate(i * 0.5), o7 = e7.evaluate(i * 0.5);
        CHECK(o6.size() == 1 && o7.size() == 1);
        CHECK(o6.begin()->first == o7.begin()->first);
        CHECK(o6.begin()->first != prev);
        prev = o6.begin()->first;
    }
    // One-shot stops and releases after one cycle.
    chase.direction = ChaseDirection::Forward; chase.oneShot = true;
    auto e8 = chaseEngine(chase, 3);
    CHECK(e8.setFader({1, 1}, 1.0, 0.0));
    CHECK_NEAR(val(e8.evaluate(1.0), 102), 1.0, 1e-9);
    e8.tick(1.6);
    CHECK(e8.view({1, 1}, 1.6)->state == ExecState::Off);
    // Pause freezes the chase; resume shifts the grid.
    chase.oneShot = false;
    auto e9 = chaseEngine(chase);
    CHECK(e9.setFader({1, 1}, 1.0, 0.0));
    CHECK(e9.pause({1, 1}, 0.25));
    CHECK_NEAR(val(e9.evaluate(10.0), 100), 1.0, 1e-9);
    CHECK(e9.pause({1, 1}, 10.0, false));
    CHECK_NEAR(val(e9.evaluate(10.24), 100), 1.0, 1e-9);
    CHECK_NEAR(val(e9.evaluate(10.26), 101), 1.0, 1e-9);
    // Speed fader drives chase rate.
    PlaybackEngine sp = chaseEngine(chase);
    ExecutorConfig cfg; cfg.id = {1, 1}; cfg.sequenceId = 1; cfg.faderMode = FaderMode::Speed;
    CHECK(sp.assign(cfg));
    CHECK(sp.go({1, 1}, 0.0));
    CHECK(sp.setFader({1, 1}, 1.0, 0.0));   // 2x -> step .25s
    CHECK_NEAR(val(sp.evaluate(0.25), 101), 1.0, 1e-9);
    CHECK(sp.setFader({1, 1}, 0.0, 0.25));  // rate 0: chase holds
    CHECK_NEAR(val(sp.evaluate(5.0), 101), 1.0, 1e-9);
}

static void testTapSync() {
    TapSync tap;
    CHECK(tap.bpm() == 0.0);
    tap.tap(0.0);
    CHECK(tap.bpm() == 0.0);
    tap.tap(0.5); tap.tap(1.0); tap.tap(1.5);
    CHECK_NEAR(tap.bpm(), 120.0, 1e-9);
    CHECK_NEAR(tap.nextBeat(1.6), 2.0, 1e-9);
    tap.tap(2.0);
    tap.tap(2.9);  // outlier interval .9 rejected by median filter
    CHECK(tap.bpm() > 100.0 && tap.bpm() < 140.0);
    tap.doubleTempo();
    CHECK(tap.bpm() > 200.0);
    tap.halfTempo();
    CHECK(tap.bpm() > 100.0 && tap.bpm() < 140.0);
    tap.tap(10.0);  // timeout gap restarts
    CHECK(tap.tapCount() == 1);
    CHECK(tap.bpm() == 0.0);
    // Tap on an executor sets chase bpm and aligns the step grid.
    ChaseConfig chase; chase.enabled = true; chase.bpm = 60; chase.fadeRatio = 0;
    auto e = chaseEngine(chase);
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    CHECK(e.tap({1, 1}, 10.0));
    CHECK(e.tap({1, 1}, 10.5));
    CHECK(e.tap({1, 1}, 11.0));              // 120 bpm, next step 11.5
    CHECK_NEAR(e.view({1, 1}, 11.0)->chaseBpm, 120.0, 1e-9);
    int before = e.view({1, 1}, 11.49)->currentCue;
    int after = e.view({1, 1}, 11.51)->currentCue;
    e.tick(11.51);
    after = e.view({1, 1}, 11.51)->currentCue;
    CHECK(after != before);
    // Global tap / beat sync aligns running chases.
    e.tapGlobal(20.0); e.tapGlobal(20.25); e.tapGlobal(20.5);  // 240 bpm
    CHECK_NEAR(e.globalBpm(), 240.0, 1e-9);
    CHECK_NEAR(e.view({1, 1}, 20.5)->chaseBpm, 240.0, 1e-9);
    CHECK(e.setChaseBpm({1, 1}, 90, 21.0));
    CHECK_NEAR(e.view({1, 1}, 21.0)->chaseBpm, 90.0, 1e-9);
    CHECK(!e.setChaseBpm({1, 1}, 0, 21.0));
}

static void testSameSequenceTwoExecutorsAndLoop() {
    auto e = makeEngine();
    ExecutorConfig dup; dup.id = {1, 5}; dup.sequenceId = 1;
    CHECK(e.assign(dup));
    CHECK(e.setFader({1, 1}, 1.0, 0.0));
    CHECK(e.setFader({1, 5}, 1.0, 0.0));
    CHECK(e.go({1, 5}, 0.0));                // independent playback state
    CHECK(e.view({1, 1}, 0.0)->currentCue == 1);
    CHECK(e.view({1, 5}, 0.0)->currentCue == 2);
    // Loop sequence wraps on GO.
    PlaybackEngine lp;
    Sequence s; s.id = 1; s.loop = true;
    s.cues = {cue(1, {{100, dim(1.0)}}), cue(2, {{100, dim(0.5)}})};
    CHECK(lp.addSequence(s));
    ExecutorConfig a; a.id = {1, 1}; a.sequenceId = 1;
    CHECK(lp.assign(a));
    CHECK(lp.setFader({1, 1}, 1.0, 0.0));
    CHECK(lp.go({1, 1}, 0.0));
    CHECK(lp.go({1, 1}, 0.0));
    CHECK(lp.view({1, 1}, 0.0)->currentCue == 1);
    // restartOnGoAtEnd
    ExecutorConfig rs; rs.id = {1, 2}; rs.sequenceId = 1; rs.restartOnGoAtEnd = true;
    Sequence s2 = s; s2.loop = false;
    PlaybackEngine lp2;
    CHECK(lp2.addSequence(s2));
    CHECK(lp2.assign(rs));
    CHECK(lp2.setFader({1, 2}, 1.0, 0.0));
    CHECK(lp2.go({1, 2}, 0.0));
    CHECK(lp2.go({1, 2}, 0.0));
    CHECK(lp2.view({1, 2}, 0.0)->currentCue == 1);
}

static void testValidationPreviewDescribe() {
    PlaybackEngine e;
    Sequence bad; bad.id = 0;
    CHECK(!e.addSequence(bad));
    Sequence s; s.id = 1;
    Cue neg = cue(1, {{100, dim(1.0)}}); neg.timing.fadeIn = -1;
    s.cues = {neg};
    CHECK(!e.addSequence(s));
    s.cues = {cue(1, {{100, dim(2.0)}})};    // value clamped
    CHECK(e.addSequence(s));
    CHECK_NEAR(e.sequence(1)->cues[0].values.at(100).value, 1.0, 1e-9);
    ExecutorConfig a; a.id = {0, 1};
    CHECK(!e.assign(a));
    a.id = {1, 1}; a.priority = 500;
    CHECK(!e.assign(a));
    a.priority = 0; a.sequenceId = 99;       // missing sequence: warning
    CHECK(e.assign(a));
    CHECK(!e.go({1, 1}, 0.0));
    CHECK(!e.validate().empty());
    CHECK(!e.go({9, 9}, 0.0));              // no such executor
    CHECK(!e.setFader({1, 1}, std::nan(""), 0.0));
    // Preview GO does not mutate.
    auto e2 = makeEngine();
    CHECK(e2.setFader({1, 1}, 1.0, 0.0));
    auto preview = e2.previewGo({1, 1}, 0.0);
    CHECK(preview.status);
    CHECK_NEAR(val(preview.output, 100), 0.5, 1e-9);
    CHECK(!preview.changed.empty());
    CHECK(e2.view({1, 1}, 0.0)->currentCue == 1);
    std::string desc = e2.describeState(0.0);
    CHECK(desc.find("exec 1.1") != std::string::npos);
    CHECK(desc.find("active 1/2") != std::string::npos);
    // Snapshot/restore is a plain copy (undo).
    PlaybackEngine snapshot = e2;
    CHECK(e2.go({1, 1}, 1.0));
    e2 = snapshot;
    CHECK(e2.view({1, 1}, 1.0)->currentCue == 1);
}

static void testSerializeRoundtrip() {
    auto e = makeEngine();
    CHECK(e.addPage({2, "Songs & More"}));
    ExecutorConfig xf; xf.id = {2, 3}; xf.sequenceId = 1; xf.name = "X Fade!";
    xf.faderMode = FaderMode::Crossfade; xf.priority = kPriorityHigh;
    xf.fixed = true; xf.exclusiveGroup = 3; xf.pickup = PickupMode::Pickup;
    ChaseConfig chase; chase.enabled = true; chase.bpm = 128; chase.fadeRatio = 0.25;
    chase.direction = ChaseDirection::Bounce; chase.seed = 7;
    xf.chase = chase;
    CHECK(e.assign(xf));
    // Per-class timing + bezier + follow on a cue.
    Cue c = cue(2, {{100, dim(0.5)}, {101, pan(0.8)}}, 2.5);
    c.timing.curveIn = Curve::bezier(0.1, 0.2, 0.3, 0.4);
    c.timing.trigger = TriggerMode::Follow; c.timing.followTime = 1.5;
    ClassTiming ct; ct.fadeIn = 5.0; ct.curveIn = Curve::easeInOut();
    c.timing.perClass[AttrClass::Position] = ct;
    CHECK(e.addCue(1, c));
    CHECK(e.setFader({1, 1}, 0.75, 0.0));
    CHECK(e.go({1, 1}, 0.0));
    e.setGrandMaster(0.9);
    std::string text = e.serialize();
    PlaybackEngine restored;
    auto st = restored.deserialize(text);
    if (!st) std::cerr << "deserialize: " << st.error << "\n" << text << "\n";
    CHECK(st);
    CHECK(restored.pages().size() == 2);
    CHECK(restored.pages()[1].name == "Songs & More");
    auto v = restored.view({2, 3}, 0.0);
    CHECK(v && v->config.name == "X Fade!" && v->config.fixed);
    CHECK(v->config.faderMode == FaderMode::Crossfade);
    CHECK(v->config.pickup == PickupMode::Pickup);
    CHECK_NEAR(v->chaseBpm, 128.0, 1e-9);
    auto v1 = restored.view({1, 1}, 0.0);
    CHECK(v1 && v1->currentCue == 2);
    CHECK_NEAR(v1->fader, 0.75, 1e-9);
    CHECK_NEAR(restored.grandMaster(), 0.9, 1e-9);
    const Cue* rc = restored.sequence(1)->cue(2);
    CHECK(rc && rc->timing.curveIn.kind == CurveKind::Bezier);
    CHECK_NEAR(rc->timing.curveIn.x1, 0.1, 1e-9);
    CHECK(rc->timing.perClass.count(AttrClass::Position) == 1);
    CHECK_NEAR(rc->timing.followTime, 1.5, 1e-9);
    CHECK(restored.serialize() == text);     // stable roundtrip
    // Corrupt input fails without clobbering state.
    CHECK(!restored.deserialize("nonsense\n"));
    CHECK(!restored.deserialize("LUMEN-PLAYBACK2 1\nbogus 1 2\nend\n"));
    CHECK(restored.view({1, 1}, 0.0).has_value());
}

static void testPerfBudget() {
    // 60 executors x 40 params arbitrated per frame. Budget is generous
    // because CI here runs many agents in parallel; the printed number is
    // the evidence, the check only catches pathological regressions.
    PlaybackEngine e;
    for (int s = 0; s < 10; ++s) {
        Sequence seq; seq.id = s + 1;
        ValueMap values;
        for (int p = 0; p < 40; ++p)
            values[s * 1000 + p] = (p % 4 == 0) ? dim(0.8) : pan(0.5);
        seq.cues = {cue(1, values), cue(2, values)};
        CHECK(e.addSequence(seq));
    }
    for (int i = 0; i < 60; ++i) {
        ExecutorConfig a; a.id = {1 + i / 20, 1 + i % 20};
        a.sequenceId = 1 + i % 10; a.priority = (i % 5) * 10 - 20;
        CHECK(e.assign(a));
        CHECK(e.setFader(a.id, 0.8, 0.0));
    }
    auto t0 = std::chrono::steady_clock::now();
    std::size_t total = 0;
    for (int frame = 0; frame < 200; ++frame)
        total += e.evaluate(frame / 40.0).size();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                  std::chrono::steady_clock::now() - t0).count();
    std::cout << "perf: 200 frames x 60 executors in " << ms << " ms ("
              << total << " params)\n";
    CHECK(total > 0);
    CHECK(ms < 5000);
}

int main() {
    testCurves();
    testBasicPlaybackAndTracking();
    testCueOnlyBlockAndFractional();
    testTimingCurvesDelayPerClass();
    testFollowAndTimecode();
    testArbitrationPriorityHtpLtp();
    testInhibitSwapFlashTempToggle();
    testFaderModes();
    testPagesPickupFixed();
    testReleaseModesAndGroups();
    testChase();
    testTapSync();
    testSameSequenceTwoExecutorsAndLoop();
    testValidationPreviewDescribe();
    testSerializeRoundtrip();
    testPerfBudget();
    std::cout << "playback2: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}
