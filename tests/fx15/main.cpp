// LUMEN fx15 tests: temporal intelligence & living systems (tempo maps,
// swing, tap tempo, beat PLL, cellular automata, Gray-Scott, boids,
// Kalman tracking/smoothing, Viterbi sequencing, genetic optimiser,
// occlusion/footprint, text, AI, perf budgets).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx8/fx8.cpp src/fx9/fx9.cpp src/fx10/fx10.cpp
//        src/fx11/fx11.cpp src/fx12/fx12.cpp src/fx13/fx13.cpp
//        src/fx14/fx14.cpp src/fx15/fx15.cpp tests/fx15/main.cpp
//        -o /tmp/fx15_tests && /tmp/fx15_tests
#include "lumen/fx15/fx15.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <new>
#include <numeric>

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

using namespace lumen::fx15;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
namespace fx14 = lumen::fx14;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static std::uint64_t rngState = 12345;
static double rnd() {
    std::uint64_t z = (rngState += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return double((z ^ (z >> 31)) >> 11) * (1.0 / 9007199254740992.0);
}
template <typename F> static double benchMs(F&& f, int batches = 5) {
    double best = 1e18;
    for (int b = 0; b < batches; ++b) {
        auto t0 = std::chrono::steady_clock::now();
        f();
        auto t1 = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    return best;
}
static Layout13 gridLayout(int cols, int rows) {
    return fx13::makeGridLayout(cols, rows, {-6, 1, 0}, 12.0 / std::max(1, cols - 1),
                                5.0 / std::max(1, rows - 1));
}

int main() {
    // ---- tempo maps
    {
        TempoMap15 flat{{0, 120}};
        CHECK(validateTempoMap(flat).empty());
        CHECK_NEAR(beatToSeconds(flat, 4), 2.0, 1e-12);
        CHECK_NEAR(beatToSeconds(flat, 0), 0.0, 1e-12);
        CHECK_NEAR(secondsToBeat(flat, 2.5), 5.0, 1e-9);
        CHECK_NEAR(bpmAtBeat(flat, 100), 120, 1e-12);
        TempoMap15 ramp{{0, 60}, {32, 120}, {64, 120}};
        CHECK_NEAR(bpmAtBeat(ramp, 16), 90, 1e-12);
        CHECK_NEAR(bpmAtBeat(ramp, -10), 60, 1e-12);   // held before first
        CHECK_NEAR(bpmAtBeat(ramp, 1000), 120, 1e-12); // held after last
        // Analytic integral vs fine Simpson integration of 60/bpm.
        double simpson = 0;
        int n = 20000;
        for (int i = 0; i <= n; ++i) {
            double beat = 64.0 * i / n;
            double w = (i == 0 || i == n) ? 1 : (i % 2 ? 4 : 2);
            simpson += w * 60.0 / bpmAtBeat(ramp, beat);
        }
        simpson *= 64.0 / n / 3;
        CHECK_NEAR(beatToSeconds(ramp, 64), simpson, 1e-6);
        for (double beat : {0.5, 7.25, 31.9, 32.0, 50.0, 200.0}) {
            double sec = beatToSeconds(ramp, beat);
            CHECK_NEAR(secondsToBeat(ramp, sec), beat, 1e-9);
        }
        CHECK(beatToSeconds(ramp, 64) < beatToSeconds(TempoMap15{{0, 60}}, 64));
        CHECK(std::isnan(beatToSeconds(TempoMap15{}, 4)));
        CHECK(!validateTempoMap(TempoMap15{{0, 120}, {0, 130}}).empty());
        CHECK(!validateTempoMap(TempoMap15{{0, 5}}).empty());
        // Swing: even slots untouched, odd slot delayed to triplet at 1.
        CHECK_NEAR(swingQuantize(1.0, 2, 1.0), 1.0, 1e-12);
        CHECK_NEAR(swingQuantize(0.5, 2, 1.0), 2.0 / 3, 1e-12);
        CHECK_NEAR(swingQuantize(0.5, 2, 0.0), 0.5, 1e-12);
        CHECK_NEAR(swingQuantize(0.51, 2, 0.5), 0.5 + 1.0 / 12, 1e-12);
        CHECK_NEAR(swingOffsetBeats(-1, 2, 1.0), 1.0 / 6, 1e-12);
        CHECK_NEAR(swingQuantize(0.5, 0, 1.0), 0.5, 1e-12);
        // Tap tempo with one wild interval.
        std::vector<double> taps;
        for (int i = 0; i <= 10; ++i) taps.push_back(i * 0.5);
        taps.push_back(5.0 + 0.5 + 0.2);  // stray double-tap
        taps.push_back(6.0);
        auto tap = tapTempo(taps);
        CHECK(tap.ok);
        CHECK_NEAR(tap.bpm, 120, 3);
        CHECK(tap.confidence > 0.5);
        CHECK(!tapTempo(std::vector<double>{0, 0.5}).ok);
        CHECK(!tapTempo(std::vector<double>{0, 0.5, 0.4}).ok);
    }
    // ---- beat tracker PLL
    {
        BeatTracker15 tracker({120});
        CHECK(std::isnan(tracker.beatAt(0)));
        double period = 60.0 / 128;  // true tempo differs from initial
        BeatUpdate15 last;
        for (int i = 0; i < 40; ++i) {
            double jitter = (rnd() - 0.5) * 0.01;
            last = tracker.update(1.0 + i * period + jitter);
            CHECK(last.accepted);
        }
        CHECK_NEAR(tracker.bpm(), 128, 2.0);
        CHECK(last.locked);
        CHECK(tracker.confidence() > 0.75);
        double bpmBefore = tracker.bpm();
        // Syncopated onset 0.45 beat off-grid: rejected, grid untouched.
        double next = tracker.nextBeatSec(1.0 + 40 * period);
        auto outlier = tracker.update(next - 0.55 * period);
        CHECK(!outlier.accepted);
        CHECK_NEAR(tracker.bpm(), bpmBefore, 1e-12);
        CHECK(tracker.outliers() >= 1);
        // Tempo drift: period shrinks 120 -> 132 over 60 beats.
        BeatTracker15 drift({120});
        double t = 0;
        for (int i = 0; i < 80; ++i) {
            drift.update(t);
            double bpm = 120 + 12.0 * std::min(1.0, i / 60.0);
            t += 60.0 / bpm;
        }
        CHECK(drift.bpm() > 128);
        CHECK_NEAR(drift.beatAt(t), std::round(drift.beatAt(t)), 0.1);
    }
    // ---- beat pulse bake
    {
        BeatPulseConfig15 cfg;
        cfg.tempo = {{0, 120}};
        cfg.decayBeats = 0.4;
        auto r = renderBeatPulseBake(8, 60, 30, cfg);
        CHECK(r.ok);
        int dim = r.baked.attrColumn(attr::Dimmer);
        CHECK_NEAR(r.baked.at(0, 0, dim), 1.0, 1e-9);    // beat 0 at t=0
        CHECK(r.baked.at(7, 0, dim) < 0.6);                // decayed
        CHECK_NEAR(r.baked.at(15, 0, dim), 1.0, 1e-6);   // beat 1 at 0.5 s
        cfg.spreadBeats = 1.0;
        auto spread = renderBeatPulseBake(8, 60, 30, cfg);
        CHECK(spread.baked.at(0, 7, dim) > spread.baked.at(0, 3, dim));
        for (auto& [name, preset] : factoryBeatPulsePresets()) {
            auto pr = renderBeatPulseBake(16, 90, 30, preset);
            CHECK(pr.ok);
            BeatPulseConfig15 byName;
            CHECK(beatPulsePresetByName(name, byName));
            CHECK(byName == preset);
        }
        BeatPulseConfig15 bad;
        bad.subdivision = 0;
        CHECK(!renderBeatPulseBake(8, 60, 30, bad).ok);
    }
    // ---- cellular automata
    {
        // Glider: population 5 forever, translates by (1,1) every 4 gens.
        CaConfig15 cfg;
        cfg.kind = CaKind15::Life; cfg.width = 32; cfg.height = 24;
        cfg.seedMode = CaSeed15::Glider; cfg.wrap = false; cfg.ghostDecay = 0;
        auto cooked = cookCa(cfg);
        CHECK(cooked.ok);
        auto& ca = cooked.ca;
        CHECK(ca.population() == 5);
        std::vector<std::pair<int,int>> before;
        for (int y = 0; y < ca.height(); ++y)
            for (int x = 0; x < ca.width(); ++x)
                if (ca.cell(x, y) == 1) before.emplace_back(x, y);
        for (int i = 0; i < 4; ++i) ca.step();
        CHECK(ca.population() == 5);
        for (auto& [x, y] : before) CHECK(ca.cell(x + 1, y + 1) == 1);
        // Blinker period 2.
        cfg.seedMode = CaSeed15::Random; cfg.density = 0;
        auto blink = cookCa(cfg);
        blink.ca.setCell(5, 5, 1); blink.ca.setCell(6, 5, 1);
        blink.ca.setCell(7, 5, 1);
        blink.ca.step();
        CHECK(blink.ca.cell(6, 4) == 1 && blink.ca.cell(6, 6) == 1);
        CHECK(blink.ca.cell(5, 5) == 0);
        blink.ca.step();
        CHECK(blink.ca.cell(5, 5) == 1 && blink.ca.cell(7, 5) == 1);
        // Elementary rule 90 from a single cell: two cells at +-1, then +-2.
        CaConfig15 el;
        el.kind = CaKind15::Elementary; el.rule = 90; el.width = 65;
        el.seedMode = CaSeed15::Single; el.wrap = false;
        auto e = cookCa(el);
        CHECK(e.ca.population() == 1);
        e.ca.step();
        CHECK(e.ca.population() == 2);
        CHECK(e.ca.cell(31, 0) == 1 && e.ca.cell(33, 0) == 1);
        e.ca.step();
        CHECK(e.ca.cell(30, 0) == 1 && e.ca.cell(34, 0) == 1);
        el.rule = 0;
        auto dead = cookCa(el);
        dead.ca.step();
        CHECK(dead.ca.population() == 0);
        el.rule = 255;
        auto full = cookCa(el);
        full.ca.step();
        CHECK(full.ca.population() == 65);
        // Brian's Brain state cycle.
        CaConfig15 bb;
        bb.kind = CaKind15::BriansBrain; bb.width = 16; bb.height = 16;
        bb.density = 0; bb.seedMode = CaSeed15::Random;
        auto brain = cookCa(bb);
        brain.ca.setCell(8, 8, 1);
        brain.ca.step();
        CHECK(brain.ca.cell(8, 8) == 2);
        brain.ca.step();
        CHECK(brain.ca.cell(8, 8) == 0);
        // Ghost glow decays after death.
        CaConfig15 ghost;
        ghost.kind = CaKind15::Life; ghost.width = 8; ghost.height = 8;
        ghost.density = 0; ghost.ghostDecay = 0.5;
        auto g = cookCa(ghost);
        g.ca.setCell(4, 4, 1);
        g.ca.step();  // lone cell dies
        CHECK_NEAR(g.ca.glow(4, 4), 0.5, 1e-6);
        // Determinism + allocation-free step.
        CaConfig15 life;
        life.colorize = true;
        auto layout = gridLayout(16, 8);
        auto bake1 = renderCaBake(layout, 120, 30, life);
        auto bake2 = renderCaBake(layout, 120, 30, life);
        CHECK(bake1.ok && bake1.baked.hash == bake2.baked.hash);
        life.seed = 99;
        CHECK(renderCaBake(layout, 120, 30, life).baked.hash != bake1.baked.hash);
        auto big = cookCa(CaConfig15{});
        g_counting = true; g_allocs = 0;
        for (int i = 0; i < 50; ++i) big.ca.step();
        g_counting = false;
        CHECK(g_allocs == 0);
        for (auto& [name, preset] : factoryCaPresets()) {
            CHECK(renderCaBake(layout, 30, 30, preset).ok);
            CaConfig15 byName;
            CHECK(caPresetByName(name, byName) && byName == preset);
        }
        CaConfig15 bad; bad.rule = 300;
        CHECK(!cookCa(bad).ok);
    }
    // ---- Gray-Scott
    {
        GrayScottConfig15 cfg;
        cfg.width = 64; cfg.height = 64;
        auto cooked = cookGrayScott(cfg);
        CHECK(cooked.ok);
        double mean0 = cooked.sim.meanB();
        cooked.sim.stepN(300);
        CHECK(cooked.sim.maxB() > 0.2);
        CHECK(cooked.sim.meanB() > mean0);       // pattern spreads
        CHECK(cooked.sim.meanB() < 0.6);
        CHECK(cooked.sim.sampleB(0.5, 0.5) >= 0);
        CHECK(cooked.sim.sampleB(-1, 2) >= 0);  // clamped uv
        // Determinism.
        auto again = cookGrayScott(cfg);
        again.sim.stepN(300);
        CHECK_NEAR(again.sim.meanB(), cooked.sim.meanB(), 1e-12);
        // Allocation-free step.
        g_counting = true; g_allocs = 0;
        cooked.sim.stepN(20);
        g_counting = false;
        CHECK(g_allocs == 0);
        // Stability guard.
        GrayScottConfig15 unstable = cfg;
        unstable.dt = 2.0;
        CHECK(!cookGrayScott(unstable).ok);
        auto layout = gridLayout(16, 8);
        for (auto& [name, preset] : factoryGrayScottPresets()) {
            preset.width = 48; preset.height = 48;
            auto r = renderGrayScottBake(layout, 30, 30, preset);
            CHECK(r.ok);
            GrayScottConfig15 byName;
            CHECK(grayScottPresetByName(name, byName));
        }
        auto bake = renderGrayScottBake(layout, 60, 30, cfg);
        CHECK(bake.ok);
        CHECK(bake.baked.attrColumn(attr::Red) >= 0);  // colorize default
    }
    // ---- boids
    {
        BoidsConfig15 cfg;
        cfg.count = 80;
        auto cooked = cookBoids(cfg);
        CHECK(cooked.ok);
        auto& flock = cooked.flock;
        for (int i = 0; i < 300; ++i) flock.step(1.0 / 30);
        for (auto& p : flock.positions()) {
            CHECK(p.x >= cfg.boundsMin.x - 1e-9 && p.x <= cfg.boundsMax.x + 1e-9);
            CHECK(p.y >= cfg.boundsMin.y - 1e-9 && p.y <= cfg.boundsMax.y + 1e-9);
            CHECK(p.z >= cfg.boundsMin.z - 1e-9 && p.z <= cfg.boundsMax.z + 1e-9);
        }
        for (auto& v : flock.velocities())
            CHECK(fx13::length13(v) <= cfg.maxSpeed + 1e-9);
        CHECK(flock.polarization() >= 0 && flock.polarization() <= 1);
        CHECK(flock.meanSpeed() > 0.5);
        // Determinism.
        auto again = cookBoids(cfg);
        for (int i = 0; i < 300; ++i) again.flock.step(1.0 / 30);
        CHECK(again.flock.positions()[0] == flock.positions()[0]);
        // Allocation-free step.
        g_counting = true; g_allocs = 0;
        flock.step(1.0 / 30);
        g_counting = false;
        CHECK(g_allocs == 0);
        // Cohesion: mean distance to centroid shrinks under Swarm Orb.
        BoidsConfig15 orb;
        CHECK(boidsPresetByName("Swarm Orb", orb));
        auto swarm = cookBoids(orb);
        auto meanRadius = [&]() {
            Vec3 c = swarm.flock.centroid();
            double s = 0;
            for (auto& p : swarm.flock.positions()) s += fx13::distance13(p, c);
            return s / swarm.flock.count();
        };
        double r0 = meanRadius();
        for (int i = 0; i < 600; ++i) swarm.flock.step(1.0 / 30);
        CHECK(meanRadius() < r0);
        // Aim bake ranges.
        auto layout = gridLayout(12, 4);
        BoidAimConfig15 aim;
        aim.flock.count = 40;
        auto bake = renderBoidAimBake(layout, 90, 30, aim);
        CHECK(bake.ok);
        for (double cell : bake.baked.frames)
            CHECK(cell >= 0 && cell <= 1);
        for (auto& [name, preset] : factoryBoidsPresets()) {
            preset.count = 32;
            BoidAimConfig15 a; a.flock = preset;
            CHECK(renderBoidAimBake(layout, 20, 30, a).ok);
            BoidsConfig15 byName;
            CHECK(boidsPresetByName(name, byName));
        }
        BoidsConfig15 bad; bad.count = 0;
        CHECK(!cookBoids(bad).ok);
    }
    // ---- Kalman tracking + smoothing + follow bake
    {
        // Truth: constant velocity; observations noisy (sigma ~0.2 m).
        int frames = 240;
        double dt = 1.0 / 30;
        std::vector<Vec3> truth(frames), obs(frames);
        for (int i = 0; i < frames; ++i) {
            double t = i * dt;
            truth[i] = {-4 + 1.1 * t, 1.7 + 0.15 * std::sin(t), 2 - 0.4 * t};
            auto noise = [&]() {
                return (rnd() + rnd() + rnd() - 1.5) / 1.5 * 0.35;
            };
            obs[i] = {truth[i].x + noise(), truth[i].y + noise(),
                      truth[i].z + noise()};
        }
        KalmanTracker15 tracker;
        tracker.init(obs[0]);
        double rawErr = 0, filtErr = 0;
        int counted = 0;
        for (int i = 1; i < frames; ++i) {
            tracker.predict(dt);
            double innov = tracker.update(obs[i]);
            CHECK(std::isfinite(innov));
            if (i > 30) {
                rawErr += std::pow(fx13::distance13(obs[i], truth[i]), 2);
                filtErr += std::pow(fx13::distance13(tracker.position(), truth[i]), 2);
                ++counted;
            }
        }
        CHECK(std::sqrt(filtErr / counted) < std::sqrt(rawErr / counted));
        CHECK(tracker.positionVariance() < 0.04);
        CHECK_NEAR(tracker.velocity().x, 1.1, 0.25);
        Vec3 ahead = tracker.predictAhead(0.5);
        CHECK(ahead.x > tracker.position().x);
        // Dropout: predict-only keeps moving, innovation NaN.
        Vec3 before = tracker.position();
        tracker.predict(dt);
        CHECK(std::isnan(tracker.update({kNaN, kNaN, kNaN})));
        CHECK(tracker.position().x > before.x);
        // RTS smoother beats raw observations.
        auto smoothed = smoothTrack(obs, dt);
        CHECK(int(smoothed.size()) == frames);
        double smoothErr = 0;
        for (int i = 30; i < frames; ++i)
            smoothErr += std::pow(fx13::distance13(smoothed[i], truth[i]), 2);
        CHECK(std::sqrt(smoothErr / counted) < std::sqrt(rawErr / counted));
        CHECK(smoothTrack({}, dt).empty());
        // Follow bake with dropouts.
        auto obsDrop = obs;
        for (int i = 100; i < 115; ++i) obsDrop[i] = {kNaN, kNaN, kNaN};
        auto layout = gridLayout(8, 2);
        auto follow = renderFollowBake(layout, frames, 30, obsDrop);
        CHECK(follow.ok);
        CHECK(follow.dropouts == 15);
        CHECK(fx13::distance13(follow.track.back(), truth.back()) < 0.5);
        for (double cell : follow.baked.frames)
            CHECK(cell >= 0 && cell <= 1);
        CHECK(!renderFollowBake(layout, frames, 30,
                                std::span<const Vec3>(obs.data(), 10)).ok);
    }
    // ---- Viterbi sequencing (optimality vs brute force)
    {
        std::vector<LookState15> looks = {
            {"dark", 0.1, 0.3, 0.1, 0.2}, {"glow", 0.4, 0.6, 0.3, 0.5},
            {"drive", 0.75, 0.9, 0.8, 0.7}, {"peak", 1.0, 1.0, 1.0, 0.9}};
        auto costOf = [&](const std::vector<int>& seq,
                          const std::vector<double>& target,
                          const SequenceConfig15& cfg) {
            double cost = 0;
            for (std::size_t i = 0; i < seq.size(); ++i) {
                double e = looks[seq[i]].energy - target[i];
                cost += cfg.energyWeight * e * e;
                if (i && seq[i] != seq[i - 1]) {
                    double dm = looks[seq[i]].movement - looks[seq[i-1]].movement;
                    double dc = looks[seq[i]].colour - looks[seq[i-1]].colour;
                    cost += cfg.switchPenalty + cfg.featureWeight * std::hypot(dm, dc);
                }
            }
            return cost;
        };
        for (int maxRep : {0, 2, 3}) {
            std::vector<double> target;
            for (int i = 0; i < 8; ++i) target.push_back(rnd());
            SequenceConfig15 cfg;
            cfg.maxRepeats = maxRep;
            auto plan = planSequence(looks, target, cfg);
            CHECK(plan.ok);
            // Brute force over all 4^8 sequences.
            double best = 1e18;
            std::vector<int> seq(8, 0);
            std::function<void(int)> go = [&](int bar) {
                if (bar == 8) {
                    if (maxRep > 0) {
                        int run = 1;
                        for (int i = 1; i < 8; ++i) {
                            run = seq[i] == seq[i-1] ? run + 1 : 1;
                            if (run > maxRep) return;
                        }
                    }
                    best = std::min(best, costOf(seq, target, cfg));
                    return;
                }
                for (int s = 0; s < 4; ++s) { seq[bar] = s; go(bar + 1); }
            };
            go(0);
            CHECK_NEAR(plan.totalCost, best, 1e-9);
            CHECK_NEAR(costOf(plan.sequence, target, cfg), plan.totalCost, 1e-9);
        }
        // Energy arc shapes.
        auto build = makeEnergyArc(ArcKind15::Build, 32);
        CHECK(build.size() == 32);
        CHECK(build.front() < build.back());
        for (double v : build) CHECK(v >= 0 && v <= 1);
        auto finale = makeEnergyArc(ArcKind15::Finale, 32);
        CHECK(finale.back() > finale[16]);
        CHECK(makeEnergyArc(ArcKind15::Wave, 0).empty());
        ArcKind15 arc;
        CHECK(arcKindFromName("peak-drop", arc) && arc == ArcKind15::PeakDrop);
        // Plan follows a build arc upward.
        auto plan = planSequence(looks, build);
        CHECK(plan.ok);
        CHECK(looks[plan.sequence.back()].energy >
              looks[plan.sequence.front()].energy);
        CHECK(plan.meanEnergyError < 0.25);
        // Apply intensity with crossfade + NaN preservation.
        std::vector<double> cells(60 * 2, 1.0);
        cells[0] = kNaN;
        auto bake = fx9::makeBake(2, {attr::Dimmer}, 30, cells);
        std::vector<int> seq = {0, 3};  // intensity 0.3 -> 1.0, 30 f/bar
        auto applied = applySequenceIntensity(bake, looks, seq, 30, 10);
        int dim = applied.attrColumn(attr::Dimmer);
        CHECK(std::isnan(applied.at(0, 0, dim)));
        CHECK_NEAR(applied.at(20, 0, dim), 0.3, 1e-9);
        CHECK_NEAR(applied.at(59, 0, dim), 1.0, 1e-9);
        double mid = applied.at(32, 0, dim);
        CHECK(mid > 0.3 && mid < 1.0);  // crossfading
        CHECK(!planSequence({}, build).ok);
    }
    // ---- genetic optimiser
    {
        GaConfig15 cfg;
        cfg.population = 40; cfg.generations = 50; cfg.seed = 7;
        std::vector<std::pair<double,double>> bounds{{-3, 3}, {-3, 3}};
        auto objective = [](std::span<const double> g) {
            return -((g[0] - 1) * (g[0] - 1) + (g[1] + 2) * (g[1] + 2));
        };
        auto r = evolveGa(cfg, bounds, objective);
        CHECK(r.ok);
        CHECK_NEAR(r.bestGenes[0], 1.0, 0.15);
        CHECK_NEAR(r.bestGenes[1], -2.0, 0.15);
        CHECK(r.bestFitness > -0.05);
        CHECK(r.evaluations == 40 * 50);
        CHECK(int(r.history.size()) == 50);
        for (std::size_t i = 1; i < r.history.size(); ++i)
            CHECK(r.history[i] >= r.history[i-1]);  // elitism monotone
        auto r2 = evolveGa(cfg, bounds, objective);
        CHECK(r2.bestGenes == r.bestGenes);          // deterministic
        cfg.seed = 8;
        CHECK(evolveGa(cfg, bounds, objective).ok);
        GaConfig15 bad; bad.population = 2;
        CHECK(!evolveGa(bad, bounds, objective).ok);
    }
    // ---- occlusion + footprint
    {
        Occluder15 sphere;
        sphere.centre = {0, 3, 0}; sphere.radius = 1; sphere.opacity = 1;
        CHECK_NEAR(segmentTransmittance({-5, 3, 0}, {5, 3, 0}, std::vector<Occluder15>{sphere}),
                   0.0, 1e-12);
        CHECK_NEAR(segmentTransmittance({-5, 6, 0}, {5, 6, 0}, std::vector<Occluder15>{sphere}),
                   1.0, 1e-12);  // passes above
        sphere.opacity = 0.5;
        CHECK_NEAR(segmentTransmittance({-5, 3, 0}, {5, 3, 0}, std::vector<Occluder15>{sphere}),
                   0.5, 1e-12);
        sphere.opacity = 1;
        // Beyond the target: no shadow.
        CHECK_NEAR(segmentTransmittance({-5, 3, 0}, {-2, 3, 0}, std::vector<Occluder15>{sphere}),
                   1.0, 1e-12);
        // Origin inside: does not block.
        CHECK_NEAR(segmentTransmittance({0, 3, 0}, {5, 3, 0}, std::vector<Occluder15>{sphere}),
                   1.0, 1e-12);
        // Grazing soft edge: half-radius offset -> sqrt(1-0.25) coverage.
        double graze = segmentTransmittance({-5, 3.5, 0}, {5, 3.5, 0}, std::vector<Occluder15>{sphere});
        CHECK_NEAR(graze, 1 - std::sqrt(0.75), 1e-9);
        Occluder15 box;
        box.kind = OccluderKind15::Box;
        box.centre = {0, 3, 0}; box.halfExtents = {1, 1, 1};
        CHECK_NEAR(segmentTransmittance({-5, 3, 0}, {5, 3, 0}, std::vector<Occluder15>{box}), 0, 1e-12);
        CHECK_NEAR(segmentTransmittance({-5, 5.5, 0}, {5, 5.5, 0}, std::vector<Occluder15>{box}), 1, 1e-12);
        // Moving occluder crosses the beam over time.
        Occluder15 moving = sphere;
        moving.centre = {0, 0, 0};
        moving.velocity = {0, 1, 0};
        CHECK_NEAR(segmentTransmittance({-5, 3, 0}, {5, 3, 0}, std::vector<Occluder15>{moving}, 0),
                   1, 1e-12);
        CHECK_NEAR(segmentTransmittance({-5, 3, 0}, {5, 3, 0}, std::vector<Occluder15>{moving}, 3),
                   0, 1e-12);
        CHECK(validateOccluders(std::vector<Occluder15>{sphere}).empty());
        // Apply to bake, NaN preserved.
        Layout13 layout = {{{-5, 3, 0}}, {{-5, 6, 0}}};
        std::vector<double> cells = {1.0, 1.0, kNaN, 1.0};
        auto bake = fx9::makeBake(2, {attr::Dimmer}, 30, cells);
        auto shadowed = applyOcclusion(bake, layout, {5, 3, 0}, std::vector<Occluder15>{sphere});
        int dim = shadowed.attrColumn(attr::Dimmer);
        CHECK_NEAR(shadowed.at(0, 0, dim), 0, 1e-12);
        CHECK_NEAR(shadowed.at(0, 1, dim), 1, 1e-12);
        CHECK(std::isnan(shadowed.at(1, 0, dim)));
        // Footprint: steep down-tilt hits floor ahead; up-tilt misses.
        fx14::OrientedFixture14 fixture;
        fixture.base.pos = {0, 6, -4};
        auto pool = beamFootprint(fixture, 0.5, 0.25, 0.5, 0);
        CHECK(pool.ok);
        CHECK(pool.centre.z > -4);
        CHECK_NEAR(pool.centre.y, 0, 1e-9);
        CHECK(pool.radiusMajor >= pool.radiusMinor);
        CHECK(pool.radiusMinor > 0);
        CHECK(!beamFootprint(fixture, 0.5, 0.75, 0.5, 0).ok);
        // Hanging mount (pitch 90): centre aim = straight down, round pool.
        fixture.mount = {0, 90, 0};
        auto down = beamFootprint(fixture, 0.5, 0.5, 0.5, 0);
        CHECK(down.ok);
        CHECK_NEAR(down.centre.x, 0, 1e-6);
        CHECK_NEAR(down.centre.z, -4, 1e-6);
        CHECK_NEAR(down.radiusMajor, down.radiusMinor, 1e-6);
        CHECK_NEAR(down.distance, 6, 1e-6);
    }
    // ---- text interchange (atomic)
    {
        TempoMap15 map{{0, 100}, {16, 128.5}, {48, 90}};
        TempoMap15 back;
        std::string error;
        CHECK(tempoMapFromText(tempoMapToText(map), back, &error));
        CHECK(back == map);
        TempoMap15 sentinel{{0, 111}};
        TempoMap15 out = sentinel;
        CHECK(!tempoMapFromText("tempo15 1\npoint 0 nope\n", out, &error));
        CHECK(out == sentinel);
        CHECK(!error.empty());
        CaConfig15 ca;
        CHECK(caPresetByName("Brian's Brain Sparks", ca));
        CaConfig15 caBack;
        CHECK(caConfigFromText(caConfigToText(ca), caBack, &error));
        CHECK(caBack == ca);
        CaConfig15 caSentinel;
        caSentinel.width = 33;
        CaConfig15 caOut = caSentinel;
        CHECK(!caConfigFromText("ca15 1\nbogus=1\n", caOut, &error));
        CHECK(caOut == caSentinel);
        GrayScottConfig15 gs;
        CHECK(grayScottPresetByName("Maze", gs));
        GrayScottConfig15 gsBack;
        CHECK(grayScottConfigFromText(grayScottConfigToText(gs), gsBack, &error));
        CHECK(gsBack == gs);
        GrayScottConfig15 gsOut = gs;
        CHECK(!grayScottConfigFromText("grayscott15 1\ndt=9\n", gsOut, &error));
        CHECK(gsOut == gs);
    }
    // ---- AI hooks
    {
        auto coral = suggestLiving("organic coral growing slowly", 0.4);
        CHECK(coral.kind == LivingKind15::GrayScott);
        CHECK(coral.presetName == "Coral Growth");
        auto flock = suggestLiving("murmuration of birds", 0.6);
        CHECK(flock.kind == LivingKind15::Boids);
        auto life = suggestLiving("game of life pixels", 0.5);
        CHECK(life.kind == LivingKind15::Cellular);
        auto beat = suggestLiving("swung groove on the beat", 0.8);
        CHECK(beat.kind == LivingKind15::BeatPulse);
        CHECK(beat.presetName == "Swung Groove");
        auto vague = suggestLiving("something nice", 0.9);
        CHECK(vague.confidence < beat.confidence);
        lumen::fx2::TeachLog teach;
        for (int i = 0; i < 10; ++i) teach.record(true);
        CHECK(suggestLiving("coral", 0.5, &teach).confidence >
              suggestLiving("coral", 0.5).confidence);
        CHECK(!explainTempo(TempoMap15{{0, 120}, {32, 140}}).empty());
        CHECK(!explainCa(CaConfig15{}).empty());
        CHECK(!explainGrayScott(GrayScottConfig15{}).empty());
        CHECK(!explainBoids(BoidsConfig15{}).empty());
        CHECK(!explainOcclusion(std::vector<Occluder15>{Occluder15{}}).empty());
        std::vector<LookState15> looks{{"a", 0.2, 0.5, 0, 0}, {"b", 0.9, 1, 1, 1}};
        auto plan = planSequence(looks, makeEnergyArc(ArcKind15::Build, 16));
        CHECK(!explainSequence(plan, looks).empty());
    }
    // ---- perf budgets
    {
        GrayScottConfig15 gs;
        gs.width = 128; gs.height = 128;
        auto sim = cookGrayScott(gs);
        double gsMs = benchMs([&]() { sim.sim.step(); });
        std::cout << "perf gray-scott 128x128 step: " << gsMs << " ms (budget "
                  << kPerfBudgetGrayScottMs << ")\n";
        CHECK(gsMs < 4 * kPerfBudgetGrayScottMs);  // CI headroom: budgets calibrated on Linux -O3; MSVC /O2 + shared runner (chunk2 ctest red suspect, Astro)
        BoidsConfig15 bc;
        bc.count = 512;
        auto flock = cookBoids(bc);
        double boidsMs = benchMs([&]() { flock.flock.step(1.0 / 30); });
        std::cout << "perf boids 512 step: " << boidsMs << " ms (budget "
                  << kPerfBudgetBoidsMs << ")\n";
        CHECK(boidsMs < 4 * kPerfBudgetBoidsMs);  // CI headroom: budgets calibrated on Linux -O3; MSVC /O2 + shared runner (chunk2 ctest red suspect, Astro)
        auto layout = gridLayout(32, 8);  // 256 fixtures
        CaConfig15 ca;
        double caMs = benchMs([&]() {
            auto r = renderCaBake(layout, 1800, 30, ca);
            if (!r.ok) std::exit(2);
        }, 3);
        std::cout << "perf ca bake 256fx x 1800: " << caMs << " ms (budget "
                  << kPerfBudgetCaMs << ")\n";
        CHECK(caMs < 4 * kPerfBudgetCaMs);  // CI headroom: budgets calibrated on Linux -O3; MSVC /O2 + shared runner (chunk2 ctest red suspect, Astro)
        std::vector<LookState15> looks;
        for (int i = 0; i < 32; ++i)
            looks.push_back({"look" + std::to_string(i), i / 31.0, 1.0,
                             rnd(), rnd()});
        auto arc = makeEnergyArc(ArcKind15::Wave, 64);
        SequenceConfig15 scfg;
        scfg.maxRepeats = 4;
        double vitMs = benchMs([&]() {
            auto r = planSequence(looks, arc, scfg);
            if (!r.ok) std::exit(2);
        });
        std::cout << "perf viterbi 64x32: " << vitMs << " ms (budget "
                  << kPerfBudgetViterbiMs << ")\n";
        CHECK(vitMs < 4 * kPerfBudgetViterbiMs);  // CI headroom: budgets calibrated on Linux -O3; MSVC /O2 + shared runner (chunk2 ctest red suspect, Astro)
        KalmanTracker15 tracker;
        tracker.init({0, 0, 0});
        double kalMs = benchMs([&]() {
            for (int i = 0; i < 1000; ++i) {
                tracker.predict(1.0 / 30);
                tracker.update({i * 0.01, 1, 2});
            }
        });
        std::cout << "perf kalman 1000 predict+update: " << kalMs
                  << " ms (budget " << kPerfBudgetKalmanMs << ")\n";
        CHECK(kalMs < 4 * kPerfBudgetKalmanMs);  // CI headroom: budgets calibrated on Linux -O3; MSVC /O2 + shared runner (chunk2 ctest red suspect, Astro)
    }

    std::cout << (g_failures ? "FAILED " : "PASSED ") << (g_checks - g_failures)
              << "/" << g_checks << " checks\n";
    return g_failures ? 1 : 0;
}
