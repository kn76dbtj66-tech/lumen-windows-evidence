// LUMEN fx6 tests: effect graph (sources/processors/combiners), modulation
// matrix (LFO/envelope/follower/beat/audio/step/math), automation lanes,
// launch quantisation, A/B morph, library, serialisation, AI hooks, perf.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx6/fx6.cpp tests/fx6/main.cpp -o /tmp/fx6_tests
//        && /tmp/fx6_tests
#include "lumen/fx6/fx6.hpp"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <set>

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

using namespace lumen::fx6;
namespace fx2 = lumen::fx2;
namespace fx3 = lumen::fx3;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static CookContext6 ctxFor(int n = 8) {
    CookContext6 ctx;
    for (int i = 1; i <= n; ++i) ctx.fixtureIds.push_back(i);
    ctx.attributes = {attr::Dimmer, attr::Pan, attr::Tilt, attr::Red,
                      attr::Green, attr::Blue, attr::White, attr::Zoom};
    return ctx;
}
// Static(dim=1,red=1) -> processor -> Output helper graph.
static Graph chainGraph(NodeKind proc, const std::map<std::string, double>& params = {}) {
    Graph g;
    Node st = makeNode(NodeKind::Static, "Src");
    st.values = {{attr::Dimmer, 1}, {attr::Red, 1}, {attr::Green, 0}, {attr::Blue, 0},
                 {attr::Pan, 0.75}, {attr::Tilt, 0.5}};
    const int a = g.addNode(st);
    Node p = makeNode(proc, "Proc");
    for (const auto& [k, v] : params) p.setParam(k, v);
    const int b = g.addNode(p);
    const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
    g.connect(a, b);
    g.connect(b, o);
    return g;
}
static std::vector<double> runOnce(CookedGraph& cg, const EvalInput& in = {}) {
    std::vector<double> base(cg.fixtureIds().size() * cg.attributes().size(), 0.0);
    std::vector<double> out(base.size(), -1.0);
    cg.evaluate(base, out, in);
    return out;
}

int main() {
    // ---------------------------------------------------------- registry/meta
    for (int i = 0; i <= static_cast<int>(NodeKind::Math); ++i) {
        const auto k = static_cast<NodeKind>(i);
        NodeKind back;
        CHECK(nodeKindFromName(nodeKindName(k), back) && back == k);
        CHECK(!paramSpecs(k).empty());
        std::set<std::string> names;
        for (const ParamSpec& s : paramSpecs(k)) {
            CHECK(names.insert(s.name).second);
            CHECK(s.def >= s.min && s.def <= s.max);
        }
        if (!isScalarKind(k) && k != NodeKind::Output)
            CHECK(findParamSpec(k, "opacity") != nullptr);
    }
    CHECK(isScalarKind(NodeKind::Lfo) && !isScalarKind(NodeKind::Static));
    CHECK(frameInputCount(NodeKind::BlendFx) == 2);
    CHECK(scalarInputCount(NodeKind::Math) == 2);
    CHECK_NEAR(applyModCurve(ModCurve::Square, -0.5), -0.25, 1e-9);
    CHECK_NEAR(applyModCurve(ModCurve::Invert, 0.25), 0.75, 1e-9);
    CHECK_NEAR(applyModCurve(ModCurve::SCurve, 0.5), 0.5, 1e-9);

    // ------------------------------------------------------------- graph edit
    {
        Graph g;
        const int a = g.addNode(makeNode(NodeKind::Static, "A"));
        const int b = g.addNode(makeNode(NodeKind::GainOffset, "B"));
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        const int lfo = g.addNode(makeNode(NodeKind::Lfo, "LFO"));
        std::string err;
        CHECK(g.connect(a, b, 0, true, &err));
        CHECK(g.connect(b, o));
        CHECK(!g.connect(lfo, b, 0, true, &err));       // scalar into frame port
        CHECK(!g.connect(a, lfo, 0, true, &err));       // frame into scalar-less node
        CHECK(!g.connect(o, b, 0, true, &err));         // Output has no output
        CHECK(!g.connect(b, a, 0, true, &err));         // cycle b->a->b
        CHECK(g.wouldCycle(b, a));
        CHECK(!g.connect(a, b, 0, false, &err));        // occupied, no replace
        CHECK(g.connect(a, b, 0, true, &err));          // replace ok
        CHECK(g.topoOrder().size() == 4);
        CHECK(g.deadNodes() == std::vector<int>{lfo});
        ModRoute r; r.sourceNode = lfo; r.targetNode = b; r.param = "gain";
        CHECK(g.addRoute(r, &err));
        CHECK(g.deadNodes().empty());
        ModRoute bad = r; bad.param = "nope";
        CHECK(!g.addRoute(bad, &err));
        bad = r; bad.sourceNode = a;
        CHECK(!g.addRoute(bad, &err));                  // frame source
        CHECK(g.search("gain").size() == 1);
        CHECK(g.setParamForKind(NodeKind::GainOffset, "gain", 0.5) == 1);
        CHECK_NEAR(g.find(b)->param("gain"), 0.5, 1e-9);
        const int dup = g.duplicateNode(b);
        CHECK(dup > 0 && g.find(dup)->name == "B copy");
        CHECK(g.removeNode(dup));
        CHECK(g.removeRoutesTo(b) == 1);
        CHECK(g.removeNode(lfo));
        CHECK(!g.removeNode(9999));
        // validation: missing output / dead / out-of-range
        Graph v;
        const int s = v.addNode(makeNode(NodeKind::Static, "S"));
        v.find(s)->setParam("value", 5.0);
        v.find(s)->setParam("bogus", 1.0);
        const auto issues = v.validate();
        bool sawOutput = false, sawRange = false;
        for (const Issue& i : issues) {
            if (i.error && i.message.find("Output") != std::string::npos) sawOutput = true;
            if (i.message.find("out of range") != std::string::npos) sawRange = true;
        }
        CHECK(sawOutput && sawRange);
        // undo history
        GraphHistory hist;
        hist.push(g);
        g.name = "Changed";
        CHECK(hist.undo(g) && g.name != "Changed");
        CHECK(hist.redo(g) && g.name == "Changed");
    }

    // --------------------------------------------------------- frame processors
    {
        auto cooked = cook(chainGraph(NodeKind::GainOffset, {{"gain", 0.5}, {"offset", 0.1}}),
                           ctxFor());
        CHECK(cooked.ok);
        auto out = runOnce(cooked.cooked);
        CHECK_NEAR(out[0], 0.6, 1e-9);                  // dimmer 1*0.5+0.1
        CHECK_NEAR(out[4], 0.1, 1e-9);                  // green 0*0.5+0.1
    }
    {
        // per-attribute gain override + attribute filter
        Graph g = chainGraph(NodeKind::GainOffset, {{"gain", 1}});
        g.find(2)->values[attr::Dimmer] = 0.25;         // Proc node
        g.find(2)->strings["attrs"] = "0";
        auto cooked = cook(g, ctxFor());
        auto out = runOnce(cooked.cooked);
        CHECK_NEAR(out[0], 0.25, 1e-9);
        CHECK_NEAR(out[3], 1.0, 1e-9);                  // red untouched by filter
    }
    {
        auto c1 = cook(chainGraph(NodeKind::Curve, {{"gamma", 2}}), ctxFor());
        CHECK_NEAR(runOnce(c1.cooked)[0], 1.0, 1e-9);
        auto c2 = cook(chainGraph(NodeKind::Quantize, {{"levels", 3}}), ctxFor());
        auto o2 = runOnce(c2.cooked);
        CHECK_NEAR(o2[0], 1.0, 1e-9); CHECK_NEAR(o2[4], 0.0, 1e-9);
        auto c3 = cook(chainGraph(NodeKind::Threshold, {{"level", 0.5}}), ctxFor());
        CHECK_NEAR(runOnce(c3.cooked)[1], 1.0, 1e-9);  // pan 0.75 -> high
        auto c4 = cook(chainGraph(NodeKind::Invert, {{"amount", 1}}), ctxFor());
        auto o4 = runOnce(c4.cooked);
        CHECK_NEAR(o4[0], 0.0, 1e-9); CHECK_NEAR(o4[4], 1.0, 1e-9);
        auto c5 = cook(chainGraph(NodeKind::HueSat, {{"hueShift", 120}}), ctxFor());
        auto o5 = runOnce(c5.cooked);                   // red -> green
        CHECK_NEAR(o5[3], 0.0, 1e-6); CHECK_NEAR(o5[4], 1.0, 1e-6);
        auto c6 = cook(chainGraph(NodeKind::ChannelRemap), ctxFor());
        auto o6 = runOnce(c6.cooked);                   // R->G
        CHECK_NEAR(o6[4], 1.0, 1e-9); CHECK_NEAR(o6[3], 0.0, 1e-9);
        auto c7 = cook(chainGraph(NodeKind::PanTilt, {{"rotate", 90}}), ctxFor());
        auto o7 = runOnce(c7.cooked);                   // (0.75,0.5) -> (0.5,0.75)
        CHECK_NEAR(o7[1], 0.5, 1e-9); CHECK_NEAR(o7[2], 0.75, 1e-9);
        auto c8 = cook(chainGraph(NodeKind::MaskFx, {{"mode", 1}}), ctxFor()); // even pass
        auto o8 = runOnce(c8.cooked);
        CHECK_NEAR(o8[0], 1.0, 1e-9);
        CHECK_NEAR(o8[8], 0.0, 1e-9);                   // fixture 1 masked out
        auto c9 = cook(chainGraph(NodeKind::StrobeGate,
                                  {{"rateHz", 0}, {"duty", 0}}), ctxFor());
        CHECK_NEAR(runOnce(c9.cooked)[0], 0.0, 1e-9);  // gate closed
        auto c10 = cook(chainGraph(NodeKind::GainOffset,
                                   {{"gain", 0}, {"opacity", 0.5}}), ctxFor());
        CHECK_NEAR(runOnce(c10.cooked)[0], 0.5, 1e-9); // opacity blends to input
    }
    {
        // FixturePermute reverse: ramp dimmer 0..1 reversed
        Graph g;
        const int ramp = g.addNode(makeNode(NodeKind::Ramp, "Ramp"));
        g.find(ramp)->setParam("spread", 0.75);         // saw: 0,.25,.5,.75
        const int perm = g.addNode(makeNode(NodeKind::FixturePermute, "Rev"));
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(ramp, perm); g.connect(perm, o);
        auto cooked = cook(g, ctxFor(4));
        auto out = runOnce(cooked.cooked);
        CHECK_NEAR(out[0], 0.75, 1e-9);
        CHECK_NEAR(out[3 * 8], 0.0, 1e-9);
        // Ramp shapes
        Graph g2;
        const int r2 = g2.addNode(makeNode(NodeKind::Ramp, "Ramp"));
        g2.find(r2)->setParam("shape", 1);
        const int o2 = g2.addNode(makeNode(NodeKind::Output, "Out"));
        g2.connect(r2, o2);
        auto ck2 = cook(g2, ctxFor(5));
        auto out2 = runOnce(ck2.cooked);
        CHECK_NEAR(out2[2 * 8], 1.0, 1e-9);             // triangle peak centre
        CHECK_NEAR(out2[0], 0.0, 1e-9);
    }
    {
        // Blend + Switch combiners
        Graph g;
        Node a = makeNode(NodeKind::Static, "A"); a.values = {{attr::Dimmer, 0.8}};
        Node b = makeNode(NodeKind::Static, "B"); b.values = {{attr::Dimmer, 0.4}};
        const int ia = g.addNode(a), ib = g.addNode(b);
        const int blend = g.addNode(makeNode(NodeKind::BlendFx, "Blend"));
        g.find(blend)->setParam("mode", static_cast<double>(BlendMode::Htp));
        g.find(blend)->setParam("mix", 1);
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(ia, blend, 0); g.connect(ib, blend, 1); g.connect(blend, o);
        auto cooked = cook(g, ctxFor(2));
        CHECK_NEAR(runOnce(cooked.cooked)[0], 0.8, 1e-9);
        g.find(blend)->kind = NodeKind::SwitchFx;
        g.find(blend)->applyDefaults();
        g.find(blend)->setParam("index", 1);
        auto cooked2 = cook(g, ctxFor(2));
        CHECK_NEAR(runOnce(cooked2.cooked)[0], 0.4, 1e-9);
    }
    {
        // Bypass / disabled pass through; output gain clamps
        Graph g = chainGraph(NodeKind::GainOffset, {{"gain", 0}});
        g.find(2)->bypass = true;                       // Proc node
        auto cooked = cook(g, ctxFor(2));
        CHECK_NEAR(runOnce(cooked.cooked)[0], 1.0, 1e-9);
    }

    // ----------------------------------------------------- temporal processors
    {
        // Smooth converges; Freeze holds; Trails decay; Delay shifts in time
        Graph g;
        Node st = makeNode(NodeKind::Static, "Src"); st.values = {{attr::Dimmer, 1}};
        const int a = g.addNode(st);
        const int sm = g.addNode(makeNode(NodeKind::Smooth, "Smooth"));
        g.find(sm)->setParam("time", 0.1);
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(a, sm); g.connect(sm, o);
        auto cooked = cook(g, ctxFor(1));
        EvalInput in; in.dtSec = 1.0 / 60;
        // first frame initialises state to input (no fade from black)
        CHECK_NEAR(runOnce(cooked.cooked, in)[0], 1.0, 1e-9);

        Graph gf = chainGraph(NodeKind::Freeze, {{"freeze", 1}});
        auto cf = cook(gf, ctxFor(1));
        CHECK_NEAR(runOnce(cf.cooked, in)[0], 1.0, 1e-9);

        Graph gd;
        Node sd = makeNode(NodeKind::Static, "Src"); sd.values = {{attr::Dimmer, 0}};
        const int ia = gd.addNode(sd);
        const int dl = gd.addNode(makeNode(NodeKind::DelayFx, "Delay"));
        gd.find(dl)->setParam("delay", 3.0 / 60.0);     // 3 frames at 60 fps
        const int od = gd.addNode(makeNode(NodeKind::Output, "Out"));
        gd.connect(ia, dl); gd.connect(dl, od);
        auto cd = cook(gd, ctxFor(1));
        std::vector<double> base(8, 0.0), out(8, 0.0);
        // Flip source value via a fresh cook is overkill: use base overlay by
        // driving Static value through automation instead.
        CookContext6 ctx = ctxFor(1);
        AutomationLane lane; lane.targetNode = ia; lane.param = "value";
        lane.addKey({0.0, 0.0, KeyInterp::Hold}); lane.addKey({0.1, 1.0});
        ctx.automation.lanes.push_back(lane);
        gd.find(ia)->values.clear();
        auto cd2 = cook(gd, ctx);
        CHECK(cd2.ok);
        double seen[16] = {};
        for (int f = 0; f < 16; ++f) {
            cd2.cooked.evaluate(base, out, in);
            seen[f] = out[0];
        }
        CHECK_NEAR(seen[0], 0.0, 1e-9);                 // delayed zeros first
        CHECK(seen[15] > 0.99);                          // then the step arrives
        bool monotonicStep = false;
        for (int f = 1; f < 16; ++f) if (seen[f - 1] < 0.5 && seen[f] > 0.5) monotonicStep = true;
        CHECK(monotonicStep);
    }

    // ------------------------------------------------------------ scalar nodes
    {
        auto scalarGraph = [](NodeKind kind, const std::map<std::string, double>& params) {
            Graph g;
            Node st = makeNode(NodeKind::Static, "Src"); st.values = {{attr::Dimmer, 1}};
            const int a = g.addNode(st);
            const int gain = g.addNode(makeNode(NodeKind::GainOffset, "Gain"));
            g.find(gain)->setParam("gain", 0);
            Node sn = makeNode(kind, "Scalar");
            for (const auto& [k, v] : params) sn.setParam(k, v);
            const int s = g.addNode(sn);
            const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
            g.connect(a, gain); g.connect(gain, o);
            ModRoute r; r.sourceNode = s; r.targetNode = gain; r.param = "gain";
            r.mode = ModMode::Replace;
            g.addRoute(r);
            return std::pair<Graph, int>{g, s};
        };
        EvalInput in; in.dtSec = 1.0 / 60;
        {
            auto [g, s] = scalarGraph(NodeKind::Constant, {{"value", 0.42}});
            auto c = cook(g, ctxFor(1));
            CHECK_NEAR(runOnce(c.cooked, in)[0], 0.42, 1e-9);
            CHECK_NEAR(c.cooked.scalarValue(s), 0.42, 1e-9);
        }
        {
            auto [g, s] = scalarGraph(NodeKind::Macro, {{"index", 2}, {"value", 0.3}});
            auto c = cook(g, ctxFor(1));
            CHECK_NEAR(runOnce(c.cooked, in)[0], 0.3, 1e-9);   // default
            EvalInput mi = in; mi.macrosSet = true; mi.macros[2] = 0.9;
            CHECK_NEAR(runOnce(c.cooked, mi)[0], 0.9, 1e-9);   // live macro
            (void)s;
        }
        {
            auto [g, s] = scalarGraph(NodeKind::Lfo, {{"rateHz", 0}, {"wave", 0}});
            auto c = cook(g, ctxFor(1));
            const double v = runOnce(c.cooked, in)[0];          // sine at phase 0
            CHECK(v >= 0.0 && v <= 1.0);
            CHECK_NEAR(c.cooked.effectiveParam(
                           g.findByName("Gain")->id, "gain"), v, 1e-9);
            (void)s;
        }
        {
            // Envelope: auto period, attack then sustain
            auto [g, s] = scalarGraph(NodeKind::Envelope,
                {{"attack", 0.05}, {"decay", 0.05}, {"sustain", 0.5},
                 {"release", 0.05}, {"period", 10}, {"gateTime", 5}});
            auto c = cook(g, ctxFor(1));
            double peak = 0, later = 0;
            for (int f = 0; f < 60; ++f) {
                const double v = runOnce(c.cooked, in)[0];
                peak = std::max(peak, v);
                if (f == 59) later = v;
            }
            CHECK(peak > 0.9);
            CHECK_NEAR(later, 0.5, 0.05);
            (void)s;
        }
        {
            // Follower on bass + AudioBand + Beat pulse/ramp/gate
            auto [g, s] = scalarGraph(NodeKind::Follower, {{"band", 1}, {"attack", 0}});
            auto c = cook(g, ctxFor(1));
            EvalInput ai = in; ai.bass = 0.7;
            CHECK_NEAR(runOnce(c.cooked, ai)[0], 0.7, 1e-6);
            auto [g2, s2] = scalarGraph(NodeKind::Beat, {{"mode", 1}, {"division", 2}});
            auto c2 = cook(g2, ctxFor(1));
            EvalInput bi = in; bi.beatPosition = 1.0;           // halfway in 2-beat cycle
            CHECK_NEAR(runOnce(c2.cooked, bi)[0], 0.5, 1e-9);
            auto [g3, s3] = scalarGraph(NodeKind::Beat, {{"mode", 2}, {"duty", 0.5}});
            auto c3 = cook(g3, ctxFor(1));
            bi.beatPosition = 0.25;
            CHECK_NEAR(runOnce(c3.cooked, bi)[0], 1.0, 1e-9);
            bi.beatPosition = 0.75;
            CHECK_NEAR(runOnce(c3.cooked, bi)[0], 0.0, 1e-9);
            (void)s; (void)s2; (void)s3;
        }
        {
            // StepSeq advances and gates; deterministic random direction
            auto [g, s] = scalarGraph(NodeKind::StepSeq, {{"rateHz", 60}, {"gate", 1}});
            g.find(s)->list = {0.1, 0.2, 0.3};
            auto c = cook(g, ctxFor(1));
            std::set<double> seen;
            for (int f = 0; f < 12; ++f) seen.insert(runOnce(c.cooked, in)[0]);
            CHECK(seen.size() == 3);
            auto [g2, s2] = scalarGraph(NodeKind::StepSeq,
                                        {{"rateHz", 60}, {"direction", 3}, {"seed", 7}});
            auto c2a = cook(g2, ctxFor(1));
            auto c2b = cook(g2, ctxFor(1));
            for (int f = 0; f < 16; ++f)
                CHECK_NEAR(runOnce(c2a.cooked, in)[0], runOnce(c2b.cooked, in)[0], 1e-12);
            (void)s2;
        }
        {
            // Math: map range + sample&hold + quantize via two constants
            Graph g;
            Node st = makeNode(NodeKind::Static, "Src"); st.values = {{attr::Dimmer, 1}};
            const int a = g.addNode(st);
            const int gain = g.addNode(makeNode(NodeKind::GainOffset, "Gain"));
            const int cst = g.addNode(makeNode(NodeKind::Constant, "C"));
            g.find(cst)->setParam("value", 0.5);
            const int math = g.addNode(makeNode(NodeKind::Math, "Map"));
            g.find(math)->setParam("op", 6);
            g.find(math)->setParam("outMin", 0.2);
            g.find(math)->setParam("outMax", 0.6);
            const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
            g.connect(a, gain); g.connect(gain, o);
            CHECK(g.connect(cst, math, 0));
            ModRoute r; r.sourceNode = math; r.targetNode = gain; r.param = "gain";
            r.mode = ModMode::Replace;
            CHECK(g.addRoute(r));
            auto c = cook(g, ctxFor(1));
            CHECK_NEAR(runOnce(c.cooked, in)[0], 0.4, 1e-9);   // map 0.5 -> 0.4
        }
        {
            // Modulation modes/curves/clamp/smoothing
            Graph g;
            Node st = makeNode(NodeKind::Static, "Src"); st.values = {{attr::Dimmer, 1}};
            const int a = g.addNode(st);
            const int gain = g.addNode(makeNode(NodeKind::GainOffset, "Gain"));
            g.find(gain)->setParam("gain", 0.5);
            const int cst = g.addNode(makeNode(NodeKind::Constant, "C"));
            g.find(cst)->setParam("value", 1.0);
            const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
            g.connect(a, gain); g.connect(gain, o);
            ModRoute r; r.sourceNode = cst; r.targetNode = gain; r.param = "gain";
            r.amount = 2.0; r.clampMax = 0.75;
            g.addRoute(r);
            auto c = cook(g, ctxFor(1));
            CHECK_NEAR(runOnce(c.cooked, in)[0], 0.75, 1e-9);  // 0.5+2 clamped
        }
    }

    // ------------------------------------------------------ phaser/bitmap nodes
    {
        Graph g;
        Node ph = makeNode(NodeKind::PhaserFx, "Wave");
        fx2::Phaser p;
        p.name = "Dim wave";
        p.mode = fx2::PhaserMode::Waveform;
        fx2::AttributeTrack t;
        t.attribute = attr::Dimmer; t.low = 0; t.high = 1;
        t.wave.kind = fx2::WaveKind::Sine;
        p.tracks = {t};
        p.speedHz = 0.5;
        ph.phaser = p; ph.hasPhaser = true;
        const int a = g.addNode(ph);
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(a, o);
        auto c = cook(g, ctxFor(4));
        CHECK(c.ok);
        std::vector<double> base(32, 0.0), out(32, 0.0);
        c.cooked.evaluateAtPhase(base, out, 0.25);
        bool anyLit = false;
        for (double v : out) if (v > 0.1) anyLit = true;
        CHECK(anyLit);
        // preset reference via pool; missing preset = issue, pass-through
        fx2::PresetPool pool = fx2::PresetPool::factory();
        Graph g2;
        Node ph2 = makeNode(NodeKind::PhaserFx, "Preset wave");
        ph2.strings["preset"] = pool.all().front().name;
        const int a2 = g2.addNode(ph2);
        const int o2 = g2.addNode(makeNode(NodeKind::Output, "Out"));
        g2.connect(a2, o2);
        CookContext6 ctx = ctxFor(4);
        ctx.presets = &pool;
        auto c2 = cook(g2, ctx);
        CHECK(c2.ok);
        g2.find(a2)->strings["preset"] = "does not exist";
        auto c3 = cook(g2, ctx);
        CHECK(c3.ok);                                   // non-strict still cooks
        bool sawErr = false;
        for (const Issue& i : c3.issues) if (i.error) sawErr = true;
        CHECK(sawErr);
        ctx.strict = true;
        CHECK(!cook(g2, ctx).ok);                       // strict fails
    }
    {
        Graph g;
        Node bmp = makeNode(NodeKind::BitmapFx, "Bmp");
        bmp.bitmap = fx3::Bitmap::solid(4, 4, {1, 0, 0, 1});
        const int a = g.addNode(bmp);
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(a, o);
        auto c = cook(g, ctxFor(4));
        auto out = runOnce(c.cooked);
        CHECK_NEAR(out[3], 1.0, 1e-6);                  // red
        CHECK_NEAR(out[0], 1.0, 1e-6);                  // dimmer = alpha
    }
    {
        // FrameNoise deterministic across cooks; evaluateAtPhase restores state
        Graph g;
        const int n = g.addNode(makeNode(NodeKind::FrameNoise, "Noise"));
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(n, o);
        auto ca = cook(g, ctxFor(8));
        auto cb = cook(g, ctxFor(8));
        EvalInput in; in.dtSec = 1.0 / 60;
        for (int f = 0; f < 10; ++f) {
            auto oa = runOnce(ca.cooked, in);
            auto ob = runOnce(cb.cooked, in);
            CHECK(oa == ob);
        }
        std::vector<double> base(64, 0.0), previewOut(64, 0.0);
        ca.cooked.evaluateAtPhase(base, previewOut, 0.5, in);
        auto after = runOnce(ca.cooked, in);
        auto expected = runOnce(cb.cooked, in);
        CHECK(after == expected);                       // preview did not disturb state
    }

    // --------------------------------------------------------------- automation
    {
        AutomationLane lane;
        lane.addKey({0, 0}); lane.addKey({1, 1}); lane.addKey({2, 0, KeyInterp::Hold});
        lane.addKey({3, 0.5});
        CHECK_NEAR(lane.valueAt(0.5), 0.5, 1e-9);
        CHECK_NEAR(lane.valueAt(2.5), 0.0, 1e-9);       // hold segment
        CHECK_NEAR(lane.valueAt(-1), 0.0, 1e-9);
        CHECK_NEAR(lane.valueAt(99), 0.5, 1e-9);
        lane.loopLength = 4;
        CHECK_NEAR(lane.valueAt(4.5), 0.5, 1e-9);
        lane.loopLength = 0;
        AutomationLane smooth;
        smooth.addKey({0, 0, KeyInterp::Smooth}); smooth.addKey({1, 1});
        CHECK_NEAR(smooth.valueAt(0.5), 0.5, 1e-9);
        CHECK(smooth.valueAt(0.25) < 0.25);             // smoothstep lags
        AutomationLane q;
        q.addKey({0.13, 0}); q.addKey({0.62, 1}); q.addKey({0.58, 0.5});
        q.quantizeTimes(0.5);
        CHECK(q.keys.size() == 2);                      // collision collapsed
        CHECK_NEAR(q.keys[1].time, 0.5, 1e-9);
        q.scaleTimes(2);
        CHECK_NEAR(q.keys[1].time, 1.0, 1e-9);
        q.offsetTimes(1);
        CHECK_NEAR(q.keys[0].time, 1.0, 1e-9);
        q.reverse();
        CHECK(q.keys[0].time <= q.keys[1].time);
        CHECK(q.bake(0, 2, 5).size() == 5);
        CHECK(q.removeKey(0) && !q.removeKey(99));
        // recorder + RDP simplification
        LaneRecorder rec;
        for (int i = 0; i <= 100; ++i) rec.sample(i * 0.01, i * 0.01); // straight line
        AutomationLane recorded = rec.finish(1, "gain", 0.001);
        CHECK(recorded.keys.size() == 2);
        LaneRecorder rec2;
        for (int i = 0; i <= 100; ++i)
            rec2.sample(i * 0.01, std::sin(i * 0.0628));
        CHECK(rec2.finish(1, "gain", 0.01).keys.size() > 4);
        // lane drives a cooked graph; validate catches bad targets
        Graph g = chainGraph(NodeKind::GainOffset, {{"gain", 0}});
        const int gainId = g.findByName("Proc")->id;
        CookContext6 ctx = ctxFor(1);
        AutomationLane drive;
        drive.targetNode = gainId; drive.param = "gain";
        drive.addKey({0, 0}); drive.addKey({1, 1});
        ctx.automation.lanes.push_back(drive);
        CHECK(ctx.automation.validate(g).empty());
        AutomationSet badSet;
        AutomationLane bad; bad.targetNode = 999; bad.param = "gain";
        badSet.lanes.push_back(bad);
        CHECK(!badSet.validate(g).empty());
        auto c = cook(g, ctx);
        EvalInput in; in.dtSec = 0.5;
        runOnce(c.cooked, in);                          // t=0.5
        CHECK_NEAR(runOnce(c.cooked, in)[0], 1.0, 0.01); // t=1.0 -> gain 1
    }
    {
        // launch quantisation + crossfade
        CHECK_NEAR(nextLaunchBeat(0.1, 4), 4.0, 1e-9);
        CHECK_NEAR(nextLaunchBeat(4.0, 4), 8.0, 1e-9);
        CHECK_NEAR(nextLaunchBeat(0.1, 0.5, 0.5), 0.75, 1e-9); // odd subdivision swung
        Crossfade xf;
        CHECK_NEAR(xf.valueAt(10), 0.0, 1e-9);
        xf.begin(4, 4);
        CHECK_NEAR(xf.valueAt(4), 0.0, 1e-9);
        CHECK_NEAR(xf.valueAt(6), 0.5, 1e-9);
        CHECK_NEAR(xf.valueAt(8), 1.0, 1e-9);
        CHECK(xf.done(8) && !xf.done(7));
    }

    // ------------------------------------------------------------ morph / diff
    {
        Graph a = chainGraph(NodeKind::GainOffset, {{"gain", 0.2}});
        Graph b = chainGraph(NodeKind::GainOffset, {{"gain", 0.8}});
        Graph mid = morphGraphs(a, b, 0.5);
        CHECK_NEAR(mid.findByName("Proc")->param("gain"), 0.5, 1e-9);
        GraphDiff d = diffGraphs(a, b);
        CHECK(d.changedNodes.size() == 1);
        CHECK(d.addedNodes.empty() && d.removedNodes.empty());
        auto ca = cook(a, ctxFor(2));
        auto cb = cook(b, ctxFor(2));
        GraphMorph morph;
        CHECK(morph.prepare(std::move(ca.cooked), std::move(cb.cooked)));
        std::vector<double> base(16, 0.0), out(16, 0.0);
        EvalInput in;
        morph.evaluate(base, out, in, 0.5);
        CHECK_NEAR(out[0], 0.5, 1e-9);
        morph.setAttrWeight(attr::Dimmer, 1.0);
        morph.evaluate(base, out, in, 0.0);
        CHECK_NEAR(out[0], 0.8, 1e-9);                  // per-attr weight wins
        auto cc = cook(a, ctxFor(3));
        auto cd = cook(b, ctxFor(2));
        GraphMorph bad;
        CHECK(!bad.prepare(std::move(cc.cooked), std::move(cd.cooked)));
    }

    // --------------------------------------------------------- serialisation
    {
        GraphLibrary factory = GraphLibrary::factory();
        CHECK(factory.size() == 7);
        CHECK(factory.validateAll().empty() ||
              [&] { for (const Issue& i : factory.validateAll()) if (i.error) return false;
                    return true; }());
        for (const GraphEntry& e : factory.all()) {
            const std::string text = graphToText(e.graph);
            Graph back;
            std::string err;
            CHECK(graphFromText(text, back, &err));
            if (!(back == e.graph))
                std::cerr << "round-trip mismatch: " << e.graph.name << " " << err << "\n";
            CHECK(back == e.graph);
            // every factory graph cooks and produces in-range output
            auto c = cook(e.graph, ctxFor(16));
            CHECK(c.ok);
            EvalInput in; in.bass = 0.8; in.energy = 0.7; in.beatPosition = 2.5;
            auto out = runOnce(c.cooked, in);
            for (double v : out) CHECK(v >= 0.0 && v <= 1.0);
        }
        Graph untouched;
        untouched.name = "Keep";
        std::string err;
        CHECK(!graphFromText("nonsense", untouched, &err));
        CHECK(untouched.name == "Keep");
        CHECK(!graphFromText("FX6GRAPH 1\nnode 1 Bogus \"x\" 1 0 0 0\nend\n", untouched, &err));
        CHECK(untouched.name == "Keep");
        // library round-trip + ops
        std::string libText = factory.exportText();
        GraphLibrary back;
        CHECK(back.importText(libText, &err) == 7);
        CHECK(back.size() == 7);
        CHECK(back.recallByName("Bass Pulse") != nullptr);
        CHECK(!back.search("bass").empty());
        CHECK(!back.filter("Colour").empty());
        CHECK(back.sorted(GraphSort::Name).front()->graph.name == "Ambient Breath");
        const int id = back.all().front().id;
        CHECK(back.setFavorite(id, true));
        CHECK(back.setRating(id, 9));
        CHECK_NEAR(back.recall(id)->rating, 5.0, 1e-9);
        back.noteUse(id);
        CHECK(back.recall(id)->useCount >= 1);
        const int dup = back.duplicate(id);
        CHECK(dup > 0 && back.size() == 8);
        CHECK(back.rename(dup, "Renamed"));
        CHECK(back.remove(dup));
        GraphLibrary merged;
        CHECK(merged.merge(factory) == 7);
        CHECK(merged.merge(factory) == 0);              // no overwrite
        CHECK(merged.merge(factory, true) == 7);
        GraphLibrary keep;
        keep.store(factory.all().front(), false);
        CHECK(keep.importText("garbage", &err) == -1);
        CHECK(keep.size() == 1);                        // atomic
    }

    // --------------------------------------------------------------- analysis/AI
    {
        Graph g = GraphLibrary::factory().recallByName("Bass Pulse")->graph;
        GraphAnalysis a = analyze(g);
        CHECK(a.frameNodes >= 3 && a.scalarNodes == 1 && a.routes == 1);
        CHECK(a.deadNodes.empty());
        CHECK(a.maxDepth >= 2);
        CHECK(a.costUnits > 0);
        // route conflict detection
        const int gainId = g.findByName("Bass gain")->id;
        const int extra = g.addNode(makeNode(NodeKind::Constant, "Extra"));
        ModRoute r; r.sourceNode = extra; r.targetNode = gainId; r.param = "gain";
        CHECK(g.addRoute(r));
        CHECK(analyze(g).routeConflicts.size() == 1);
        CHECK(explain(g).find("Bass Pulse") != std::string::npos);
        CHECK(explainNode(*g.find(gainId)).find("GainOffset") != std::string::npos);

        auto bass = suggestGraph({"bass reactive pulse", 128, 0.8, 16, false});
        CHECK(bass.graph.name == "Bass Pulse" && bass.confidence > 0.7);
        auto move = suggestGraph({"slow movement orbit", 120, 0.5, 16, false});
        CHECK(move.graph.name == "Movement Orbit");
        auto bmp = suggestGraph({"pixel bitmap matrix", 120, 0.5, 64, true});
        CHECK(bmp.graph.name == "Bitmap Drift");
        auto amb = suggestGraph({"ambient calm breath", 90, 0.2, 16, false});
        CHECK(amb.graph.name == "Ambient Breath");
        fx2::TeachLog teach;
        teach.record(true); teach.record(true);
        auto taught = suggestGraph({"something", 120, 0.5, 16, false}, &teach);
        CHECK(taught.confidence >= 0.55);
        for (const GraphSuggestion& s : {bass, move, bmp, amb}) {
            auto c = cook(s.graph, ctxFor(8));
            CHECK(c.ok);
        }
        // preview stats + bake
        auto c = cook(bass.graph, ctxFor(8));
        std::vector<double> base(64, 0.0);
        std::vector<fx2::AttrStats> stats;
        EvalInput in; in.bass = 1.0;
        CHECK(preview(c.cooked, base, 16, stats, in));
        CHECK(stats.size() == 8);
        CHECK(stats[0].max >= stats[0].mean && stats[0].mean >= stats[0].min);
        CHECK(bakeFrames(c.cooked, base, 4, in).size() == 64 * 4);
    }

    // ------------------------------------------------------- perf + alloc-free
    {
        // ~12-node graph: phaser + bitmap + processors + modulation
        Graph g;
        Node ph = makeNode(NodeKind::PhaserFx, "Wave");
        fx2::Phaser p;
        p.mode = fx2::PhaserMode::Waveform;
        for (AttributeId a : {attr::Dimmer, attr::Red, attr::Green, attr::Blue}) {
            fx2::AttributeTrack t;
            t.attribute = a; t.low = 0.1; t.high = 1.0;
            t.wave.kind = fx2::WaveKind::Sine;
            p.tracks.push_back(t);
        }
        p.speedHz = 0.5;
        ph.phaser = p; ph.hasPhaser = true;
        const int phId = g.addNode(ph);
        const int bmp = g.addNode(makeNode(NodeKind::BitmapFx, "Bmp"));
        const int blend = g.addNode(makeNode(NodeKind::BlendFx, "Blend"));
        const int hue = g.addNode(makeNode(NodeKind::HueSat, "Hue"));
        const int gain = g.addNode(makeNode(NodeKind::GainOffset, "Gain"));
        const int smooth = g.addNode(makeNode(NodeKind::Smooth, "Smooth"));
        const int trails = g.addNode(makeNode(NodeKind::Trails, "Trails"));
        const int curve = g.addNode(makeNode(NodeKind::Curve, "Curve"));
        const int lfo = g.addNode(makeNode(NodeKind::Lfo, "LFO"));
        const int bass = g.addNode(makeNode(NodeKind::AudioBand, "Bass"));
        g.find(bass)->setParam("band", 1);
        const int math = g.addNode(makeNode(NodeKind::Math, "Math"));
        const int o = g.addNode(makeNode(NodeKind::Output, "Out"));
        g.connect(phId, blend, 0); g.connect(bmp, blend, 1);
        g.connect(blend, hue); g.connect(hue, gain); g.connect(gain, smooth);
        g.connect(smooth, trails); g.connect(trails, curve); g.connect(curve, o);
        g.connect(lfo, math, 0); g.connect(bass, math, 1);
        ModRoute r1; r1.sourceNode = math; r1.targetNode = hue; r1.param = "hueShift";
        r1.amount = 90;
        ModRoute r2; r2.sourceNode = bass; r2.targetNode = gain; r2.param = "gain";
        r2.amount = 0.5;
        g.addRoute(r1); g.addRoute(r2);
        CookContext6 ctx = ctxFor(1000);
        auto cooked = cook(g, ctx);
        CHECK(cooked.ok);
        std::vector<double> base(1000 * 8, 0.0), out(1000 * 8, 0.0);
        EvalInput in; in.bass = 0.8; in.energy = 0.7; in.beatPosition = 3.25;
        cooked.cooked.evaluate(base, out, in);          // warm state
        g_allocs = 0; g_counting = true;
        cooked.cooked.evaluate(base, out, in);
        cooked.cooked.evaluateAtPhase(base, out, 0.3, in);
        g_counting = false;
        CHECK(g_allocs == 0);
        double bestMs = 1e9;
        for (int batch = 0; batch < 15; ++batch) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int f = 0; f < 20; ++f) cooked.cooked.evaluate(base, out, in);
            const auto t1 = std::chrono::steady_clock::now();
            bestMs = std::min(bestMs,
                std::chrono::duration<double, std::milli>(t1 - t0).count() / 20.0);
        }
        std::cout << "fx6 perf: " << bestMs << " ms/frame (1000 fx x 8 attrs x 12 nodes, budget "
                  << kPerfBudgetMs1000 << " ms)\n";
        CHECK(bestMs < kPerfBudgetMs1000);
        for (double v : out) CHECK(v >= 0.0 && v <= 1.0);
    }

    std::cout << "fx6 tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
