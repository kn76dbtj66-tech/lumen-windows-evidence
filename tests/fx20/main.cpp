// LUMEN fx20 tests: counterexample-guided synthesis (sketch render /
// blends / selection, scoring, objective + property penalty, pattern
// search fit proven by RMSE, CEGIS feedback loop, impossible/locked
// honesty, discrete waveform search, sketch inference from examples,
// hole sensitivity, stationarity certificate, Pareto sweep,
// simplification equivalence, text round trip + atomicity, intent
// suggestion EN/IT, perf budgets).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx20/fx20.cpp
//        src/fx19/fx19.cpp tests/fx20/main.cpp build/liblumen_core.a
//        -o /tmp/fx20_tests && /tmp/fx20_tests
// (fx19 is compiled in because the archive predates it.)
#include "lumen/fx20/fx20.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::fx20;
namespace fx9 = lumen::fx9;
namespace fx19 = lumen::fx19;
namespace fx2 = lumen::fx2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
template <typename F> static double benchMs(F&& f, int batches = 3) {
    double best = 1e18;
    for (int b = 0; b < batches; ++b) {
        auto t0 = std::chrono::steady_clock::now();
        f();
        auto t1 = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double, std::milli>(
                                  t1 - t0).count());
    }
    return best;
}
static bool hasError(const std::vector<Issue>& v) {
    return std::any_of(v.begin(), v.end(),
                       [](const Issue& i) { return i.error; });
}
static Layer20 constLayer(AttributeId a, double v, Blend20 blend = Blend20::Replace) {
    Layer20 l;
    l.attr = a;
    l.wave = Wave20::Const;
    l.blend = blend;
    l.amp = hole(0.0, -1.0, 1.0, true);
    l.offset = hole(v, -0.5, 1.5);
    return l;
}
static Sketch20 baseSketch(int fixtures = 8, int frames = 60) {
    Sketch20 s;
    s.fixtureCount = fixtures;
    s.frames = frames;
    s.attributes = {attr::Dimmer};
    return s;
}
static double maxDimmer(const fx9::BakedShow9& b) {
    double m = 0;
    int col = b.attrColumn(attr::Dimmer);
    for (int fr = 0; fr < b.frameCount; ++fr)
        for (int fx = 0; fx < b.fixtureCount; ++fx)
            m = std::max(m, b.at(fr, fx, col));
    return m;
}

int main() {
    // ------------------------------------------------------------ names/waves
    for (Wave20 w : {Wave20::Const, Wave20::Sine, Wave20::Triangle, Wave20::SawUp,
                     Wave20::SawDown, Wave20::Square, Wave20::Pulse, Wave20::Chase,
                     Wave20::Noise}) {
        Wave20 back;
        CHECK(waveFromName(waveName(w), back) && back == w);
    }
    for (Select20 s : {Select20::All, Select20::Even, Select20::Odd, Select20::Mod,
                       Select20::Range, Select20::FirstHalf, Select20::SecondHalf}) {
        Select20 back;
        CHECK(selectFromName(selectName(s), back) && back == s);
    }
    for (Blend20 b : {Blend20::Replace, Blend20::Add, Blend20::Max, Blend20::Min,
                      Blend20::Multiply}) {
        Blend20 back;
        CHECK(blendFromName(blendName(b), back) && back == b);
    }
    Wave20 dummyW;
    CHECK(!waveFromName("bogus", dummyW));
    CHECK_NEAR(waveValue(Wave20::Sine, 0.0, 0.5, 1, 0, 0), 0.0, 1e-12);
    CHECK_NEAR(waveValue(Wave20::Sine, 0.25, 0.5, 1, 0, 0), 0.5, 1e-12);
    CHECK_NEAR(waveValue(Wave20::Sine, 0.5, 0.5, 1, 0, 0), 1.0, 1e-12);
    CHECK_NEAR(waveValue(Wave20::Sine, 1.5, 0.5, 1, 0, 0), 1.0, 1e-12);  // wraps
    CHECK_NEAR(waveValue(Wave20::Triangle, 0.25, 0.5, 1, 0, 0), 0.5, 1e-12);
    CHECK_NEAR(waveValue(Wave20::SawUp, 0.3, 0.5, 1, 0, 0), 0.3, 1e-12);
    CHECK_NEAR(waveValue(Wave20::SawDown, 0.3, 0.5, 1, 0, 0), 0.7, 1e-12);
    CHECK(waveValue(Wave20::Square, 0.2, 0.25, 1, 0, 0) == 1.0);
    CHECK(waveValue(Wave20::Square, 0.3, 0.25, 1, 0, 0) == 0.0);
    CHECK_NEAR(waveValue(Wave20::Chase, 0.0, 0.5, 1, 0, 0), 1.0, 1e-12);
    CHECK_NEAR(waveValue(Wave20::Pulse, 0.0, 0.5, 1, 0, 0), 1.0, 1e-12);
    double n1 = waveValue(Wave20::Noise, 0.0, 0.5, 7, 3, 2);
    CHECK(n1 >= 0.0 && n1 < 1.0);
    CHECK(n1 == waveValue(Wave20::Noise, 0.9, 0.5, 7, 3, 2));  // phase-free
    CHECK(n1 != waveValue(Wave20::Noise, 0.0, 0.5, 7, 3, 3));

    // ------------------------------------------------------------- validation
    {
        Sketch20 s = baseSketch();
        s.layers = {constLayer(attr::Dimmer, 0.5)};
        CHECK(!hasError(validateSketch(s)));
        Sketch20 dup = s;
        dup.attributes = {attr::Dimmer, attr::Dimmer};
        CHECK(hasError(validateSketch(dup)));
        Sketch20 wrongAttr = s;
        wrongAttr.layers[0].attr = attr::Pan;
        CHECK(hasError(validateSketch(wrongAttr)));
        Sketch20 outOfBounds = s;
        outOfBounds.layers[0].amp = hole(2.0, -1.0, 1.0);
        CHECK(hasError(validateSketch(outOfBounds)));
        Sketch20 badMod = s;
        badMod.layers[0].modK = 0;
        CHECK(hasError(validateSketch(badMod)));
        Sketch20 badFrames = s;
        badFrames.frames = 0;
        CHECK(hasError(validateSketch(badFrames)));
        CHECK(!renderSketch(wrongAttr).ok);
        CHECK(!renderSketch(s, {1.0, 2.0}).ok);  // wrong param count
    }

    // ------------------------------------------------------ render / selection
    {
        Sketch20 s = baseSketch(8, 4);
        Layer20 even = constLayer(attr::Dimmer, 0.8);
        even.select = Select20::Even;
        s.layers = {even};
        BakeResult20 r = renderSketch(s);
        CHECK(r.ok);
        CHECK_NEAR(r.baked.at(0, 0, 0), 0.8, 1e-12);
        CHECK(std::isnan(r.baked.at(0, 1, 0)));  // undriven stays NaN
        CHECK_NEAR(r.baked.at(3, 6, 0), 0.8, 1e-12);
        Layer20 odd = constLayer(attr::Dimmer, 0.3, Blend20::Replace);
        odd.select = Select20::Odd;
        s.layers.push_back(odd);
        r = renderSketch(s);
        CHECK_NEAR(r.baked.at(0, 1, 0), 0.3, 1e-12);
        // Mod / Range / halves
        Layer20 mod = constLayer(attr::Dimmer, 0.1);
        mod.select = Select20::Mod;
        mod.modK = 3;
        mod.modR = 1;
        CHECK(layerSelects(mod, 1, 8) && layerSelects(mod, 4, 8) &&
              !layerSelects(mod, 2, 8));
        Layer20 range = constLayer(attr::Dimmer, 0.1);
        range.select = Select20::Range;
        range.rangeLo = 2;
        range.rangeHi = 4;
        CHECK(layerSelects(range, 3, 8) && !layerSelects(range, 5, 8));
        Layer20 half = constLayer(attr::Dimmer, 0.1);
        half.select = Select20::SecondHalf;
        CHECK(!layerSelects(half, 3, 8) && layerSelects(half, 4, 8));
        // Blends + clamp + base
        Sketch20 b = baseSketch(2, 2);
        b.driveBase = true;
        b.baseValue = 0.4;
        b.layers = {constLayer(attr::Dimmer, 0.3, Blend20::Add)};
        CHECK_NEAR(renderSketch(b).baked.at(0, 0, 0), 0.7, 1e-12);
        b.layers = {constLayer(attr::Dimmer, 0.9, Blend20::Add)};
        CHECK_NEAR(renderSketch(b).baked.at(0, 0, 0), 1.0, 1e-12);  // clamped
        b.layers = {constLayer(attr::Dimmer, 0.5, Blend20::Multiply)};
        CHECK_NEAR(renderSketch(b).baked.at(0, 0, 0), 0.2, 1e-12);
        b.layers = {constLayer(attr::Dimmer, 0.9, Blend20::Max)};
        CHECK_NEAR(renderSketch(b).baked.at(0, 0, 0), 0.9, 1e-12);
        b.layers = {constLayer(attr::Dimmer, 0.1, Blend20::Min)};
        CHECK_NEAR(renderSketch(b).baked.at(0, 0, 0), 0.1, 1e-12);
        // Params plumbing
        CHECK(holeCount(b) == kParamsPerLayer20);
        CHECK(paramName(b, 1) == "L0.dimmer.offset");
        CHECK(paramName(b, 99) == "?");
        std::vector<double> p = sketchParams(b);
        p[1] = 99.0;
        Sketch20 clamped = withParams(b, p);
        CHECK_NEAR(clamped.layers[0].offset.value, 1.5, 1e-12);  // hole hi
    }

    // ---------------------------------------------------------------- scoring
    {
        Sketch20 s = baseSketch(4, 10);
        s.layers = {constLayer(attr::Dimmer, 0.6)};
        fx9::BakedShow9 cand = renderSketch(s).baked;
        Score20 same = scoreAgainst(cand, cand);
        CHECK(same.ok && same.rmse == 0.0 && same.cells == 40);
        s.layers = {constLayer(attr::Dimmer, 0.8)};
        fx9::BakedShow9 target = renderSketch(s).baked;
        Score20 sc = scoreAgainst(cand, target);
        CHECK_NEAR(sc.rmse, 0.2, 1e-12);
        CHECK_NEAR(sc.mae, 0.2, 1e-12);
        CHECK(sc.perAttrRmse.size() == 1);
        CHECK_NEAR(sc.perFrameRmse[0], 0.2, 1e-12);
        // Undriven candidate vs driven target = full error.
        Sketch20 empty = baseSketch(4, 10);
        Score20 miss = scoreAgainst(renderSketch(empty).baked, target);
        CHECK_NEAR(miss.rmse, 1.0, 1e-12);
        CHECK(miss.undrivenMisses == 40);
        // NaN target cells are skipped.
        std::vector<double> cells(40, kNaN);
        cells[0] = 0.6;
        fx9::BakedShow9 sparse = fx9::makeBake(4, {attr::Dimmer}, 30.0, cells);
        Score20 sp = scoreAgainst(cand, sparse);
        CHECK(sp.cells == 1 && sp.rmse == 0.0);
        CHECK(std::isnan(sp.perFrameRmse[5]));
        // Frame weights move the RMSE toward the weighted frames.
        std::vector<double> tcells(40, 0.6);
        for (int fx = 0; fx < 4; ++fx) tcells[fx] = 1.0;  // frame 0 differs
        fx9::BakedShow9 t2 = fx9::makeBake(4, {attr::Dimmer}, 30.0, tcells);
        std::vector<double> w(10, 1.0);
        double unweighted = scoreAgainst(cand, t2).rmse;
        w[0] = 100.0;
        CHECK(scoreAgainst(cand, t2, w).rmse > unweighted);
        CHECK(!scoreAgainst(cand, t2, {1.0}).ok);  // bad weight size
        Sketch20 other = baseSketch(5, 10);
        other.layers = {constLayer(attr::Dimmer, 0.5)};
        CHECK(!scoreAgainst(cand, renderSketch(other).baked).ok);
    }

    // --------------------------------------------------------------- objective
    {
        Sketch20 s = baseSketch(4, 30);
        Layer20 l;
        l.wave = Wave20::Sine;
        l.amp = hole(0.9, 0.0, 1.0);
        l.offset = hole(0.1, 0.0, 1.0, true);
        l.cycles = hole(2.0, 0.0, 8.0, true);
        s.layers = {l};
        fx19::PropertySet19 props;
        props.properties.push_back(
            {"Ceiling", "", fx19::Severity19::Critical,
             fx19::neverExceeds(attr::Dimmer, 0.5)});
        SynthConfig20 cfg;
        Objective20 bad = evaluateObjective(s, sketchParams(s), {}, props, {}, cfg);
        CHECK(bad.ok && bad.violations == 1 && bad.propertyPenalty > 0);
        CHECK(bad.worstMargin < 0);
        std::vector<double> p = sketchParams(s);
        p[0] = 0.3;  // peak 0.4 <= 0.5
        Objective20 good = evaluateObjective(s, p, {}, props, {}, cfg);
        CHECK(good.violations == 0 && good.propertyPenalty == 0.0);
        CHECK(good.total < bad.total);
        // Unknown (missing column) is penalised lightly, not a violation.
        fx19::PropertySet19 unknownProps;
        unknownProps.properties.push_back(
            {"StrobeCap", "", fx19::Severity19::Warning,
             fx19::neverExceeds(attr::Strobe, 0.2)});
        Objective20 unk = evaluateObjective(s, p, {}, unknownProps, {}, cfg);
        CHECK(unk.unknowns == 1 && unk.violations == 0);
        CHECK_NEAR(unk.propertyPenalty, cfg.propertyWeight * 0.25, 1e-12);
        // Energy / slew / sparsity on a constant sketch.
        Sketch20 c = baseSketch(2, 5);
        c.layers = {constLayer(attr::Dimmer, 0.6)};
        Objective20 co = evaluateObjective(c, sketchParams(c), {}, {}, {}, cfg);
        CHECK_NEAR(co.energy, 0.6, 1e-12);
        CHECK_NEAR(co.slew, 0.0, 1e-12);
        CHECK_NEAR(co.sparsity, 0.0, 1e-12);  // amp locked at 0
    }

    // ------------------------------------------- synthesis: fit an example
    Sketch20 truth = baseSketch(8, 300);
    {
        Layer20 l;
        l.wave = Wave20::Sine;
        l.amp = hole(0.6, 0.0, 1.0);
        l.offset = hole(0.2, 0.0, 0.8);
        l.cycles = hole(2.0, 0.0, 4.0);
        l.phase = hole(0.1, 0.0, 1.0);
        l.spatial = hole(0.125, -0.5, 0.5);
        truth.layers = {l};
    }
    fx9::BakedShow9 truthBake = renderSketch(truth).baked;
    {
        Sketch20 start = truth;
        start.layers[0].amp.value = 0.3;
        start.layers[0].offset.value = 0.4;
        start.layers[0].cycles.value = 1.5;
        start.layers[0].phase.value = 0.0;
        start.layers[0].spatial.value = 0.0;
        SynthConfig20 cfg;
        cfg.maxEvaluations = 8000;
        cfg.restarts = 2;
        cfg.cegisIterations = 1;
        cfg.targetRmse = 0.01;
        SynthResult20 r = synthesize(start, {Example20{truthBake, 1.0}}, {}, {},
                                     cfg);
        CHECK(r.ok);
        CHECK(r.success);
        CHECK(r.score.rmse <= 0.01);
        CHECK(r.evaluations <= cfg.maxEvaluations);
        CHECK_NEAR(r.sketch.layers[0].amp.value, 0.6, 0.05);
        CHECK_NEAR(r.sketch.layers[0].cycles.value, 2.0, 0.05);
        // Deterministic: same inputs, bit-identical params.
        SynthResult20 r2 = synthesize(start, {Example20{truthBake, 1.0}}, {}, {},
                                      cfg);
        CHECK(r2.params == r.params);
        CHECK(explainSynthesis(r).find("proven") != std::string::npos);
    }

    // --------------------------------- synthesis: property only, proven audit
    {
        Sketch20 s = baseSketch(8, 300);
        Layer20 l;
        l.wave = Wave20::Sine;
        l.amp = hole(0.9, 0.0, 1.0);
        l.offset = hole(0.1, 0.0, 1.0, true);
        l.cycles = hole(2.0, 0.0, 8.0, true);
        s.layers = {l};
        fx19::PropertySet19 props;
        props.properties.push_back(
            {"Ceiling", "", fx19::Severity19::Critical,
             fx19::neverExceeds(attr::Dimmer, 0.5)});
        SynthConfig20 cfg;
        cfg.maxEvaluations = 4000;
        SynthResult20 r = synthesize(s, {}, props, {}, cfg);
        CHECK(r.ok && r.success);
        CHECK(r.audit.passed == 1 && r.audit.failed == 0);
        CHECK(maxDimmer(r.baked) <= 0.5 + 1e-9);
        // Independent re-check agrees.
        CHECK(fx19::checkFormula(r.baked, {}, props.properties[0].formula)
                  .verdict.isTrue());
    }

    // ------------------------------------------------- CEGIS feedback loop
    {
        // Example wants a bright sine; the property caps it. With a tiny
        // initial penalty the first rounds violate, counterexamples are
        // fed back and the penalty doubles until the property wins.
        Sketch20 s = baseSketch(4, 120);
        Layer20 l;
        l.wave = Wave20::Sine;
        l.amp = hole(0.9, 0.0, 1.0);
        l.offset = hole(0.05, 0.0, 1.0, true);
        l.cycles = hole(2.0, 0.0, 8.0, true);
        s.layers = {l};
        fx9::BakedShow9 bright = renderSketch(s).baked;
        fx19::PropertySet19 props;
        props.properties.push_back(
            {"Ceiling", "", fx19::Severity19::Critical,
             fx19::neverExceeds(attr::Dimmer, 0.5)});
        SynthConfig20 cfg;
        cfg.maxEvaluations = 20000;
        cfg.restarts = 1;
        cfg.propertyWeight = 0.05;
        cfg.targetRmse = 1.0;  // fit is allowed to give way to the property
        cfg.cegisIterations = 10;
        SynthResult20 r = synthesize(s, {Example20{bright, 1.0}}, props, {}, cfg);
        CHECK(r.ok && r.success);
        CHECK(r.history.size() > 1);                    // loop actually iterated
        CHECK(r.history.front().violations == 1);       // started violated
        CHECK(!r.counterexampleFrames.empty());         // feedback happened
        CHECK(r.audit.failed == 0);
        CHECK(maxDimmer(r.baked) <= 0.5 + 1e-9);
    }

    // ------------------------------------------- impossible / locked honesty
    {
        Sketch20 s = baseSketch(4, 60);
        s.layers = {constLayer(attr::Dimmer, 0.7)};
        fx19::PropertySet19 props;
        props.properties.push_back(
            {"Floor", "", fx19::Severity19::Warning,
             fx19::alwaysAtLeast(attr::Dimmer, 0.9)});
        props.properties.push_back(
            {"Ceiling", "", fx19::Severity19::Warning,
             fx19::neverExceeds(attr::Dimmer, 0.5)});
        SynthConfig20 cfg;
        cfg.maxEvaluations = 3000;
        cfg.cegisIterations = 3;
        SynthResult20 r = synthesize(s, {}, props, {}, cfg);
        CHECK(r.ok);
        CHECK(!r.success);                 // never a silent pass
        CHECK(r.audit.failed >= 1);
        CHECK(r.message.find("not a pass") != std::string::npos);
        CHECK(explainSynthesis(r).find("NOT proven") != std::string::npos);
        // Locked hole cannot move to satisfy the ceiling.
        Sketch20 locked = baseSketch(4, 60);
        Layer20 l;
        l.wave = Wave20::Sine;
        l.amp = hole(0.9, 0.0, 1.0, true);
        l.offset = hole(0.1, 0.0, 1.0, true);
        l.cycles = hole(2.0, 0.0, 8.0, true);
        locked.layers = {l};
        fx19::PropertySet19 ceil;
        ceil.properties.push_back(
            {"Ceiling", "", fx19::Severity19::Critical,
             fx19::neverExceeds(attr::Dimmer, 0.5)});
        SynthResult20 lr = synthesize(locked, {}, ceil, {}, cfg);
        CHECK(!lr.success);
        CHECK_NEAR(lr.sketch.layers[0].amp.value, 0.9, 1e-12);
        // Invalid input is reported, not searched.
        Sketch20 bad = baseSketch(4, 60);
        bad.layers = {constLayer(attr::Pan, 0.5)};
        SynthResult20 br = synthesize(bad, {}, {}, {}, cfg);
        CHECK(!br.ok && hasError(br.issues));
        Sketch20 mismatch = baseSketch(5, 60);
        mismatch.layers = {constLayer(attr::Dimmer, 0.5)};
        SynthResult20 mr = synthesize(
            mismatch, {Example20{renderSketch(baseSketch(4, 60)).baked, 1.0}},
            {}, {}, cfg);
        CHECK(!mr.ok);
    }

    // ------------------------------------------------ discrete waveform search
    {
        Sketch20 target = baseSketch(8, 300);
        Layer20 tl;
        tl.wave = Wave20::Triangle;
        tl.amp = hole(0.7, 0.0, 1.0);
        tl.offset = hole(0.15, 0.0, 0.8);
        tl.cycles = hole(3.0, 0.0, 8.0, true);
        tl.spatial = hole(0.125, -0.5, 0.5, true);
        target.layers = {tl};
        fx9::BakedShow9 tb = renderSketch(target).baked;
        Sketch20 start = target;
        start.layers[0].wave = Wave20::Sine;
        start.layers[0].waveAlternatives = {Wave20::Triangle, Wave20::Square};
        start.layers[0].amp.value = 0.4;
        start.layers[0].offset.value = 0.3;
        SynthConfig20 cfg;
        cfg.maxEvaluations = 6000;
        cfg.restarts = 1;
        cfg.cegisIterations = 1;
        cfg.targetRmse = 0.01;
        SynthResult20 r = synthesize(start, {Example20{tb, 1.0}}, {}, {}, cfg);
        CHECK(r.success);
        CHECK(r.sketch.layers[0].wave == Wave20::Triangle);
    }

    // ------------------------------------------------------------ inference
    {
        InferConfig20 icfg;
        icfg.refineEvaluations = 2500;
        InferResult20 inf = inferSketch(truthBake, icfg);
        CHECK(inf.ok);
        CHECK(inf.score.rmse < 0.02);
        CHECK(!inf.sketch.layers.empty());
        CHECK(inf.sketch.layers[0].wave == Wave20::Sine);
        CHECK(explainInference(inf).find("Inferred") != std::string::npos);
        // Constant + NaN columns.
        Sketch20 mix;
        mix.fixtureCount = 6;
        mix.frames = 90;
        mix.attributes = {attr::Dimmer, attr::Red, attr::Pan};
        mix.layers = {constLayer(attr::Dimmer, 0.42)};
        InferResult20 minf = inferSketch(renderSketch(mix).baked, icfg);
        CHECK(minf.ok);
        CHECK(minf.sketch.layers.size() == 1);  // NaN columns get no layer
        CHECK(minf.sketch.layers[0].wave == Wave20::Const);
        CHECK_NEAR(minf.sketch.layers[0].offset.value, 0.42, 0.01);
        // Two-component signal: residual layer helps.
        Sketch20 two = baseSketch(8, 300);
        Layer20 a;
        a.wave = Wave20::Sine;
        a.amp = hole(0.5, 0.0, 1.0);
        a.offset = hole(0.25, 0.0, 0.8);
        a.cycles = hole(2.0, 0.0, 16.0);
        Layer20 b2;
        b2.wave = Wave20::Sine;
        b2.blend = Blend20::Add;
        b2.amp = hole(0.2, -1.0, 1.0);
        b2.offset = hole(0.0, -0.5, 0.5);
        b2.cycles = hole(6.0, 0.0, 16.0);
        two.layers = {a, b2};
        fx9::BakedShow9 twoBake = renderSketch(two).baked;
        InferConfig20 one = icfg;
        one.maxLayersPerAttr = 1;
        InferConfig20 twoCfg = icfg;
        twoCfg.maxLayersPerAttr = 2;
        InferResult20 i1 = inferSketch(twoBake, one);
        InferResult20 i2 = inferSketch(twoBake, twoCfg);
        CHECK(i2.score.rmse < i1.score.rmse);
        CHECK(i2.score.rmse < 0.03);
        CHECK(!inferSketch(fx9::BakedShow9{}, icfg).ok);
    }

    // ------------------------------------------------- sensitivity/stationarity
    {
        Sketch20 s = truth;
        std::vector<Example20> ex{Example20{truthBake, 1.0}};
        std::vector<HoleSensitivity20> sens =
            analyzeHoles(s, sketchParams(s), ex, {}, {});
        CHECK(sens.size() == 6);
        for (std::size_t i = 1; i < sens.size(); ++i)
            CHECK(sens[i - 1].influence >= sens[i].influence);  // sorted
        bool widthDead = false;
        for (const HoleSensitivity20& h : sens)
            if (h.name == "L0.dimmer.width") widthDead = h.dead;
        CHECK(widthDead);  // sine ignores width
        // At the exact fit the objective is stationary...
        Stationarity20 st = verifyLocalOptimum(s, sketchParams(s), ex, {}, {});
        CHECK(st.ok && st.stationary);
        // ...and away from it, it is not, with a named culprit hole.
        std::vector<double> p = sketchParams(s);
        p[0] = 0.2;  // amp far off
        Stationarity20 st2 = verifyLocalOptimum(s, p, ex, {}, {});
        CHECK(st2.ok && !st2.stationary);
        CHECK(st2.bestImprovement > 0 && st2.worstHole >= 0);
    }

    // ----------------------------------------------------------------- Pareto
    {
        Sketch20 s = baseSketch(4, 30);
        s.layers = {constLayer(attr::Dimmer, 0.2)};
        Sketch20 target = baseSketch(4, 30);
        target.layers = {constLayer(attr::Dimmer, 0.8)};
        SynthConfig20 cfg;
        cfg.maxEvaluations = 2000;
        cfg.restarts = 1;
        cfg.cegisIterations = 1;
        cfg.targetRmse = 0.01;
        std::vector<ParetoPoint20> pts = paretoSweep(
            s, {Example20{renderSketch(target).baked, 1.0}}, {}, {}, cfg,
            {0.0, 0.5, 2.0});
        CHECK(pts.size() == 3);
        CHECK_NEAR(pts[0].exampleRmse, 0.0, 0.01);   // pure fit
        CHECK_NEAR(pts[0].energy, 0.8, 0.01);
        CHECK(pts[2].energy < 0.05);                 // energy wins at lambda 2
        CHECK(pts[2].exampleRmse > 0.7);
        CHECK(!pts[0].dominated && !pts[2].dominated);
        CHECK(explainPareto(pts).find("frontier") != std::string::npos);
    }

    // ----------------------------------------------------------- simplification
    {
        Sketch20 s = baseSketch(4, 30);
        s.driveBase = true;
        s.baseValue = 0.1;
        Layer20 main = constLayer(attr::Dimmer, 0.5);
        Layer20 identity = constLayer(attr::Dimmer, 0.0, Blend20::Add);
        Layer20 dupA, dupB;
        for (Layer20* d : {&dupA, &dupB}) {
            d->wave = Wave20::Sine;
            d->blend = Blend20::Add;
            d->amp = hole(0.1, -1.0, 1.0);
            d->offset = hole(0.02, -0.5, 0.5);
            d->cycles = hole(2.0, 0.0, 8.0);
            d->phase = hole(1.25, 0.0, 2.0);  // wraps to 0.25
        }
        s.layers = {main, identity, dupA, dupB};
        SimplifyResult20 simp = simplifySketch(s);
        CHECK(simp.removedLayers == 1);
        CHECK(simp.mergedLayers == 1);
        CHECK(simp.sketch.layers.size() == 2);
        Score20 delta = scoreAgainst(renderSketch(simp.sketch).baked,
                                     renderSketch(s).baked);
        CHECK(delta.ok && delta.rmse < 1e-12 && delta.undrivenMisses == 0);
        // Identity without a driven base is kept (drivenness preserved).
        Sketch20 bare = baseSketch(4, 30);
        bare.layers = {identity};
        CHECK(simplifySketch(bare).removedLayers == 0);
    }

    // -------------------------------------------------------------------- text
    {
        Sketch20 s;
        s.name = "My Chase";
        s.fixtureCount = 12;
        s.frames = 240;
        s.fps = 25.0;
        s.driveBase = true;
        s.baseValue = 0.05;
        s.attributes = {attr::Dimmer, attr::Pan, 1007};
        Layer20 l;
        l.wave = Wave20::Chase;
        l.waveAlternatives = {Wave20::Pulse, Wave20::Triangle};
        l.select = Select20::Mod;
        l.modK = 3;
        l.modR = 1;
        l.blend = Blend20::Max;
        l.amp = hole(0.7, 0.0, 1.0);
        l.offset = hole(0.1, 0.0, 0.5, true);
        l.cycles = hole(4.0, 0.0, 32.0);
        l.phase = hole(0.25, 0.0, 1.0);
        l.spatial = hole(0.125, -1.0, 1.0);
        l.width = hole(0.3, 0.02, 0.98);
        l.seed = 12345;
        Layer20 pan = constLayer(attr::Pan, 0.5);
        Layer20 custom = constLayer(1007, 0.3);
        s.layers = {l, pan, custom};
        std::string text = sketchToText(s);
        Sketch20 back;
        std::vector<Issue> issues;
        CHECK(sketchFromText(text, back, &issues));
        CHECK(back == s);  // exact round trip
        // Atomic: garbage leaves the output untouched.
        Sketch20 sentinel = s;
        CHECK(!sketchFromText("sketch20 fixtures=8\nattrs dimmer\nlayer dimmer bogus all replace\n",
                              sentinel, &issues));
        CHECK(sentinel == s);
        CHECK(!sketchFromText("", sentinel));
        CHECK(!sketchFromText("attrs dimmer\n", sentinel));
    }

    // ---------------------------------------------------------------------- AI
    {
        SketchSuggestion20 chase = suggestSketch("a chase across the rig", 16);
        CHECK(chase.sketch.layers[0].wave == Wave20::Chase);
        CHECK(chase.confidence > 0.5);
        SketchSuggestion20 it = suggestSketch("arcobaleno lento", 16);
        CHECK(it.sketch.attributes.size() == 4);  // RGB wash
        SketchSuggestion20 buio = suggestSketch("buio totale", 16);
        CHECK_NEAR(renderSketch(buio.sketch).baked.at(0, 0, 0), 0.0, 1e-12);
        SketchSuggestion20 strobe = suggestSketch("strobo club", 16);
        bool capped = false;
        for (const Layer20& l : strobe.sketch.layers)
            if (l.attr == attr::Strobe) capped = l.offset.hi <= 0.2;
        CHECK(capped);
        fx2::TeachLog teach;
        teach.record(true);
        teach.record(true);
        SketchSuggestion20 biased = suggestSketch("a chase across the rig", 16, &teach);
        CHECK(biased.confidence > chase.confidence);
        CHECK(!hasError(validateSketch(chase.sketch)));
        CHECK(!hasError(validateSketch(it.sketch)));
        CHECK(!hasError(validateSketch(strobe.sketch)));
    }

    // -------------------------------------------------------------------- perf
    {
        Sketch20 big;
        big.fixtureCount = 128;
        big.frames = 900;
        big.attributes = {attr::Dimmer, attr::Red, attr::Green, attr::Blue};
        for (int i = 0; i < 8; ++i) {
            Layer20 l;
            l.attr = big.attributes[i % 4];
            l.wave = Wave20::Sine;
            l.blend = i < 4 ? Blend20::Replace : Blend20::Add;
            l.cycles = hole(2.0 + i, 0.0, 32.0);
            l.spatial = hole(0.01 * i, -1.0, 1.0);
            big.layers.push_back(l);
        }
        double renderMs = benchMs([&] { (void)renderSketch(big); }, 1);
        std::cout << "perf render " << renderMs << " ms (budget "
                  << kPerfBudgetRenderMs << ")\n";
        CHECK(renderMs < 40 * kPerfBudgetRenderMs);  // shared-VM load headroom

        Sketch20 s = baseSketch(32, 300);
        s.attributes = {attr::Dimmer, attr::Strobe};
        for (int i = 0; i < 4; ++i) {
            Layer20 l;
            l.attr = i == 3 ? attr::Strobe : attr::Dimmer;
            l.wave = Wave20::Sine;
            l.blend = i == 0 ? Blend20::Replace : Blend20::Add;
            if (i == 3) l.blend = Blend20::Replace;
            l.amp = hole(0.2, 0.0, 1.0);
            l.offset = hole(0.1, 0.0, 0.8);
            l.cycles = hole(1.0 + i, 0.0, 16.0);
            l.spatial = hole(0.03, -0.5, 0.5);
            s.layers.push_back(l);
        }
        fx19::PropertySet19 props;
        props.properties.push_back(
            {"Ceiling", "", fx19::Severity19::Critical,
             fx19::neverExceeds(attr::Dimmer, 0.95)});
        props.properties.push_back(
            {"StrobeCap", "", fx19::Severity19::Critical,
             fx19::neverExceeds(attr::Strobe, 0.2)});
        SynthConfig20 cfg;
        cfg.maxEvaluations = 800;
        cfg.restarts = 1;
        cfg.cegisIterations = 2;
        SynthResult20 perfRes;
        double synthMs = benchMs(
            [&] { perfRes = synthesize(s, {}, props, {}, cfg); }, 1);
        std::cout << "perf synth " << synthMs << " ms (budget "
                  << kPerfBudgetSynthMs << ", evals " << perfRes.evaluations
                  << ")\n";
        CHECK(synthMs < 40 * kPerfBudgetSynthMs);

        Sketch20 inf;
        inf.fixtureCount = 32;
        inf.frames = 300;
        inf.attributes = {attr::Dimmer, attr::Red, attr::Green, attr::Blue};
        for (int i = 0; i < 4; ++i) {
            Layer20 l;
            l.attr = inf.attributes[i];
            l.wave = Wave20::Sine;
            l.amp = hole(0.4, 0.0, 1.0);
            l.offset = hole(0.3, 0.0, 0.8);
            l.cycles = hole(1.0 + i, 0.0, 16.0);
            l.phase = hole(i / 4.0, 0.0, 1.0);
            l.spatial = hole(1.0 / 32, -0.5, 0.5);
            inf.layers.push_back(l);
        }
        fx9::BakedShow9 infBake = renderSketch(inf).baked;
        InferConfig20 icfg;
        icfg.refineEvaluations = 800;
        InferResult20 infRes;
        double inferMs = benchMs([&] { infRes = inferSketch(infBake, icfg); }, 1);
        std::cout << "perf infer " << inferMs << " ms (budget "
                  << kPerfBudgetInferMs << ", rmse " << infRes.score.rmse << ")\n";
        CHECK(inferMs < 40 * kPerfBudgetInferMs);
        CHECK(infRes.score.rmse < 0.05);
    }

    std::cout << "fx20 tests: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
