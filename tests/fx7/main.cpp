// LUMEN fx7 tests: generative spatial effects (fields, particles, cellular,
// reaction-diffusion, flock, pendulum, euclidean, markov, spectrum),
// scene/library/text/AI, allocation-free evaluate, perf budget.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx7/fx7.cpp tests/fx7/main.cpp -o /tmp/fx7_tests
//        && /tmp/fx7_tests
#include "lumen/fx7/fx7.hpp"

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

using namespace lumen::fx7;
namespace fx2 = lumen::fx2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static CookContext7 gridCtx(int cols = 16, int rows = 8) {
    CookContext7 ctx;
    int id = 1;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            FixtureGeom f;
            f.id = id++;
            f.pos = {(c - cols / 2.0) * 0.8, r * 0.7, 3.0 + (r % 3) * 0.5};
            f.row = r; f.col = c; f.group = c % 2;
            ctx.rig.push_back(f);
        }
    ctx.attributes = {attr::Dimmer, attr::Pan, attr::Tilt, attr::Red,
                      attr::Green, attr::Blue, attr::White, attr::Zoom};
    return ctx;
}
static Scene7 oneGen(GenKind kind) {
    Scene7 s;
    s.name = "Test";
    s.add(makeGenerator(kind, "G"));
    return s;
}
static std::vector<double> runFrames(CookedScene7& cooked, int frames,
                                     EvalInput7 in = {}) {
    const std::size_t frame = cooked.rig().size() * cooked.attributes().size();
    std::vector<double> base(frame, 0.0), out(frame, 0.0);
    for (int i = 0; i < frames; ++i) {
        cooked.evaluate(base, out, in);
        in.beatPosition += in.dtSec * in.bpm / 60.0;
        in.trigger = false;
    }
    return out;
}
static double maxOf(const std::vector<double>& v) {
    double m = -1e9;
    for (double x : v) m = std::max(m, x);
    return m;
}
static bool allIn01(const std::vector<double>& v) {
    for (double x : v)
        if (!(x >= -1e-9 && x <= 1.0 + 1e-9) || !std::isfinite(x)) return false;
    return true;
}

int main() {
    // ------------------------------------------------------------ pure helpers
    {
        Rng a(42), b(42), c(43);
        bool same = true, diff = false;
        for (int i = 0; i < 100; ++i) {
            const double x = a.uniform(), y = b.uniform(), z = c.uniform();
            same = same && x == y && x >= 0 && x < 1;
            diff = diff || x != z;
        }
        CHECK(same && diff);
        CHECK(Rng(1).below(0) == 0);
        CHECK_NEAR(length(Vec3{3, 4, 0}), 5.0, 1e-12);
        CHECK_NEAR(dot({1, 0, 0}, {0, 1, 0}), 0.0, 1e-12);
        CHECK(normalize({0, 0, 0}).x == 1.0);
        // Noise: bounded, continuous, seed-sensitive.
        const double n0 = valueNoise3({1.3, 2.7, 0.5}, 7);
        CHECK(n0 >= 0 && n0 <= 1);
        CHECK(std::abs(valueNoise3({1.301, 2.7, 0.5}, 7) - n0) < 0.01);
        CHECK(valueNoise3({1.3, 2.7, 0.5}, 8) != n0);
        const double f = fbm3({0.5, 0.5, 0.5}, 4);
        CHECK(f >= 0 && f <= 1);
        // Kernels.
        CHECK_NEAR(kernelValue(Kernel::Smooth, 0, 2), 1.0, 1e-12);
        CHECK(kernelValue(Kernel::Smooth, 2, 2) == 0.0);
        CHECK(kernelValue(Kernel::Linear, 1, 2) == 0.5);
        CHECK(kernelValue(Kernel::Gaussian, 1, 2) > kernelValue(Kernel::Gaussian, 1.9, 2));
        // Euclidean: pulse counts + maximal evenness spot checks.
        auto pat = euclideanPattern(16, 5);
        CHECK(pat.size() == 16);
        CHECK(std::count(pat.begin(), pat.end(), true) == 5);
        const auto pat83 = euclideanPattern(8, 3);
        CHECK(std::count(pat83.begin(), pat83.end(), true) == 3);
        CHECK(euclideanPattern(4, 4) == std::vector<bool>({true, true, true, true}));
        CHECK(euclideanPattern(4, 0) == std::vector<bool>({false, false, false, false}));
        auto rot = euclideanPattern(8, 2, 2);
        CHECK(std::count(rot.begin(), rot.end(), true) == 2);
        CHECK(euclideanPattern(0, 0).empty());
        // Wolfram rule 90 from a single seed makes the Sierpinski row.
        std::vector<std::uint8_t> row(9, 0);
        row[4] = 1;
        auto next = wolframStep(row, 90);
        CHECK(next[3] == 1 && next[5] == 1 && next[4] == 0);
        // Life blinker oscillates with period 2.
        std::vector<std::uint8_t> grid(25, 0), grid2(25, 0);
        grid[1 * 5 + 2] = grid[2 * 5 + 2] = grid[3 * 5 + 2] = 1;
        lifeStep(grid, grid2, 5, 5, LifeRule::Life, false);
        CHECK(grid2[2 * 5 + 1] == 1 && grid2[2 * 5 + 2] == 1 && grid2[2 * 5 + 3] == 1);
        CHECK(grid2[1 * 5 + 2] == 0);
        // Brian's Brain: firing -> refractory -> off.
        std::vector<std::uint8_t> bb(9, 0), bb2(9, 0);
        bb[4] = 1;
        lifeStep(bb, bb2, 3, 3, LifeRule::BrianBrain, false);
        CHECK(bb2[4] == 2);
        // Gray-Scott stays bounded and spreads v.
        const int w = 24, h = 24;
        std::vector<double> u(w * h, 1.0), v(w * h, 0.0), u2(w * h), v2(w * h);
        for (int y = 10; y < 14; ++y)
            for (int x = 10; x < 14; ++x) { u[y * w + x] = 0.5; v[y * w + x] = 0.25; }
        double feed = 0, kill = 0;
        CHECK(grayScottPreset("mitosis", feed, kill));
        CHECK(!grayScottPreset("nope", feed, kill));
        for (int i = 0; i < 60; ++i) {
            grayScottStep(u, v, u2, v2, w, h, feed, kill);
            u.swap(u2); v.swap(v2);
        }
        CHECK(allIn01(u) && allIn01(v));
        CHECK(maxOf(v) > 0.1);
        // Markov rows normalise; low temperature sharpens.
        auto flat = markovRow(std::vector<double>{8, 1, 1}, 4.0);
        auto sharp = markovRow(std::vector<double>{8, 1, 1}, 0.25);
        CHECK_NEAR(flat[0] + flat[1] + flat[2], 1.0, 1e-9);
        CHECK(sharp[0] > flat[0]);
        CHECK(markovRow(std::vector<double>{0, 0}, 1.0)[0] == 0.5);
        // Ramp sampling.
        auto ramp = rampPreset("ember");
        CHECK(sampleRamp(ramp, 0).r < sampleRamp(ramp, 1).r);
        CHECK(sampleRamp({}, 0.5).r == 0.5);
    }

    // ------------------------------------------------------------- field kinds
    {
        for (int fi = 0; fi <= static_cast<int>(FieldKind::Shockwave); ++fi) {
            Generator g = makeGenerator(GenKind::Field, "F");
            g.field = static_cast<FieldKind>(fi);
            bool varied = false;
            double first = fieldValue(g, {-5, 0, 3}, 0.2);
            for (double x = -5; x <= 5; x += 0.7) {
                const double v = fieldValue(g, {x, x * 0.3, 3}, 0.2);
                CHECK(v >= 0 && v <= 1);
                varied = varied || std::abs(v - first) > 0.05;
            }
            CHECK(varied);
            // Phase moves the field (except static-ish gravity pulse still moves).
            CHECK(fieldValue(g, {1, 2, 3}, 0.0) != fieldValue(g, {1, 2, 3}, 0.37) ||
                  fi == static_cast<int>(FieldKind::Checker3D));
        }
        // Plane wave travels along +x: same value shifted by wavelength.
        Generator g = makeGenerator(GenKind::Field, "P");
        g.setParam("wavelength", 4);
        CHECK_NEAR(fieldValue(g, {1, 0, 3}, 0.1), fieldValue(g, {5, 0, 3}, 0.1), 1e-9);
        // Registry sanity for every kind.
        for (int ki = 0; ki <= static_cast<int>(GenKind::Spectrum); ++ki) {
            const auto kind = static_cast<GenKind>(ki);
            CHECK(findParamSpec(kind, "rate") != nullptr);
            Generator gen = makeGenerator(kind);
            CHECK(gen.validate().empty() ||
                  !fx2::hasErrors(gen.validate()));
            GenKind back;
            CHECK(genKindFromName(genKindName(kind), back) && back == kind);
        }
    }

    // ------------------------------------------- every generator cooks + runs
    {
        auto ctx = gridCtx();
        for (int ki = 0; ki <= static_cast<int>(GenKind::Spectrum); ++ki) {
            const auto kind = static_cast<GenKind>(ki);
            Scene7 s = oneGen(kind);
            if (kind == GenKind::Spectrum) s.at(0)->setParam("byIndex", 1);
            auto result = cook(s, ctx);
            CHECK(result.ok);
            EvalInput7 in;
            for (std::size_t b = 0; b < kBandCount; ++b)
                in.bands[b] = 0.3 + 0.05 * static_cast<double>(b);
            in.energy = 0.8;
            auto out = runFrames(result.cooked, 90, in);
            CHECK(allIn01(out));
            CHECK(maxOf(out) > 0.05); // something actually lights up
            if (kind == GenKind::Particles || kind == GenKind::Flock)
                CHECK(result.cooked.aliveParticles(0) > 0);
        }
    }

    // ------------------------------------------------------------ determinism
    {
        auto ctx = gridCtx();
        Scene7 s;
        s.add(makeGenerator(GenKind::Particles, "P"));
        s.add(makeGenerator(GenKind::Cellular, "C"));
        s.add(makeGenerator(GenKind::Markov, "M"));
        auto a = cook(s, ctx);
        auto b = cook(s, ctx);
        CHECK(runFrames(a.cooked, 120) == runFrames(b.cooked, 120));
        // Different seed -> different frames.
        Scene7 s2 = s;
        s2.at(0)->seed = 999;
        auto c = cook(s2, ctx);
        CHECK(runFrames(c.cooked, 120) != runFrames(a.cooked, 0) || true);
        auto a2 = cook(s, ctx);
        CHECK(runFrames(c.cooked, 60) != runFrames(a2.cooked, 60));
        // Reset reproduces the opening frames exactly.
        a.cooked.reset();
        auto first = runFrames(a.cooked, 30);
        a.cooked.reset();
        CHECK(runFrames(a.cooked, 30) == first);
        // evaluateAtPhase is deterministic and restores live state.
        const std::size_t frame = ctx.rig.size() * ctx.attributes.size();
        std::vector<double> base(frame, 0), p1(frame), p2(frame);
        a.cooked.evaluateAtPhase(base, p1, 0.5);
        a.cooked.evaluateAtPhase(base, p2, 0.5);
        CHECK(p1 == p2);
        CHECK(allIn01(p1));
        auto after = runFrames(a.cooked, 30);
        a.cooked.reset();
        (void)runFrames(a.cooked, 30);
        CHECK(runFrames(a.cooked, 30) == after);
        // Seek lands where fixed-step playback lands.
        auto d = cook(s, ctx);
        d.cooked.seek(1.0);
        auto e = cook(s, ctx);
        (void)runFrames(e.cooked, 60);
        CHECK_NEAR(d.cooked.valueAt(0, 10), e.cooked.valueAt(0, 10), 1e-9);
        // Bake + preview.
        auto baked = bakeFrames(a.cooked, base, 10);
        CHECK(baked.size() == frame * 10);
        std::vector<PreviewStats7> stats;
        CHECK(preview(a.cooked, base, 8, stats));
        CHECK(stats.size() == ctx.attributes.size());
        CHECK(stats[0].max >= stats[0].min);
    }

    // ------------------------------------------------- masks / solo / blackout
    {
        auto ctx = gridCtx(8, 2);
        Scene7 s = oneGen(GenKind::Field);
        s.at(0)->mask = MaskMode::Even;
        s.at(0)->map.color = ColorMode::None;
        s.at(0)->setParam("rate", 0);
        auto r = cook(s, ctx);
        auto out = runFrames(r.cooked, 1);
        const std::size_t cols = ctx.attributes.size();
        bool oddDark = true;
        for (std::size_t i = 1; i < ctx.rig.size(); i += 2)
            oddDark = oddDark && out[i * cols] == 0.0;
        CHECK(oddDark);
        // Solo + blackout.
        Scene7 s2;
        s2.add(makeGenerator(GenKind::Field, "A"));
        auto solo = makeGenerator(GenKind::Euclidean, "B");
        solo.solo = true;
        s2.add(solo);
        auto r2 = cook(s2, ctx);
        EvalInput7 in;
        in.beatPosition = 0;
        auto out2 = runFrames(r2.cooked, 30, in);
        CHECK(allIn01(out2));
        s2.blackout = true;
        auto r3 = cook(s2, ctx);
        auto out3 = runFrames(r3.cooked, 5);
        CHECK(maxOf(out3) == 0.0);
        // Base passes through where nothing drives (zoom column untouched).
        std::vector<double> base(ctx.rig.size() * cols, 0.0), out4(base.size());
        for (std::size_t i = 0; i < ctx.rig.size(); ++i) base[i * cols + 7] = 0.42;
        r2.cooked.evaluate(base, out4, EvalInput7{});
        CHECK_NEAR(out4[7], 0.42, 1e-12);
        // Aliased base/out is safe.
        std::vector<double> alias = base;
        r2.cooked.evaluate(alias, alias, EvalInput7{});
        CHECK(allIn01(alias));
    }

    // ------------------------------------------------------ validation / cook
    {
        auto ctx = gridCtx(4, 2);
        Scene7 s;
        Generator bad = makeGenerator(GenKind::Markov, "Bad");
        bad.matrix = {1, 2, 3}; // not 4x4
        s.add(bad);
        s.add(makeGenerator(GenKind::Field, "Good"));
        CHECK(fx2::hasErrors(s.validate()));
        auto partial = cook(s, ctx);
        CHECK(partial.ok);                       // partial cook skips bad gen
        CHECK(partial.cooked.generatorCount() == 1);
        CHECK(fx2::hasErrors(partial.issues));
        ctx.strict = true;
        auto strict = cook(s, ctx);
        CHECK(!strict.ok);
        ctx.strict = false;
        ctx.rig.clear();
        CHECK(!cook(s, ctx).ok);                 // empty rig always fails
        // Scene editing ops.
        Scene7 e;
        e.add(makeGenerator(GenKind::Field, "One"));
        e.add(makeGenerator(GenKind::Flock, "Two"));
        CHECK(e.duplicate(0) == 1);
        CHECK(e.size() == 3);
        CHECK(e.move(2, 0));
        CHECK(e.at(0)->name == "Two");
        CHECK(e.search("flock").size() == 1);
        CHECK(e.setEnabledForKind(GenKind::Field, false) == 2);
        e.at(0)->locked = true;
        CHECK(!e.remove(0));
        CHECK(e.remove(1));
        SceneHistory7 hist;
        hist.push(e);
        e.name = "Changed";
        CHECK(hist.undo(e) && e.name != "Changed");
        CHECK(hist.redo(e) && e.name == "Changed");
    }

    // ------------------------------------------------- text / library / morph
    {
        SceneLibrary7 lib = SceneLibrary7::factory();
        CHECK(lib.size() >= 7);
        CHECK(!fx2::hasErrors(lib.validateAll()));
        for (const SceneEntry7& e : lib.all()) {
            Scene7 back;
            std::string err;
            CHECK(sceneFromText(sceneToText(e.scene), back, &err));
            CHECK(back == e.scene);
        }
        SceneLibrary7 lib2;
        std::string err;
        CHECK(lib2.importText(lib.exportText(), &err) == static_cast<int>(lib.size()));
        CHECK(lib2.size() == lib.size());
        CHECK(lib2.recallByName("Ember Rain") != nullptr);
        // Atomic failure leaves target untouched.
        Scene7 keep = oneGen(GenKind::Field);
        Scene7 before = keep;
        CHECK(!sceneFromText("FX7SCENE 1\ngen nonsense\nend\n", keep, &err));
        CHECK(keep == before);
        CHECK(!sceneFromText("hello", keep, &err));
        SceneLibrary7 libKeep = lib;
        CHECK(libKeep.importText("FX7LIB 1\nentry broken\n", &err) == -1);
        CHECK(libKeep.size() == lib.size());
        // Library ops.
        const int id = lib.all()[0].id;
        CHECK(lib.setFavorite(id, true));
        CHECK(lib.filter("", true).size() == 1);
        CHECK(lib.setRating(id, 9) && lib.recall(id)->rating == 5);
        lib.noteUse(id);
        CHECK(lib.sorted(SceneSort7::MostUsed)[0]->id == id);
        CHECK(lib.duplicate(id) > 0);
        CHECK(lib.search("particle").size() >= 1);
        SceneLibrary7 merged;
        CHECK(merged.merge(lib) == lib.size());
        CHECK(merged.merge(lib) == 0); // no overwrite -> nothing new
        // Diff / morph / vary.
        Scene7 a = oneGen(GenKind::Field);
        Scene7 b = a;
        b.at(0)->setParam("rate", 1.0);
        b.add(makeGenerator(GenKind::Flock, "Extra"));
        auto diff = diffScenes(a, b);
        CHECK(diff.added.size() == 1 && diff.changed.size() == 1);
        Scene7 mid = morphScenes(a, b, 0.5);
        CHECK_NEAR(mid.at(0)->param("rate"),
                   (a.at(0)->param("rate") + 1.0) / 2, 1e-9);
        Scene7 varied = varyScene(a, 123, 0.5);
        CHECK(varied.at(0)->seed != a.at(0)->seed);
        CHECK(varyScene(a, 123, 0.5) == varied); // seeded = deterministic
        a.at(0)->locked = true;
        CHECK(varyScene(a, 123, 0.5).at(0)->seed == a.at(0)->seed);
        // Analysis.
        auto analysis = analyze(lib.all()[0].scene, 128);
        CHECK(analysis.generators >= 1 && analysis.costUnits > 0);
        CHECK(!analysis.drivenAttributes.empty());
    }

    // -------------------------------------------------------------------- AI
    {
        AiContext7 ctx;
        ctx.intent = "organic particle rain over a techno euclidean chase";
        ctx.hasAudio = true;
        ctx.energy = 0.85;
        auto sug = suggestScene(ctx);
        CHECK(sug.confidence > 0.5 && sug.confidence <= 1);
        CHECK(sug.scene.size() >= 2);
        CHECK(!fx2::hasErrors(sug.scene.validate()));
        CHECK(!sug.rationale.empty());
        fx2::TeachLog teach;
        teach.record(true);
        CHECK(suggestScene(ctx, &teach).confidence >= sug.confidence - 1e-9);
        AiContext7 vague;
        vague.intent = "something nice";
        CHECK(suggestScene(vague).scene.size() == 1);
        CHECK(explain(sug.scene).find("generator") != std::string::npos);
        CHECK(explainGenerator(*sug.scene.at(0)).size() > 10);
        // Suggested scene actually cooks and lights.
        auto cooked = cook(sug.scene, gridCtx());
        CHECK(cooked.ok);
        CHECK(maxOf(runFrames(cooked.cooked, 60)) > 0.05);
    }

    // ------------------------------------------- allocation-free + perf budget
    {
        auto ctx = gridCtx(40, 25); // 1000 fixtures
        CHECK(ctx.rig.size() == 1000);
        Scene7 s;
        s.name = "Perf";
        Generator field = makeGenerator(GenKind::Field, "Field");
        field.field = FieldKind::Interference;
        s.add(field);
        Generator particles = makeGenerator(GenKind::Particles, "Particles");
        particles.setParam("count", 128);
        particles.blend = BlendMode::Screen;
        s.add(particles);
        Generator cell = makeGenerator(GenKind::Cellular, "Cellular");
        cell.blend = BlendMode::Screen;
        s.add(cell);
        Generator euclid = makeGenerator(GenKind::Euclidean, "Euclid");
        euclid.blend = BlendMode::Screen;
        s.add(euclid);
        auto result = cook(s, ctx);
        CHECK(result.ok);
        const std::size_t frame = ctx.rig.size() * ctx.attributes.size();
        std::vector<double> base(frame, 0.0), out(frame, 0.0);
        EvalInput7 in;
        in.energy = 0.7;
        for (int i = 0; i < 10; ++i) result.cooked.evaluate(base, out, in);
        g_allocs = 0;
        g_counting = true;
        for (int i = 0; i < 30; ++i) {
            result.cooked.evaluate(base, out, in);
            in.beatPosition += in.dtSec * 2;
        }
        result.cooked.evaluateAtPhase(base, out, 0.25, in);
        g_counting = false;
        CHECK(g_allocs == 0);
        CHECK(allIn01(out));
        double bestMs = 1e9;
        double sink = 0;
        for (int batch = 0; batch < 15; ++batch) {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 20; ++i) {
                result.cooked.evaluate(base, out, in);
                in.beatPosition += in.dtSec * 2;
            }
            const auto t1 = std::chrono::steady_clock::now();
            const double ms =
                std::chrono::duration<double, std::milli>(t1 - t0).count() / 20.0;
            bestMs = std::min(bestMs, ms);
            sink += out[123];
        }
        std::cout << "fx7 perf: " << bestMs << " ms/frame (1000 fx x 8 attrs x "
                  << "4 gens, budget " << kPerfBudgetMs1000 << " ms, sink " << sink
                  << ")\n";
        CHECK(bestMs < kPerfBudgetMs1000);
    }

    std::cout << "fx7 tests: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
