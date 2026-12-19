// LUMEN fx2 deep phaser tests.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx2/editor.cpp src/fx2/editor_c_api.cpp tests/fx2/main.cpp
//        -o /tmp/fx2_tests && /tmp/fx2_tests
#include "lumen/fx2/phaser.hpp"
#include "lumen/fx2/editor.hpp"
#include "lumen/fx2/editor_c_api.h"
#include <cstring>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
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

using namespace lumen::fx2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static std::vector<FixtureCtx> selection(std::size_t n) {
    std::vector<FixtureCtx> f(n);
    for (std::size_t i = 0; i < n; ++i) {
        f[i].fixtureId = static_cast<int>(i) + 1;
        f[i].index = i; f[i].count = n;
        f[i].x = static_cast<double>(i); f[i].y = 0;
        f[i].pixelCol = static_cast<int>(i % 10); f[i].pixelRow = static_cast<int>(i / 10);
        f[i].pixelCols = 10; f[i].pixelRows = static_cast<int>((n + 9) / 10);
    }
    return f;
}
static Phaser stepsPhaser() {
    Phaser p; p.name = "Steps"; p.mode = PhaserMode::Steps;
    PhaserStep a; a.width = 1; a.transition = 0; a.values = {{attr::Dimmer, 1.0}, {attr::Red, 1.0}};
    PhaserStep b; b.width = 1; b.transition = 0; b.values = {{attr::Dimmer, 0.0}}; // Red holds
    p.steps = {a, b};
    p.distribution.spread = 0; // all fixtures in phase
    return p;
}
static double eval1(const Phaser& p, double phase, double base = 0.0) {
    auto f = selection(1);
    std::vector<double> b(p.attributeList().size(), base), out(b.size(), -1);
    CompiledPhaser::compile(p).evaluateBatch(f, SelectionBounds::compute(f), b, out, phase);
    return out[0];
}

static void testWaveformsAndCurveEditor() {
    Waveform sine; sine.kind = WaveKind::Sine;
    CHECK_NEAR(sine.sample(0.0), 0.0, 1e-9);
    CHECK_NEAR(sine.sample(0.25), 0.5, 1e-9);
    CHECK_NEAR(sine.sample(0.5), 1.0, 1e-9);
    CHECK_NEAR(sine.sample(1.25), 0.5, 1e-9); // wraps
    Waveform pulse; pulse.kind = WaveKind::Pulse; pulse.width = 0.25;
    CHECK(pulse.sample(0.1) == 1.0 && pulse.sample(0.5) == 0.0);
    Waveform saw; saw.kind = WaveKind::SawUp; saw.width = 1.0;
    CHECK_NEAR(saw.sample(0.5), 0.5, 1e-9);
    Waveform noise; noise.kind = WaveKind::Noise; noise.seed = 7;
    CHECK(noise.sample(0.3) == noise.sample(0.3));       // deterministic
    CHECK(noise.sample(0.3) != noise.sample(0.31));
    Waveform inv = sine; inv.invert = true;
    CHECK_NEAR(inv.sample(0.0), 1.0, 1e-9);

    WaveformCurve c;
    c.setPoints({{1, 0, Interp::Linear}, {0, 0, Interp::Linear}, {0.5, 1, Interp::Smooth}});
    CHECK(c.points()[0].x == 0 && c.points()[2].x == 1); // sorted
    CHECK_NEAR(c.sample(0.25), 0.5, 1e-9);               // smoothstep midpoint
    CHECK(c.addPoint(0.75, 0.25) == 2);
    CHECK(c.movePoint(2, 0.6, 0.9));
    CHECK(c.removePoint(0));
    CHECK(!c.removePoint(99));
    WaveformCurve two; two.setPoints({{0, 0}, {1, 1}});
    CHECK(!two.removePoint(0));                          // keeps >=2
    // Bezier segment: symmetric handles -> midpoint 0.5, monotonic.
    WaveformCurve bz;
    bz.setPoints({{0, 0, Interp::Bezier, 0.42, 0, 0.58, 1}, {1, 1, Interp::Linear}});
    CHECK_NEAR(bz.sample(0.5), 0.5, 1e-6);
    CHECK(bz.sample(0.25) < 0.25 && bz.sample(0.75) > 0.75);
    // Step interp holds.
    WaveformCurve st; st.setPoints({{0, 0.2, Interp::Step}, {0.5, 0.8, Interp::Step}});
    CHECK_NEAR(st.sample(0.49), 0.2, 1e-9);
    CHECK_NEAR(st.sample(0.5), 0.8, 1e-9);
    // Preset curve approximates sine.
    auto preset = WaveformCurve::preset(WaveKind::Sine, 33);
    CHECK_NEAR(preset.sample(0.5), 1.0, 0.01);
    // Transition shaping endpoints + accel slows start.
    CHECK(shapeTransition(0, 1, 0) == 0 && shapeTransition(1, 1, 0) == 1);
    CHECK(shapeTransition(0.5, 1, 0) < 0.5);
    CHECK(shapeTransition(0.5, 0, 1) > 0.5);
    CHECK_NEAR(shapeTransition(0.3, 0, 0), 0.3, 1e-12);
}

static void testSteps() {
    Phaser p = stepsPhaser();
    CHECK(eval1(p, 0.0) == 1.0);
    CHECK(eval1(p, 0.49) == 1.0);
    CHECK(eval1(p, 0.5) == 0.0);
    CHECK(eval1(p, 0.99) == 0.0);
    // Hold: Red stays 1 in step b (attr order Dimmer,Red).
    auto f = selection(1);
    std::vector<double> base(2, 0), out(2);
    CompiledPhaser::compile(p).evaluateBatch(f, SelectionBounds::compute(f), base, out, 0.75);
    CHECK(out[0] == 0.0 && out[1] == 1.0);
    // Transition fade: halfway into step b's transition -> 0.5.
    p.steps[1].transition = 1.0;
    CHECK_NEAR(eval1(p, 0.75), 0.5, 1e-9);
    // Weighted widths: step a 3x wider.
    p = stepsPhaser(); p.steps[0].width = 3;
    CHECK(eval1(p, 0.7) == 1.0 && eval1(p, 0.8) == 0.0);
    // Curve-shaped transition.
    p = stepsPhaser(); p.steps[1].transition = 1.0; p.steps[1].useCurve = true;
    p.steps[1].curve.setPoints({{0, 0, Interp::Step}, {0.5, 1, Interp::Step}});
    CHECK(eval1(p, 0.6) == 1.0);   // curve still 0 -> holds previous
    CHECK(eval1(p, 0.9) == 0.0);
    // Size master scales around swing centre (0.5).
    p = stepsPhaser(); p.size = 0.5;
    CHECK_NEAR(eval1(p, 0.0), 0.75, 1e-9);
    CHECK_NEAR(eval1(p, 0.5), 0.25, 1e-9);
    // Validation catches bad phasers.
    Phaser bad; bad.mode = PhaserMode::Steps;
    CHECK(hasErrors(validate(bad)));
    bad.steps = {PhaserStep{}};
    bad.steps[0].width = 0; bad.steps[0].transition = 2;
    bad.steps[0].values = {{attr::Dimmer, 0}, {attr::Dimmer, 1}};
    CHECK(hasErrors(validate(bad)));
    CHECK(!hasErrors(validate(stepsPhaser())));
}

static void testDistribution() {
    auto f = selection(5);
    auto bounds = SelectionBounds::compute(f);
    Distribution d;
    CHECK_NEAR(d.normalizedFor(f[0], bounds), 0.0, 1e-9);
    CHECK_NEAR(d.normalizedFor(f[4], bounds), 1.0, 1e-9);
    d.mode = DistributionMode::Wings;
    CHECK_NEAR(d.normalizedFor(f[2], bounds), 1.0, 1e-9);
    CHECK_NEAR(d.normalizedFor(f[0], bounds), 0.0, 1e-9);
    CHECK_NEAR(d.normalizedFor(f[4], bounds), 0.0, 1e-9);
    d.mode = DistributionMode::Blocks; d.blockSize = 2;
    CHECK(d.normalizedFor(f[0], bounds) == d.normalizedFor(f[1], bounds));
    CHECK(d.normalizedFor(f[2], bounds) > d.normalizedFor(f[1], bounds));
    d.mode = DistributionMode::Groups; d.groupSize = 2;
    CHECK(d.normalizedFor(f[0], bounds) == d.normalizedFor(f[1], bounds));
    d.groupInnerSpread = 1.0;
    CHECK(d.normalizedFor(f[0], bounds) != d.normalizedFor(f[1], bounds));
    d.mode = DistributionMode::Shuffle; d.seed = 3;
    CHECK(d.normalizedFor(f[1], bounds) == d.normalizedFor(f[1], bounds));
    CHECK(d.normalizedFor(f[0], bounds) != d.normalizedFor(f[1], bounds));
    d.mode = DistributionMode::CoordinateX;
    CHECK_NEAR(d.normalizedFor(f[4], bounds), 1.0, 1e-9);
    // Coordinates independent of selection order:
    auto g = f; std::swap(g[0].x, g[4].x);
    CHECK_NEAR(d.normalizedFor(g[0], bounds), 1.0, 1e-9);
    d.mode = DistributionMode::Radial;
    CHECK(d.normalizedFor(f[2], bounds) < d.normalizedFor(f[0], bounds));
    d.mode = DistributionMode::Angular;
    CHECK(d.normalizedFor(f[4], bounds) >= 0 && d.normalizedFor(f[4], bounds) < 1);
    d.mode = DistributionMode::PixelColumn;
    CHECK_NEAR(d.normalizedFor(f[4], bounds), 4.0 / 9.0, 1e-9);
    d.mode = DistributionMode::PixelDiagonal;
    CHECK(d.normalizedFor(f[4], bounds) > d.normalizedFor(f[0], bounds));
    // Spread/offset/from-to/reverse.
    d = Distribution{}; d.spread = 2; d.offset = 0.25;
    CHECK_NEAR(d.phaseFor(f[4], bounds), 2.25, 1e-9);
    d.reverse = true;
    CHECK_NEAR(d.phaseFor(f[0], bounds), 2.25, 1e-9);
    d = Distribution{}; d.from = 0.2; d.to = 0.6;
    CHECK_NEAR(d.normalizedFor(f[4], bounds), 0.6, 1e-9);
    // Phase spread across fixtures in evaluation: chase.
    Phaser p = stepsPhaser(); p.distribution.spread = 1.0;
    auto many = selection(4);
    std::vector<double> base(8, 0), out(8);
    CompiledPhaser::compile(p).evaluateBatch(many, SelectionBounds::compute(many), base, out, 0.0);
    CHECK(out[0] == 1.0);            // fixture0 phase 0 -> step a
    CHECK(out[2 * 2] == 0.0);        // fixture2 phase 2/3 -> step b
}

static void testMasksBlendRelative() {
    Phaser p = stepsPhaser();
    auto f = selection(4);
    std::vector<double> base(8, 0.3), out(8, -1);
    auto run = [&](double phase = 0.0) {
        CompiledPhaser::compile(p).evaluateBatch(f, SelectionBounds::compute(f), base, out, phase);
    };
    p.mask.fixtures = FixtureMaskMode::Odd; run();
    CHECK(out[0] == 1.0 && out[2] == 0.3 && out[4] == 1.0 && out[6] == 0.3);
    p.mask.fixtures = FixtureMaskMode::EveryN; p.mask.everyN = 3; p.mask.everyOffset = 1; run();
    CHECK(out[0] == 0.3 && out[2] == 1.0 && out[4] == 0.3);
    p.mask.fixtures = FixtureMaskMode::ExplicitIds; p.mask.explicitIds = {4, 2}; run();
    CHECK(out[0] == 0.3 && out[2] == 1.0 && out[6] == 1.0);
    p.mask = Mask{}; p.mask.allAttributes = false; p.mask.attributes = {attr::Red}; run();
    CHECK(out[0] == 0.3 && out[1] == 1.0); // dimmer masked, red passes
    p.mask = Mask{}; p.mask.valueGate = true; p.mask.gateMin = 0.5; run();
    CHECK(out[0] == 0.3);                  // base below gate -> untouched
    p.mask = Mask{}; p.mask.phaseWindow = true; p.mask.phaseBegin = 0.8; p.mask.phaseEnd = 0.2;
    run(0.0); CHECK(out[0] == 1.0);        // wrap window includes 0
    run(0.5); CHECK(out[0] == 0.3);        // outside window

    // Blend modes (absolute candidate 1.0 at phase 0, base 0.3).
    p = stepsPhaser();
    auto blendVal = [&](BlendMode b, double phase = 0.0, double baseV = 0.3) {
        p.blend = b; return eval1(p, phase, baseV);
    };
    CHECK_NEAR(blendVal(BlendMode::Replace), 1.0, 1e-9);
    CHECK_NEAR(blendVal(BlendMode::Htp, 0.5), 0.3, 1e-9);   // candidate 0 < base
    CHECK_NEAR(blendVal(BlendMode::Min), 0.3, 1e-9);
    CHECK_NEAR(blendVal(BlendMode::Add), 0.8, 1e-9);        // 0.3 + (1-0.5)
    CHECK_NEAR(blendVal(BlendMode::Subtract, 0.5), 0.8, 1e-9);
    CHECK_NEAR(blendVal(BlendMode::Multiply), 0.3, 1e-9);
    CHECK_NEAR(blendVal(BlendMode::Screen), 1.0, 1e-9);
    // Relative: step values are deltas.
    p = stepsPhaser(); p.valueMode = ValueMode::Relative;
    p.steps[0].values = {{attr::Dimmer, 0.25}};
    p.steps[1].values = {{attr::Dimmer, -0.25}};
    CHECK_NEAR(eval1(p, 0.0, 0.5), 0.75, 1e-9);
    CHECK_NEAR(eval1(p, 0.5, 0.5), 0.25, 1e-9);
    p.valueMode = ValueMode::RelativePercent;
    CHECK_NEAR(eval1(p, 0.0, 0.5), 0.625, 1e-9);
    // Stopped phaser passes base through.
    p.running = false;
    CHECK_NEAR(eval1(p, 0.0, 0.42), 0.42, 1e-9);
}

static void testSpeedTapClock() {
    TapTempo tap;
    CHECK(tap.bpm() == 0);
    tap.tap(0.0); tap.tap(0.5); tap.tap(1.0); tap.tap(1.5);
    CHECK_NEAR(tap.bpm(), 120.0, 1e-9);
    tap.tap(10.0); // timeout restarts
    CHECK(tap.tapCount() == 1 && tap.bpm() == 0);
    SpeedMaster master; master.id = 1; master.bpm = 128;
    Phaser p; p.beatsPerCycle = 4; p.speedMasterId = 1;
    CHECK_NEAR(resolveHz(p, std::span<const SpeedMaster>(&master, 1)), 128.0 / 60 / 4, 1e-9);
    master.multiplier = 2;
    CHECK_NEAR(resolveHz(p, std::span<const SpeedMaster>(&master, 1)), 256.0 / 60 / 4, 1e-9);
    master.paused = true;
    CHECK(resolveHz(p, std::span<const SpeedMaster>(&master, 1)) == 0);
    master.paused = false; master.multiplier = 1;
    master.applyTap(0); master.applyTap(0.6); master.applyTap(1.2);
    CHECK_NEAR(master.bpm, 100.0, 1e-9);
    Phaser hz; hz.speedHz = 2; hz.rate = 0.5; hz.reverse = true;
    CHECK_NEAR(resolveHz(hz, {}), -1.0, 1e-9);
    PhaserClock clock;
    clock.advance(0.25, 2.0); CHECK_NEAR(clock.phase, 0.5, 1e-9);
    clock.advance(0.5, 2.0);  CHECK_NEAR(clock.phase, 0.5, 1e-9); // wrapped full cycle
    // Frame-rate independence: 60 small steps == 1 big step.
    PhaserClock a, b;
    for (int i = 0; i < 60; ++i) a.advance(1.0 / 60, 0.7);
    b.advance(1.0, 0.7);
    CHECK_NEAR(a.phase, b.phase, 1e-9);
    CHECK_NEAR(PhaserClock::phaseAtTime(2.5, 0.4), 0.0, 1e-9);
}

static void testSerializationPoolHistory() {
    Phaser p = stepsPhaser();
    p.name = "My Phaser"; p.blend = BlendMode::Htp; p.valueMode = ValueMode::Relative;
    p.distribution.mode = DistributionMode::Wings; p.distribution.spread = 1.5;
    p.mask.fixtures = FixtureMaskMode::EveryN; p.mask.everyN = 3;
    p.steps[0].useCurve = true;
    p.steps[0].curve.setPoints({{0, 0, Interp::Bezier, 0.2, 0.1, 0.8, 0.9}, {1, 1}});
    AttributeTrack t; t.attribute = attr::Pan; t.low = -0.2; t.high = 0.2;
    t.wave.kind = WaveKind::Custom; t.wave.curve = WaveformCurve::preset(WaveKind::Triangle, 9);
    p.tracks = {t};
    Phaser q;
    std::string err;
    CHECK(fromText(toText(p), q, &err));
    CHECK(q.name == "My Phaser" && q.blend == BlendMode::Htp);
    CHECK(q.distribution.mode == DistributionMode::Wings);
    CHECK_NEAR(q.distribution.spread, 1.5, 1e-12);
    CHECK(q.steps.size() == 2 && q.steps[0].useCurve);
    CHECK(q.steps[0].curve.points().size() == 2);
    CHECK(q.tracks.size() == 1 && q.tracks[0].wave.curve.points().size() == 9);
    CHECK(!fromText("garbage", q, &err) && !err.empty());

    PresetPool pool = PresetPool::factory();
    CHECK(pool.size() >= 7);
    CHECK(pool.recallByName("Rainbow") != nullptr);
    CHECK(!pool.search("color").empty());
    CHECK(!pool.byTag("movement").empty());
    const std::size_t before = pool.size();
    Preset custom; custom.name = "Custom"; custom.tags = {"mine"}; custom.phaser = stepsPhaser();
    const int id = pool.store(custom);
    CHECK(pool.size() == before + 1 && pool.recall(id) != nullptr);
    pool.store(custom); // overwrite same name
    CHECK(pool.size() == before + 1);
    PresetPool pool2;
    CHECK(pool2.importText(pool.exportText(), &err) == static_cast<int>(pool.size()));
    CHECK(pool2.recallByName("Custom") != nullptr);
    CHECK(pool.remove(id) && pool.recall(id) == nullptr);
    CHECK(!pool.remove(99999));

    PhaserHistory hist;
    Phaser cur = stepsPhaser(); cur.name = "A";
    hist.push(cur); cur.name = "B";
    CHECK(hist.undo(cur) && cur.name == "A");
    CHECK(hist.redo(cur) && cur.name == "B");
    CHECK(hist.undo(cur) && !hist.undo(cur));
}

static void testAiHooks() {
    AiContext ctx; ctx.intent = "slow rainbow"; ctx.bpm = 100; ctx.energy = 0.3;
    Suggestion s = suggest(ctx);
    CHECK(s.phaser.tracks.size() == 3);
    CHECK(s.confidence > 0.5 && !s.rationale.empty());
    CHECK(s.phaser.beatsPerCycle > 4); // slowed
    ctx.intent = "circle movement"; ctx.energy = 0.9;
    s = suggest(ctx);
    CHECK(s.phaser.valueMode == ValueMode::Relative && s.phaser.tracks.size() == 2);
    ctx.intent = "hard chase"; ctx.fixtureCount = 12;
    s = suggest(ctx);
    CHECK(s.phaser.mode == PhaserMode::Steps && s.phaser.distribution.spread >= 6);
    ctx.intent = "stage sweep"; ctx.hasCoordinates = true;
    s = suggest(ctx);
    CHECK(s.phaser.distribution.mode == DistributionMode::CoordinateX);
    // Teach bias moves confidence.
    TeachLog teach;
    const double baseConf = suggest(ctx).confidence;
    teach.record(true); teach.record(true);
    CHECK(suggest(ctx, &teach).confidence > baseConf);
    teach.record(false); teach.record(false); teach.record(false);
    CHECK(suggest(ctx, &teach).confidence < baseConf);
    // Preview stats + frames.
    auto f = selection(8);
    Phaser wave; wave.mode = PhaserMode::Waveform;
    AttributeTrack t; t.attribute = attr::Dimmer; t.low = 0; t.high = 1;
    wave.tracks = {t};
    std::vector<double> base(8, 0), frames(16 * 8, -1);
    std::vector<AttrStats> stats;
    CHECK(preview(wave, f, base, 16, stats, frames));
    CHECK(stats.size() == 1 && stats[0].max > 0.95 && stats[0].min < 0.05);
    CHECK_NEAR(stats[0].mean, 0.5, 0.05);
    CHECK(frames[0] >= 0);
    Phaser invalid; invalid.mode = PhaserMode::Steps; // no steps
    CHECK(!preview(invalid, f, base, 4, stats));
    // Apply: valid swaps + undoable; invalid leaves current untouched.
    Phaser cur = stepsPhaser(); cur.name = "Before";
    PhaserHistory hist;
    Suggestion good; good.phaser = wave; good.phaser.name = "After";
    CHECK(applySuggestion(cur, good, hist).ok && cur.name == "After");
    CHECK(hist.undo(cur) && cur.name == "Before");
    Suggestion bad; bad.phaser = invalid;
    CHECK(!applySuggestion(cur, bad, hist).ok && cur.name == "Before");
    CHECK(explain(wave).find("DIMMER") != std::string::npos);
}

static void testPerf1000() {
    // 1000 fixtures x 4 attributes, steps mode with transitions + distribution.
    Phaser p; p.name = "Bench"; p.mode = PhaserMode::Steps;
    for (int i = 0; i < 4; ++i) {
        PhaserStep s; s.width = 1; s.transition = 0.8; s.accel = 0.5; s.decel = 0.5;
        s.values = {{attr::Dimmer, i % 2 ? 1.0 : 0.0}, {attr::Red, i / 3.0},
                    {attr::Green, 1 - i / 3.0}, {attr::Pan, 0.25 * i}};
        p.steps.push_back(s);
    }
    p.distribution.mode = DistributionMode::CoordinateX; p.distribution.spread = 2;
    auto fixtures = selection(1000);
    const auto bounds = SelectionBounds::compute(fixtures);
    const auto compiled = CompiledPhaser::compile(p);
    CHECK(compiled.attributeCount() == 4);
    std::vector<double> base(4000, 0.5), out(4000, 0);
    compiled.evaluateBatch(fixtures, bounds, base, out, 0.13); // warm-up
    g_allocs = 0; g_counting = true;
    for (int i = 0; i < 100; ++i)
        compiled.evaluateBatch(fixtures, bounds, base, out, i * 0.01);
    g_counting = false;
    CHECK(g_allocs == 0); // allocation-free evaluation
    constexpr int kFrames = 2000;
    const auto t0 = std::chrono::steady_clock::now();
    double sink = 0;
    for (int i = 0; i < kFrames; ++i) {
        compiled.evaluateBatch(fixtures, bounds, base, out, i * 0.001);
        sink += out[static_cast<std::size_t>(i) % out.size()];
    }
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0).count() / kFrames;
    std::cout << "fx2 bench: 1000 fixtures x 4 attrs = " << ms << " ms/frame (budget "
              << kPerfBudgetMs1000 << " ms), sink=" << sink << "\n";
    CHECK(ms < kPerfBudgetMs1000);
    // Waveform mode benchmark sanity (same budget).
    Phaser w; w.mode = PhaserMode::Waveform;
    for (AttributeId a : {attr::Dimmer, attr::Red, attr::Green, attr::Blue}) {
        AttributeTrack t; t.attribute = a; t.low = 0; t.high = 1; t.phaseShift = a * 0.1;
        w.tracks.push_back(t);
    }
    const auto cw = CompiledPhaser::compile(w);
    const auto t1 = std::chrono::steady_clock::now();
    for (int i = 0; i < kFrames; ++i) cw.evaluateBatch(fixtures, bounds, base, out, i * 0.001);
    const double msW = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - t1).count() / kFrames;
    std::cout << "fx2 bench waveform: " << msW << " ms/frame\n";
    CHECK(msW < kPerfBudgetMs1000);
}

// ---- S14.01 editor wired to engine + M6.08 audio-reactive modulation ----
static void testEditorE2e() {
    using namespace lumen::fx2::editor;
    auto sel = selection(16);
    std::vector<PatchEntry> patch;
    for (int i = 0; i < 16; ++i) {
        PatchEntry pe; pe.fixtureId = i + 1; pe.universe = 0; pe.startChannel = 1 + i * 8;
        pe.channels = {{attr::Dimmer, 0, false}, {attr::Pan, 1, true}};
        patch.push_back(pe);
    }
    EffectEditor ed(sel, patch, 1);
    Phaser d; d.name = "E2E"; d.mode = PhaserMode::Waveform; d.speedHz = 0.5; d.size = 1.0;
    AttributeTrack t; t.attribute = attr::Dimmer; t.low = 0; t.high = 1; t.wave.kind = WaveKind::Sine;
    d.tracks.push_back(t);
    AttributeTrack pan; pan.attribute = attr::Pan; pan.low = 0.25; pan.high = 0.75;
    pan.wave.kind = WaveKind::Triangle;
    d.tracks.push_back(pan);
    ed.createEffect(d);
    CHECK(ed.dirty() && !ed.hasApplied() && !ed.canUndo());
    // Preview: draft renders into patched DMX bytes, phase spread visible.
    std::vector<double> vals;
    auto snap0 = ed.renderDraftAt(0.25, &vals);
    CHECK(vals.size() == 32);
    CHECK(snap0.activeChannels() > 0);
    CHECK(snap0.at(0, 1) == static_cast<std::uint8_t>(std::lround(vals[0] * 255)));
    CHECK(snap0.diffCount(ed.renderDraftAt(0.75)) > 0); // phase moves output
    // Live param edit -> snapshot changes immediately (size 1 -> 0.2).
    CHECK(ed.edit(EditIntent::size(0.2)).ok);
    CHECK(ed.draft().size == 0.2 && ed.dirty());
    CHECK(ed.renderDraftAt(0.25).diffCount(snap0) > 0);
    // Invalid edit is atomic: draft untouched.
    CHECK(!ed.edit(EditIntent::trackBounds(9, 0, 1)).ok);
    CHECK(ed.draft().size == 0.2 && ed.draft().tracks.size() == 2);
    CHECK(!ed.edit(EditIntent::speedHz(-5)).ok); CHECK(ed.draft().speedHz == 0.5);
    // Gesture coalescing: 20 slider edits = one undo step.
    ed.beginGesture();
    for (int i = 0; i < 20; ++i) CHECK(ed.edit(EditIntent::size(0.2 + i * 0.01)).ok);
    ed.endGesture();
    CHECK(ed.undo()); CHECK_NEAR(ed.draft().size, 0.2, 1e-9);
    CHECK(ed.redo()); CHECK_NEAR(ed.draft().size, 0.39, 1e-9);
    // Apply -> applied snapshot equals draft; discard restores after edit.
    CHECK(ed.apply().ok);
    CHECK(ed.hasApplied() && !ed.dirty());
    CHECK(ed.renderApplied().diffCount(ed.renderDraft()) == 0);
    CHECK(ed.edit(EditIntent::size(1.5)).ok && ed.dirty());
    CHECK(ed.renderApplied().diffCount(ed.renderDraft()) > 0);
    ed.discardDraft();
    CHECK_NEAR(ed.draft().size, 0.39, 1e-9); CHECK(!ed.dirty());
    CHECK(ed.undo()); CHECK_NEAR(ed.draft().size, 1.5, 1e-9); // discard undoable
    CHECK(ed.undo()); CHECK_NEAR(ed.draft().size, 0.39, 1e-9);
    // Selection edit: duplicate rejected, remove works.
    FixtureCtx extra; extra.fixtureId = 1;
    CHECK(!ed.addToSelection(extra));
    CHECK(ed.removeFromSelection(16));
    CHECK(ed.selection().size() == 15);
    // Clock: advance moves phase by speed*dt.
    ed.restartPhase(); ed.advance(0.5);
    CHECK_NEAR(ed.phase(), 0.25, 1e-9);
    // --- M6.08: simulated stream deterministic + modulation non-destructive
    SimulatedFeatureStream sim(7, 124.0);
    CHECK(sim.at(1.234).bass == sim.at(1.234).bass);
    CHECK(sim.render(0, 0.05, 40).size() == 40);
    EditIntent route; route.kind = EditKind::AddModRoute;
    route.route.source = ModSource::Bass; route.route.target = ModTarget::Size;
    route.route.depth = 0.8; route.route.attack = 1.0; route.route.release = 0.2;
    CHECK(ed.edit(route).ok);
    CHECK(ed.modRoutes().size() == 1);
    AudioFeatures loud; loud.bass = 1; loud.rms = 0.9; loud.onset = 0;
    auto mp = ed.processAudio(loud, 1.0 / 60);
    CHECK(mp.size > ed.draft().size);                    // bass pumps size up
    CHECK_NEAR(ed.draft().size, 0.39, 1e-9);            // draft never rewritten
    CHECK(ed.renderModulated().diffCount(ed.renderDraft()) > 0);
    AudioFeatures quiet;                                 // all zero
    for (int i = 0; i < 60; ++i) mp = ed.processAudio(quiet, 1.0 / 60);
    CHECK_NEAR(mp.size, ed.draft().size, 0.02);          // release settles back
    // Determinism: identical stream+dt => identical snapshots.
    EffectEditor a(sel, patch, 1), b(sel, patch, 1);
    a.createEffect(d); b.createEffect(d);
    a.edit(route); b.edit(route);
    for (int i = 0; i < 120; ++i) {
        auto f = sim.at(i * 0.016);
        a.processAudio(f, 0.016); b.processAudio(f, 0.016);
        a.advance(0.016); b.advance(0.016);
    }
    CHECK(a.renderModulated().hash() == b.renderModulated().hash());
    CHECK(a.renderModulated().diffCount(a.renderDraft()) > 0);
    // Onset retrigger + AI route suggestion/preview/apply (undoable).
    auto sug = ed.aiSuggestRoutes("bass pump with flash restart");
    CHECK(!sug.routes.empty() && sug.confidence > 0.4);
    auto prev = ed.aiPreviewRoutes(sug, loud);
    CHECK(prev.hashBefore != prev.hashAfter);
    const std::size_t routesBefore = ed.modRoutes().size();
    CHECK(ed.aiApplyRoutes(sug).ok);
    CHECK(ed.modRoutes().size() > routesBefore);
    CHECK(ed.undo()); CHECK(ed.modRoutes().size() == routesBefore);
    CHECK(!ed.aiExplain().empty() && !ed.aiRead().empty());
    // Perf: render+snapshot 1000 fixtures within editor budget.
    std::vector<PatchEntry> bigPatch;
    for (int i = 0; i < 1000; ++i) {
        PatchEntry pe; pe.fixtureId = i + 1; pe.universe = (i * 8) / 512;
        pe.startChannel = (i * 8) % 512 + 1;
        pe.channels = {{attr::Dimmer, 0, false}};
        bigPatch.push_back(pe);
    }
    EffectEditor big(selection(1000), bigPatch, 16);
    big.createEffect(d);
    const auto t0 = std::chrono::steady_clock::now();
    std::uint64_t sink = 0;
    for (int i = 0; i < 200; ++i) { big.advance(0.016); sink += big.renderDraft().hash() & 1; }
    const double ms = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - t0).count() / 200;
    std::cout << "fx2 editor bench: render+snapshot 1000 fixtures = " << ms
              << " ms/frame (budget " << kEditorPerfBudgetMs1000 << "), sink=" << sink << "\n";
    CHECK(ms < kEditorPerfBudgetMs1000);
}


// ---- CP379 grid phase: progtools phase-x rows consumed by the editor ----
static void testGridPhase() {
    using namespace lumen::fx2::editor;
    auto sel = selection(16);
    std::vector<PatchEntry> patch;
    for (int i = 0; i < 16; ++i) {
        PatchEntry pe; pe.fixtureId = i + 1; pe.universe = 0;
        pe.startChannel = 1 + i * 8;
        pe.channels = {{attr::Dimmer, 0, false}};
        patch.push_back(pe);
    }
    EffectEditor ed(sel, patch, 1);
    Phaser d; d.name = "Grid"; d.mode = PhaserMode::Waveform;
    d.speedHz = 0.5; d.size = 1.0;
    AttributeTrack t; t.attribute = attr::Dimmer; t.low = 0; t.high = 1;
    t.wave.kind = WaveKind::Sine;
    d.tracks.push_back(t);
    ed.createEffect(d);
    CHECK(!ed.gridPhaseActive() && ed.gridPhaseCount() == 0);
    CHECK(!ed.clearGridPhases().ok);  // refused when not active
    // Wings pattern from progtools phase-x: symmetric x = same degrees.
    const std::vector<GridPhase> rows = {
        {301, 0, 0.0, 0.0}, {302, 180, 0.5, 0.5}, {303, 0, 1.0, 1.0},
        {304, 0, 1.0, 0.0}, {305, 180, 0.5, 0.5}, {306, 0, 0.0, 1.0}};
    std::vector<PatchEntry> gpatch;
    for (int i = 0; i < 6; ++i) {
        PatchEntry pe; pe.fixtureId = 301 + i; pe.universe = 0;
        pe.startChannel = 1 + i * 8;
        pe.channels = {{attr::Dimmer, 0, false}};
        gpatch.push_back(pe);
    }
    CHECK(ed.applyGridPhases(rows, gpatch).ok);
    CHECK(ed.gridPhaseActive() && ed.gridPhaseCount() == 6);
    CHECK(ed.selection().size() == 6 && ed.selection()[0].fixtureId == 301);
    CHECK_NEAR(ed.selection()[0].explicitPhase, 0.0, 1e-9);
    CHECK_NEAR(ed.selection()[1].explicitPhase, 0.5, 1e-9);
    CHECK(ed.draft().distribution.spread == 1.0 && ed.dirty());
    std::vector<double> vals;
    auto snap = ed.renderDraftAt(0.0, &vals);
    CHECK(vals.size() == 6);
    CHECK_NEAR(vals[0], vals[2], 1e-9);        // wings share the phase
    CHECK(std::abs(vals[0] - vals[1]) > 0.5);  // 0deg vs 180deg differ
    CHECK(snap.activeChannels() > 0);          // adopted patch renders
    // Atomic refusals leave selection/draft untouched.
    const std::vector<GridPhase> dup = {{301, 0, 0, 0}, {301, 90, 1, 1}};
    CHECK(!ed.applyGridPhases(dup, {}).ok);
    const std::vector<GridPhase> badx = {{401, 0, 1.5, 0}};
    CHECK(!ed.applyGridPhases(badx, {}).ok);
    CHECK(!ed.applyGridPhases({}, {}).ok);
    CHECK(ed.selection().size() == 6 && ed.gridPhaseActive());
    // Spread scales the grid degrees (0 = unison), mode preserved.
    EditIntent sp; sp.kind = EditKind::SetDistribution;
    sp.distribution = DistributionMode::Explicit; sp.a = 0.0; sp.b = 0.0;
    CHECK(ed.edit(sp).ok);
    (void)ed.renderDraftAt(0.0, &vals);
    for (double v : vals) CHECK_NEAR(v, vals[0], 1e-9);
    CHECK(ed.undo());  // spread back to 1
    CHECK(ed.draft().distribution.spread == 1.0 && ed.gridPhaseActive());
    // Undo of the grid send restores selection/patch/mode; redo reapplies.
    CHECK(ed.undo());
    CHECK(!ed.gridPhaseActive() && ed.selection().size() == 16);
    CHECK(ed.selection()[0].fixtureId == 1);
    CHECK(ed.redo());
    CHECK(ed.gridPhaseActive() && ed.selection().size() == 6);
    // Clear keeps the adopted selection, back to order distribution.
    CHECK(ed.clearGridPhases().ok);
    CHECK(!ed.gridPhaseActive() && ed.selection().size() == 6);
    CHECK(ed.selection()[0].explicitPhase == 0.0);
    CHECK(ed.undo() && ed.gridPhaseActive());  // clear undoable
    // C ABI staging: commit consumes, bad row refuses atomically.
    // CP384: without a bound real patch the grid commit is refused
    // (no sequential demo addresses invented); after binding the real
    // patch (301..306 on U2 @101+12i, dimmer offset 4) it consumes.
    LumenFxEditor* e = lumen_fx_editor_create_demo(16);
    CHECK(e != nullptr);
    CHECK(lumen_fx_editor_commit_grid_phases(e) == 0);  // no staging
    CHECK(lumen_fx_editor_begin_grid_phases(e) == 1);
    for (const auto& r : rows)
        CHECK(lumen_fx_editor_add_grid_phase(
                  e, r.fixtureId, r.phaseDeg, r.gridX, r.gridY) == 1);
    CHECK(lumen_fx_editor_commit_grid_phases(e) == 0);  // patch not bound
    CHECK(lumen_fx_editor_begin_patch_bind(e) == 1);
    for (int i = 0; i < 6; ++i) {
        CHECK(lumen_fx_editor_add_patch_entry(e, 301 + i, 1, 101 + i * 12) == 1);
        CHECK(lumen_fx_editor_add_patch_channel(e, 301 + i, attr::Dimmer, 4, 0) == 1);
    }
    CHECK(lumen_fx_editor_commit_patch_only(e) == 1);
    CHECK(lumen_fx_editor_begin_grid_phases(e) == 1);
    for (const auto& r : rows)
        CHECK(lumen_fx_editor_add_grid_phase(
                  e, r.fixtureId, r.phaseDeg, r.gridX, r.gridY) == 1);
    CHECK(lumen_fx_editor_commit_grid_phases(e) == 1);
    char buf[8192];
    CHECK(lumen_fx_editor_state_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"distribution\":\"explicit-grid\"") != nullptr);
    CHECK(std::strstr(buf, "\"gridPhaseCount\":6") != nullptr);
    CHECK(std::strstr(buf, "\"fixture\":301") != nullptr);
    CHECK(std::strstr(buf, "\"patchBound\":true") != nullptr);
    CHECK(std::strstr(buf, "\"selectionIds\":[301,302,303,304,305,306]") != nullptr);
    CHECK(std::strstr(buf, "\"universe\":2,\"address\":101") != nullptr);
    std::uint8_t s512[512]; double v6[6];
    CHECK(lumen_fx_editor_render(e, 0, s512, v6, 6) > 0);
    // Real address: fixture 301 dimmer byte lives on U2 @101+4=105,
    // universe 1 stays dark (no sequential demo patch on U1).
    std::uint8_t u1[512], u2[512];
    CHECK(lumen_fx_editor_render_universe(e, 0, 0, u1) > 0);
    CHECK(lumen_fx_editor_render_universe(e, 0, 1, u2) > 0);
    int u1Active = 0; for (std::uint8_t b : u1) if (b) ++u1Active;
    CHECK(u1Active == 0);
    CHECK(u2[104] == static_cast<std::uint8_t>(std::lround(v6[0] * 255.0)));
    CHECK(lumen_fx_editor_begin_grid_phases(e) == 1);
    CHECK(lumen_fx_editor_add_grid_phase(e, 0, 0, -1, -1) == 1);
    CHECK(lumen_fx_editor_commit_grid_phases(e) == 0);  // refused
    CHECK(lumen_fx_editor_state_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"gridPhaseCount\":6") != nullptr);  // kept
    CHECK(lumen_fx_editor_clear_grid_phases(e) == 1);
    CHECK(lumen_fx_editor_state_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"gridPhaseCount\":0") != nullptr);
    lumen_fx_editor_destroy(e);
}

// ---- CP384: real patch / Programmer selection binding ----
static void testPatchBind() {
    using namespace lumen::fx2::editor;
    EffectEditor ed(selection(16), {}, 1);
    Phaser d; d.name = "Bind"; d.mode = PhaserMode::Waveform;
    d.speedHz = 0.5; d.size = 1.0;
    AttributeTrack t; t.attribute = attr::Dimmer; t.low = 0; t.high = 1;
    t.wave.kind = WaveKind::Sine;
    d.tracks.push_back(t);
    ed.createEffect(d);
    CHECK(!ed.patchBound());
    // Real rig patch shape: dimmers 1..6 U1@1.., washes 11..14
    // U1@101+5i, spots 21..24 U2@1+11i (pan/tilt 16-bit, dimmer +4).
    std::vector<PatchEntry> rig;
    for (int i = 0; i < 6; ++i)
        rig.push_back({1 + i, 0, 1 + i, {{attr::Dimmer, 0, false}}});
    for (int i = 0; i < 4; ++i)
        rig.push_back({11 + i, 0, 101 + i * 5,
                       {{attr::Dimmer, 0, false}, {attr::Red, 1, false}}});
    for (int i = 0; i < 4; ++i)
        rig.push_back({21 + i, 1, 1 + i * 11,
                       {{attr::Pan, 0, true}, {attr::Tilt, 2, true},
                        {attr::Dimmer, 4, false}}});
    // Programmer selection = spots, in programmer order.
    std::vector<FixtureCtx> sel;
    for (int i = 0; i < 4; ++i) {
        FixtureCtx f; f.fixtureId = 21 + i;
        f.x = i / 3.0; f.y = 0.5; sel.push_back(f);
    }
    CHECK(ed.bindSelection(sel, rig).ok);
    CHECK(ed.patchBound() && ed.selection().size() == 4);
    CHECK(ed.selection()[0].fixtureId == 21 && ed.selectionPatchedCount() == 4);
    CHECK(ed.universes() == 2);
    std::vector<double> vals;
    auto snap = ed.renderDraftAt(0.25, &vals);  // sine peak-ish
    CHECK(snap.universes() == 2);
    CHECK(snap.at(1, 1 + 4) > 0);        // spot 21 dimmer U2@5
    CHECK(snap.at(0, 5) == 0);            // nothing invented on U1
    CHECK(snap.at(1, 1 + 33 + 4) > 0);   // spot 24 dimmer U2@38
    // Atomic refusals: unpatched selection id, duplicate patch entry,
    // address/channel overflow, duplicate selection id, empty.
    std::vector<FixtureCtx> badSel = sel;
    badSel[0].fixtureId = 99;
    CHECK(!ed.bindSelection(badSel, rig).ok);
    auto dupPatch = rig; dupPatch.push_back(rig[0]);
    CHECK(!ed.bindSelection(sel, dupPatch).ok);
    auto overPatch = rig; overPatch[10].startChannel = 510;  // dimmer +4 > 512
    CHECK(!ed.bindSelection(sel, overPatch).ok);
    auto dupSel = sel; dupSel[1].fixtureId = 21;
    CHECK(!ed.bindSelection(dupSel, rig).ok);
    CHECK(!ed.bindSelection({}, rig).ok);
    CHECK(!ed.bindPatch({}).ok);
    CHECK(ed.selection().size() == 4 && ed.selection()[0].fixtureId == 21);
    // Grid send after bind filters the bound patch; unpatched id refused.
    const std::vector<GridPhase> rows = {
        {21, 0, 0, 0}, {22, 180, 0.33, 0}, {23, 0, 0.66, 0}, {24, 180, 1, 0}};
    CHECK(ed.applyGridPhases(rows, rig).ok);
    CHECK(ed.gridPhaseActive() && ed.patch().size() == rig.size());
    const std::vector<GridPhase> stray = {{101, 0, 0, 0}};
    CHECK(!ed.applyGridPhases(stray, rig).ok);
    CHECK(ed.gridPhaseCount() == 4);
    // Undo grid, then undo bind: back to the unbound demo selection.
    CHECK(ed.undo() && !ed.gridPhaseActive() && ed.patchBound());
    CHECK(ed.undo() && !ed.patchBound() && ed.selection().size() == 16);
    CHECK(ed.redo() && ed.patchBound() && ed.selection().size() == 4);
}

// ---- C ABI: the exact boundary the PySide/QML app binds to ----
static void testEditorCApi() {
    LumenFxEditor* e = lumen_fx_editor_create_demo(16);
    CHECK(e != nullptr);
    std::uint8_t snap[512]; double vals[16];
    CHECK(lumen_fx_editor_render(e, 0, snap, vals, 16) > 0);
    const std::uint8_t before = snap[0];
    CHECK(lumen_fx_editor_edit(e, 0, 0.1, 0, 0) == 1);          // size
    lumen_fx_editor_advance(e, 0.5);
    CHECK(lumen_fx_editor_render(e, 0, snap, vals, 16) >= 0);
    CHECK(snap[0] != before || vals[0] < 0.6);                   // live edit visible
    CHECK(lumen_fx_editor_edit(e, 4, 0, 1, 99) == 0);            // bad track rejected
    char buf[4096];
    CHECK(lumen_fx_editor_last_error(e, buf, sizeof buf) > 0);
    CHECK(lumen_fx_editor_apply(e) == 1);
    CHECK(lumen_fx_editor_state_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"applied\":true") != nullptr);
    CHECK(std::strstr(buf, "\"dirty\":false") != nullptr);
    CHECK(lumen_fx_editor_undo(e) == 1);
    CHECK(lumen_fx_editor_state_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"dirty\":true") != nullptr);
    // Audio-reactive through the ABI: bass->size route + loud frame.
    CHECK(lumen_fx_editor_edit(e, 9, 0.8, 0, 2) == 1);
    lumen_fx_editor_process_audio(e, 0.9, 1.0, 0.5, 0.5, 0.0, 0.016);
    std::uint8_t mod[512], draft[512];
    lumen_fx_editor_render(e, 2, mod, nullptr, 0);
    lumen_fx_editor_render(e, 0, draft, nullptr, 0);
    CHECK(std::memcmp(mod, draft, 512) != 0);
    lumen_fx_editor_process_audio_sim(e, 0.0, 0.016);            // simulated stream
    CHECK(lumen_fx_editor_create_effect(e, "Nuovo", 4, 1.0, 1.0, 0.5) == 1);
    CHECK(lumen_fx_editor_state_json(e, buf, sizeof buf) > 0);
    CHECK(std::strstr(buf, "\"wave\":4") != nullptr);
    lumen_fx_editor_destroy(e);
    lumen_fx_editor_destroy(nullptr);
}

int main() {
    testWaveformsAndCurveEditor();
    testSteps();
    testDistribution();
    testMasksBlendRelative();
    testSpeedTapClock();
    testSerializationPoolHistory();
    testAiHooks();
    testPerf1000();
    testEditorE2e();
    testGridPhase();
    testPatchBind();
    testEditorCApi();
    std::cout << "fx2 tests: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}
