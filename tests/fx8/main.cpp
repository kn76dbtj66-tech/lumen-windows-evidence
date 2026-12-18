// LUMEN fx8 tests: effect performance layer (lifecycle/stomp/flash/temp,
// arbitration HTP/LTP/priority, masters/blackout/inhibitive, strobe+slew
// safety, timeline/tempo/loop, snapshots, text/library/AI, allocation-free
// evaluate, perf budget).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx8/fx8.cpp tests/fx8/main.cpp -o /tmp/fx8_tests
//        && /tmp/fx8_tests
#include "lumen/fx8/fx8.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>

#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
static bool g_counting = false;
static long long g_allocs = 0;
void* operator new(std::size_t n) {
    if (g_counting) ++g_allocs;
    void* p = std::malloc(n ? n : 1);
    if (!p) throw std::bad_alloc();
    return p;
}
void* operator new[](std::size_t n) { return operator new(n); }
void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    try { return operator new(n); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept {
    return operator new(n, t);
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

using namespace lumen::fx8;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static const double kNaN = std::numeric_limits<double>::quiet_NaN();

static InstanceDef def(const char* name, int prio = 0, double fade = 0) {
    auto d = makeInstance(name, "test:src");
    d.priority = prio;
    d.fadeInSec = fade;
    d.fadeOutSec = fade;
    return d;
}
static CookContext8 ctx(int fixtures = 4) {
    CookContext8 c;
    c.fixtureCount = fixtures;
    c.attributes = {attr::Dimmer, attr::Pan, attr::Red};
    return c;
}
// Run n frames with constant contributions; returns last out frame.
static std::vector<double> run(CookedShow8& c, int frames,
                               const std::vector<double>& contrib,
                               double dt = 0.1, double beat = 0) {
    std::size_t cells = static_cast<std::size_t>(c.fixtureCount()) *
                        c.attributes().size();
    std::vector<double> base(cells, 0.0), out(cells, 0.0);
    EvalInput8 in;
    in.dtSec = dt;
    for (int i = 0; i < frames; ++i) {
        in.beatPosition = beat + i * dt * 2; // 120bpm
        c.evaluate(base, contrib, out, in);
    }
    return out;
}
static std::vector<double> contribFor(std::size_t inst, std::size_t cells,
                                      double v) {
    return std::vector<double>(inst * cells, v);
}

int main() {
    // ---- helpers
    CHECK_NEAR(fadeCurveValue(FadeCurve::Linear, 0.3), 0.3, 1e-9);
    CHECK_NEAR(fadeCurveValue(FadeCurve::Smooth, 0.5), 0.5, 1e-9);
    CHECK(fadeCurveValue(FadeCurve::Exponential, 0.5) < 0.5);
    CHECK(fadeCurveValue(FadeCurve::Log, 0.25) > 0.25);
    CHECK(fadeCurveValue(FadeCurve::Step, 0.99) == 0);
    CHECK(fadeCurveValue(FadeCurve::Step, 1) == 1);
    for (auto c : {FadeCurve::Linear, FadeCurve::Smooth, FadeCurve::Exponential,
                   FadeCurve::SCurve, FadeCurve::Step, FadeCurve::Log}) {
        CHECK_NEAR(fadeCurveValue(c, 0), 0, 1e-9);
        CHECK_NEAR(fadeCurveValue(c, 1), 1, 1e-9);
        FadeCurve back;
        CHECK(fadeCurveFromName(fadeCurveName(c), back) && back == c);
    }
    CHECK_NEAR(quantizeBeat(3.2, 4), 4, 1e-9);
    CHECK_NEAR(quantizeBeat(4.0, 4), 4, 1e-9);
    CHECK_NEAR(quantizeBeat(3.2, 0), 3.2, 1e-9);
    CHECK(isIntensityAttr(attr::Dimmer) && !isIntensityAttr(attr::Pan));

    // ---- lifecycle: fade in/out, delay, pause, stomp, hold, auto-release
    {
        Show8 s;
        auto d = def("A", 0, 1.0);
        d.fadeInCurve = FadeCurve::Linear;
        d.fadeOutCurve = FadeCurve::Linear;
        s.add(d);
        auto res = cook(s, ctx());
        CHECK(res.ok);
        auto& c = res.cooked;
        CHECK(c.state(0) == InstanceState::Idle);
        CHECK(c.go(0));
        CHECK(!c.go(0)); // already going
        auto contrib = contribFor(1, 12, 1.0);
        run(c, 5, contrib); // 0.5s
        CHECK(c.state(0) == InstanceState::FadingIn);
        CHECK_NEAR(c.level(0), 0.5, 0.02);
        run(c, 6, contrib);
        CHECK(c.state(0) == InstanceState::Running);
        CHECK_NEAR(c.level(0), 1.0, 1e-9);
        CHECK(c.pause(0));
        run(c, 5, contrib);
        CHECK(c.state(0) == InstanceState::Paused);
        CHECK(c.resume(0));
        CHECK(c.release(0));
        run(c, 5, contrib);
        CHECK(c.state(0) == InstanceState::FadingOut);
        CHECK_NEAR(c.level(0), 0.5, 0.02);
        CHECK(c.go(0)); // re-go mid fade-out
        run(c, 10, contrib);
        CHECK(c.state(0) == InstanceState::Running);
        CHECK(c.stomp(0)); // instant
        CHECK(c.state(0) == InstanceState::Idle && c.level(0) == 0);
        CHECK(!c.release(0));
        CHECK(c.toggle(0));
        run(c, 11, contrib);
        CHECK(c.toggle(0)); // release
        run(c, 11, contrib);
        CHECK(c.state(0) == InstanceState::Idle);
        CHECK(!c.go(99));
    }
    {
        Show8 s;
        auto d = def("Delayed", 0, 0);
        d.delayInSec = 0.3;
        d.autoReleaseSec = 0.5;
        s.add(d);
        auto hold = def("Hold", 0, 0);
        hold.releaseMode = ReleaseMode::Hold;
        s.add(hold);
        auto stompRel = def("StompRel", 0, 5.0);
        stompRel.releaseMode = ReleaseMode::Stomp;
        stompRel.fadeInSec = 0;
        s.add(stompRel);
        auto res = cook(s, ctx());
        auto& c = res.cooked;
        auto contrib = contribFor(3, 12, 0.8);
        CHECK(c.go(0));
        CHECK(c.state(0) == InstanceState::DelayIn);
        run(c, 2, contrib);
        CHECK(c.level(0) == 0);
        run(c, 2, contrib);
        CHECK(c.state(0) == InstanceState::Running);
        run(c, 6, contrib); // auto-release fires
        CHECK(c.state(0) == InstanceState::Idle);
        CHECK(c.go(1));
        run(c, 1, contrib);
        CHECK(!c.release(1)); // hold refuses
        CHECK(c.state(1) == InstanceState::Running);
        CHECK(c.stomp(1));    // stomp overrides hold
        CHECK(c.go(2));
        run(c, 1, contrib);
        CHECK(c.release(2));  // stomp-release: instant despite 5s fadeOut
        CHECK(c.state(2) == InstanceState::Idle && c.level(2) == 0);
    }
    // ---- flash + temp from idle
    {
        Show8 s;
        auto d = def("F");
        d.flashLevel = 0.7;
        s.add(d);
        auto res = cook(s, ctx());
        auto& c = res.cooked;
        auto contrib = contribFor(1, 12, 1.0);
        CHECK(c.flash(0, true));
        auto out = run(c, 1, contrib);
        CHECK_NEAR(c.level(0), 0.7, 1e-9);
        CHECK_NEAR(out[0], 0.7, 1e-9); // dimmer cell
        CHECK(c.flash(0, false));
        CHECK(c.setTemp(0, 0.4));
        out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.4, 1e-9);
        CHECK(c.setTemp(0, -1));
        out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.0, 1e-9);
    }
    // ---- kill others / protect / releaseAll / kill group
    {
        Show8 s;
        auto wash = def("Wash"); wash.protect = true; s.add(wash);
        auto a = def("A"); a.killGroup = 1; s.add(a);
        auto b = def("B"); b.killGroup = 1; b.killOthersOnGo = true; s.add(b);
        auto other = def("Other"); other.killGroup = 2; s.add(other);
        auto res = cook(s, ctx());
        auto& c = res.cooked;
        auto contrib = contribFor(4, 12, 1.0);
        c.go(0); c.go(1); c.go(3);
        run(c, 1, contrib);
        CHECK(c.go(2)); // kills A (same group), not Wash (protected) / Other
        run(c, 1, contrib);
        CHECK(c.state(1) == InstanceState::Idle);
        CHECK(c.state(0) == InstanceState::Running);
        CHECK(c.state(3) == InstanceState::Running);
        CHECK(c.releaseAll() == 2); // B + Other, Wash protected
        run(c, 1, contrib);
        CHECK(c.state(0) == InstanceState::Running);
        CHECK(c.releaseAll(true) == 1);
        c.go(0); c.go(1);
        run(c, 1, contrib);
        CHECK(c.stompAll() == 1);
        CHECK(c.state(0) == InstanceState::Running);
    }
    // ---- arbitration: priority, LTP, HTP, blend, NaN, masks, attr filter
    {
        Show8 s;
        s.add(def("Low", 0));
        s.add(def("High", 10));
        auto res = cook(s, ctx(2));
        auto& c = res.cooked;
        std::vector<double> contrib(2 * 6, 0.0);
        // instance0 dimmer=0.3, instance1 dimmer=0.9 (fixture0)
        contrib[0] = 0.3; contrib[6] = 0.9;
        c.go(0); c.go(1);
        auto out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.9, 1e-9); // priority wins
        CHECK(c.stats().activeInstances == 2);
        CHECK(c.stats().conflicts == 0);
    }
    {
        Show8 s;
        s.add(def("First", 5));
        s.add(def("Second", 5));
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        std::vector<double> contrib(2 * 3, 0.0);
        contrib[0] = 0.3; contrib[3] = 0.8;
        c.go(1); run(c, 1, contrib); // Second first...
        c.go(0);                      // ...then First: LTP tiebreak wins
        auto out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.3, 1e-9);
        CHECK(c.stats().conflicts > 0); // same priority flagged
    }
    {
        Show8 s;
        s.add(def("LowPrioBright", 0));
        s.add(def("HighPrioDim", 10));
        s.setAttrMode(attr::Dimmer, Arbitration::Htp);
        s.setAttrMode(attr::Red, Arbitration::Ltp);
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        std::vector<double> contrib(2 * 3, 0.0);
        contrib[0] = 0.95; contrib[3] = 0.2;   // dimmer: HTP picks 0.95
        contrib[2] = 0.1;  contrib[5] = 0.6;    // red: LTP...
        c.go(1); run(c, 1, contrib);
        c.go(0);                                 // low prio activated last
        auto out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.95, 1e-9);
        CHECK_NEAR(out[2], 0.1, 1e-9); // LTP ignores priority
    }
    {
        Show8 s;
        auto add = def("Add");
        add.blend = BlendMode::Add;
        add.mask = MaskMode8::Odd;
        add.attributes = {attr::Dimmer};
        s.add(add);
        auto res = cook(s, ctx(4));
        auto& c = res.cooked;
        std::vector<double> base(12, 0.2), out(12, 0);
        std::vector<double> contrib(12, 0.5);
        contrib[0] = kNaN; // fixture0 dimmer undriven
        c.go(0);
        EvalInput8 in; in.dtSec = 0.1;
        c.evaluate(base, contrib, out, in);
        CHECK_NEAR(out[0], 0.2, 1e-9);        // NaN passes base through
        CHECK_NEAR(out[3], 0.2, 1e-9);        // fixture1 masked out (odd)
        CHECK_NEAR(out[6], 0.7, 1e-9);        // fixture2: base+add
        CHECK_NEAR(out[7], 0.2, 1e-9);        // pan not in allow-list
        // alias-safe + NaN base sanitised
        std::vector<double> alias(12, kNaN);
        c.evaluate(alias, contrib, alias, in);
        CHECK_NEAR(alias[6], 0.5, 1e-9);
        CHECK(alias[1] == 0.0);
    }
    // ---- masters: grand, blackout fade, inhibitive (+exempt), group, rate
    {
        Show8 s;
        auto d = def("A"); d.masterGroup = 3; s.add(d);
        auto exempt = def("Exempt", 10);
        exempt.inhibitiveApplies = false;
        exempt.mask = MaskMode8::Range; exempt.maskBegin = 1; exempt.maskEnd = 1;
        s.add(exempt);
        s.masters.groupMasters = {{3, 0.5}};
        auto res = cook(s, ctx(2));
        auto& c = res.cooked;
        auto contrib = contribFor(2, 6, 1.0);
        c.go(0); c.go(1);
        auto out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.5, 1e-9);  // group master halves level
        CHECK_NEAR(out[3], 1.0, 1e-9);  // exempt instance full on fixture1
        c.setInhibitive(0.3);
        out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.3, 1e-9);  // capped
        CHECK_NEAR(out[3], 1.0, 1e-9);  // exempt cell uncapped
        c.setInhibitive(1.0);
        c.setGrandMaster(0.5);
        out = run(c, 1, contrib);
        CHECK_NEAR(out[0], 0.25, 1e-9); // grand scales intensity
        CHECK_NEAR(out[1], 0.5, 1e-9);  // pan: level only, no grand
        c.setGrandMaster(1.0);
        c.setBlackout(true);             // 0.5s fade
        out = run(c, 2, contrib, 0.1);   // 0.2s in
        CHECK(out[0] > 0 && out[0] < 0.5);
        out = run(c, 5, contrib, 0.1);
        CHECK_NEAR(out[0], 0.0, 1e-9);
        CHECK_NEAR(c.blackoutFactor(), 0.0, 1e-9);
        c.setBlackout(false);
        run(c, 6, contrib, 0.1);
        CHECK_NEAR(c.blackoutFactor(), 1.0, 1e-9);
        c.setRateMaster(2.0);
        CHECK_NEAR(c.effectiveRate(0), 2.0, 1e-9);
        c.setGroupMaster(3, 1.0);
        CHECK_NEAR(c.level(0), 1.0, 1e-9);
    }
    // ---- safety: slew + strobe limiter
    {
        Show8 s;
        s.add(def("A"));
        s.safety.slewPerSec = 1.0; // pan/tilt max 1/s
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        std::vector<double> contrib(3, 0.0);
        c.go(0);
        auto out = run(c, 1, contrib, 0.1);
        CHECK_NEAR(out[1], 0.0, 1e-9);
        contrib[1] = 1.0; // pan jumps
        out = run(c, 1, contrib, 0.1);
        CHECK_NEAR(out[1], 0.1, 1e-9); // slewed
        CHECK(c.stats().limiterHits >= 1);
        out = run(c, 9, contrib, 0.1);
        CHECK_NEAR(out[1], 1.0, 1e-9);
    }
    {
        Show8 s;
        s.add(def("Strober"));
        s.safety.maxFlashesPerSec = 3;
        s.safety.safeLevel = 0.2;
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        c.go(0);
        std::vector<double> base(3, 0), out(3, 0), contrib(3, 0);
        EvalInput8 in; in.dtSec = 0.05; // 20 fps, toggle every frame = 10Hz
        int clamped = 0, full = 0;
        for (int i = 0; i < 40; ++i) {   // 2 seconds
            contrib[0] = (i % 2 == 0) ? 1.0 : 0.0;
            c.evaluate(base, contrib, out, in);
            if (contrib[0] == 1.0 && out[0] <= 0.21) ++clamped;
            if (contrib[0] == 1.0 && out[0] > 0.9) ++full;
        }
        CHECK(full >= 3);      // first flashes pass
        CHECK(clamped > 0);    // excess clamped to safe level
        CHECK(c.totalLimiterHits() > 0);
        // Limiter off: everything passes.
        Show8 s2;
        s2.add(def("Strober"));
        s2.safety.strobeLimit = false;
        auto res2 = cook(s2, ctx(1));
        res2.cooked.go(0);
        contrib[0] = 1.0;
        res2.cooked.evaluate(base, contrib, out, in);
        CHECK_NEAR(out[0], 1.0, 1e-9);
        CHECK(res2.cooked.stats().limiterHits == 0);
    }
    // ---- scheduled commands, quantised
    {
        Show8 s;
        s.add(def("A"));
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        auto contrib = contribFor(1, 3, 1.0);
        c.scheduleQuantized(3.2, 4, CommandKind::Go, 0); // fires at beat 4
        c.schedule(8, CommandKind::Stomp, 0);
        run(c, 1, contrib, 0.1, 3.9);
        CHECK(c.state(0) == InstanceState::Idle);
        run(c, 1, contrib, 0.1, 4.0);
        CHECK(c.state(0) == InstanceState::Running);
        run(c, 1, contrib, 0.1, 8.5);
        CHECK(c.state(0) == InstanceState::Idle);
        CHECK(c.scheduled().size() == 2 && c.scheduled()[0].fired);
    }
    // ---- timeline model: tempo, events, edit ops
    {
        Timeline8 t;
        t.setTempo({{0, 120}, {16, 60}});
        CHECK_NEAR(t.bpmAt(0), 120, 1e-9);
        CHECK_NEAR(t.bpmAt(20), 60, 1e-9);
        CHECK_NEAR(t.beatToSec(16), 8.0, 1e-9);
        CHECK_NEAR(t.beatToSec(32), 24.0, 1e-9);
        CHECK_NEAR(t.secToBeat(24.0), 32.0, 1e-6);
        CHECK_NEAR(t.secToBeat(t.beatToSec(7.5)), 7.5, 1e-6);
        Clip8 clip; clip.name = "C"; clip.instance = 0;
        clip.startBeat = 4; clip.lengthBeats = 8;
        clip.fadeInBeats = 2; clip.fadeOutBeats = 2;
        int ci = t.addClip(clip);
        CHECK(ci == 0);
        CHECK_NEAR(t.clipLevelAt(t.clips[0], 4), 0, 1e-9);
        CHECK_NEAR(t.clipLevelAt(t.clips[0], 5), 0.5, 1e-9);
        CHECK_NEAR(t.clipLevelAt(t.clips[0], 8), 1, 1e-9);
        CHECK_NEAR(t.clipLevelAt(t.clips[0], 11), 0.5, 1e-9);
        CHECK(t.clipLevelAt(t.clips[0], 12) == 0);
        CHECK(t.activeAt(6).size() == 1 && t.activeAt(20).empty());
        t.addMarker({"Drop", "drop", 8});
        auto ev = t.eventsBetween(0, 16);
        CHECK(ev.size() == 3);
        CHECK(ev[0].kind == TimelineEventKind::ClipEnter);
        CHECK(ev[1].kind == TimelineEventKind::Marker);
        CHECK(ev[2].kind == TimelineEventKind::ClipExit);
        CHECK(t.markerAtOrBefore(9) && t.markerAtOrBefore(9)->name == "Drop");
        int tail = t.splitClip(0, 8);
        CHECK(tail == 1);
        CHECK_NEAR(t.clips[0].lengthBeats, 4, 1e-9);
        CHECK_NEAR(t.clips[1].startBeat, 8, 1e-9);
        CHECK(t.splitClip(0, 100) == -1);
        CHECK(t.moveClip(1, 20, 2) && t.clips[1].track == 2);
        CHECK(t.trimClip(1, 20, 2));
        CHECK(t.duplicateClip(0, 16) == 2);
        t.clips[0].locked = true;
        CHECK(!t.removeClip(0));
        CHECK(t.removeClip(2));
        CHECK_NEAR(t.durationBeats(), 22, 1e-9);
    }
    // ---- timeline playback drives instances, loop wraps
    {
        Show8 s;
        s.add(def("A"));
        s.add(def("B"));
        s.timeline.setTempo({{0, 120}}); // 2 beats/sec
        s.timeline.addClip({"A", 0, 0, 0, 4, 0, 0, 1, true, false});
        s.timeline.addClip({"B", 1, 1, 4, 4, 2, 0, 0.6, true, false});
        s.timeline.addMarker({"Start", "intro", 0});
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        auto contrib = contribFor(2, 3, 1.0);
        c.setTimelineEnabled(true);
        run(c, 1, contrib, 0.1); // playhead 0.2: A in
        CHECK(c.state(0) == InstanceState::Running);
        CHECK(c.state(1) == InstanceState::Idle);
        run(c, 20, contrib, 0.1); // +2s -> beat 4.2: B in (fading cap), A out
        CHECK(c.state(0) == InstanceState::Idle);
        CHECK(c.state(1) == InstanceState::Running);
        CHECK(c.level(1) < 0.6); // clip fade-in cap
        run(c, 10, contrib, 0.1); // beat 6.2: cap at peak 0.6
        CHECK_NEAR(c.level(1), 0.6, 0.02);
        CHECK(c.currentMarker() && c.currentMarker()->name == "Start");
        c.seekTimeline(1.0);
        CHECK(c.state(0) == InstanceState::Running);
        CHECK(c.state(1) == InstanceState::Idle);
        // Loop
        Show8 s2;
        s2.add(def("A"));
        s2.timeline.setTempo({{0, 120}});
        s2.timeline.loopEnabled = true;
        s2.timeline.loopStartBeat = 0;
        s2.timeline.loopEndBeat = 4;
        s2.timeline.addClip({"A", 0, 0, 0, 2, 0, 0, 1, true, false});
        auto res2 = cook(s2, ctx(1));
        auto& c2 = res2.cooked;
        auto contrib1 = contribFor(1, 3, 1.0);
        c2.setTimelineEnabled(true);
        run(c2, 15, contrib1, 0.1); // beat 3: clip out
        CHECK(c2.state(0) == InstanceState::Idle);
        run(c2, 10, contrib1, 0.1); // wraps past 4 -> beat ~1: back in
        CHECK(c2.playheadBeat() < 4);
        CHECK(c2.state(0) == InstanceState::Running);
    }
    // ---- snapshot morph
    {
        Show8 s;
        s.add(def("A"));
        s.add(def("B"));
        auto res = cook(s, ctx(1));
        auto& c = res.cooked;
        auto contrib = contribFor(2, 3, 1.0);
        c.go(0);
        run(c, 1, contrib);
        auto snap = c.snapshot();
        CHECK_NEAR(snap.levels[0], 1.0, 1e-9);
        c.stomp(0); c.go(1);
        run(c, 1, contrib);
        c.applySnapshot(snap, 1.0); // morph back over 1s
        run(c, 5, contrib, 0.1);
        CHECK(c.level(0) > 0.2 && c.level(0) < 0.8);
        run(c, 6, contrib, 0.1);
        CHECK_NEAR(c.level(0), 1.0, 1e-9);
        CHECK_NEAR(c.level(1), 0.0, 1e-9);
        CHECK(c.state(1) == InstanceState::Idle);
    }
    // ---- show edit ops keep clip refs, history, validation, cook modes
    {
        Show8 s;
        s.add(def("A")); s.add(def("B")); s.add(def("C"));
        s.timeline.addClip({"Bclip", 1, 0, 0, 4, 0, 0, 1, true, false});
        CHECK(s.move(1, 2));
        CHECK(s.timeline.clips[0].instance == 2);
        CHECK(s.remove(0));
        CHECK(s.timeline.clips[0].instance == 1);
        CHECK(s.duplicate(0) == 2);
        CHECK(s.search("copy").size() == 1);
        CHECK(s.setEnabledForPriority(0, false) == 3);
        ShowHistory8 hist;
        hist.push(s);
        s.name = "Changed";
        CHECK(hist.undo(s) && s.name == "Show");
        CHECK(hist.redo(s) && s.name == "Changed");
        // Invalid instance: strict fails, partial drops.
        Show8 bad;
        auto broken = def("Broken");
        broken.rateScale = -1;
        bad.add(broken);
        bad.add(def("Good"));
        bad.timeline.addClip({"bad", 0, 0, 0, 4, 0, 0, 1, true, false});
        bad.timeline.addClip({"good", 1, 0, 0, 4, 0, 0, 1, true, false});
        CookContext8 strictCtx = ctx(1);
        strictCtx.strict = true;
        CHECK(!cook(bad, strictCtx).ok);
        auto partial = cook(bad, ctx(1));
        CHECK(partial.ok && partial.cooked.instanceCount() == 1);
        CookContext8 empty;
        CHECK(!cook(bad, empty).ok);
    }
    // ---- text round-trip + atomic failure
    {
        auto lib = ShowLibrary8::factory();
        CHECK(lib.size() == 3);
        for (const auto& e : lib.all()) {
            std::string text = showToText(e.show);
            Show8 back;
            std::string err;
            CHECK(showFromText(text, back, &err));
            if (!(back == e.show)) std::cerr << "roundtrip diff: " << e.show.name << "\n";
            CHECK(back == e.show);
        }
        Show8 keep;
        keep.name = "Keep Me";
        std::string err;
        CHECK(!showFromText("garbage", keep, &err));
        CHECK(keep.name == "Keep Me" && !err.empty());
        CHECK(!showFromText("lumen-fx8-show 1\nbogus x=1\nend\n", keep, &err));
        CHECK(keep.name == "Keep Me");
        // Quoted names with spaces/quotes survive.
        Show8 s;
        s.name = "My \"Show\"";
        s.add(def("A B"));
        Show8 back;
        CHECK(showFromText(showToText(s), back));
        CHECK(back.name == s.name && back.instances[0].name == "A B");
    }
    // ---- library ops + text
    {
        auto lib = ShowLibrary8::factory();
        const auto* club = lib.recallByName("Club Night");
        CHECK(club != nullptr);
        CHECK(lib.search("techno").size() == 1);
        CHECK(lib.filter("theatre").size() == 1);
        CHECK(lib.filter("", true).size() == 1);
        int id = club->id;
        lib.noteUse(id);
        CHECK(lib.sorted(ShowSort8::MostUsed)[0]->id == id);
        CHECK(lib.setRating(id, 9) && lib.recall(id)->rating == 5);
        int dup = lib.duplicate(id);
        CHECK(dup > 0 && lib.size() == 4);
        CHECK(lib.rename(dup, "Club Night 2"));
        CHECK(lib.remove(dup));
        std::string text = lib.exportText();
        ShowLibrary8 lib2;
        std::string err;
        CHECK(lib2.importText(text, &err) == 3);
        CHECK(lib2.recallByName("Theatre Act") != nullptr);
        CHECK(lib2.importText("nope", &err) == -1);
        CHECK(lib2.size() == 3); // atomic
        ShowLibrary8 lib3;
        CHECK(lib3.merge(lib) == 3);
        CHECK(lib3.merge(lib) == 0); // no overwrite
        CHECK(lumen::fx2::hasErrors(lib.validateAll()) == false);
    }
    // ---- analyze + AI
    {
        auto lib = ShowLibrary8::factory();
        const Show8& club = lib.recallByName("Club Night")->show;
        auto a = analyze(club);
        CHECK(a.instances == 4 && a.protectedCount == 1);
        CHECK(a.maxPriority == 20);
        CHECK(a.timelineBeats == 96);
        CHECK(a.strobeRisk >= 1);
        CHECK(!explain(club).empty());
        CHECK(explainInstance(club.instances[0]).find("Base Wash") !=
              std::string::npos);
        AiContext8 ai;
        ai.intent = "techno drop with strobe, keep it safe for epilepsy";
        ai.bpm = 140; ai.energy = 0.9;
        auto sug = suggestShow(ai);
        CHECK(sug.confidence > 0.5 && sug.confidence <= 1);
        CHECK(sug.show.safety.strobeLimit);
        CHECK(sug.show.safety.maxFlashesPerSec == 2.0); // safe -> tightened
        CHECK(sug.show.instances.size() == 4);
        CHECK(!lumen::fx2::hasErrors(sug.show.validate()));
        CHECK(sug.rationale.find("strobe") != std::string::npos);
        ai.intent = "ambient chill drift";
        auto amb = suggestShow(ai);
        CHECK(amb.show.instances[1].fadeInSec >= 10);
        lumen::fx2::TeachLog teach;
        teach.record(true); teach.record(true);
        CHECK(suggestShow(ai, &teach).confidence >= amb.confidence);
    }
    // ---- allocation-free evaluate + perf budget
    {
        Show8 s;
        for (int i = 0; i < 8; ++i) {
            auto d = def(("I" + std::to_string(i)).c_str(), i);
            if (i % 2) d.mask = MaskMode8::Odd;
            s.add(d);
        }
        s.setAttrMode(attr::Dimmer, Arbitration::Htp);
        s.setAttrMode(attr::Red, Arbitration::Ltp);
        CookContext8 big;
        big.fixtureCount = 1000;
        big.attributes = {attr::Dimmer, attr::Pan, attr::Tilt, attr::Red,
                          attr::Green, attr::Blue, attr::White, attr::Zoom};
        auto res = cook(s, big);
        CHECK(res.ok);
        auto& c = res.cooked;
        for (std::size_t i = 0; i < 8; ++i) c.go(i);
        std::vector<double> base(8000, 0.1), out(8000, 0),
            contrib(8 * 8000, 0.6);
        EvalInput8 in; in.dtSec = 1.0 / 60;
        c.evaluate(base, contrib, out, in); // warm
        g_allocs = 0; g_counting = true;
        for (int i = 0; i < 10; ++i) c.evaluate(base, contrib, out, in);
        g_counting = false;
        CHECK(g_allocs == 0);
        double bestMs = 1e9;
        for (int batch = 0; batch < 15; ++batch) {
            auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 20; ++i) c.evaluate(base, contrib, out, in);
            auto t1 = std::chrono::steady_clock::now();
            double ms = std::chrono::duration<double, std::milli>(t1 - t0).count() / 20;
            bestMs = std::min(bestMs, ms);
        }
        std::cout << "fx8 perf: " << bestMs << " ms/frame (budget "
                  << kPerfBudgetMs1000 << ")\n";
        CHECK(bestMs < kPerfBudgetMs1000);
        CHECK(out[0] > 0 && out[0] <= 1);
    }

    std::cout << "fx8: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
