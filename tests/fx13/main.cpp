// LUMEN fx13 tests: spatial synthesis & procedural choreography
// (geometry/aim, palettes, noise/fields, Euclidean rhythm/sequencer,
// movement, spring/pendulum/particles, transforms, Markov, text, AI,
// perf budgets).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx8/fx8.cpp src/fx9/fx9.cpp src/fx10/fx10.cpp
//        src/fx11/fx11.cpp src/fx12/fx12.cpp src/fx13/fx13.cpp
//        tests/fx13/main.cpp -o /tmp/fx13_tests && /tmp/fx13_tests
#include "lumen/fx13/fx13.hpp"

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

using namespace lumen::fx13;
namespace fx9 = lumen::fx9;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static const double kPi = 3.14159265358979323846;
static std::string patStr(const std::vector<char>& p) {
    std::string s;
    for (char c : p) s += c ? '1' : '0';
    return s;
}
static fx9::BakedShow9 rampBake(int fixtures, int frames) {
    std::vector<double> fr(std::size_t(frames) * fixtures * 2, kNaN);
    for (int f = 0; f < frames; ++f)
        for (int i = 0; i < fixtures; ++i) {
            fr[(std::size_t(f) * fixtures + i) * 2] = i * 0.1 + f * 0.01;
            fr[(std::size_t(f) * fixtures + i) * 2 + 1] = double(i);  // gobo
        }
    return fx9::makeBake(fixtures, {attr::Dimmer, attr::Gobo}, 30,
                         std::move(fr));
}

int main() {
    // ---- geometry & layouts
    {
        CHECK_NEAR(length13({3, 4, 0}), 5, 1e-12);
        CHECK_NEAR(distance13({0, 0, 0}, {1, 2, 2}), 3, 1e-12);
        CHECK(normalize13({0, 0, 0}) == Vec3{});
        CHECK_NEAR(length13(normalize13({1, 2, 3})), 1, 1e-12);
        auto line = makeLineLayout(5, {-4, 6, 0}, {4, 6, 0});
        CHECK(line.size() == 5);
        CHECK_NEAR(line[0].pos.x, -4, 1e-12);
        CHECK_NEAR(line[2].pos.x, 0, 1e-12);
        CHECK_NEAR(line[4].pos.x, 4, 1e-12);
        CHECK(makeLineLayout(0, {}, {}).empty());
        auto one = makeLineLayout(1, {0, 0, 0}, {10, 0, 0});
        CHECK_NEAR(one[0].pos.x, 5, 1e-12);  // midpoint
        auto grid = makeGridLayout(4, 3, {0, 2, -1}, 1.5, 0.8);
        CHECK(grid.size() == 12);
        auto gs = layoutStats(grid);
        CHECK(gs.count == 12);
        CHECK_NEAR(gs.centroid.x, 0, 1e-9);
        CHECK_NEAR(gs.centroid.y, 2.8, 1e-9);
        CHECK_NEAR(gs.min.x, -2.25, 1e-9);
        CHECK(gs.meanSpacing > 0.7 && gs.meanSpacing < 0.9);
        CHECK(layoutStats({}).count == 0);
        auto arc = makeArcLayout(3, {0, 5, 0}, 10, -90, 90);
        CHECK_NEAR(arc[0].pos.x, -10, 1e-9);
        CHECK_NEAR(arc[1].pos.z, 10, 1e-9);
        CHECK_NEAR(arc[2].pos.x, 10, 1e-9);
        auto circle = makeCircleLayout(4, {0, 0, 0}, 5);
        for (auto& f : circle) CHECK_NEAR(length13(f.pos), 5, 1e-9);
        auto twin = makeTwinTrussLayout(3, 8, 7, 4);
        CHECK(twin.size() == 6);
        CHECK_NEAR(twin[0].pos.z, 2, 1e-12);   // front first
        CHECK_NEAR(twin[1].pos.z, -2, 1e-12);
        CHECK_NEAR(twin[0].pos.x, twin[1].pos.x, 1e-12);
        CHECK(nearestFixture(line, {3.9, 6, 0}) == 4);
        CHECK(nearestFixture({}, {0, 0, 0}) == -1);
        // sort orders
        auto byX = layoutOrder(line, SortOrder13::X);
        CHECK(byX == std::vector<int>({0, 1, 2, 3, 4}));
        auto shuffled = makeLineLayout(3, {4, 0, 0}, {-4, 0, 0});
        CHECK(layoutOrder(shuffled, SortOrder13::X) ==
              std::vector<int>({2, 1, 0}));
        SortOrder13 so;
        CHECK(sortOrderFromName("angle", so) &&
              so == SortOrder13::AngleAroundCentre);
        CHECK(!sortOrderFromName("bogus", so));
    }
    // ---- aim / inverse square / beam
    {
        FixturePos13 f;
        f.pos = {0, 6, 0};
        auto ahead = aimAt(f, {0, 6, 10});
        CHECK_NEAR(ahead.pan, 0.5, 1e-12);
        CHECK_NEAR(ahead.tilt, 0.5, 1e-12);
        CHECK_NEAR(ahead.distance, 10, 1e-12);
        CHECK(!ahead.clamped);
        auto right = aimAt(f, {10, 6, 0});  // +90 deg heading, 540 range
        CHECK_NEAR(right.pan, 0.5 + 90.0 / 540, 1e-9);
        auto down = aimAt(f, {0, 0, 6});    // -45 deg tilt, 270 range
        CHECK_NEAR(down.tilt, 0.5 - 45.0 / 270, 1e-9);
        auto self = aimAt(f, f.pos);
        CHECK_NEAR(self.pan, 0.5, 1e-12);
        FixturePos13 narrow = f;
        narrow.panRangeDeg = 90;
        auto behind = aimAt(narrow, {0, 6, -10});
        CHECK(behind.clamped);
        CHECK(behind.pan >= 0 && behind.pan <= 1);
        CHECK_NEAR(inverseSquareGain(8, 8), 1, 1e-12);
        CHECK_NEAR(inverseSquareGain(16, 8), 0.25, 1e-12);
        CHECK_NEAR(inverseSquareGain(1, 8), 4, 1e-12);  // capped
        CHECK_NEAR(inverseSquareGain(0, 8), 4, 1e-12);
        CHECK_NEAR(beamRadius(10, 0), 10 * std::tan(2.5 * kPi / 180), 1e-9);
        CHECK(beamRadius(10, 1) > beamRadius(10, 0));
        CHECK(beamRadius(-1, 0.5) == 0);
        auto layout = makeLineLayout(4, {-3, 6, 0}, {3, 6, 0});
        auto bake = renderAimBake(layout, 31, 30, {-2, 0, 8}, {2, 0, 8});
        CHECK(bake.fixtureCount == 4 && bake.frameCount == 31);
        CHECK(bake.attrColumn(attr::Pan) == 1);
        // target crosses centre: middle frame pan near 0.5 for centre-ish fx
        CHECK(std::abs(bake.at(15, 1, 1) - 0.5) < 0.05);
        CHECK(bake.at(0, 0, 0) > 0 && bake.at(0, 0, 0) <= 1);
        CHECK(renderAimBake({}, 10, 30, {}, {}).frameCount == 0);
    }
    // ---- palette
    {
        Palette13 pal;
        CHECK(paletteByName("Sunset", pal));
        CHECK(!paletteByName("Nope", pal));
        auto lo = samplePalette(pal, 0), hi = samplePalette(pal, 1);
        CHECK_NEAR(lo[0], 0.05, 1e-12);
        CHECK_NEAR(hi[0], 1.0, 1e-12);
        auto mid = samplePalette({{0, 0, 0, 0}, {1, 1, 1, 1}}, 0.25);
        CHECK_NEAR(mid[0], 0.25, 1e-12);
        CHECK((samplePalette({}, 0.5) == std::array<double, 3>({0, 0, 0})));
        // unsorted stops still sample correctly
        auto u = samplePalette({{1, 1, 0, 0}, {0, 0, 0, 0}}, 0.5);
        CHECK_NEAR(u[0], 0.5, 1e-12);
        CHECK(factoryPalettes().size() >= 5);
    }
    // ---- noise & fields
    {
        double n1 = valueNoise13(1.3, 2.7, -0.4, 42);
        CHECK(n1 >= 0 && n1 <= 1);
        CHECK(n1 == valueNoise13(1.3, 2.7, -0.4, 42));  // deterministic
        CHECK(n1 != valueNoise13(1.3, 2.7, -0.4, 43));
        // continuity: small step, small change
        CHECK(std::abs(valueNoise13(1.301, 2.7, -0.4, 42) - n1) < 0.01);
        double fb = fbm13(0.5, 0.5, 0.5, 5, 7);
        CHECK(fb >= 0 && fb <= 1);
        CHECK(fbm13(0.5, 0.5, 0.5, 1, 7) ==
              valueNoise13(0.5, 0.5, 0.5, 7));
        FieldKind13 fk;
        CHECK(fieldKindFromName("ripple", fk) &&
              fk == FieldKind13::RadialRipple);
        CHECK(!fieldKindFromName("bogus", fk));
        FieldConfig13 grad;
        grad.kind = FieldKind13::Gradient;
        grad.scale = 0.25; grad.speed = 0;
        CHECK_NEAR(sampleField(grad, {-2, 0, 0}, 0), 0, 1e-12);
        CHECK_NEAR(sampleField(grad, {0, 0, 0}, 0), 0.5, 1e-12);
        CHECK_NEAR(sampleField(grad, {2, 0, 0}, 0), 1, 1e-12);
        FieldConfig13 wave;
        wave.kind = FieldKind13::TravelingWave;
        wave.scale = 0.25; wave.speed = 0.5;
        CHECK_NEAR(sampleFieldRaw(wave, {0, 0, 0}, 0), 0.5, 1e-12);
        CHECK_NEAR(sampleFieldRaw(wave, {1, 0, 0}, 0), 1.0, 1e-9);
        // wave travels: same phase one period later in time/space
        CHECK_NEAR(sampleFieldRaw(wave, {0, 0, 0}, 2.0), 0.5, 1e-9);
        FieldConfig13 ripple;
        ripple.kind = FieldKind13::RadialRipple;
        ripple.scale = 0.5; ripple.speed = 0;
        CHECK_NEAR(sampleFieldRaw(ripple, {0, 0, 0}, 0), 0.5, 1e-12);
        CHECK_NEAR(sampleFieldRaw(ripple, {0.5, 0, 0}, 0), 1.0, 1e-9);
        CHECK_NEAR(sampleFieldRaw(ripple, {0, 0, 0.5}, 0), 1.0, 1e-9);
        FieldConfig13 rings;
        rings.kind = FieldKind13::Rings; rings.scale = 0.5; rings.speed = 0;
        CHECK(sampleFieldRaw(rings, {0.2, 0, 0}, 0) == 1);
        CHECK(sampleFieldRaw(rings, {1.2, 0, 0}, 0) == 0);
        FieldConfig13 checker;
        checker.kind = FieldKind13::Checker; checker.scale = 0.5;
        checker.speed = 0;
        CHECK(sampleFieldRaw(checker, {0.1, 0, 0}, 0) !=
              sampleFieldRaw(checker, {1.1, 0, 0}, 0));
        // amplitude/offset/sharpness
        FieldConfig13 shaped = wave;
        shaped.amplitude = 0.5; shaped.offset = 0.25; shaped.sharpness = 2;
        CHECK_NEAR(sampleField(shaped, {1, 0, 0}, 0), 0.75, 1e-9);
        CHECK(validateFieldConfig(FieldConfig13{}).empty());
        FieldConfig13 bad;
        bad.scale = -1;
        CHECK(!validateFieldConfig(bad).empty());
        bad = {}; bad.octaves = 99;
        CHECK(!validateFieldConfig(bad).empty());
        // render
        auto layout = makeGridLayout(8, 4, {0, 5, 0}, 1, 1);
        FieldConfig13 ocean;
        CHECK(fieldPresetByName("Ocean Wave", ocean));
        auto res = renderFieldBake(layout, 90, 30, ocean);
        CHECK(res.ok);
        CHECK(res.baked.fixtureCount == 32 && res.baked.frameCount == 90);
        CHECK(res.baked.attributes.size() == 4);  // dimmer + RGB
        for (double v : res.baked.frames) CHECK(v >= 0 && v <= 1);
        auto again = renderFieldBake(layout, 90, 30, ocean);
        CHECK(res.baked.hash == again.baked.hash);  // deterministic
        FieldConfig13 noise;
        CHECK(fieldPresetByName("Nebula Noise", noise));
        auto nres = renderFieldBake(layout, 30, 30, noise);
        CHECK(nres.ok && nres.baked.hash != res.baked.hash);
        CHECK(!renderFieldBake({}, 30, 30, ocean).ok);
        CHECK(!renderFieldBake(layout, kMaxFieldFrames + 1, 30, ocean).ok);
        CHECK(factoryFieldPresets().size() >= 8);
    }
    // ---- rhythm
    {
        CHECK(patStr(euclideanPattern(3, 8)) == "10010010");
        CHECK(patStr(euclideanPattern(2, 5)) == "10010");
        CHECK(patStr(euclideanPattern(0, 8)) == "00000000");
        CHECK(patStr(euclideanPattern(8, 8)) == "11111111");
        CHECK(euclideanPattern(3, 0).empty());
        CHECK(patStr(euclideanPattern(3, 8, 1)) == "01001001");
        // evenness: gaps between hits differ by at most 1
        for (auto [p, s] : {std::pair{5, 12}, {7, 16}, {4, 9}, {11, 24}}) {
            auto pat = euclideanPattern(p, s);
            auto m = patternMetrics(pat);
            CHECK(m.hits == p);
            CHECK(m.longestRest - 0 >= 0);
            int minGap = s, maxGap = 0, last = -1, first = -1;
            for (int i = 0; i < s; ++i)
                if (pat[std::size_t(i)]) {
                    if (first < 0) first = i;
                    if (last >= 0) {
                        minGap = std::min(minGap, i - last);
                        maxGap = std::max(maxGap, i - last);
                    }
                    last = i;
                }
            int wrap = s - last + first;
            minGap = std::min(minGap, wrap);
            maxGap = std::max(maxGap, wrap);
            CHECK(maxGap - minGap <= 1);
        }
        CHECK(patStr(rotatePattern(euclideanPattern(3, 8), 8)) == "10010010");
        CHECK(patStr(invertPattern(euclideanPattern(3, 8))) == "01101101");
        CHECK(patStr(reversePattern(euclideanPattern(3, 8))) == "01001001");
        auto uni = combinePatterns(euclideanPattern(3, 8),
                                   euclideanPattern(4, 8), PatternOp13::Or);
        CHECK(uni.size() == 8);
        CHECK(patternMetrics(uni).hits >= 5);
        auto poly = combinePatterns(euclideanPattern(3, 4),
                                    euclideanPattern(2, 6), PatternOp13::And);
        CHECK(poly.size() == 12);  // LCM
        CHECK(combinePatterns(std::vector<char>(997, 1),
                              std::vector<char>(991, 1), PatternOp13::Or)
                  .empty());  // over cap
        auto m = patternMetrics(euclideanPattern(3, 8));
        CHECK(m.steps == 8 && m.hits == 3);
        CHECK_NEAR(m.density, 3.0 / 8, 1e-12);
        CHECK(m.longestRest == 2 && m.longestRun == 1);
        CHECK(patternMetrics({}).steps == 0);
        CHECK(patternMetrics(std::vector<char>(4, 1)).longestRest == 0);
        // sequencer
        SequenceConfig13 seq;
        CHECK(sequencePresetByName("Tresillo 3-8", seq));
        seq.bpm = 120; seq.stepsPerBeat = 2;  // step = 0.25 s
        seq.attackSec = 0; seq.releaseSec = 0; seq.gate = 1;
        seq.spread = SeqSpread13::Same;
        auto sres = renderSequenceBake(2, 60, 30, seq);  // 2 s = one cycle
        CHECK(sres.ok);
        // step 0 hit (accent), step 1 rest, step 3 hit
        CHECK_NEAR(sres.baked.at(0, 0, 0), seq.accentLevel, 1e-9);
        CHECK_NEAR(sres.baked.at(8, 0, 0), seq.restLevel, 1e-9);   // t=.267 step1
        CHECK_NEAR(sres.baked.at(23, 0, 0), seq.level, 1e-9);      // t=.767 step3
        seq.spread = SeqSpread13::RotatePerFixture;
        auto p0 = spreadPattern(seq, 0, 4), p1 = spreadPattern(seq, 1, 4);
        CHECK(p0 != p1);
        CHECK(patternMetrics(p1).hits == 3);
        seq.spread = SeqSpread13::InvertOdd;
        CHECK(patternMetrics(spreadPattern(seq, 1, 4)).hits == 5);
        seq.spread = SeqSpread13::MirrorHalf;
        CHECK(spreadPattern(seq, 3, 4) == reversePattern(seq.pattern));
        SequenceConfig13 bad;
        bad.pattern.clear();
        CHECK(!validateSequenceConfig(bad).empty());
        bad = {}; bad.gate = 0;
        CHECK(!validateSequenceConfig(bad).empty());
        CHECK(!renderSequenceBake(0, 30, 30, seq).ok);
        // gate: hit ends before step end
        SequenceConfig13 gated;
        gated.pattern = {1, 0};
        gated.bpm = 60; gated.stepsPerBeat = 1;  // 1 s steps
        gated.gate = 0.5; gated.attackSec = 0; gated.releaseSec = 0;
        gated.spread = SeqSpread13::Same;
        auto g = renderSequenceBake(1, 60, 30, gated);
        CHECK(g.ok);
        CHECK_NEAR(g.baked.at(3, 0, 0), 1, 1e-9);    // t=0.1 inside gate
        CHECK_NEAR(g.baked.at(20, 0, 0), 0, 1e-9);   // t=0.67 past gate
        CHECK(factorySequencePresets().size() >= 6);
    }
    // ---- movement
    {
        MovementKind13 mk;
        CHECK(movementKindFromName("figure-eight", mk) &&
              mk == MovementKind13::FigureEight);
        CHECK(!movementKindFromName("bogus", mk));
        MovementConfig13 circle;
        CHECK(movementPresetByName("Circle Chase", circle));
        auto a = movementAt(circle, 0, 8, 0);
        CHECK_NEAR(a.first, 0.5, 1e-9);          // sin(0)
        CHECK_NEAR(a.second, 0.5 + circle.ampY, 1e-9);  // cos(0)
        // phase spread: fixture 4 of 8 is half a cycle ahead
        auto b = movementAt(circle, 4, 8, 0);
        CHECK_NEAR(b.second, 0.5 - circle.ampY, 1e-9);
        MovementConfig13 unison;
        CHECK(movementPresetByName("Unison Circle", unison));
        CHECK(movementAt(unison, 0, 8, 1.3) == movementAt(unison, 5, 8, 1.3));
        // bounds for every kind
        for (auto& [name, cfg] : factoryMovementPresets())
            for (int i = 0; i < 200; ++i) {
                auto [pan, tilt] = movementAt(cfg, i % 7, 7, i * 0.37);
                CHECK(pan >= 0 && pan <= 1 && tilt >= 0 && tilt <= 1);
            }
        // random walk continuity + determinism
        MovementConfig13 walk;
        CHECK(movementPresetByName("Organic Walk", walk));
        auto w1 = movementAt(walk, 2, 8, 3.0);
        auto w2 = movementAt(walk, 2, 8, 3.01);
        CHECK(std::abs(w1.first - w2.first) < 0.05);
        CHECK(w1 == movementAt(walk, 2, 8, 3.0));
        // peak speed of a circle: amp * 2pi*freq
        auto peak = movementPeakSpeed(circle);
        CHECK_NEAR(peak.first, circle.ampX * 2 * kPi * circle.freqX, 0.02);
        MovementConfig13 bad;
        bad.ampX = 0.9;
        CHECK(!validateMovementConfig(bad).empty());
        auto bake = renderMovementBake(8, 90, 30, circle);
        CHECK(bake.fixtureCount == 8 && bake.attributes.size() == 2);
        CHECK(renderMovementBake(0, 90, 30, circle).frameCount == 0);
    }
    // ---- springs
    {
        SpringConfig13 cfg;
        cfg.stiffness = 40; cfg.dampingRatio = 1.0;
        CHECK_NEAR(springDampingCoeff(cfg), 2 * std::sqrt(40), 1e-9);
        CHECK_NEAR(springNaturalHz(cfg), std::sqrt(40) / (2 * kPi), 1e-9);
        CHECK(validateSpringConfig(cfg).empty());
        SpringConfig13 bad;
        bad.stiffness = 0;
        CHECK(!validateSpringConfig(bad).empty());
        CHECK(!cookSprings(0, cfg).ok);
        auto cooked = cookSprings(4, cfg, 0.0);
        CHECK(cooked.ok && cooked.bank.size() == 4);
        std::vector<double> targets(4, 1.0), out(4, 0);
        double prev = 0;
        for (int i = 0; i < 300; ++i) {  // 10 s at 30 fps
            cooked.bank.step(targets, 1.0 / 30, out);
            CHECK(out[0] >= prev - 1e-9);   // critical: monotone, no overshoot
            CHECK(out[0] <= 1.0 + 1e-9);
            prev = out[0];
        }
        CHECK_NEAR(out[0], 1.0, 1e-4);
        // underdamped overshoots
        SpringConfig13 under;
        under.stiffness = 60; under.dampingRatio = 0.15;
        auto ub = cookSprings(1, under, 0.0);
        std::vector<double> t1{1}, o1{0};
        double peak = 0;
        for (int i = 0; i < 120; ++i) {
            ub.bank.step(t1, 1.0 / 30, o1);
            peak = std::max(peak, o1[0]);
        }
        CHECK(peak > 1.2);
        CHECK_NEAR(o1[0], 1.0, 0.05);
        // stiff spring stays stable at frame dt (sub-stepping)
        SpringConfig13 stiff;
        stiff.stiffness = 5000; stiff.dampingRatio = 0.7;
        auto sb = cookSprings(1, stiff, 0.0);
        for (int i = 0; i < 60; ++i) sb.bank.step(t1, 1.0 / 30, o1);
        CHECK(std::isfinite(o1[0]));
        CHECK_NEAR(o1[0], 1.0, 0.01);
        // NaN target holds position
        auto hb = cookSprings(1, cfg, 0.7);
        std::vector<double> tn{kNaN};
        hb.bank.step(tn, 1.0 / 30, o1);
        CHECK_NEAR(o1[0], 0.7, 1e-12);
        // max velocity cap
        SpringConfig13 capped;
        capped.stiffness = 500; capped.dampingRatio = 0.2;
        capped.maxVelocity = 0.5;
        auto cb = cookSprings(1, capped, 0.0);
        cb.bank.step(t1, 1.0 / 30, o1);
        CHECK(std::abs(cb.bank.velocities()[0]) <= 0.5 + 1e-12);
        // springBake: step input rings, NaN preserved, primed start
        std::vector<double> fr(90 * 2, kNaN);
        for (int f = 0; f < 90; ++f) {
            fr[std::size_t(f) * 2] = f < 10 ? 0.0 : 1.0;
            fr[std::size_t(f) * 2 + 1] = f == 50 ? kNaN : 0.5;
        }
        auto bake = fx9::makeBake(2, {attr::Dimmer}, 30, fr);
        auto sprung = springBake(bake, attr::Dimmer, under);
        CHECK_NEAR(sprung.at(0, 0, 0), 0.0, 1e-12);  // primed, no sweep
        double sp = 0;
        for (int f = 0; f < 90; ++f) sp = std::max(sp, sprung.at(f, 0, 0));
        CHECK(sp > 1.1);                              // overshoot kept
        CHECK(std::isnan(sprung.at(50, 1, 0)));       // NaN preserved
        CHECK(springBake(bake, attr::Pan, under).hash == bake.hash);
    }
    // ---- pendulum & particles
    {
        CHECK_NEAR(pendulumPeriodSec(2.0), 2 * kPi * std::sqrt(2 / 9.80665),
                   1e-9);
        CHECK(pendulumPeriodSec(0) == 0);
        PendulumConfig13 pc;
        pc.lengthM = 2; pc.dampingRatio = 0; pc.startAngleDeg = 20;
        auto series = pendulumSeries(pc, 300, 30);  // 10 s
        CHECK(series.size() == 300);
        CHECK_NEAR(series[0], 0.5 + (20 * kPi / 180) / kPi, 1e-9);
        // zero crossings: period ~2.84 s -> about 7 crossings in 10 s
        int crossings = 0;
        for (std::size_t i = 1; i < series.size(); ++i)
            if ((series[i - 1] - 0.5) * (series[i] - 0.5) < 0) ++crossings;
        CHECK(crossings >= 6 && crossings <= 8);
        PendulumConfig13 damped = pc;
        damped.dampingRatio = 0.2;
        auto ds = pendulumSeries(damped, 300, 30);
        double early = 0, late = 0;
        for (int i = 0; i < 30; ++i) early = std::max(early, std::abs(ds[i] - 0.5));
        for (int i = 270; i < 300; ++i) late = std::max(late, std::abs(ds[i] - 0.5));
        CHECK(late < early * 0.5);
        CHECK(pendulumSeries(pc, 0, 30).empty());

        ParticleConfig13 part;
        part.count = 64; part.seed = 5;
        CHECK(validateParticleConfig(part).empty());
        auto pos1 = simulateParticles(part, 60, 30);
        auto pos2 = simulateParticles(part, 60, 30);
        CHECK(pos1.size() == 60u * 64u);
        CHECK(pos1 == pos2);  // deterministic
        ParticleConfig13 other = part;
        other.seed = 6;
        CHECK(simulateParticles(other, 60, 30) != pos1);
        for (auto& p : pos1) CHECK(p.y >= part.floorY - 1e-9);  // floor bounce
        ParticleConfig13 badp;
        badp.count = kMaxParticles + 1;
        CHECK(!validateParticleConfig(badp).empty());
        auto layout = makeGridLayout(6, 3, {0, 3, 0}, 1.2, 1);
        auto pbake = renderParticleBake(layout, 60, 30, part);
        CHECK(pbake.fixtureCount == 18 && pbake.frameCount == 60);
        double mx = 0;
        for (double v : pbake.frames) { CHECK(v >= 0 && v <= 1); mx = std::max(mx, v); }
        CHECK(mx > 0.1);  // something lit up
    }
    // ---- transforms
    {
        auto bake = rampBake(4, 10);
        auto mirrored = mirrorFixtures(bake);
        CHECK_NEAR(mirrored.at(0, 0, 0), bake.at(0, 3, 0), 1e-12);
        CHECK_NEAR(mirrored.at(0, 3, 0), bake.at(0, 0, 0), 1e-12);
        auto rotated = rotateFixtureOrder(bake, 1);
        CHECK_NEAR(rotated.at(0, 1, 0), bake.at(0, 0, 0), 1e-12);
        CHECK(rotateFixtureOrder(bake, 4).hash == bake.hash);
        CHECK(remapFixtures(bake, std::vector<int>{0, 0, 1, 2}).frameCount == 0);
        CHECK(remapFixtures(bake, std::vector<int>{0, 1}).frameCount == 0);
        auto kal = kaleidoscopeFixtures(rampBake(8, 5), 4);
        // second half mirrors first: fixture 7 = source 0, 4 = source 3
        CHECK_NEAR(kal.at(0, 7, 0), 0.0, 1e-12);
        CHECK_NEAR(kal.at(0, 4, 0), 0.3, 1e-12);
        CHECK_NEAR(kal.at(0, 2, 0), 0.2, 1e-12);
        auto layout = makeLineLayout(4, {3, 0, 0}, {-3, 0, 0});
        auto sorted = sortBakeByLayout(bake, layout, SortOrder13::X);
        CHECK_NEAR(sorted.at(0, 0, 0), bake.at(0, 3, 0), 1e-12);
        CHECK(sortBakeByLayout(bake, makeLineLayout(3, {}, {}),
                               SortOrder13::X).frameCount == 0);
        // propagation delay: fixture 30 m away at 30 m/s, 30 fps -> 30 fr
        std::vector<double> fr(60 * 2, 0);
        for (int f = 0; f < 60; ++f) {
            fr[std::size_t(f) * 2] = f / 60.0;
            fr[std::size_t(f) * 2 + 1] = f / 60.0;
        }
        auto wave = fx9::makeBake(2, {attr::Dimmer}, 30, fr);
        Layout13 two = {FixturePos13{}, FixturePos13{}};
        two[1].pos = {30, 0, 0};
        auto delayed = propagationDelay(wave, two, {0, 0, 0}, 30);
        CHECK_NEAR(delayed.at(40, 0, 0), 40 / 60.0, 1e-9);   // at origin
        CHECK_NEAR(delayed.at(40, 1, 0), 10 / 60.0, 1e-9);   // 30 fr later
        CHECK_NEAR(delayed.at(5, 1, 0), 0.0, 1e-9);           // head holds
        CHECK(propagationDelay(wave, two, {0, 0, 0}, 0).hash == wave.hash);
        // discrete attribute holds (no fractional gobo)
        auto dbake = rampBake(2, 60);
        auto ddelayed = propagationDelay(dbake, two, {0, 0, 0}, 25);
        for (int f = 0; f < 60; ++f) {
            double g = ddelayed.at(f, 1, 1);
            CHECK(g == 0 || g == 1);
        }
    }
    // ---- markov
    {
        MarkovConfig13 mc;
        mc.states = 2;
        mc.transitions = {0.9, 0.1, 0.5, 0.5};
        CHECK(validateMarkovConfig(mc).empty());
        auto stat = markovStationary(mc);
        CHECK(stat.size() == 2);
        // pi = [0.5/(0.1+0.5), 0.1/0.6]
        CHECK_NEAR(stat[0], 0.5 / 0.6, 1e-6);
        CHECK_NEAR(stat[0] + stat[1], 1, 1e-9);
        auto seq = markovSequence(mc, 1000);
        CHECK(seq.size() == 1000);
        CHECK(seq[0] == mc.startState);
        CHECK(seq == markovSequence(mc, 1000));  // seeded
        int zeros = 0;
        for (int s : seq) if (s == 0) ++zeros;
        CHECK(zeros > 700 && zeros < 950);  // near stationary 83%
        MarkovConfig13 bad = mc;
        bad.transitions = {0.5, 0.4, 0.5, 0.5};  // row sums to 0.9
        CHECK(!validateMarkovConfig(bad).empty());
        CHECK(markovSequence(bad, 10).empty());
        Palette13 pal;
        CHECK(paletteByName("Ocean", pal));
        auto bake = renderMarkovBake(6, 90, 30, mc, pal, 0.5);
        CHECK(bake.fixtureCount == 6 && bake.attributes.size() == 4);
        for (double v : bake.frames) CHECK(v >= 0 && v <= 1);
        CHECK(renderMarkovBake(6, 90, 30, mc, pal, 0.5).hash == bake.hash);
    }
    // ---- text interchange
    {
        FieldConfig13 cfg;
        CHECK(fieldPresetByName("Nebula Noise", cfg));
        cfg.centre = {1.5, -2, 3.25};
        FieldConfig13 back;
        std::string error;
        CHECK(fieldConfigFromText(fieldConfigToText(cfg), back, &error));
        CHECK(back == cfg);
        FieldConfig13 sentinel = cfg;
        CHECK(!fieldConfigFromText("kind=bogus\n", back, &error));
        CHECK(back == sentinel);  // atomic
        CHECK(!error.empty());
        CHECK(!fieldConfigFromText("nonsense\n", back, &error));
        CHECK(!fieldConfigFromText("scale=-2\n", back, &error));
        MovementConfig13 mv;
        CHECK(movementPresetByName("Figure Eight", mv));
        MovementConfig13 mvBack;
        CHECK(movementConfigFromText(movementConfigToText(mv), mvBack, &error));
        CHECK(mvBack == mv);
        CHECK(!movementConfigFromText("ampX=9\n", mvBack, &error));
        CHECK(mvBack == mv);
        SequenceConfig13 sq;
        CHECK(sequencePresetByName("Dense 7-16", sq));
        SequenceConfig13 sqBack;
        CHECK(sequenceConfigFromText(sequenceConfigToText(sq), sqBack, &error));
        CHECK(sqBack == sq);
        SequenceConfig13 parsed;
        CHECK(sequenceConfigFromText("pattern=x..x\nbpm=90\n", parsed, &error));
        CHECK(patStr(parsed.pattern) == "1001");
        CHECK(!sequenceConfigFromText("pattern=12\n", sqBack, &error));
        CHECK(sqBack == sq);
    }
    // ---- AI hooks
    {
        auto ripple = suggestField("rain drops on a pond", 120, 0.4);
        CHECK(ripple.presetName == "Ripple Pond");
        CHECK(ripple.confidence > 0.5 && ripple.confidence <= 0.98);
        CHECK_NEAR(ripple.config.speed, 120 / 240.0, 1e-12);  // bar-locked
        CHECK(suggestField("nebula clouds", 0, 0.3).presetName ==
              "Nebula Noise");
        CHECK(suggestField("theatre gentle", 0, 0.2).presetName ==
              "Sunset Gradient");
        CHECK(suggestField("", 0, 0.95).presetName == "Neon Checker");
        lumen::fx2::TeachLog teach;
        for (int i = 0; i < 10; ++i) teach.record(true);
        auto boosted = suggestField("spiral galaxy", 0, 0.5, &teach);
        CHECK(boosted.confidence >
              suggestField("spiral galaxy", 0, 0.5).confidence);
        auto chase = suggestMovement("circle chase", 128, 0.8);
        CHECK(chase.presetName == "Circle Chase");
        CHECK_NEAR(chase.config.freqX, 128 / 480.0, 1e-12);
        CHECK(suggestMovement("slow theatre sweep", 0, 0.2).presetName ==
              "Theatre Sweep");
        CHECK(suggestMovement("organic wander", 0, 0.3).presetName ==
              "Organic Walk");
        CHECK(!explainField(ripple.config).empty());
        CHECK(!explainMovement(chase.config).empty());
        SequenceConfig13 sq;
        CHECK(sequencePresetByName("Tresillo 3-8", sq));
        CHECK(explainSequence(sq).find("10010010") != std::string::npos);
        CHECK(explainLayout(makeGridLayout(4, 2, {0, 5, 0}, 1, 1))
                  .find("8 fixtures") != std::string::npos);
    }
    // ---- perf budgets
    {
        SpringConfig13 cfg;
        auto cooked = cookSprings(1000, cfg, 0.0);
        std::vector<double> targets(1000, 0.8), out(1000, 0);
        cooked.bank.step(targets, 1.0 / 30, out);  // warm
        g_allocs = 0;
        g_counting = true;
        cooked.bank.step(targets, 1.0 / 30, out);
        g_counting = false;
        CHECK(g_allocs == 0);  // allocation-free step
        double best = 1e9;
        for (int batch = 0; batch < 5; ++batch) {
            auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < 100; ++i)
                cooked.bank.step(targets, 1.0 / 30, out);
            auto t1 = std::chrono::steady_clock::now();
            best = std::min(best, std::chrono::duration<double, std::milli>(
                                      t1 - t0).count() / 100);
        }
        std::cout << "spring 1000/step: " << best << " ms (budget "
                  << kPerfBudgetSpringMs1000 << ")\n";
        CHECK(best < kPerfBudgetSpringMs1000);
        auto layout = makeGridLayout(32, 8, {0, 5, 0}, 0.8, 0.8);
        FieldConfig13 ocean;
        CHECK(fieldPresetByName("Ocean Wave", ocean));
        double bestField = 1e9;
        for (int run = 0; run < 3; ++run) {
            auto t0 = std::chrono::steady_clock::now();
            auto res = renderFieldBake(layout, 1800, 30, ocean);
            auto t1 = std::chrono::steady_clock::now();
            CHECK(res.ok);
            bestField = std::min(bestField,
                                 std::chrono::duration<double, std::milli>(
                                     t1 - t0).count());
        }
        std::cout << "field 256x1800: " << bestField << " ms (budget "
                  << kPerfBudgetFieldMs << ")\n";
        CHECK(bestField < kPerfBudgetFieldMs);
    }

    std::cout << (g_failures ? "FAILURES: " : "ALL PASS: ") << g_checks
              << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}
