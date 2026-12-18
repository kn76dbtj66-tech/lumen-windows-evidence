// LUMEN diag2 tests: tiny self-contained harness (style of tests/rigcheck).
// Build: g++ -std=c++20 -Iinclude src/core/dmx_engine.cpp src/diag2/*.cpp
//        tests/diag2/main.cpp
//        -o /tmp/diag2_tests && /tmp/diag2_tests
#include "lumen/core/dmx_engine.hpp"
#include "lumen/diag2/diag2.hpp"

#include <cmath>
#include <iostream>

using namespace lumen::diag2;
using lumen::core::FrameSnapshot;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << "  " #cond  \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::abs(a - b) <= eps; }
static bool contains(const std::string& h, const std::string& n) {
    return h.find(n) != std::string::npos;
}
static bool hasCode(const std::vector<Issue>& v, const std::string& code) {
    for (const auto& i : v)
        if (i.code == code) return true;
    return false;
}

// Snapshot with given universes; requested defaults to effective.
static FrameSnapshot snap(double t, std::uint64_t frame = 0) {
    FrameSnapshot s;
    s.timeSeconds = t;
    s.frame = frame;
    return s;
}
static void set(FrameSnapshot& s, int universe, int channel, int value,
                bool alsoRequested = true) {
    s.universes[universe][std::size_t(channel - 1)] = std::uint8_t(value);
    if (alsoRequested)
        s.requested[universe][std::size_t(channel - 1)] = std::uint8_t(value);
}

// ------------------------------------------------------------- frame stats
static void testAnalyzeUniverse() {
    std::array<std::uint8_t, 512> eff{};
    eff.fill(0);
    eff[0] = 255; eff[1] = 128; eff[2] = 128;   // run 1..3
    eff[9] = 10;                                 // run 10..10
    eff[511] = 255;                              // run 512..512 (edge)
    auto st = analyzeUniverse(1, eff);
    CHECK(st.active == 5 && st.zero == 507 && st.full == 2);
    CHECK(st.peak == 255 && st.peakChannel == 1);
    CHECK(near(st.mean, (255 + 128 + 128 + 10 + 255) / 512.0));
    CHECK(near(st.meanActive, (255 + 128 + 128 + 10 + 255) / 5.0));
    CHECK(st.histogram[0] == 508);   // zeros + value 10
    CHECK(st.histogram[8] == 2);     // 128s
    CHECK(st.histogram[15] == 2);    // 255s
    CHECK(st.runs.size() == 3);
    CHECK(st.runs[0].startChannel == 1 && st.runs[0].endChannel == 3 &&
          st.runs[0].peak == 255 && st.runs[0].length() == 3);
    CHECK(st.runs[2].startChannel == 512 && st.runs[2].endChannel == 512);
    CHECK(!st.hasRequested && near(st.masterTransmission, 1.0));
    CHECK(st.entropyBits > 0.0 && st.entropyBits < 1.0);  // mostly zeros

    std::array<std::uint8_t, 512> zero{};
    zero.fill(0);
    auto z = analyzeUniverse(2, zero);
    CHECK(z.active == 0 && z.peakChannel == 0 && near(z.entropyBits, 0.0));
    CHECK(z.runs.empty() && near(z.meanActive, 0.0));

    // Uniform distribution -> entropy near 8 bits.
    std::array<std::uint8_t, 512> uni{};
    for (int i = 0; i < 512; ++i) uni[std::size_t(i)] = std::uint8_t(i % 256);
    CHECK(near(analyzeUniverse(1, uni).entropyBits, 8.0, 1e-9));

    // Requested vs effective: suppression + attenuation + transmission.
    std::array<std::uint8_t, 512> req{};
    req.fill(0);
    req[0] = 200; req[1] = 100; req[2] = 50;
    std::array<std::uint8_t, 512> half{};
    half.fill(0);
    half[0] = 100; half[1] = 50;  // ch3 suppressed entirely
    auto m = analyzeUniverse(1, half, &req);
    CHECK(m.hasRequested && m.requestedActive == 3);
    CHECK(m.suppressed == 1 && m.attenuated == 2);
    CHECK(near(m.masterTransmission, 150.0 / 350.0));
    CHECK(near(m.meanRequested, 350.0 / 512.0));
}

static void testAnalyzeFrame() {
    auto s = snap(1.0, 7);
    set(s, 1, 1, 255);
    set(s, 2, 512, 10);
    auto fa = analyzeFrame(s);
    CHECK(fa.frame == 7 && fa.universes.size() == 2);
    CHECK(fa.totalChannels == 1024 && fa.totalActive == 2 && fa.totalFull == 1);
    CHECK(fa.peak == 255 && !fa.allZero && fa.requestedAny);
    CHECK(!fa.darkWhileRequested);
    CHECK(fa.universe(2) != nullptr && fa.universe(2)->active == 1);
    CHECK(fa.universe(9) == nullptr);
    CHECK(near(fa.activeFraction(), 2.0 / 1024.0));

    // Blackout: requested look, effective dark.
    FrameSnapshot dark = snap(2.0);
    dark.blackout = true;
    dark.universes[1].fill(0);
    dark.requested[1].fill(0);
    dark.requested[1][0] = 200;
    auto d = analyzeFrame(dark);
    CHECK(d.allZero && d.requestedAny && d.darkWhileRequested);
    CHECK(d.totalSuppressed == 1);

    // Empty snapshot: no universes, no crash, allZero vacuously true.
    auto e = analyzeFrame(snap(0.0));
    CHECK(e.totalChannels == 0 && e.allZero && !e.darkWhileRequested);
    CHECK(near(e.activeFraction(), 0.0));
}

// -------------------------------------------------------------------- diff
static void testDiff() {
    auto a = snap(0.0);
    set(a, 1, 1, 100); set(a, 1, 2, 50); set(a, 1, 3, 0);
    auto b = snap(0.025);
    set(b, 1, 1, 150);  // +50
    set(b, 1, 2, 0);    // off
    set(b, 1, 3, 10);   // on
    set(b, 2, 1, 255);  // universe only in b
    auto d = diffFrames(a, b);
    CHECK(d.comparedChannels == 1024);
    CHECK(d.changed == 4 && d.increased == 3 && d.decreased == 1);
    CHECK(d.turnedOn == 2 && d.turnedOff == 1);
    CHECK(d.maxAbsDelta == 255 && d.maxDeltaAt.universe == 2 &&
          d.maxDeltaAt.channel == 1 && d.maxDeltaAt.value == 255);
    CHECK(near(d.meanAbsDeltaChanged, (50 + 50 + 10 + 255) / 4.0));
    CHECK(d.changes.size() == 4 && !d.truncated);
    CHECK(d.changes[0].delta() == 255);  // largest first
    CHECK(near(d.changedFraction(), 4.0 / 1024.0));

    auto capped = diffFrames(a, b, 2);
    CHECK(capped.changes.size() == 2 && capped.truncated && capped.changed == 4);
    auto same = diffFrames(a, a);
    CHECK(same.changed == 0 && near(same.meanAbsDelta, 0.0));
    auto none = diffFrames(snap(0), snap(1));
    CHECK(none.comparedChannels == 0 && near(none.changedFraction(), 0.0));
}

// ----------------------------------------------------------------- monitor
static void testMonitorActivity() {
    DmxMonitor mon;
    for (int i = 0; i <= 10; ++i) {  // ch1 fades 0..100 step 10
        auto s = snap(i * 0.025, std::uint64_t(i));
        set(s, 1, 1, i * 10);
        set(s, 1, 2, 200);  // parked
        mon.observe(s);
    }
    CHECK(mon.framesObserved() == 11);
    auto ch1 = mon.channelStats(1, 1);
    CHECK(ch1 && ch1->current == 100 && ch1->minValue == 0 && ch1->maxValue == 100);
    CHECK(ch1->changes == 10 && ch1->directionReversals == 0);
    CHECK(near(ch1->mean, 50.0));
    CHECK(ch1->variance > 0.0 && near(ch1->stddev(), std::sqrt(ch1->variance)));
    CHECK(near(ch1->reversalRate(), 0.0));
    CHECK(near(ch1->meanAbsDeltaPerChange(), 10.0));
    auto ch2 = mon.channelStats(1, 2);
    CHECK(ch2 && ch2->changes == 0 && near(ch2->variance, 0.0));
    CHECK(!mon.channelStats(1, 0));
    CHECK(!mon.channelStats(1, 513));
    CHECK(!mon.channelStats(99, 1));
    auto movers = mon.topMovers(5);
    CHECK(movers.size() == 1 && movers[0].channel == 1);  // parked excluded
    CHECK(mon.lastDiff() && mon.lastDiff()->changed == 1);
    CHECK(mon.latest() && mon.latest()->totalActive == 2);

    // Stuck: parked ch2 (200 since t=0) is stuck at t=31 with default 30 s;
    // ch1 last changed at t=0.25 and is non-zero, also stuck by then.
    CHECK(mon.stuckChannels(10.0).empty());
    auto stuck = mon.stuckChannels(31.0);
    CHECK(stuck.size() == 2 && stuck[0].channel == 2);  // oldest first
    bool sawStuck = hasCode(mon.issues(31.0), "dmx.stuck_channel");
    CHECK(sawStuck);

    mon.reset();
    CHECK(mon.framesObserved() == 0 && !mon.latest() && !mon.lastDiff());
    CHECK(!mon.channelStats(1, 1));
}

static void testMonitorFlickerAndIssues() {
    MonitorOptions opts;
    opts.flickerMinReversals = 4;
    DmxMonitor mon(opts);
    for (int i = 0; i < 12; ++i) {  // ch5 strobes 0/255
        auto s = snap(i * 0.025, std::uint64_t(i));
        set(s, 1, 5, (i % 2) ? 255 : 0);
        set(s, 1, 6, i * 10);  // monotonic fade, must not flicker-flag
        mon.observe(s);
    }
    auto flick = mon.flickeringChannels();
    CHECK(flick.size() == 1 && flick[0].channel == 5);
    CHECK(flick[0].reversalRate() > 0.9);
    CHECK(hasCode(mon.issues(1.0), "dmx.flicker"));

    // Saturation: >25% of a universe at 255.
    DmxMonitor sat;
    auto s = snap(0.0);
    for (int c = 1; c <= 200; ++c) set(s, 1, c, 255);
    sat.observe(s);
    CHECK(hasCode(sat.issues(0.0), "dmx.saturation"));

    // Dark while requested = blocker, sorted first.
    DmxMonitor dark;
    FrameSnapshot ds = snap(0.0);
    ds.blackout = true;
    ds.universes[1].fill(0);
    ds.requested[1].fill(0);
    ds.requested[1][0] = 255;
    dark.observe(ds);
    auto issues = dark.issues(0.0);
    CHECK(!issues.empty() && issues[0].code == "dmx.dark_while_requested");
    CHECK(issues[0].severity == Severity::Blocker);
    CHECK(contains(issues[0].message, "blacked out"));

    // Grand master at zero, no blackout flag: message points at the master.
    DmxMonitor gm;
    FrameSnapshot gs = snap(0.0);
    gs.grandMaster = 0.0;
    gs.universes[1].fill(0);
    gs.requested[1].fill(0);
    gs.requested[1][0] = 255;
    gm.observe(gs);
    auto gi = gm.issues(0.0);
    CHECK(hasCode(gi, "dmx.dark_while_requested"));
    CHECK(contains(gi[0].message, "grand master"));

    // Idle all-zero is info only.
    DmxMonitor idle;
    auto is = snap(0.0);
    is.universes[1].fill(0);
    is.requested[1].fill(0);
    idle.observe(is);
    auto ii = idle.issues(0.0);
    CHECK(ii.size() == 1 && ii[0].code == "dmx.all_zero" &&
          ii[0].severity == Severity::Info);

    // Partial suppression (master at 50%): info, not blocker.
    DmxMonitor half;
    FrameSnapshot hs = snap(0.0);
    hs.grandMaster = 0.5;
    hs.universes[1].fill(0);
    hs.requested[1].fill(0);
    hs.universes[1][0] = 100;
    hs.requested[1][0] = 200;
    hs.requested[1][1] = 10;  // rounds/suppressed to 0
    half.observe(hs);
    CHECK(hasCode(half.issues(0.0), "dmx.suppressed_by_master"));

    // Rapid change: whole universe flips between frames.
    DmxMonitor rapid;
    auto r1 = snap(0.0); r1.universes[1].fill(0); r1.requested[1].fill(0);
    auto r2 = snap(0.025); r2.universes[1].fill(255); r2.requested[1].fill(255);
    rapid.observe(r1);
    rapid.observe(r2);
    CHECK(hasCode(rapid.issues(0.025), "dmx.rapid_change"));

    // Out-of-order snapshot does not move lastChange backwards.
    DmxMonitor ooo;
    auto o1 = snap(10.0); set(o1, 1, 1, 100);
    auto o2 = snap(5.0); set(o2, 1, 1, 50);   // time goes backwards
    ooo.observe(o1);
    ooo.observe(o2);
    auto oc = ooo.channelStats(1, 1);
    CHECK(oc && near(oc->lastChangeSeconds, 10.0));
}

// ------------------------------------------------------------------ timing
static void testPercentile() {
    CHECK(near(percentile({}, 50), 0.0));
    CHECK(near(percentile({5.0}, 95), 5.0));
    CHECK(near(percentile({1, 2, 3, 4}, 50), 2.5));
    CHECK(near(percentile({4, 1, 3, 2}, 0), 1.0));    // unsorted input ok
    CHECK(near(percentile({1, 2, 3, 4}, 100), 4.0));
    CHECK(near(percentile({1, 2, 3, 4}, 250), 4.0));  // clamped
    CHECK(near(percentile({0, 10}, 90), 9.0));
}

static void testTimingClean() {
    FrameTiming ft;  // 40 Hz target
    for (int i = 0; i <= 100; ++i) CHECK(ft.observe(i * 0.025));
    auto st = ft.stats();
    CHECK(st.frames == 101 && st.intervals == 100);
    CHECK(near(st.mean, 0.025, 1e-9) && near(st.median, 0.025, 1e-9));
    CHECK(near(st.p95, 0.025, 1e-9) && near(st.stddev, 0.0, 1e-9));
    CHECK(near(st.jitter, 0.0, 1e-9) && near(st.fpsMedian, 40.0, 1e-6));
    CHECK(st.lateCount == 0 && st.stallCount == 0 && st.droppedEstimate == 0);
    CHECK(st.histogram.size() == 7 && st.histogram[2] == 100);  // on-target bin
    CHECK(st.healthScore == 100 && std::string(st.grade()) == "A");
    CHECK(near(st.durationSeconds, 2.5, 1e-9));
    CHECK(ft.recentIntervals(3).size() == 3);
    CHECK(ft.recentIntervals(1000).size() == 100);
}

static void testTimingPathologies() {
    FrameTiming ft;
    double t = 0.0;
    ft.observe(t);
    for (int i = 0; i < 40; ++i) { t += 0.025; ft.observe(t); }
    t += 0.100; ft.observe(t);   // 100 ms gap: stall, ~3 dropped
    t += 0.001; ft.observe(t);   // burst catch-up: early
    t += 0.050; ft.observe(t);   // 50 ms: late, 1 dropped
    auto st = ft.stats();
    CHECK(st.stallCount == 1 && near(st.longestStallSeconds, 0.100, 1e-9));
    CHECK(st.earlyCount == 1);
    CHECK(st.lateCount == 2);              // 100 ms and 50 ms > 37.5 ms budget
    CHECK(st.droppedEstimate == 4);        // 3 + 1
    CHECK(st.max > 0.099 && st.min < 0.002);
    CHECK(st.jitter > 0.0 && st.coefficientOfVariation > 0.0);
    CHECK(st.healthScore < 100);
    CHECK(st.histogram[0] == 1 && st.histogram[6] == 1);

    // Backwards / non-finite timestamps rejected, state unharmed.
    CHECK(!ft.observe(t - 1.0));
    CHECK(!ft.observe(std::nan("")));
    CHECK(ft.rejected() == 2);
    CHECK(ft.observe(t));  // equal timestamp accepted (zero interval)
    CHECK(ft.stats().min == 0.0);

    // observeInterval path + rejection.
    FrameTiming iv;
    CHECK(iv.observeInterval(0.025));
    CHECK(iv.observeInterval(0.025));
    CHECK(!iv.observeInterval(-0.01));
    CHECK(iv.stats().intervals == 2 && near(iv.stats().mean, 0.025, 1e-12));

    // Empty tracker: no evidence, health 100, grade A.
    FrameTiming empty;
    auto es = empty.stats();
    CHECK(es.frames == 0 && es.intervals == 0 && es.healthScore == 100);
    CHECK(empty.observe(3.0));
    CHECK(empty.stats().frames == 1 && empty.stats().intervals == 0);

    // Wrong rate: steady 20 Hz against a 40 Hz target scores down.
    FrameTiming slow;
    for (int i = 0; i <= 50; ++i) slow.observe(i * 0.050);
    auto ss = slow.stats();
    CHECK(near(ss.fpsMedian, 20.0, 1e-6));
    CHECK(ss.healthScore <= 60);
    CHECK(ss.lateCount == 50);

    // Capacity ring evicts oldest intervals.
    TimingOptions cap;
    cap.capacity = 10;
    FrameTiming ring(cap);
    for (int i = 0; i <= 50; ++i) ring.observe(i * 0.025);
    CHECK(ring.retainedIntervals() == 10);
    CHECK(ring.stats().intervals == 10 && ring.stats().frames == 11);
    CHECK(near(ring.stats().durationSeconds, 0.25, 1e-9));

    // Windowed stats only see recent intervals.
    FrameTiming win;
    double wt = 0.0;
    win.observe(wt);
    for (int i = 0; i < 40; ++i) { wt += 0.100; win.observe(wt); }  // slow era
    for (int i = 0; i < 40; ++i) { wt += 0.025; win.observe(wt); }  // clean era
    auto recent = win.statsForWindow(0.5);
    CHECK(recent.intervals == 20 && near(recent.median, 0.025, 1e-9));
    CHECK(recent.stallCount == 0);
    CHECK(win.stats().stallCount == 40);
    CHECK(win.statsForWindow(0.0).intervals == 80);  // 0 = all

    // Invalid options are sanitized, not fatal.
    TimingOptions bad;
    bad.targetPeriodSeconds = -1.0;
    bad.capacity = 0;
    FrameTiming sanitized(bad);
    CHECK(near(sanitized.options().targetPeriodSeconds, 0.025));
    CHECK(near(sanitized.budgetSeconds(), 0.0375, 1e-12));
}

// ------------------------------------------------------------------ report
static void testReport() {
    DiagnosticsSession session;
    for (int i = 0; i <= 40; ++i) {
        auto s = snap(i * 0.025, std::uint64_t(i));
        set(s, 1, 1, 128);
        set(s, 1, 2, i * 5);
        session.observe(s);
    }
    auto r = session.report(1.0);
    CHECK(r.framesObserved == 41 && r.hasFrame && r.hasDiff);
    CHECK(r.blockers == 0 && r.showReady());
    CHECK(r.healthScore >= 90 && std::string(r.grade()) == "A");
    CHECK(near(r.timing.fpsMedian, 40.0, 1e-6));
    std::string text = toText(r);
    CHECK(contains(text, "health") && contains(text, "U1:"));
    CHECK(contains(text, "Timing:"));
    std::string json = toJson(r);
    CHECK(contains(json, "\"healthScore\":"));
    CHECK(contains(json, "\"fpsMedian\":40.000"));
    CHECK(contains(json, "\"issues\":["));
    auto why = explain(r);
    CHECK(!why.empty() && contains(why.back(), "healthy"));

    // Blackout session: blocker caps health, explain points at blackout.
    DiagnosticsSession dark;
    for (int i = 0; i < 5; ++i) {
        FrameSnapshot s = snap(i * 0.025, std::uint64_t(i));
        s.blackout = true;
        s.universes[1].fill(0);
        s.requested[1].fill(0);
        s.requested[1][0] = 255;
        dark.observe(s);
    }
    auto dr = dark.report(0.1);
    CHECK(dr.blockers == 1 && !dr.showReady());
    CHECK(dr.healthScore <= 59);
    bool explained = false;
    for (const auto& line : explain(dr))
        if (contains(line, "blackout")) explained = true;
    CHECK(explained);
    CHECK(contains(toJson(dr), "\"darkWhileRequested\":true"));
    CHECK(contains(toText(dr), "BLACKOUT"));

    // Timing stall surfaces as its own issue code in the report.
    DiagnosticsSession stall;
    double t = 0.0;
    for (int i = 0; i < 30; ++i) {
        auto s = snap(t, std::uint64_t(i));
        set(s, 1, 1, 100 + i);
        stall.observe(s);
        t += (i == 15) ? 0.200 : 0.025;
    }
    auto sr = stall.report(t);
    CHECK(hasCode(sr.issues, "timing.stall"));
    CHECK(hasCode(sr.issues, "timing.dropped_estimate"));
    CHECK(sr.warnings >= 1);

    // Empty session report is well-formed.
    DiagnosticsSession none;
    auto nr = none.report(0.0);
    CHECK(nr.framesObserved == 0 && !nr.hasFrame && nr.healthScore == 100);
    CHECK(contains(toJson(nr), "\"framesObserved\":0"));
    CHECK(explain(nr).size() == 1);

    // Reset clears both halves.
    session.reset();
    CHECK(session.report(0.0).framesObserved == 0);
    CHECK(session.timing().retainedIntervals() == 0);
}

// Integration: real DmxEngine snapshots feed the session unchanged.
static void testEngineIntegration() {
    lumen::core::DmxEngine engine;
    engine.addUniverse(1);
    engine.addLayer("main", 0);
    engine.setChannel("main", 1, 1, 255);
    engine.setChannel("main", 1, 2, 128);
    DiagnosticsSession session;
    engine.setTime(0.0);
    auto fa = session.observe(engine.snapshot());
    CHECK(fa.totalActive == 2 && fa.peak == 255 && !fa.darkWhileRequested);
    engine.setBlackout(true);
    engine.setTime(0.025);
    fa = session.observe(engine.snapshot());
    CHECK(fa.allZero && fa.darkWhileRequested && fa.totalSuppressed == 2);
    auto r = session.report(0.025);
    CHECK(r.blockers == 1 && hasCode(r.issues, "dmx.dark_while_requested"));
}

int main() {
    testAnalyzeUniverse();
    testAnalyzeFrame();
    testDiff();
    testMonitorActivity();
    testMonitorFlickerAndIssues();
    testPercentile();
    testTimingClean();
    testTimingPathologies();
    testReport();
    testEngineIntegration();
    std::cout << "diag2: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
