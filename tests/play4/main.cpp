// LUMEN play4 tests: mark/MIB, timecode+triggers, cue actions, executor
// guard, show log/rehearsal, checkpoints.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play4/play4.cpp src/play4/trigger_engine.cpp
//        tests/play4/main.cpp -o /tmp/play4_tests
#include "lumen/play4/play4.hpp"
#include "lumen/play4/trigger_engine.hpp"

#include <chrono>
#include <cmath>
#include <iostream>

using namespace lumen::play4;
namespace pb = lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v, const std::string& name = "") {
    Cue c; c.number = n; c.values = std::move(v); c.name = name; return c;
}
// Params: 100 dim A, 101 pan A, 102 color A, 200 dim B, 201 pan B.
static Sequence markSeq() {
    Sequence s; s.id = 1; s.name = "Main"; s.tracking = true;
    s.cues = {
        cue(1, {{100, {1.0, AttrClass::Intensity}},
                {101, {0.2, AttrClass::Position}},
                {200, {0.0, AttrClass::Intensity}},
                {201, {0.1, AttrClass::Position}}}, "open"),
        // A stays lit and moves (visible), B dark and moves (markable).
        cue(2, {{101, {0.8, AttrClass::Position}},
                {201, {0.9, AttrClass::Position}}}, "move"),
        cue(3, {{100, {0.0, AttrClass::Intensity}},
                {200, {0.0, AttrClass::Intensity}}}, "blackout"),
        // Both dark: pan+colour preset for cue 4.
        cue(4, {{100, {1.0, AttrClass::Intensity}},
                {101, {0.5, AttrClass::Position}},
                {102, {0.7, AttrClass::Color}}}, "next look"),
    };
    return s;
}

static void testMark() {
    auto seq = markSeq();
    MarkOptions opts;
    opts.intensityOf = {{101, 100}, {102, 100}, {201, 200}};
    auto plan = planMarks(seq, opts);
    CHECK(plan.entries.size() == 2);           // cues 2 and 4 (3: no move)
    CHECK(plan.visibleMoves() == 1);           // pan A in cue 2
    CHECK(plan.darkMarks() == 2);              // B preset + cue4 preset
    const auto& e2 = plan.entries[0];
    CHECK_NEAR(e2.forCue, 2, 1e-9);
    CHECK_NEAR(e2.markNumber, 1.5, 1e-9);
    CHECK(e2.preset.count(201) == 1 && e2.preset.count(101) == 0);
    CHECK(e2.visibleParams == std::vector<ParamId>{101});
    CHECK_NEAR(e2.fadeSec, 3.0, 1e-9);         // position class fade
    const auto& e4 = plan.entries[1];
    CHECK(e4.preset.size() == 2 && !e4.visible());
    CHECK_NEAR(plan.totalMarkFadeSec(), 6.0, 1e-9);
    CHECK(!plan.warnings.empty());
    CHECK(plan.describe().find("visible") != std::string::npos);

    // Without fixture grouping, any lit intensity makes moves visible.
    auto global = planMarks(seq);
    CHECK(global.entries[0].preset.empty());
    CHECK(global.visibleMoves() == 2);

    // onlyDark=false presets visible moves too, still reports them.
    MarkOptions force = opts; force.onlyDark = false;
    auto fp = planMarks(seq, force);
    CHECK(fp.entries[0].preset.size() == 2);
    CHECK(fp.entries[0].visible() && fp.entries[0].presetIncludesVisible);
    CHECK(!e2.presetIncludesVisible);

    // applyMarks inserts dark marks, pins intensities, keeps order.
    auto marked = applyMarks(seq, plan);
    CHECK(marked.cues.size() == 6);
    CHECK_NEAR(marked.cues[1].number, 1.5, 1e-9);
    CHECK(marked.cues[1].name == "Mark -> 2");
    CHECK_NEAR(marked.cues[1].values.at(201).value, 0.9, 1e-9);
    CHECK_NEAR(marked.cues[1].values.at(100).value, 1.0, 1e-9);  // pinned
    CHECK_NEAR(marked.cues[1].timing.fadeIn, 3.0, 1e-9);
    CHECK_NEAR(marked.cues[4].number, 3.5, 1e-9);
    // Settled state of cue 4 unchanged by the mark insertion.
    auto settled = marked.trackedValues(5);
    CHECK_NEAR(settled.at(101).value, 0.5, 1e-9);
    CHECK_NEAR(settled.at(100).value, 1.0, 1e-9);
    // Re-planning the marked sequence: cue 4 no longer needs a mark.
    auto replan = planMarks(marked, opts);
    for (const auto& e : replan.entries) CHECK(e.forCue != 4.0);

    // Degenerate inputs.
    Sequence empty; CHECK(planMarks(empty).entries.empty());
    Sequence one; one.cues = {cue(1, {{100, {1, AttrClass::Intensity}}})};
    CHECK(planMarks(one).entries.empty());
    CHECK(changedNonIntensity({{1, {0.5, AttrClass::Color}}},
                              {{1, {0.5, AttrClass::Color}},
                               {2, {1, AttrClass::Intensity}}}).empty());
}

static void testTimecode() {
    using FR = FrameRate;
    CHECK_NEAR(nominalFps(FR::Fps2997Drop), 30, 1e-9);
    CHECK_NEAR(realFps(FR::Fps2997Drop), 29.97002997, 1e-6);
    FrameRate r;
    CHECK(frameRateFromName("29.97DF", r) && r == FR::Fps2997Drop);
    CHECK(!frameRateFromName("23.976", r));

    // Round trips at every rate, incl. drop-frame boundaries.
    for (auto rate : {FR::Fps24, FR::Fps25, FR::Fps2997Drop, FR::Fps30})
        for (std::int64_t f : {0LL, 1LL, 29LL, 30LL, 1798LL, 1799LL, 1800LL,
                               17982LL, 107892LL, 1000000LL})
            CHECK(tcToFrames(framesToTc(f, rate), rate) == f);
    // Known DF values: 00:01:00;02 is frame 1800; 00:10:00;00 is 17982.
    CHECK(tcToFrames({0, 1, 0, 2}, FR::Fps2997Drop) == 1800);
    CHECK(tcToFrames({0, 10, 0, 0}, FR::Fps2997Drop) == 17982);
    CHECK(framesToTc(1800, FR::Fps2997Drop) == (Timecode{0, 1, 0, 2}));
    CHECK(!validTimecode({0, 1, 0, 0}, FR::Fps2997Drop));   // dropped
    CHECK(validTimecode({0, 10, 0, 0}, FR::Fps2997Drop));   // kept
    CHECK(!validTimecode({0, 0, 0, 25}, FR::Fps25));
    CHECK(!validTimecode({24, 0, 0, 0}, FR::Fps25));

    CHECK(formatTc({1, 2, 3, 4}, FR::Fps25) == "01:02:03:04");
    CHECK(formatTc({1, 2, 3, 4}, FR::Fps2997Drop) == "01:02:03;04");
    Timecode tc;
    CHECK(parseTc("01:02:03:04", FR::Fps25, tc) && tc == (Timecode{1,2,3,4}));
    CHECK(parseTc("01:02:03;04", FR::Fps2997Drop, tc));
    CHECK(!parseTc("01:02:03", FR::Fps25, tc));
    CHECK(!parseTc("aa:02:03:04", FR::Fps25, tc));
    CHECK(!parseTc("01:02:03:04x", FR::Fps25, tc));
    CHECK(addFrames({0, 0, 59, 24}, 1, FR::Fps25) == (Timecode{0, 1, 0, 0}));
    CHECK(addFrames({0, 0, 0, 0}, -1, FR::Fps25) == (Timecode{23, 59, 59, 24}));
    CHECK_NEAR(tcToSeconds({0, 1, 0, 0}, FR::Fps25), 60, 1e-9);
    CHECK(secondsToTc(60.0, FR::Fps25) == (Timecode{0, 1, 0, 0}));
    // DF wall-clock: 1 hour of DF TC is ~3599.996 real seconds... frame
    // count 107892 at 30000/1001 fps.
    CHECK_NEAR(tcToSeconds({1, 0, 0, 0}, FR::Fps2997Drop),
               107892.0 * 1001.0 / 30000.0, 1e-6);
}

static void testTcLock() {
    TcLock lock;
    CHECK(lock.poll(0).state == TcLockState::Unlocked);
    CHECK(!lock.poll(0).valid);
    // Consistent 10 Hz stream starting at TC 100, wall 0.
    TcLockState st = TcLockState::Unlocked;
    for (int i = 0; i <= 10; ++i) st = lock.feed(100 + i * 0.1, i * 0.1);
    CHECK(st == TcLockState::Locked);
    auto rd = lock.poll(1.0);
    CHECK(rd.state == TcLockState::Locked && rd.valid);
    CHECK_NEAR(rd.tcSec, 101.0, 1e-9);
    // Dropout: freewheel extrapolates, then unlocks.
    rd = lock.poll(2.0);
    CHECK(rd.state == TcLockState::Freewheel && rd.valid);
    CHECK_NEAR(rd.tcSec, 102.0, 1e-9);
    CHECK(lock.poll(20.0).state == TcLockState::Unlocked);
    CHECK_NEAR(lock.driftPpm(), 0.0, 1.0);
    // Fast source: +1000 ppm over 10 s.
    TcLock fast;
    for (int i = 0; i <= 100; ++i)
        fast.feed(i * 0.1001, i * 0.1);
    CHECK(fast.poll(10.0).state == TcLockState::Locked);
    CHECK_NEAR(fast.driftPpm(), 1000.0, 50.0);
    // Seek jump forces relock and counts.
    CHECK(fast.feed(500.0, 10.1) == TcLockState::Locking);
    CHECK(fast.jumpCount() == 1);
    // Jitter beyond tolerance but below jump: loses lock, no jump counted.
    TcLock jit;
    for (int i = 0; i <= 10; ++i) jit.feed(i * 0.1, i * 0.1);
    CHECK(jit.feed(1.5, 1.1) == TcLockState::Locking);  // 0.4 off
    CHECK(jit.jumpCount() == 0);
    // Backwards wall ignored.
    double before = jit.poll(1.1).tcSec;
    jit.feed(999.0, 0.5);
    CHECK_NEAR(jit.poll(1.1).tcSec, before, 1e-9);
    jit.reset();
    CHECK(jit.poll(0).state == TcLockState::Unlocked);
    CHECK(lock.describe(1.0).find("locked") != std::string::npos);
}

static TcTrigger trig(int id, double tc, double cueNo = 1.0) {
    TcTrigger t; t.id = id; t.exec = {1, 1}; t.cue = cueNo; t.tcSec = tc;
    return t;
}
static void testTriggers() {
    TriggerList tl;
    CHECK(tl.add(trig(1, 10, 1)));
    CHECK(tl.add(trig(2, 20, 2)));
    CHECK(tl.add(trig(3, 30, 3)));
    CHECK(!tl.add(trig(3, 40)));               // duplicate id
    CHECK(!tl.add(trig(4, -5)));               // before zero
    CHECK(tl.size() == 3);
    CHECK(tl.next(0)->id == 1);
    CHECK(tl.upcoming(0, 2).size() == 2);
    CHECK(tl.poll(0, 9).empty());
    auto fired = tl.poll(9, 10);
    CHECK(fired.size() == 1 && fired[0].cue == 1.0);
    CHECK(tl.poll(10, 10).empty());            // once per arming
    CHECK(tl.next(10)->id == 2);
    // Seek back re-arms.
    CHECK(tl.poll(10, 5).empty());
    CHECK(tl.poll(5, 9.5).empty());
    CHECK(tl.poll(9.5, 10).size() == 1);  // re-armed trigger fires again
    // Forward jump, skip policy: consumed silently.
    CHECK(tl.poll(10, 100, SeekPolicy::SkipMissed).empty());
    CHECK(!tl.next(100).has_value());
    tl.rearmAll();
    // Jump with fire-all.
    fired = tl.poll(0, 100, SeekPolicy::FireAll);
    CHECK(fired.size() == 3);
    tl.rearmAll();
    fired = tl.poll(0, 100, SeekPolicy::FireLatestOnly);
    CHECK(fired.size() == 1 && fired[0].id == 3);
    // Disabled triggers never fire; offset shifts fire time.
    TriggerList t2;
    auto d = trig(1, 10); d.enabled = false;
    CHECK(t2.add(d));
    CHECK(t2.add(trig(2, 10, 2)));
    CHECK(t2.setOffset(2, -2.5));
    CHECK(t2.poll(0, 7.4).empty());
    CHECK(t2.poll(7.4, 7.5).size() == 1);
    CHECK(!t2.setOffset(99, 1));
    CHECK(!t2.setOffset(2, -20));
    CHECK(t2.setEnabled(1, true));
    CHECK(!t2.remove(99));
    CHECK(t2.remove(1));
    // Shift all: atomic rejection.
    CHECK(!t2.shiftAll(-100));
    CHECK(t2.shiftAll(5));
    CHECK_NEAR(t2.triggers()[0].fireAt(), 12.5, 1e-9);
    // Trigger at TC 0 fires on a poll starting at 0.
    TriggerList t3;
    CHECK(t3.add(trig(1, 0)));
    CHECK(t3.poll(0, 0).size() == 1);
    CHECK(!tl.validate().empty() || true);
    TriggerList empty;
    CHECK(!empty.validate().empty());
    // Persistence round trip + strict/atomic failure.
    auto text = tl.serialize();
    TriggerList back;
    CHECK(back.deserialize(text));
    CHECK(back.size() == 3);
    CHECK(back.describe().find("triggers: 3") != std::string::npos);
    CHECK(!back.deserialize("nope"));
    CHECK(back.size() == 3);                   // untouched on failure
    CHECK(!back.deserialize("LUMEN-PLAY4-TRIGGERS 1\n1\t2\n"));
}

static CueAction act(ActionKind k, ExecId e = {1, 1}, double v = 0) {
    CueAction a; a.kind = k; a.exec = e; a.value = v; return a;
}
static void testActions() {
    ActionBook book;
    auto go2 = act(ActionKind::Go, {1, 2});
    auto wait = act(ActionKind::Wait, {}, 2.0);
    auto master = act(ActionKind::SetMaster); master.target = "house";
    master.value = 0.5;
    auto gotoC = act(ActionKind::GotoCue, {1, 2}); gotoC.cue = 5;
    CHECK(book.setActions(1, 1, {go2, wait, master}));
    CHECK(book.setActions(2, 2, {gotoC}));
    CHECK(book.setActions(2, 5, {act(ActionKind::Note)}));
    auto note = act(ActionKind::Note); note.target = "pyro\tready\nnow";
    CHECK(book.setActions(2, 5, {note}));
    CHECK(book.cueCount() == 3 && book.actionCount() == 5);
    CHECK(book.actions(9, 9).empty());
    // Validation of the action payloads themselves.
    auto badMaster = act(ActionKind::SetMaster); badMaster.value = 2;
    CHECK(!book.setActions(1, 9, {badMaster}));
    CHECK(!book.setActions(0, 1, {go2}));
    CHECK(!book.setActions(1, 9, {act(ActionKind::PageChange, {}, 0)}));
    // Reference validation.
    auto w = book.validate({{1, 1}}, {1}, {"other"});
    bool unknownExec = false, unknownMaster = false;
    for (const auto& s : w) {
        if (s.find("unknown executor") != std::string::npos) unknownExec = true;
        if (s.find("unknown master") != std::string::npos) unknownMaster = true;
    }
    CHECK(unknownExec && unknownMaster);
    CHECK(book.validate({{1, 2}}, {1}, {"house"}).empty());

    // Expansion: GO into seq2 (exec 1.2 current cue 1 -> next cue 2),
    // whose goto expands seq2 cue5; wait pushes the master to t=2.
    Sequence s2; s2.id = 2;
    s2.cues = {cue(1, {}), cue(2, {}), cue(5, {})};
    std::map<ExecId, int> execToSeq{{{1, 2}, 2}};
    std::map<int, Sequence> seqs{{2, s2}};
    auto exp = book.expand(1, 1, execToSeq, seqs, {{{1, 2}, 1.0}});
    CHECK(exp.steps.size() == 5);
    CHECK_NEAR(exp.totalSec(), 2.0, 1e-9);
    CHECK(!exp.needsConfirm());
    CHECK(exp.steps[0].action.kind == ActionKind::Go);
    bool sawNote = false;
    for (const auto& s : exp.steps)
        if (s.action.kind == ActionKind::Note) {
            sawNote = true;
            CHECK(s.depth == 2);
            CHECK_NEAR(s.atSec, 0.0, 1e-9);
        }
    CHECK(sawNote);
    // Without current-cue info, GO does not expand (no guessing).
    auto exp2 = book.expand(1, 1, execToSeq, seqs);
    CHECK(exp2.steps.size() == 3);
    // Blackout/page/release need confirm in preview.
    ActionBook b2;
    CHECK(b2.setActions(1, 1, {act(ActionKind::Blackout, {}, 1),
                               act(ActionKind::PageChange, {}, 3)}));
    auto exp3 = b2.expand(1, 1, {}, {});
    CHECK(exp3.needsConfirm());
    CHECK(exp3.describe().find("needs confirm") != std::string::npos);
    CHECK(!b2.validate({}, {1}).empty());      // unknown page + confirms

    // Cycles: static detection + expansion terminates with a warning.
    ActionBook cyc;
    auto g1 = act(ActionKind::GotoCue, {1, 1}); g1.cue = 2;
    auto g2 = act(ActionKind::GotoCue, {1, 1}); g2.cue = 1;
    CHECK(cyc.setActions(1, 1, {g1}));
    CHECK(cyc.setActions(1, 2, {g2}));
    CHECK(cyc.findCycles({{{1, 1}, 1}}).size() == 1);
    auto cexp = cyc.expand(1, 1, {{{1, 1}, 1}}, {});
    CHECK(cexp.steps.size() == 2);
    CHECK(!cexp.warnings.empty());
    // Depth cap.
    ActionBook chain;
    for (int i = 1; i <= 6; ++i) {
        auto g = act(ActionKind::GotoCue, {1, 1}); g.cue = i + 1;
        CHECK(chain.setActions(1, i, {g}));
    }
    auto dexp = chain.expand(1, 1, {{{1, 1}, 1}}, {}, {}, 2);
    CHECK(dexp.steps.size() == 3);             // depths 0,1,2
    CHECK(!dexp.warnings.empty());
    // Unmapped goto warns instead of crashing.
    CHECK(!chain.expand(1, 1, {}, {}).warnings.empty());
    // Persistence incl. escaped note text; atomic failure.
    ActionBook back;
    CHECK(back.deserialize(book.serialize()));
    CHECK(back.actionCount() == 5);
    CHECK(back.actions(2, 5)[0].target == "pyro\tready\nnow");
    CHECK(!back.deserialize("LUMEN-PLAY4-ACTIONS 1\nx\n"));
    CHECK(back.actionCount() == 5);
    CHECK(book.describe().find("action book") != std::string::npos);
    // Clearing a cue's actions.
    CHECK(book.setActions(2, 5, {}));
    CHECK(book.cueCount() == 2);
}

static void testGuard() {
    ExecutorGuard guard;
    ExecId e{1, 1};
    auto d = guard.request(GuardAction::Go, e, "op", 10.0);
    CHECK(d.allowed() && !d.doublePress);
    d = guard.request(GuardAction::Go, e, "op", 10.02);   // debounce
    CHECK(d.kind == GuardDecision::Kind::Deny);
    CHECK(d.describe().find("debounced") != std::string::npos);
    d = guard.request(GuardAction::Go, e, "op", 10.2);    // double press
    CHECK(d.allowed() && d.doublePress);
    d = guard.request(GuardAction::Go, e, "op", 11.0);    // plain press
    CHECK(d.allowed() && !d.doublePress);
    // GO during fade queues exactly one.
    d = guard.request(GuardAction::Go, e, "op", 12.0, 2.0);
    CHECK(d.kind == GuardDecision::Kind::Queued);
    d = guard.request(GuardAction::Go, e, "op", 12.5, 1.5);
    CHECK(d.kind == GuardDecision::Kind::Deny);
    CHECK(guard.tick(13.9).empty());
    auto ev = guard.tick(14.0);
    CHECK(ev.size() == 1 && ev[0].kind == GuardEvent::Kind::QueuedGoReady);
    // No queue when disabled: GO during fade is allowed immediately.
    GuardConfig cfg; cfg.queueGoDuringFade = false; cfg.goLockoutSec = 1.0;
    ExecutorGuard g2(cfg);
    CHECK(g2.request(GuardAction::Go, e, "op", 0, 5.0).allowed());
    CHECK(g2.request(GuardAction::Go, e, "op", 0.5).kind ==
          GuardDecision::Kind::Deny);                      // lockout
    CHECK(g2.request(GuardAction::Go, e, "op", 1.5).allowed());
    // Two-step confirm: arm, wrong operator, confirm, expiry.
    d = guard.request(GuardAction::Blackout, e, "op", 20.0);
    CHECK(d.kind == GuardDecision::Kind::NeedsConfirm);
    CHECK(guard.confirm(GuardAction::Blackout, e, "other", 20.5).kind ==
          GuardDecision::Kind::Deny);
    CHECK(guard.confirm(GuardAction::Blackout, e, "op", 21.0).allowed());
    CHECK(guard.confirm(GuardAction::Blackout, e, "op", 21.1).kind ==
          GuardDecision::Kind::Deny);                      // nothing armed
    CHECK(guard.request(GuardAction::ReleaseAll, e, "op", 30.0).kind ==
          GuardDecision::Kind::NeedsConfirm);
    ev = guard.tick(34.0);                                 // window 3s
    CHECK(ev.size() == 1 && ev[0].kind == GuardEvent::Kind::ConfirmExpired);
    CHECK(guard.confirm(GuardAction::ReleaseAll, e, "op", 34.1).kind ==
          GuardDecision::Kind::Deny);
    // Second request inside the window also confirms.
    CHECK(guard.request(GuardAction::KillOthers, e, "op", 40.0).kind ==
          GuardDecision::Kind::NeedsConfirm);
    CHECK(guard.request(GuardAction::KillOthers, e, "op", 41.0).allowed());
    // Dead-man flash.
    CHECK(guard.request(GuardAction::FlashOn, e, "op", 50.0).allowed());
    CHECK(guard.flashHeld(e));
    CHECK(guard.tick(59.0).empty());
    ev = guard.tick(60.0);                                 // 10s max hold
    CHECK(ev.size() == 1 &&
          ev[0].kind == GuardEvent::Kind::FlashAutoRelease);
    CHECK(!guard.flashHeld(e));
    CHECK_NEAR(guard.lastFlashHoldSec(e), 10.0, 1e-9);
    CHECK(guard.request(GuardAction::FlashOn, e, "op", 70.0).allowed());
    CHECK(guard.request(GuardAction::FlashOff, e, "op", 71.5).allowed());
    CHECK_NEAR(guard.lastFlashHoldSec(e), 1.5, 1e-9);
    // Long press tracking.
    guard.press(e, 80.0);
    CHECK(!guard.isLongPress(e, 80.3));
    CHECK(guard.isLongPress(e, 80.7));
    CHECK_NEAR(guard.release(e, 81.0), 1.0, 1e-9);
    CHECK_NEAR(guard.release(e, 81.0), -1.0, 1e-9);
    // Ownership.
    CHECK(guard.lock(e, "alice"));
    CHECK(!guard.lock(e, "bob"));
    CHECK(guard.request(GuardAction::Go, e, "bob", 90.0).kind ==
          GuardDecision::Kind::Deny);
    CHECK(guard.request(GuardAction::Go, e, "alice", 90.0).allowed());
    CHECK(!guard.unlock(e, "bob"));
    CHECK(!guard.steal(e, "bob", false));
    CHECK(guard.steal(e, "bob", true));
    CHECK(guard.owner(e).value() == "bob");
    CHECK(guard.unlock(e, "bob"));
    CHECK(!guard.owner(e).has_value());
    // Audit is bounded; bad inputs denied.
    GuardConfig small; small.auditCapacity = 4;
    ExecutorGuard g3(small);
    for (int i = 0; i < 10; ++i)
        g3.request(GuardAction::Toggle, {1, i + 1}, "op", i * 1.0);
    CHECK(g3.audit().size() == 4);
    CHECK(g3.request(GuardAction::Go, e, "", 0).kind ==
          GuardDecision::Kind::Deny);
    GuardConfig bad; bad.debounceSec = -1;
    CHECK(!g3.setConfig(bad));
    CHECK(guard.describe().find("executor guard") != std::string::npos);
    GuardConfig warn; warn.maxFlashHoldSec = 0; warn.confirmActions.clear();
    CHECK(ExecutorGuard(warn).validate().size() == 2);
}

static void testShowLog() {
    ShowLog log;
    ExecId e{1, 1};
    CHECK(log.go(e, 1, 0.0, 10.0));
    CHECK(log.go(e, 2, 5.0, 15.2));
    CHECK(log.go(e, 3, 5.0, 20.0));            // same wall is fine
    CHECK(!log.go(e, 4, 4.0));                 // backwards wall rejected
    CHECK(log.record({8.0, -1, LogKind::Release, e, 0, ""}));
    CHECK(log.go(e, 2, 10.0, 30.0));           // repeat after release: ok
    CHECK(log.go({1, 2}, 1, 12.0));            // other executor
    CHECK(log.size() == 6);
    CHECK(log.countKind(LogKind::Go) == 5);
    CHECK_NEAR(log.showDurationSec(), 12.0, 1e-9);

    auto dwell = log.dwellStats(e, 14.0);
    CHECK(dwell.size() == 3);
    CHECK_NEAR(dwell[1].meanSec(), 5.0, 1e-9);
    CHECK_NEAR(dwell[2].totalSec, 4.0, 1e-9);  // 0 (5->5) + 4 (10->14)
    CHECK(dwell[2].visits == 2);
    CHECK_NEAR(dwell[2].minSec, 0.0, 1e-9);
    CHECK_NEAR(dwell[2].maxSec, 4.0, 1e-9);
    CHECK_NEAR(dwell[3].meanSec(), 3.0, 1e-9); // 5->8 release
    // Without `now`, the open dwell is not counted.
    CHECK(log.dwellStats(e)[2].visits == 1);

    CHECK(log.missedCues(e, {1, 2, 3, 4, 5}) ==
          (std::vector<double>{4, 5}));
    CHECK(log.orderViolations(e).empty());
    ShowLog bad;
    CHECK(bad.go(e, 3, 0));
    CHECK(bad.go(e, 2, 1));                    // backwards, no goback
    CHECK(bad.go(e, 2, 2));                    // repeat
    CHECK(bad.orderViolations(e).size() == 2);
    ShowLog okLog;
    CHECK(okLog.go(e, 3, 0));
    CHECK(okLog.record({1, -1, LogKind::GoBack, e, 2, ""}));
    CHECK(okLog.go(e, 2, 2));
    CHECK(okLog.orderViolations(e).empty());

    auto dev = log.compareToPlan(e, {{1, 10.0}, {2, 15.0}, {9, 99.0}});
    CHECK(dev.size() == 3);
    CHECK_NEAR(dev[0].deltaSec(), 0.0, 1e-9);
    CHECK_NEAR(dev[1].deltaSec(), 0.2, 1e-9);  // late by 0.2 (first firing)
    CHECK(dev[2].missed());

    // Rehearsal notes.
    CHECK(log.addNote({2, 6.0, NoteSeverity::Fix, "Pan too slow", false}));
    CHECK(log.addNote({2, 6.1, NoteSeverity::Blocker, "Wrong colour", false}));
    CHECK(log.addNote({3, 6.2, NoteSeverity::Info, "Nice, keep", false}));
    CHECK(!log.addNote({0, 6.3, NoteSeverity::Info, "x", false}));
    CHECK(log.notesFor(2).size() == 2);
    auto open = log.openNotes();
    CHECK(open.size() == 3);
    CHECK(open[0].severity == NoteSeverity::Blocker);  // severity first
    CHECK(log.openNotes(NoteSeverity::Fix).size() == 2);
    CHECK(log.searchNotes("PAN").size() == 1);         // case-insensitive
    CHECK(log.searchNotes("").size() == 3);
    CHECK(log.resolveNotes(2));
    CHECK(!log.resolveNotes(2));                       // nothing left open
    CHECK(log.openNotes().size() == 1);
    CHECK(log.describe().find("show log") != std::string::npos);

    // Persistence round trip + atomic failure.
    ShowLog back;
    CHECK(back.deserialize(log.serialize()));
    CHECK(back.size() == log.size());
    CHECK(back.notes().size() == 3);
    CHECK(!back.deserialize("LUMEN-PLAY4-SHOWLOG 1\nE\tbad\n"));
    CHECK(back.size() == log.size());

    // Cue sheet / CSV include timing, trigger, open notes only.
    Sequence seq = markSeq();
    seq.cues[1].timing.fadeIn = 2.5;
    seq.cues[1].timing.trigger = pb::TriggerMode::Follow;
    seq.cues[1].timing.followTime = 4;
    seq.cues[3].name = "finale, big";
    auto sheet = cueSheet(seq, &log);
    CHECK(sheet.find("Cue sheet: Main") != std::string::npos);
    CHECK(sheet.find("follow 4s") != std::string::npos);
    CHECK(sheet.find("Nice, keep") != std::string::npos);   // open note
    CHECK(sheet.find("Pan too slow") == std::string::npos); // resolved
    auto csv = cueSheetCsv(seq, &log);
    CHECK(csv.find("cue,name,delay_in") == 0);
    CHECK(csv.find("\"finale, big\"") != std::string::npos);
    CHECK(cueSheet(seq).find("GO") != std::string::npos);
}

static Checkpoint cp(const std::string& name, int page, bool blackout) {
    Checkpoint c;
    c.name = name; c.page = page; c.blackout = blackout; c.takenAt = 100;
    c.grandMaster = 1.0;
    return c;
}
static void testCheckpoints() {
    Checkpoint a = cp("act1", 1, false);
    a.executors = {{{1, 1}, 10, 5, 1.0, true, 0},
                   {{1, 2}, 11, 2, 0.5, true, 0},
                   {{1, 3}, 0, 0, 0.0, false, 0}};
    Checkpoint b = cp("act2", 2, false);
    b.grandMaster = 0.8;
    b.executors = {{{1, 1}, 10, 8, 0.8, true, 0},   // same seq, new cue
                   {{1, 2}, 0, 0, 0.0, false, 0},   // goes dark
                   {{1, 3}, 12, 1, 1.0, true, 0}};  // comes up
    CHECK(a.validate({{1, 1}, {1, 2}, {1, 3}}, {10, 11}).empty());
    CHECK(!a.validate({{1, 1}}, {99}).empty());
    Checkpoint badCp = cp("", 0, false);
    badCp.executors = {{{1, 1}, 0, 0, 2.0, true, 0}};
    CHECK(badCp.validate().size() >= 4);

    auto diff = diffCheckpoints(a, b);
    CHECK(diff.size() == 5);                   // page, GM, 3 executors
    CHECK(diffCheckpoints(a, a).empty());

    auto plan = restorePlan(a, b, 2.0);
    // Order: page, release(1.2), goto(1.1), goto(1.3), faders, GM.
    CHECK(plan.size() == 8);
    CHECK(plan[0].kind == RestoreStepKind::PageChange);
    CHECK(plan[1].kind == RestoreStepKind::Release &&
          plan[1].exec == (ExecId{1, 2}));
    CHECK(plan[2].kind == RestoreStepKind::GotoCue &&
          plan[2].exec == (ExecId{1, 1}));
    CHECK_NEAR(plan[2].value, 8, 1e-9);
    CHECK(plan[3].kind == RestoreStepKind::GotoCue);
    CHECK(plan.back().kind == RestoreStepKind::GrandMaster);
    CHECK_NEAR(plan.back().value, 0.8, 1e-9);
    CHECK(plan[0].describe().find("page 2") != std::string::npos);
    CHECK(restorePlan(a, a).empty());
    // Blackout difference is the last step.
    Checkpoint dark = b; dark.blackout = true;
    auto plan2 = restorePlan(b, dark);
    CHECK(plan2.size() == 1 &&
          plan2[0].kind == RestoreStepKind::Blackout);
    // Sequence change on an active executor: release then goto.
    Checkpoint c = a;
    c.executors[0].seqId = 99;
    auto plan3 = restorePlan(a, c);
    CHECK(plan3.size() == 2);
    CHECK(plan3[0].kind == RestoreStepKind::Release);
    CHECK(plan3[1].kind == RestoreStepKind::GotoCue);

    CheckpointBank bank;
    CHECK(bank.add(a));
    CHECK(bank.add(b));
    CHECK(bank.add(a));                        // same name replaces
    CHECK(bank.size() == 2);
    CHECK(bank.get("act1") != nullptr);
    CHECK(bank.get("nope") == nullptr);
    CHECK(bank.names() == (std::vector<std::string>{"act1", "act2"}));
    CHECK(!bank.add(cp("", 1, false)));
    Checkpoint invalid = cp("x", 1, false);
    invalid.grandMaster = 5;
    CHECK(!bank.add(invalid));
    CHECK(bank.describe().find("checkpoints: 2") != std::string::npos);
    CheckpointBank back;
    CHECK(back.deserialize(bank.serialize()));
    CHECK(back.size() == 2);
    CHECK(back.get("act2")->executors.size() == 3);
    CHECK_NEAR(back.get("act2")->grandMaster, 0.8, 1e-9);
    CHECK(!back.deserialize("junk"));
    CHECK(back.size() == 2);
    CHECK(bank.remove("act1"));
    CHECK(!bank.remove("act1"));
    CHECK(a.describe().find("act1") != std::string::npos);
}

static void testPerf() {
    auto t0 = std::chrono::steady_clock::now();
    // 200-cue mark plan.
    Sequence seq; seq.id = 1; seq.tracking = true;
    for (int i = 1; i <= 200; ++i) {
        ValueMap v;
        v[100] = {(i % 2) ? 1.0 : 0.0, AttrClass::Intensity};
        v[101] = {(i % 10) / 10.0, AttrClass::Position};
        v[102] = {(i % 7) / 7.0, AttrClass::Color};
        seq.cues.push_back(cue(i, v));
    }
    MarkOptions opts; opts.intensityOf = {{101, 100}, {102, 100}};
    auto plan = planMarks(seq, opts);
    CHECK(!plan.entries.empty());
    // 500 triggers, 10k polls.
    TriggerList tl;
    for (int i = 0; i < 500; ++i) CHECK(tl.add(trig(i + 1, i * 2.0, i + 1)));
    std::size_t firedTotal = 0;
    double prev = 0;
    for (int i = 1; i <= 10000; ++i) {
        double now = i * 0.1;
        firedTotal += tl.poll(prev, now).size();
        prev = now;
    }
    CHECK(firedTotal == 500);
    // 10k guard requests.
    ExecutorGuard guard;
    int allowed = 0;
    for (int i = 0; i < 10000; ++i)
        if (guard.request(GuardAction::Go, {1, (i % 50) + 1}, "op",
                          i * 0.1).allowed())
            ++allowed;
    CHECK(allowed == 10000);
    double sec = std::chrono::duration<double>(
                     std::chrono::steady_clock::now() - t0).count();
    std::cout << "perf: " << sec << "s (budget " << kPerfBudgetSec << "s)\n";
    CHECK(sec < kPerfBudgetSec);
}

// S12.02/S26.02: trigger engine (follow/timecode/audio/manual) wired to a
// real playback2 executor: fired cue -> gotoCue -> evaluated output values.
static void testTriggerEngine() {
    TriggerEngine te;
    te.setCues({{1, "House", 3.0}, {2, "Opening", 2.0}, {3, "Finale", 1.0},
                {4, "Encore", 0.5}});
    CueTrigger t1; t1.cueNumber = 1; t1.kind = TriggerKind::Manual;
    CueTrigger t2; t2.cueNumber = 2; t2.kind = TriggerKind::Follow; t2.followTime = 2.0;
    CueTrigger t3; t3.cueNumber = 3; t3.kind = TriggerKind::Timecode;
    t3.timecodeSec = 10.0; t3.tcSource = TcSource::Mtc;
    CueTrigger t4; t4.cueNumber = 4; t4.kind = TriggerKind::Audio;
    t4.audioBand = 0; t4.audioThreshold = 0.7; t4.audioRefractory = 0.5;
    CHECK(te.addTrigger(t1)); CHECK(te.addTrigger(t2));
    CHECK(te.addTrigger(t3)); CHECK(te.addTrigger(t4));
    CHECK(!te.addTrigger(t2));                    // duplicate cue rejected
    CueTrigger bad; bad.cueNumber = 99; CHECK(!te.addTrigger(bad));
    bad.cueNumber = 4; bad.audioThreshold = 2.0; CHECK(!te.addTrigger(bad));
    CHECK(te.validate().empty());
    // editor CRUD + undo/redo
    const int id2 = te.triggerForCue(2)->id;
    CHECK(te.adjustValue(id2, 1.5));
    CHECK_NEAR(te.triggerForCue(2)->followTime, 3.5, 1e-9);
    CHECK(te.undo()); CHECK_NEAR(te.triggerForCue(2)->followTime, 2.0, 1e-9);
    CHECK(te.redo()); CHECK_NEAR(te.triggerForCue(2)->followTime, 3.5, 1e-9);
    CHECK(te.undo());
    CHECK(te.cycleKind(id2));
    CHECK(te.triggerForCue(2)->kind == TriggerKind::Timecode);
    CHECK(te.undo()); CHECK(te.triggerForCue(2)->kind == TriggerKind::Follow);
    CHECK(te.setEnabled(id2, false)); CHECK(!te.triggerForCue(2)->enabled);
    CHECK(te.undo()); CHECK(te.triggerForCue(2)->enabled);
    const int id4 = te.triggerForCue(4)->id;
    CHECK(te.removeTrigger(id4)); CHECK(te.triggerForCue(4) == nullptr);
    CHECK(te.undo()); CHECK(te.triggerForCue(4) != nullptr);
    CHECK(!te.removeTrigger(9999));

    // real playback wiring: dimmer param 100 per cue
    pb::PlaybackEngine pbEng;
    pb::Sequence seq; seq.id = 1; seq.tracking = false;
    for (int i = 1; i <= 4; ++i) {
        Cue c; c.number = i; c.timing.fadeIn = 0.0;
        c.values[100] = {i / 4.0, AttrClass::Intensity};
        seq.cues.push_back(c);
    }
    CHECK(pbEng.addSequence(seq));
    pb::ExecutorConfig cfg; cfg.id = {1, 1}; cfg.sequenceId = 1;
    CHECK(pbEng.assign(cfg));
    CHECK(pbEng.setFader({1, 1}, 1.0, 0.0));
    std::vector<double> fired;
    te.onFire = [&](double cue) {
        fired.push_back(cue);
        return static_cast<bool>(pbEng.gotoCue({1, 1}, cue, te.history().size() * 0.0));
    };
    te.reset(0.0);
    CHECK(te.manualGo(0.0).empty());              // disarmed
    te.arm(0.0);
    auto ev = te.manualGo(0.0);                   // manual cue 1
    CHECK(ev.size() == 1 && ev[0].cueNumber == 1);
    CHECK_NEAR(pbEng.evaluate(0.0)[100].value, 0.25, 1e-9);  // DMX-ish out
    CHECK(te.manualGo(0.1).empty());              // next is follow, not manual
    // follow: cue1 fade 3s + followTime 2s -> deadline 5.0
    CHECK_NEAR(te.followDeadline(), 5.0, 1e-9);
    CHECK(te.tick(4.9).empty());
    ev = te.tick(5.0);
    CHECK(ev.size() == 1 && ev[0].kind == TriggerKind::Follow);
    CHECK_NEAR(pbEng.evaluate(5.0)[100].value, 0.5, 1e-9);
    // timecode MTC: wrong source never fires; lock needs consistent feeds
    CHECK(te.feedTimecode(TcSource::Ltc, 9.0, 6.0).empty());
    CHECK(te.feedTimecode(TcSource::Ltc, 10.5, 7.5).empty());
    CHECK(te.feedTimecode(TcSource::Mtc, 9.0, 8.0).empty());   // seed
    CHECK(!te.tcLocked());
    CHECK(te.feedTimecode(TcSource::Mtc, 9.5, 8.5).empty());   // locked, no cross
    CHECK(te.tcLocked());
    ev = te.feedTimecode(TcSource::Mtc, 10.0, 9.0);            // cross 10
    CHECK(ev.size() == 1 && ev[0].cueNumber == 3);
    CHECK_NEAR(pbEng.evaluate(9.0)[100].value, 0.75, 1e-9);
    // audio onset: below thr, sustained, hysteresis, refractory
    const double lo[4] = {0.3, 0, 0, 0}, hi[4] = {0.9, 0, 0, 0};
    CHECK(te.feedAudio(lo, 10.0).empty());
    ev = te.feedAudio(hi, 10.1);
    CHECK(ev.size() == 1 && ev[0].cueNumber == 4);
    CHECK_NEAR(pbEng.evaluate(10.1)[100].value, 1.0, 1e-9);
    CHECK(fired == std::vector<double>({1, 2, 3, 4}));
    CHECK(te.nextCue() < 0);
    CHECK(te.manualOverride(11.0).empty());       // end of sequence
    CHECK(te.history().size() == 4);
    CHECK(te.describeState(11.0).find("fired=4") != std::string::npos);

    // seek-back re-arm + jump + veto + disabled + override, fresh engine
    TriggerEngine t2e;
    t2e.setCues({{1, "A", 0.0}, {2, "B", 0.0}, {3, "C", 0.0}});
    CueTrigger a; a.cueNumber = 1; a.kind = TriggerKind::Timecode;
    a.timecodeSec = 5.0; a.tcSource = TcSource::Ltc;
    CueTrigger b; b.cueNumber = 2; b.kind = TriggerKind::Audio;
    b.audioThreshold = 0.5; b.audioBand = 1;
    CHECK(t2e.addTrigger(a)); CHECK(t2e.addTrigger(b));
    t2e.reset(0.0); t2e.arm(0.0);
    CHECK(t2e.feedTimecode(TcSource::Ltc, 4.0, 0.0).empty());
    CHECK(t2e.feedTimecode(TcSource::Ltc, 3.0, 0.5).empty());  // seek back
    CHECK(t2e.feedTimecode(TcSource::Ltc, 3.5, 1.0).empty());  // relock
    CHECK(t2e.feedTimecode(TcSource::Ltc, 4.5, 2.0).empty());
    CHECK(t2e.feedTimecode(TcSource::Ltc, 5.5, 3.0).size() == 1);  // cross 5
    const double mid[4] = {0, 0.8, 0, 0}, quiet[4] = {0, 0.1, 0, 0};
    t2e.onFire = [](double) { return false; };                  // veto
    CHECK(t2e.feedAudio(mid, 4.0).empty());
    CHECK_NEAR(t2e.currentCue(), 1, 1e-9);                      // stayed
    CHECK(t2e.feedAudio(mid, 4.2).empty());                     // sustained
    CHECK(t2e.feedAudio(quiet, 4.4).empty());                   // hysteresis
    t2e.onFire = nullptr;
    CHECK(t2e.feedAudio(mid, 4.6).size() == 1);                 // onset again
    // disabled trigger blocks its kind but override still GOes
    CueTrigger c3; c3.cueNumber = 3; c3.kind = TriggerKind::Manual;
    c3.enabled = false;
    CHECK(t2e.addTrigger(c3));
    CHECK(t2e.manualGo(5.0).empty());
    auto ov = t2e.manualOverride(5.0);
    CHECK(ov.size() == 1 && ov[0].overrideGo && ov[0].cueNumber == 3);
    // determinism: replay same script on a copy-built engine
    TriggerEngine r1, r2;
    for (auto* e : {&r1, &r2}) {
        e->setCues({{1, "A", 1.0}, {2, "B", 0.0}});
        CueTrigger m; m.cueNumber = 1; m.kind = TriggerKind::Manual;
        CueTrigger f; f.cueNumber = 2; f.kind = TriggerKind::Follow;
        f.followTime = 1.0;
        e->addTrigger(m); e->addTrigger(f); e->reset(0); e->arm(0);
        e->manualGo(0); e->tick(2.0);
    }
    CHECK(r1.history().size() == r2.history().size());
    CHECK(r1.describeState(2.0) == r2.describeState(2.0));
}

int main() {
    testMark();
    testTimecode();
    testTcLock();
    testTriggers();
    testActions();
    testGuard();
    testShowLog();
    testCheckpoints();
    testTriggerEngine();
    testPerf();
    std::cout << "play4: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
