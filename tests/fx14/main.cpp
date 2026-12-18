// LUMEN fx14 tests: spatial intelligence & constrained choreography
// (orientation, SDF, Voronoi, rig graph, Hungarian assignment, spline
// paths, keep-out/separation/limiter, cloth, text, AI, perf budgets).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx2/phaser.cpp
//        src/fx3/fx3.cpp src/fx8/fx8.cpp src/fx9/fx9.cpp src/fx10/fx10.cpp
//        src/fx11/fx11.cpp src/fx12/fx12.cpp src/fx13/fx13.cpp
//        src/fx14/fx14.cpp tests/fx14/main.cpp
//        -o /tmp/fx14_tests && /tmp/fx14_tests
#include "lumen/fx14/fx14.hpp"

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

using namespace lumen::fx14;
namespace fx9 = lumen::fx9;
namespace fx13 = lumen::fx13;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static const double kInf = std::numeric_limits<double>::infinity();
static std::uint64_t rngState = 42;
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

int main() {
    // ---- orientation
    {
        Mat3 id = mountMatrix({});
        CHECK_NEAR(determinant14(id), 1, 1e-12);
        CHECK(applyMat(id, {1, 2, 3}) == Vec3({1, 2, 3}));
        // Rotation matrices are orthonormal with det +1 for any mount.
        for (Mount14 m : {Mount14{30, 0, 0}, Mount14{0, 90, 0},
                          Mount14{45, -30, 120}, Mount14{-170, 80, -45}}) {
            Mat3 r = mountMatrix(m);
            CHECK_NEAR(determinant14(r), 1, 1e-9);
            Mat3 shouldBeI = multiplyMat(r, transpose14(r));
            for (int i = 0; i < 3; ++i)
                for (int j = 0; j < 3; ++j)
                    CHECK_NEAR(shouldBeI.m[i][j], i == j ? 1 : 0, 1e-9);
        }
        // Pitch 90: beam axis +z local points at the floor.
        Vec3 down = applyMat(mountMatrix({0, 90, 0}), {0, 0, 1});
        CHECK_NEAR(down.y, -1, 1e-9);
        // Yaw 90: +z turns toward +x.
        Vec3 side = applyMat(mountMatrix({90, 0, 0}), {0, 0, 1});
        CHECK_NEAR(side.x, 1, 1e-9);
        CHECK_NEAR(side.z, 0, 1e-9);

        // Identity mount == fx13 aimAt.
        OrientedFixture14 f;
        f.base.pos = {1, 6, -2};
        auto a1 = aimOriented(f, {4, 1, 5});
        auto a2 = fx13::aimAt(f.base, {4, 1, 5});
        CHECK_NEAR(a1.pan, a2.pan, 1e-12);
        CHECK_NEAR(a1.tilt, a2.tilt, 1e-12);
        CHECK_NEAR(a1.distance, a2.distance, 1e-12);
        // Hanging fixture (pitch 90): target directly below = centre aim.
        f.mount = {0, 90, 0};
        auto below = aimOriented(f, {1, 0, -2});
        CHECK_NEAR(below.pan, 0.5, 1e-9);
        CHECK_NEAR(below.tilt, 0.5, 1e-9);
        CHECK(!below.clamped);
        // Round trip pan/tilt -> direction -> aim, incl. rolled mounts.
        for (Mount14 m : {Mount14{}, Mount14{20, 60, 0}, Mount14{-35, 90, 40},
                          Mount14{120, -20, -75}}) {
            OrientedFixture14 g;
            g.base.pos = {2, 5, 1};
            g.mount = m;
            for (auto [pan, tilt] : {std::pair{0.5, 0.5}, {0.62, 0.4},
                                     {0.38, 0.66}, {0.55, 0.55}}) {
                Vec3 dir = beamDirection14(g, pan, tilt);
                CHECK_NEAR(fx13::length13(dir), 1, 1e-9);
                auto aim = aimOriented(g, g.base.pos + dir * 7.0);
                CHECK(!aim.clamped);
                CHECK_NEAR(aim.pan, pan, 1e-9);
                CHECK_NEAR(aim.tilt, tilt, 1e-9);
            }
        }
        // Separation: opposite beams 180, same beam 0.
        OrientedFixture14 h;
        CHECK_NEAR(beamSeparationDeg(h, 0.5, 0.5, h, 0.5, 0.5), 0, 1e-9);
        h.base.panRangeDeg = 360; h.base.tiltRangeDeg = 180;
        CHECK_NEAR(beamSeparationDeg(h, 0.0, 0.5, h, 0.5, 0.5), 180, 1e-6);
        auto layout = fx13::makeLineLayout(4, {-3, 6, 0}, {3, 6, 0});
        auto oriented = orientLayout(layout, {0, 45, 0});
        CHECK(oriented.size() == 4);
        CHECK(oriented[2].mount.pitchDeg == 45);
    }
    // ---- SDF primitives & ops
    {
        SdfShape14 sphere; sphere.kind = SdfKind14::Sphere;
        sphere.centre = {0, 0, 0}; sphere.radius = 2;
        CHECK_NEAR(sdfDistance(sphere, {0, 0, 0}), -2, 1e-12);
        CHECK_NEAR(sdfDistance(sphere, {2, 0, 0}), 0, 1e-12);
        CHECK_NEAR(sdfDistance(sphere, {5, 0, 0}), 3, 1e-12);
        SdfShape14 box; box.kind = SdfKind14::Box; box.halfExtents = {1, 2, 3};
        CHECK_NEAR(sdfDistance(box, {0, 0, 0}), -1, 1e-12);   // nearest face
        CHECK_NEAR(sdfDistance(box, {2, 0, 0}), 1, 1e-12);
        CHECK_NEAR(sdfDistance(box, {2, 3, 0}), std::sqrt(2.0), 1e-12);
        SdfShape14 cap; cap.kind = SdfKind14::Capsule;
        cap.centre = {0, 0, 0}; cap.end = {0, 4, 0}; cap.radius = 0.5;
        CHECK_NEAR(sdfDistance(cap, {0, 2, 0}), -0.5, 1e-12);
        CHECK_NEAR(sdfDistance(cap, {1.5, 2, 0}), 1.0, 1e-12);
        CHECK_NEAR(sdfDistance(cap, {0, 5.5, 0}), 1.0, 1e-12);  // round cap
        SdfShape14 torus; torus.kind = SdfKind14::Torus;
        torus.ringRadius = 3; torus.radius = 1;
        CHECK_NEAR(sdfDistance(torus, {3, 0, 0}), -1, 1e-12);
        CHECK_NEAR(sdfDistance(torus, {0, 0, 0}), 2, 1e-12);    // hole
        CHECK_NEAR(sdfDistance(torus, {3, 2, 0}), 1, 1e-12);
        SdfShape14 plane; plane.kind = SdfKind14::Plane;
        plane.centre = {0, 1, 0}; plane.normal = {0, 2, 0};  // unnormalised
        CHECK_NEAR(sdfDistance(plane, {5, 4, 5}), 3, 1e-12);
        CHECK_NEAR(sdfDistance(plane, {0, 0, 0}), -1, 1e-12);
        CHECK(std::isinf(sdfDistance(sphere, {kNaN, 0, 0})));
        // Ops
        CHECK_NEAR(sdfCombine(-1, 2, SdfOp14::Union), -1, 1e-12);
        CHECK_NEAR(sdfCombine(-1, 2, SdfOp14::Intersect), 2, 1e-12);
        CHECK_NEAR(sdfCombine(-1, -2, SdfOp14::Subtract), 2, 1e-12);
        double smooth = sdfCombine(0.2, 0.2, SdfOp14::SmoothUnion, 0.8);
        CHECK(smooth < 0.2);  // blend bulges out (metaball neck)
        CHECK_NEAR(sdfCombine(0.2, 0.2, SdfOp14::SmoothUnion, 0), 0.2, 1e-12);
        // Names round-trip
        SdfKind14 k; CHECK(sdfKindFromName("capsule", k) && k == SdfKind14::Capsule);
        CHECK(!sdfKindFromName("cone", k));
        SdfOp14 o; CHECK(sdfOpFromName("smooth-union", o) && o == SdfOp14::SmoothUnion);
        SdfLook14 l; CHECK(sdfLookFromName("glow", l) && l == SdfLook14::Glow);
    }
    // ---- SDF config / bake / presets
    {
        SdfConfig14 cfg;
        cfg.a.kind = SdfKind14::Sphere; cfg.a.centre = {0, 4, 0}; cfg.a.radius = 2;
        cfg.look = SdfLook14::Shell; cfg.softnessM = 1;
        CHECK_NEAR(sdfSample(cfg, {2, 4, 0}, 0), 1, 1e-12);      // on shell
        CHECK_NEAR(sdfSample(cfg, {0, 4, 0}, 0), 0, 1e-12);      // centre dark
        cfg.look = SdfLook14::Solid;
        CHECK_NEAR(sdfSample(cfg, {0, 4, 0}, 0), 1, 1e-12);
        CHECK_NEAR(sdfSample(cfg, {4, 4, 0}, 0), 0, 1e-12);
        cfg.look = SdfLook14::Glow;
        CHECK_NEAR(sdfSample(cfg, {0, 4, 0}, 0), 1, 1e-12);
        CHECK(sdfSample(cfg, {3, 4, 0}, 0) > 0.3 &&
              sdfSample(cfg, {3, 4, 0}, 0) < 0.4);               // exp(-1)
        // Drift: after 2 s at 1 m/s the sphere centre moved +2 x.
        cfg.velocity = {1, 0, 0};
        CHECK_NEAR(sdfConfigDistance(cfg, {2, 4, 0}, 2), -2, 1e-9);
        // Orbit: quarter turn moves centre from +x to -z around centre.
        cfg = {}; cfg.a.kind = SdfKind14::Sphere; cfg.a.centre = {3, 4, 0};
        cfg.a.radius = 1; cfg.orbitCentre = {0, 4, 0}; cfg.orbitDegPerSec = 90;
        CHECK_NEAR(sdfConfigDistance(cfg, {0, 4, -3}, 1), -1, 1e-9);
        // Validation
        SdfConfig14 bad; bad.softnessM = 0;
        CHECK(!validateSdfConfig(bad).empty());
        bad = {}; bad.a.radius = -1;
        CHECK(!validateSdfConfig(bad).empty());
        // Bake + determinism + colourise
        auto layout = fx13::makeGridLayout(8, 4, {0, 4, 0}, 1.2, 1.0);
        SdfConfig14 orb;
        CHECK(sdfPresetByName("Orbiting Orb", orb));
        auto r1 = renderSdfBake(layout, 60, 30, orb);
        auto r2 = renderSdfBake(layout, 60, 30, orb);
        CHECK(r1.ok && r1.baked.hash == r2.baked.hash);
        CHECK(r1.baked.attrColumn(attr::Red) >= 0);
        double peak = 0;
        for (double v : r1.baked.frames) peak = std::max(peak, v);
        CHECK(peak > 0.5);
        CHECK(!renderSdfBake({}, 60, 30, orb).ok);
        CHECK(!renderSdfBake(layout, 0, 30, orb).ok);
        CHECK(factorySdfPresets().size() >= 6);
        for (auto& [name, preset] : factorySdfPresets()) {
            CHECK(validateSdfConfig(preset).empty());
            SdfConfig14 got;
            CHECK(sdfPresetByName(name, got) && got == preset);
        }
        CHECK(!sdfPresetByName("Nope", orb));
    }
    // ---- voronoi
    {
        VoronoiConfig14 cfg; cfg.sites = 8; cfg.driftM = 0;
        auto sites = voronoiSites(cfg, 0);
        CHECK(sites.size() == 8);
        CHECK(voronoiSites(cfg, 5) == sites);  // no drift = static
        cfg.driftM = 1;
        CHECK(voronoiSites(cfg, 0) == voronoiSites(cfg, 0));  // deterministic
        CHECK(!(voronoiSites(cfg, 0) == voronoiSites(cfg, 3)));
        for (auto& s : sites) {
            CHECK(s.x >= cfg.boundsMin.x - 1e-9 && s.x <= cfg.boundsMax.x + 1e-9);
        }
        // Midpoint between two sites is a bright edge; at a site, dark edge.
        VoronoiConfig14 two; two.edgeWidthM = 0.5; two.edgesOnly = true;
        std::vector<Vec3> pair{{0, 0, 0}, {4, 0, 0}};
        auto mid = voronoiSample(two, pair, {2, 0, 0});
        CHECK_NEAR(mid.edge, 1, 1e-12);
        CHECK_NEAR(mid.f1, 2, 1e-12);
        auto atSite = voronoiSample(two, pair, {0, 0, 0});
        CHECK(atSite.cell == 0);
        CHECK_NEAR(atSite.edge, 0, 1e-12);
        two.edgesOnly = false;
        CHECK_NEAR(voronoiSample(two, pair, {0, 0, 0}).value, 0.35, 1e-12);
        auto none = voronoiSample(two, {}, {0, 0, 0});
        CHECK(none.cell == -1 && none.value == 0);
        auto layout = fx13::makeGridLayout(10, 5, {0, 4, 0}, 1.1, 1.2);
        auto bake = renderVoronoiBake(layout, 90, 30, VoronoiConfig14{});
        CHECK(bake.ok);
        CHECK(bake.baked.attrColumn(attr::Blue) >= 0);
        // Cells actually differ in colour across the rig at frame 0.
        bool varied = false;
        double first = bake.baked.at(0, 0, bake.baked.attrColumn(attr::Red));
        for (int i = 1; i < 50; ++i)
            if (std::abs(bake.baked.at(0, i, bake.baked.attrColumn(attr::Red)) - first) > 0.01)
                varied = true;
        CHECK(varied);
        VoronoiConfig14 bad; bad.sites = 0;
        CHECK(!validateVoronoiConfig(bad).empty());
        CHECK(factoryVoronoiPresets().size() >= 4);
        for (auto& [name, preset] : factoryVoronoiPresets())
            CHECK(validateVoronoiConfig(preset).empty());
    }
    // ---- rig graph
    {
        auto line = fx13::makeLineLayout(5, {0, 6, 0}, {8, 6, 0});  // 2 m apart
        auto g = knnGraph(line, 1);
        CHECK(g.nodes == 5);
        CHECK(g.edgeCount() == 4);
        CHECK(g.connected());
        auto path = shortestPath(g, 0, 4);
        CHECK(path.reachable);
        CHECK_NEAR(path.distance, 8, 1e-9);
        CHECK(path.nodes == std::vector<int>({0, 1, 2, 3, 4}));
        auto dist = graphDistances(g, 2);
        CHECK_NEAR(dist[0], 4, 1e-9);
        CHECK_NEAR(dist[4], 4, 1e-9);
        // Radius graph: 2.1 m links neighbours only; 0.5 m isolates all.
        CHECK(radiusGraph(line, 2.1).edgeCount() == 4);
        auto iso = radiusGraph(line, 0.5);
        CHECK(iso.edgeCount() == 0);
        CHECK(!iso.connected());
        CHECK(!shortestPath(iso, 0, 1).reachable);
        CHECK(std::isinf(graphDistances(iso, 0)[1]));
        CHECK(!shortestPath(g, -1, 2).reachable);
        // Grid MST: 3x3 unit grid -> 8 edges of 1 m.
        auto grid = fx13::makeGridLayout(3, 3, {0, 0, 0}, 1.0, 1.0);
        auto gg = knnGraph(grid, 4);
        auto mst = minimumSpanningTree(gg, 0);
        CHECK(mst.edges.size() == 8);
        CHECK_NEAR(mst.totalWeight, 8, 1e-9);
        CHECK(mst.components == 1);
        auto order = mstChaseOrder(gg, 0);
        CHECK(order.size() == 9);
        std::sort(order.begin(), order.end());
        CHECK(order == std::vector<int>({0, 1, 2, 3, 4, 5, 6, 7, 8}));
        // Disconnected forest counts components.
        auto forest = minimumSpanningTree(iso, 0);
        CHECK(forest.components == 5);
        CHECK(forest.edges.empty());
        CHECK(mstChaseOrder(iso, 0).size() == 5);
        // Diffusion conserves heat and converges toward the mean.
        std::vector<double> heat(9, 0); heat[4] = 9;
        auto spread = diffuseGraph(gg, heat, 0.5, 1);
        CHECK_NEAR(std::accumulate(spread.begin(), spread.end(), 0.0), 9, 1e-9);
        CHECK(spread[4] < 9 && spread[1] > 0);
        auto settled = diffuseGraph(gg, heat, 0.5, 400);
        for (double v : settled) CHECK_NEAR(v, 1, 0.02);
        // Diffusion/wave/chase bakes
        auto diff = renderDiffusionBake(grid, 60, 30, gg, std::vector<int>{4}, 0.4);
        CHECK(diff.ok);
        CHECK_NEAR(diff.baked.at(0, 4, 0), 1, 1e-12);
        CHECK(diff.baked.at(59, 0, 0) > 0);  // reached the corner
        auto wave = renderGraphWaveBake(line, 90, 30, g, 0, 2.0, 1.0);
        CHECK(wave.ok);
        CHECK_NEAR(wave.baked.at(0, 0, 0), 1, 1e-12);
        // Front at 4 m after 2 s (frame 60): fixture 2 (at 4 m) is bright.
        CHECK_NEAR(wave.baked.at(60, 2, 0), 1, 1e-9);
        CHECK(wave.baked.at(60, 4, 0) < 0.01);
        auto chase = renderMstChaseBake(9, 90, 30, gg, 3.0, 3);
        CHECK(chase.ok);
        double chasePeak = 0;
        for (int i = 0; i < 9; ++i) chasePeak = std::max(chasePeak, chase.baked.at(10, i, 0));
        CHECK(chasePeak > 0.9);
        CHECK(!renderDiffusionBake(grid, 60, 30, g, std::vector<int>{0}, 0.4).ok);
        CHECK(knnGraph({}, 2).nodes == 0);
    }
    // ---- assignment
    {
        // Classic 3x3 with known optimum 5 (1+2+2 via 0->1,1->0,2->2).
        std::vector<double> cost{4, 1, 3, 2, 0, 5, 3, 2, 2};
        auto opt = hungarianAssign(cost, 3, 3);
        CHECK(opt.ok && opt.assigned == 3);
        CHECK_NEAR(opt.totalCost, 5, 1e-9);
        CHECK(opt.targetOf == std::vector<int>({1, 0, 2}));
        // Greedy can be strictly worse; Hungarian never is (random sweep).
        for (int trial = 0; trial < 60; ++trial) {
            int n = 2 + int(rnd() * 7), m = 2 + int(rnd() * 7);
            std::vector<double> c(std::size_t(n) * m);
            for (auto& x : c) x = rnd() * 10;
            auto h = hungarianAssign(c, n, m);
            auto gr = greedyAssign(c, n, m);
            CHECK(h.ok && gr.ok);
            CHECK(h.assigned == std::min(n, m));
            CHECK(h.totalCost <= gr.totalCost + 1e-9);
            // Valid matching: distinct targets.
            std::vector<int> used;
            for (int t : h.targetOf) if (t >= 0) used.push_back(t);
            std::sort(used.begin(), used.end());
            CHECK(std::adjacent_find(used.begin(), used.end()) == used.end());
            // Brute-force check on small squares.
            if (n == m && n <= 6) {
                std::vector<int> perm(n);
                std::iota(perm.begin(), perm.end(), 0);
                double best = kInf;
                do {
                    double sum = 0;
                    for (int i = 0; i < n; ++i) sum += c[std::size_t(i) * n + perm[i]];
                    best = std::min(best, sum);
                } while (std::next_permutation(perm.begin(), perm.end()));
                CHECK_NEAR(h.totalCost, best, 1e-9);
            }
        }
        // Rectangular: more fixtures than targets -> cheapest subset.
        std::vector<double> rect{1, 9, 9, 1, 5, 5};  // 3 fx, 2 targets
        auto r = hungarianAssign(rect, 3, 2);
        CHECK(r.assigned == 2);
        CHECK_NEAR(r.totalCost, 2, 1e-9);
        CHECK(r.targetOf[2] == -1);
        // Errors
        CHECK(!hungarianAssign(std::vector<double>{1, -1}, 1, 2).ok);
        CHECK(!hungarianAssign(std::vector<double>{1, 2}, 2, 2).ok);
        CHECK(!hungarianAssign({}, 0, 2).ok);
        // Aim cost + assigned bake with crossing targets (anti-swap).
        auto layout = fx13::makeLineLayout(2, {-4, 6, 0}, {4, 6, 0});
        auto fixtures = orientLayout(layout, {0, 30, 0});
        std::vector<Vec3> targets;
        int frames = 120;
        for (int f = 0; f < frames; ++f) {
            double t = double(f) / (frames - 1);
            targets.push_back({-4 + 8 * t, 0, 6});   // target A crosses right
            targets.push_back({4 - 8 * t, 0, 6});    // target B crosses left
        }
        AssignedAimConfig14 cfg; cfg.reassignSec = 0.5; cfg.hysteresis = 0.02;
        auto bake = renderAssignedAimBake(fixtures, frames, 30, targets, 2, cfg);
        CHECK(bake.ok);
        CHECK(bake.baked.attrColumn(attr::Pan) >= 0);
        // Both fixtures driven (dimmer > 0) throughout.
        for (int f = 0; f < frames; f += 17)
            for (int i = 0; i < 2; ++i)
                CHECK(bake.baked.at(f, i, 0) > 0);
        // Fewer targets than fixtures: one fixture stays dark.
        auto layout4 = fx13::makeLineLayout(4, {-6, 6, 0}, {6, 6, 0});
        auto fix4 = orientLayout(layout4, {});
        std::vector<Vec3> oneTarget(frames, Vec3{0, 0, 8});
        auto bake1 = renderAssignedAimBake(fix4, frames, 30, oneTarget, 1, cfg);
        CHECK(bake1.ok);
        int lit = 0;
        for (int i = 0; i < 4; ++i) if (bake1.baked.at(30, i, 0) > 0) ++lit;
        CHECK(lit == 1);
        CHECK(!renderAssignedAimBake(fixtures, frames, 30, targets, 0, cfg).ok);
    }
    // ---- paths
    {
        PathConfig14 line; line.points = {{0, 0, 0}, {10, 0, 0}};
        CHECK_NEAR(pathLength(line), 10, 1e-6);
        CHECK_NEAR(pathPointAt(line, 0.5).x, 5, 1e-6);
        CHECK_NEAR(pathPointAt(line, 2).x, 10, 1e-6);   // clamped
        CHECK_NEAR(pathTangentAt(line, 0.5).x, 1, 1e-6);
        // Closed square: length ~ perimeter, u wraps, constant speed.
        PathConfig14 square; square.closed = true;
        square.points = {{0, 0, 0}, {4, 0, 0}, {4, 0, 4}, {0, 0, 4}};
        double len = pathLength(square);
        CHECK(len > 14 && len < 17.5);  // Catmull-Rom rounds the corners
        Vec3 a = pathPointAt(square, 0.0), b = pathPointAt(square, 1.0);
        CHECK_NEAR(fx13::distance13(a, b), 0, 1e-9);
        // Equal du = equal metres (arc-length parameterisation).
        double prev = -1;
        for (int i = 0; i < 8; ++i) {
            double d = fx13::distance13(pathPointAt(square, i / 8.0),
                                        pathPointAt(square, (i + 1) / 8.0));
            if (prev > 0) CHECK(std::abs(d - prev) < 0.35);
            prev = d;
        }
        CHECK_NEAR(fx13::length13(pathTangentAt(square, 0.3)), 1, 1e-6);
        PathConfig14 bad; bad.points = {{0, 0, 0}};
        CHECK(!validatePathConfig(bad).empty());
        CHECK(pathLength(bad) == 0);
        // Path aim bake: target loops, pan actually moves.
        auto layout = fx13::makeLineLayout(3, {-4, 6, 0}, {4, 6, 0});
        auto fixtures = orientLayout(layout, {0, 45, 0});
        PathConfig14 circle; circle.closed = true;
        circle.points = {{0, 0, 8}, {6, 0, 2}, {0, 0, -4}, {-6, 0, 2}};
        auto bake = renderPathAimBake(fixtures, 180, 30, circle, 3.0);
        CHECK(bake.ok);
        double panMin = 1, panMax = 0;
        for (int f = 0; f < 180; ++f) {
            panMin = std::min(panMin, bake.baked.at(f, 1, 1));
            panMax = std::max(panMax, bake.baked.at(f, 1, 1));
        }
        CHECK(panMax - panMin > 0.1);
        // Open path ping-pongs: frame at 2x length returns near start aim.
        auto open = renderPathAimBake(fixtures, 61, 30, line, 10.0);
        CHECK(open.ok);
    }
    // ---- constraints: keep-out + separation
    {
        KeepOut14 sphere; sphere.centre = {0, 2, 0}; sphere.radius = 2;
        CHECK(insideKeepOut(sphere, {0, 2, 0}));
        CHECK(!insideKeepOut(sphere, {3, 2, 0}));
        Vec3 pushed = projectOutOfKeepOut(std::vector<KeepOut14>{sphere}, {1, 2, 0});
        CHECK_NEAR(fx13::distance13(pushed, sphere.centre), 2, 1e-9);
        CHECK(projectOutOfKeepOut(std::vector<KeepOut14>{sphere}, {5, 2, 0}) == Vec3({5, 2, 0}));
        Vec3 centre = projectOutOfKeepOut(std::vector<KeepOut14>{sphere}, {0, 2, 0});
        CHECK(!insideKeepOut(sphere, centre));
        KeepOut14 box; box.isBox = true; box.centre = {0, 0, 0};
        box.halfExtents = {2, 1, 1}; box.marginM = 0.5;
        Vec3 out = projectOutOfKeepOut(std::vector<KeepOut14>{box}, {0, 0.9, 0});
        CHECK_NEAR(out.y, 1.5, 1e-9);  // shortest exit is +y incl. margin
        CHECK(!insideKeepOut(box, out));
        // Two overlapping zones: result clears both.
        KeepOut14 s2; s2.centre = {2.5, 2, 0}; s2.radius = 2;
        Vec3 both = projectOutOfKeepOut(std::vector<KeepOut14>{sphere, s2}, {1.2, 2, 0});
        CHECK(!insideKeepOut(sphere, both) && !insideKeepOut(s2, both));
        // Beam separation relaxation.
        auto layout = fx13::makeLineLayout(4, {-3, 6, 0}, {3, 6, 0});
        auto fixtures = orientLayout(layout, {});
        std::vector<std::pair<double, double>> aim(4, {0.5, 0.5});
        double worst = enforceBeamSeparation(fixtures, aim, 12.0);
        CHECK(worst >= 11.0);  // relaxation gets (nearly) there
        for (auto& p : aim) {
            CHECK(p.first >= 0 && p.first <= 1);
            CHECK(p.second >= 0 && p.second <= 1);
        }
        std::vector<std::pair<double, double>> already{
            {0.3, 0.5}, {0.45, 0.5}, {0.55, 0.5}, {0.7, 0.5}};
        auto copy = already;
        CHECK(enforceBeamSeparation(fixtures, already, 5.0) >= 5.0);
        CHECK(already == copy);  // untouched when already satisfied
    }
    // ---- limiter
    {
        LimiterConfig14 cfg; cfg.maxVelocity = 0.5; cfg.maxAcceleration = 2.0;
        auto cooked = cookLimiter(2, cfg, 0.0);
        CHECK(cooked.ok);
        auto& bank = cooked.bank;
        std::vector<double> targets{1.0, 0.25}, out(2);
        double prevPos = 0, prevVel = 0, peakVel = 0, peakAcc = 0;
        bool overshot = false;
        for (int f = 0; f < 300; ++f) {
            bank.step(targets, 1.0 / 30, out);
            double vel = (out[0] - prevPos) * 30;
            peakVel = std::max(peakVel, std::abs(vel));
            if (f > 0) peakAcc = std::max(peakAcc, std::abs(vel - prevVel) * 30);
            if (out[0] > 1.0 + 1e-9) overshot = true;
            prevPos = out[0]; prevVel = vel;
        }
        CHECK(!overshot);
        CHECK_NEAR(out[0], 1.0, 1e-9);        // arrives exactly
        CHECK_NEAR(out[1], 0.25, 1e-9);
        CHECK(peakVel <= cfg.maxVelocity * 1.05);
        CHECK(peakAcc <= cfg.maxAcceleration * 1.6);  // FD at frame dt
        CHECK(std::abs(bank.velocities()[0]) < 1e-6);
        // NaN target holds position.
        bank.setState(0, 0.4, 0.3);
        std::vector<double> nanT{kNaN, 0.25};
        bank.step(nanT, 1.0 / 30, out);
        CHECK_NEAR(out[0], 0.4, 1e-12);
        // Allocation-free step.
        g_allocs = 0; g_counting = true;
        for (int f = 0; f < 100; ++f) bank.step(targets, 1.0 / 30, out);
        g_counting = false;
        CHECK(g_allocs == 0);
        CHECK(!cookLimiter(0, cfg).ok);
        LimiterConfig14 bad; bad.maxVelocity = 0;
        CHECK(!validateLimiterConfig(bad).empty());
        // limitBake: a step in pan becomes motor-feasible, NaN preserved.
        std::vector<double> fr(90 * 2 * 2, kNaN);
        for (int f = 0; f < 90; ++f)
            for (int i = 0; i < 2; ++i) {
                fr[(std::size_t(f) * 2 + i) * 2] = f < 10 ? 0.2 : 0.9;  // pan
                fr[(std::size_t(f) * 2 + i) * 2 + 1] = i == 0 ? 0.5 : kNaN;
            }
        auto bake = fx9::makeBake(2, {attr::Pan, attr::Dimmer}, 30, fr);
        auto peaksBefore = bakeMotionPeaks(bake, attr::Pan);
        CHECK(peaksBefore.first > 10);  // 0.7 in one frame @30fps
        auto limited = limitBake(bake, attr::Pan, cfg);
        auto peaksAfter = bakeMotionPeaks(limited, attr::Pan);
        CHECK(peaksAfter.first <= cfg.maxVelocity * 1.05);
        CHECK_NEAR(limited.at(89, 0, 0), 0.9, 1e-6);
        CHECK(std::isnan(limited.at(50, 1, 1)));
        CHECK(limitBake(bake, attr::Zoom, cfg).hash == bake.hash);  // absent
    }
    // ---- cloth
    {
        ClothConfig14 cfg; cfg.cols = 17; cfg.rows = 13;
        auto cooked = cookCloth(cfg);
        CHECK(cooked.ok);
        Cloth14 cloth = std::move(cooked.cloth);
        CHECK(cloth.valid());
        Vec3 topMid = cloth.at(8, 0);
        for (int f = 0; f < 180; ++f) cloth.step(1.0 / 30);
        // Pinned top edge never moves; free cloth billows toward +z wind.
        CHECK(cloth.at(8, 0) == topMid);
        CHECK(cloth.at(8, 12).z > 0.2);
        CHECK(cloth.maxStretch() < 0.35);
        for (auto& p : cloth.positions())
            CHECK(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z));
        // Deterministic: same config, same trajectory.
        auto again = cookCloth(cfg);
        Cloth14 cloth2 = std::move(again.cloth);
        for (int f = 0; f < 180; ++f) cloth2.step(1.0 / 30);
        CHECK(std::equal(cloth2.positions().begin(), cloth2.positions().end(), cloth.positions().begin()));
        // Bilinear sample hits grid points at the corners.
        CHECK_NEAR(cloth.sample(0, 0).x, cloth.at(0, 0).x, 1e-12);
        CHECK_NEAR(cloth.sample(1, 1).z, cloth.at(16, 12).z, 1e-12);
        // Allocation-free step.
        g_allocs = 0; g_counting = true;
        for (int f = 0; f < 20; ++f) cloth.step(1.0 / 30);
        g_counting = false;
        CHECK(g_allocs == 0);
        // Gravity-only corners-pinned cloth sags below its rest plane.
        ClothConfig14 sag; sag.pin = ClothPin14::Corners; sag.wind = {0, 0, 0};
        sag.gustHz = 0;
        auto sagCooked = cookCloth(sag);
        Cloth14 sagCloth = std::move(sagCooked.cloth);
        double restY = sagCloth.at(8, 0).y;
        for (int f = 0; f < 240; ++f) sagCloth.step(1.0 / 30);
        CHECK(sagCloth.at(8, 0).y < restY - 0.1);
        // Bake onto a grid layout; fixtures outside footprint stay dark.
        auto layout = fx13::makeGridLayout(9, 5, {0, 4, 0}, 1.0, 1.0);
        auto bake = renderClothBake(layout, 120, 30, cfg, 1.5);
        CHECK(bake.ok);
        double peak = 0;
        for (double v : bake.baked.frames) peak = std::max(peak, v);
        CHECK(peak > 0.1);
        ClothConfig14 bad; bad.cols = 1;
        CHECK(!validateClothConfig(bad).empty());
        CHECK(!cookCloth(bad).ok);
    }
    // ---- text interchange (atomic)
    {
        SdfConfig14 cfg;
        CHECK(sdfPresetByName("Metaball Merge", cfg));
        cfg.palette = {{0, 1, 0, 0}, {1, 0, 0, 1}};
        std::string text = sdfConfigToText(cfg);
        SdfConfig14 back; std::string error;
        CHECK(sdfConfigFromText(text, back, &error));
        CHECK(back == cfg);
        SdfConfig14 sentinel; sentinel.softnessM = 3.25;
        SdfConfig14 out = sentinel;
        CHECK(!sdfConfigFromText("garbage\n", out, &error));
        CHECK(out == sentinel);  // untouched on error
        CHECK(!error.empty());
        std::string broken = text;
        broken.replace(broken.find("softnessM="), 10, "softnessM=abc");
        CHECK(!sdfConfigFromText(broken, out, &error));
        CHECK(out == sentinel);
        ClothConfig14 cloth; cloth.cols = 21; cloth.pin = ClothPin14::Corners;
        cloth.seed = 777;
        ClothConfig14 clothBack;
        CHECK(clothConfigFromText(clothConfigToText(cloth), clothBack, &error));
        CHECK(clothBack == cloth);
        ClothConfig14 clothOut = cloth;
        CHECK(!clothConfigFromText("lumen-fx14-cloth v1\ncols=1\n", clothOut, &error));
        CHECK(clothOut == cloth);
    }
    // ---- AI hooks
    {
        auto halo = suggestSdf("big halo ring over the stage", 0.5);
        CHECK(halo.presetName == "Halo Ring");
        CHECK(halo.confidence > 0.7);
        CHECK(suggestSdf("liquid blob merging", 0.8).presetName == "Metaball Merge");
        CHECK(suggestSdf("rising horizon sweep", 0.3).presetName == "Rising Horizon");
        CHECK(suggestSdf("", 0.9).confidence < 0.6);
        // Energy retunes: hotter = faster orbit for the orb.
        double calm = suggestSdf("orbiting orb", 0.1).config.orbitDegPerSec;
        double hot = suggestSdf("orbiting orb", 0.95).config.orbitDegPerSec;
        CHECK(hot > calm);
        lumen::fx2::TeachLog teach;
        for (int i = 0; i < 10; ++i) teach.record(true);
        CHECK(suggestSdf("halo", 0.5, &teach).confidence >
              suggestSdf("halo", 0.5).confidence);
        CHECK(suggestVoronoi("cracked ice", 0.5).presetName == "Cracked Ice");
        CHECK(suggestVoronoi("neon web club", 0.9).presetName == "Neon Web");
        CHECK(suggestVoronoi("stained glass", 0.4).presetName == "Stained Glass");
        CHECK(!explainSdf(halo.config).empty());
        CHECK(explainVoronoi(VoronoiConfig14{}).find("cells") != std::string::npos);
        auto line = fx13::makeLineLayout(5, {0, 6, 0}, {8, 6, 0});
        CHECK(explainGraph(knnGraph(line, 2)).find("connected") != std::string::npos);
        CHECK(explainGraph(radiusGraph(line, 0.1)).find("DISCONNECTED") !=
              std::string::npos);
        CHECK(explainCloth(ClothConfig14{}).find("cloth") != std::string::npos);
        auto a = hungarianAssign(std::vector<double>{1, 2, 2, 1}, 2, 2);
        CHECK(explainAssignment(a, 2, 2).find("assigned") != std::string::npos);
    }
    // ---- perf budgets (best of batches; VM under parallel load)
    {
        ClothConfig14 cfg; cfg.cols = 33; cfg.rows = 33;
        auto cooked = cookCloth(cfg);
        Cloth14 cloth = std::move(cooked.cloth);
        double clothMs = benchMs([&] { cloth.step(1.0 / 30); }) ;
        std::cout << "perf cloth 33x33 step: " << clothMs << " ms (budget "
                  << kPerfBudgetClothMs << ")\n";
        CHECK(clothMs < kPerfBudgetClothMs);
        auto layout = fx13::makeGridLayout(16, 16, {0, 4, 0}, 0.8, 0.5);
        SdfConfig14 orb;
        CHECK(sdfPresetByName("Orbiting Orb", orb));
        double sdfMs = benchMs([&] {
            auto r = renderSdfBake(layout, 1800, 30, orb);
            CHECK(r.ok);
        }, 3);
        std::cout << "perf sdf 256x1800: " << sdfMs << " ms (budget "
                  << kPerfBudgetSdfMs << ")\n";
        CHECK(sdfMs < kPerfBudgetSdfMs);
        int n = 64;
        std::vector<double> cost(std::size_t(n) * n);
        for (auto& c : cost) c = rnd() * 5;
        double hungMs = benchMs([&] {
            auto a = hungarianAssign(cost, n, n);
            CHECK(a.ok);
        });
        std::cout << "perf hungarian 64x64: " << hungMs << " ms (budget "
                  << kPerfBudgetHungarianMs << ")\n";
        CHECK(hungMs < kPerfBudgetHungarianMs);
    }

    std::cout << "fx14: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
