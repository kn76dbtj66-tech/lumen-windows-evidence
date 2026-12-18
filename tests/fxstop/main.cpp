// S14.04 fxstop tests (Vega). Virtual only.
#include "lumen/fxstop/fxstop.hpp"
#include "lumen/fxstop/fxstop_c.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
using namespace lumen::fxstop;
static int g_pass = 0, g_fail = 0;
#define CHECK(c) do { if (c) ++g_pass; else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
static bool near(double a, double b, double e = 1e-9) {
    return std::fabs(a - b) <= e;
}
static EffectDef def(const char* id, const char* group, int pri) {
    EffectDef d; d.id = id; d.group = group; d.priority = pri;
    d.home = 0.2; d.amplitude = 0.8; d.periodMs = 1000;
    return d;
}

int main() {
    // curves & waves
    for (Curve c : {Curve::Linear, Curve::Smooth, Curve::EaseIn,
                    Curve::EaseOut, Curve::Exponential}) {
        CHECK(near(curveValue(c, 0), 0));
        CHECK(near(curveValue(c, 1), 1));
        CHECK(curveValue(c, -1) == 0 && curveValue(c, 2) == 1);
        CHECK(curveValue(c, 0.25) < curveValue(c, 0.75));
    }
    CHECK(near(curveValue(Curve::Linear, 0.3), 0.3));
    CHECK(near(curveValue(Curve::Smooth, 0.5), 0.5));
    CHECK(curveValue(Curve::EaseIn, 0.5) < 0.5);
    CHECK(curveValue(Curve::EaseOut, 0.5) > 0.5);
    CHECK(near(waveValue(Wave::Sine, 0), 0));
    CHECK(near(waveValue(Wave::Sine, 0.25), 1));
    CHECK(waveValue(Wave::Square, 0.1) == 1);
    CHECK(waveValue(Wave::Square, 0.6) == -1);
    CHECK(near(waveValue(Wave::Triangle, 0), -1));
    CHECK(near(waveValue(Wave::Triangle, 0.5), 1));
    CHECK(near(waveValue(Wave::Ramp, 0), -1));
    CHECK(near(waveValue(Wave::Ramp, 1.25), -0.5));  // wraps
    // names round-trip
    CHECK(stateFromName(stateName(State::Stomped)) == State::Stomped);
    CHECK(stopModeFromName("release-to-home") == StopMode::ReleaseToHome);
    CHECK(retriggerFromName("toggle") == Retrigger::Toggle);
    CHECK(curveFromName("ease-out") == Curve::EaseOut);
    CHECK(waveFromName("triangle") == Wave::Triangle);
    CHECK(!stateFromName("bogus") && !curveFromName(""));

    // validation
    {
        Engine e; std::string err;
        CHECK(e.addEffect(def("a", "dimmer", 100), &err));
        CHECK(!e.addEffect(def("a", "dimmer", 100), &err));  // dup
        CHECK(!e.addEffect(def("bad id!", "dimmer", 1), &err));
        CHECK(!e.addEffect(def("b", "dimmer", 1001), &err));
        auto d = def("c", "dimmer", 1); d.periodMs = 0;
        CHECK(!e.addEffect(d, &err));
        d = def("c", "dimmer", 1); d.amplitude = -1;
        CHECK(!e.addEffect(d, &err));
        d = def("c", "dimmer", 1); d.fadeMs = -5;
        CHECK(!e.addEffect(d, &err));
        CHECK(!e.advance(-1));
        CHECK(e.trigger("nope") == TriggerResult::Rejected);
        CHECK(!e.stop("nope"));
    }

    // immediate stop + idempotent + value=home
    {
        Engine e; auto d = def("a", "dimmer", 100);
        d.stopMode = StopMode::Immediate; e.addEffect(d);
        CHECK(e.trigger("a") == TriggerResult::Started);
        e.advance(250);
        CHECK(near(e.find("a")->value(), 1.0, 1e-6));  // sine peak
        CHECK(e.stop("a"));
        CHECK(e.find("a")->state == State::Idle);
        CHECK(near(e.find("a")->value(), 0.2));
        CHECK(e.stop("a"));  // idempotent
        CHECK(near(e.groupValue("dimmer", 0.33), 0.33));  // fallback
    }

    // fade stop: phase keeps running, level shrinks, ends idle at home
    {
        Engine e; auto d = def("a", "dimmer", 100);
        d.stopMode = StopMode::Fade; d.fadeMs = 400; d.curve = Curve::Linear;
        e.addEffect(d); e.trigger("a"); e.advance(100);
        double ph = e.find("a")->phase;
        e.stop("a");
        CHECK(e.find("a")->state == State::Stopping);
        e.advance(200);
        CHECK(near(e.find("a")->level, 0.5, 1e-9));
        CHECK(e.find("a")->phase > ph);  // phase advanced during fade
        e.advance(200);
        CHECK(e.find("a")->state == State::Idle);
        CHECK(near(e.find("a")->value(), 0.2));
        // zero-length fade = immediate
        auto d2 = def("b", "dimmer", 50);
        d2.stopMode = StopMode::Fade; d2.fadeMs = 0; e.addEffect(d2);
        e.trigger("b"); e.stop("b");
        CHECK(e.find("b")->state == State::Idle);
    }

    // release-to-home: phase frozen, value glides to home
    {
        Engine e; auto d = def("a", "pan", 100);
        d.stopMode = StopMode::ReleaseToHome; d.releaseMs = 500;
        d.curve = Curve::Linear; e.addEffect(d);
        e.trigger("a"); e.advance(250);  // value 1.0
        e.stop("a");
        CHECK(e.find("a")->state == State::Releasing);
        double ph = e.find("a")->phase;
        e.advance(250);
        CHECK(near(e.find("a")->value(), 0.6, 1e-9));  // halfway 1.0->0.2
        CHECK(near(e.find("a")->phase, ph));           // frozen
        e.advance(250);
        CHECK(e.find("a")->state == State::Idle);
        CHECK(near(e.find("a")->value(), 0.2));
    }

    // fade-in attack
    {
        Engine e; auto d = def("a", "dimmer", 100);
        d.fadeInMs = 200; d.curve = Curve::Linear; e.addEffect(d);
        e.trigger("a");
        CHECK(near(e.find("a")->level, 0));
        e.advance(100); CHECK(near(e.find("a")->level, 0.5));
        e.advance(100); CHECK(near(e.find("a")->level, 1.0));
    }

    // retrigger rules
    {
        Engine e;
        auto r = def("r", "g1", 10); r.retrigger = Retrigger::Restart;
        auto i = def("i", "g2", 10); i.retrigger = Retrigger::Ignore;
        auto t = def("t", "g3", 10); t.retrigger = Retrigger::Toggle;
        t.stopMode = StopMode::Immediate;
        auto s = def("s", "g4", 10); s.retrigger = Retrigger::Resume;
        s.stopMode = StopMode::Fade; s.fadeMs = 1000; s.curve = Curve::Linear;
        e.addEffect(r); e.addEffect(i); e.addEffect(t); e.addEffect(s);
        e.trigger("r"); e.advance(300);
        CHECK(e.trigger("r") == TriggerResult::Restarted);
        CHECK(near(e.find("r")->phase, 0));
        e.trigger("i"); e.advance(300);
        double ph = e.find("i")->phase;
        CHECK(e.trigger("i") == TriggerResult::Ignored);
        CHECK(near(e.find("i")->phase, ph));
        CHECK(e.trigger("t") == TriggerResult::Started);
        CHECK(e.trigger("t") == TriggerResult::ToggledOff);
        CHECK(e.find("t")->state == State::Idle);
        CHECK(e.trigger("t") == TriggerResult::Started);
        e.trigger("s"); e.advance(100); e.stop("s"); e.advance(500);
        CHECK(e.find("s")->state == State::Stopping);
        CHECK(near(e.find("s")->level, 0.5));
        CHECK(e.trigger("s") == TriggerResult::Resumed);
        CHECK(e.find("s")->state == State::Running);
        CHECK(near(e.find("s")->level, 1.0));  // fadeInMs=0 -> instant
        CHECK(e.trigger("s") == TriggerResult::Ignored);  // already running
    }

    // stomp on start + resume in sync + group winner
    {
        Engine e;
        auto low = def("low", "dimmer", 100);
        auto hi = def("hi", "dimmer", 300);
        hi.stompOnStart = true; hi.stopMode = StopMode::Immediate;
        auto other = def("pan1", "pan", 500);
        e.addEffect(low); e.addEffect(hi); e.addEffect(other);
        e.trigger("low"); e.trigger("pan1"); e.advance(100);
        e.trigger("hi");
        CHECK(e.find("low")->state == State::Stomped);
        CHECK(e.find("low")->stompedBy == "hi");
        CHECK(near(e.find("low")->value(), 0.2));  // suppressed to home
        CHECK(e.find("pan1")->state == State::Running);  // other group safe
        CHECK(e.groupWinner("dimmer")->def.id == "hi");
        double ph = e.find("low")->phase;
        e.advance(100);
        CHECK(e.find("low")->phase > ph);  // phase runs underneath
        CHECK(e.trigger("low") == TriggerResult::Rejected);  // no break stomp
        e.stop("hi");  // immediate -> victim resumes
        CHECK(e.find("low")->state == State::Running);
        CHECK(e.groupWinner("dimmer")->def.id == "low");
    }

    // stomp priority rules: lower priority cannot stomp higher; equal can
    {
        Engine e;
        auto a = def("a", "dimmer", 200);
        auto b = def("b", "dimmer", 100); b.stompOnStart = true;
        auto c = def("c", "dimmer", 200); c.stompOnStart = true;
        e.addEffect(a); e.addEffect(b); e.addEffect(c);
        e.trigger("a"); e.trigger("b");
        CHECK(e.find("a")->state == State::Running);  // b too weak
        CHECK(!e.stomp("b", "a"));
        CHECK(!e.stomp("a", "a"));        // self
        CHECK(!e.stomp("a", "nope"));
        e.trigger("c");                   // equal priority stomps a and b
        CHECK(e.find("a")->state == State::Stomped);
        CHECK(e.find("b")->state == State::Stomped);
        CHECK(e.unstomp("a"));
        CHECK(e.find("a")->state == State::Running);
        CHECK(!e.unstomp("a"));           // not stomped anymore
        // cross-group manual stomp rejected
        auto p = def("p", "pan", 900); e.addEffect(p); e.trigger("p");
        CHECK(!e.stomp("p", "a"));
    }

    // fade-out stomper: victim resumes only when stomper reaches idle
    {
        Engine e;
        auto low = def("low", "dimmer", 100);
        auto hi = def("hi", "dimmer", 300);
        hi.stompOnStart = true; hi.stopMode = StopMode::Fade; hi.fadeMs = 400;
        e.addEffect(low); e.addEffect(hi);
        e.trigger("low"); e.trigger("hi");
        e.stop("hi");
        e.advance(200);
        CHECK(e.find("hi")->state == State::Stopping);
        CHECK(e.find("low")->state == State::Stomped);  // still held
        e.advance(200);
        CHECK(e.find("hi")->state == State::Idle);
        CHECK(e.find("low")->state == State::Running);  // resumed
    }

    // stop while stomped: pending vs immediate
    {
        Engine e;
        auto low = def("low", "dimmer", 100);
        low.stopMode = StopMode::Fade; low.fadeMs = 300;
        auto hi = def("hi", "dimmer", 300);
        hi.stompOnStart = true; hi.stopMode = StopMode::Immediate;
        e.addEffect(low); e.addEffect(hi);
        e.trigger("low"); e.trigger("hi");
        CHECK(e.stop("low"));  // pending fade
        CHECK(e.find("low")->state == State::Stomped);
        CHECK(e.find("low")->stopPendingWhileStomped);
        e.stop("hi");          // low unstomps into its fade
        CHECK(e.find("low")->state == State::Stopping);
        e.advance(300);
        CHECK(e.find("low")->state == State::Idle);
        // immediate while stomped goes straight idle, no resume later
        e.trigger("low"); e.trigger("hi");
        CHECK(e.find("low")->state == State::Stomped);
        CHECK(e.stop("low", StopMode::Immediate));
        CHECK(e.find("low")->state == State::Idle);
        e.stop("hi");
        CHECK(e.find("low")->state == State::Idle);
    }

    // stopAll: stompers first, everything idle (immediate)
    {
        Engine e; e.seedDemo();
        e.trigger("chase"); e.trigger("sweep"); e.trigger("pulse");
        CHECK(e.count(State::Stomped) == 1);
        CHECK(e.stopAll(StopMode::Immediate));
        CHECK(e.count(State::Idle) == 3);
        // remove stomper releases victim
        Engine e2; e2.seedDemo();
        e2.trigger("chase"); e2.trigger("pulse");
        CHECK(e2.find("chase")->state == State::Stomped);
        CHECK(e2.removeEffect("pulse"));
        CHECK(e2.find("chase")->state == State::Running);
        CHECK(!e2.removeEffect("pulse"));
    }

    // determinism: chunking of advance does not change result
    {
        Engine a, b;
        a.seedDemo(); b.seedDemo();
        a.trigger("chase"); b.trigger("chase");
        a.trigger("pulse"); b.trigger("pulse");
        a.advance(1000);
        for (int i = 0; i < 10; ++i) b.advance(100);
        CHECK(a.checksum() == b.checksum());
        CHECK(a.clockMs() == 1000);
        CHECK(!a.events().empty());
    }

    // encode/decode round-trip mid-transition + tamper rejection
    {
        Engine e; e.seedDemo();
        e.demoStep(); e.demoStep(); e.demoStep();  // pulse fading, chase stomped
        std::string enc = e.encode();
        Engine f;
        CHECK(f.decode(enc));
        CHECK(f.checksum() == e.checksum());
        CHECK(f.clockMs() == e.clockMs());
        CHECK(f.find("chase")->state == State::Stomped);
        CHECK(f.find("pulse")->state == State::Stopping);
        // continuing both stays identical
        e.advance(500); f.advance(500);
        CHECK(f.checksum() == e.checksum());
        // tamper: flip a digit in body
        std::string bad = enc;
        auto pos = bad.find("clock ");
        bad[pos + 6] = bad[pos + 6] == '0' ? '1' : '0';
        Engine g; std::string err;
        CHECK(!g.decode(bad, &err));
        CHECK(g.effects().empty());  // all-or-nothing
        CHECK(!g.decode("FXSTOP1\nclock 0 seq 0 stage 0\n", &err));
        CHECK(!g.decode("", &err));
        // wrong version with valid checksum still rejected
        std::string body = "FXSTOP9\nclock 0 seq 0 stage 0\n";
        char tail[64];
        std::snprintf(tail, sizeof tail, "checksum %08x\n", fnv1a(body));
        CHECK(!g.decode(body + tail, &err));
    }

    // demo script stages
    {
        Engine e; e.seedDemo();
        CHECK(e.effects().size() == 3);
        CHECK(e.demoStep() == 1);
        CHECK(e.count(State::Running) == 2);
        CHECK(e.demoStep() == 2);
        CHECK(e.find("chase")->state == State::Stomped);
        CHECK(e.demoStep() == 3);
        CHECK(e.find("pulse")->state == State::Stopping);
        CHECK(e.demoStep() == 4);
        CHECK(e.find("chase")->state == State::Running);  // resumed
        CHECK(e.demoStep() == 5);
        CHECK(e.find("sweep")->state == State::Releasing);
        CHECK(e.demoStep() == 6);
        CHECK(e.find("sweep")->state == State::Running);  // resume retrigger
        CHECK(e.demoStep() == 7);
        CHECK(e.count(State::Idle) == 3);
        CHECK(e.demoStep() == 1);  // cycles
        CHECK(e.summary().find("fxstop") != std::string::npos);
    }

    // C ABI
    {
        lumen_fxstop* p = lumen_fxstop_create();
        CHECK(p != nullptr);
        CHECK(lumen_fxstop_seed_demo(p) == 0);
        CHECK(lumen_fxstop_effect_count(p) == 3);
        CHECK(lumen_fxstop_demo_step(p) == 1);
        CHECK(lumen_fxstop_demo_step(p) == 2);
        CHECK(lumen_fxstop_count_state(p, 4) == 1);  // stomped
        CHECK(lumen_fxstop_count_state(p, 99) == -1);
        CHECK(lumen_fxstop_clock_ms(p) == 500);
        CHECK(lumen_fxstop_advance(p, -5) == -1);
        char buf[8192];
        int n = lumen_fxstop_summary(p, buf, sizeof buf);
        CHECK(n > 0 && std::strstr(buf, "stomped") != nullptr);
        n = lumen_fxstop_encode(p, buf, sizeof buf);
        CHECK(n > 0);
        lumen_fxstop* q = lumen_fxstop_create();
        CHECK(lumen_fxstop_decode(q, buf) == 0);
        CHECK(lumen_fxstop_clock_ms(q) == lumen_fxstop_clock_ms(p));
        CHECK(lumen_fxstop_decode(q, "garbage") == -1);
        CHECK(lumen_fxstop_summary(nullptr, buf, sizeof buf) == -1);
        lumen_fxstop_destroy(p);
        lumen_fxstop_destroy(q);
        lumen_fxstop_destroy(nullptr);
    }

    std::printf("fxstop: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
