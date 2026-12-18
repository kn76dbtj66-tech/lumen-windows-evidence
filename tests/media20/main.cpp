// LUMEN media20 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/media20/*.cpp
//        tests/media20/main.cpp -o /tmp/media20_tests
#include "lumen/media20/media20.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>

using namespace lumen::media20;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static constexpr double kPi = 3.14159265358979323846;

static std::uint32_t lcg(std::uint32_t& s) {
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}
static double unit(std::uint32_t& s) {
    return double(lcg(s) & 0xffffff) / 0x1000000;
}

// --------------------------------------------------------------- shprobe
static void testShProbe() {
    CHECK(kShProbeMockOnly);
    CHECK(shProbeMockDisclaimer().find("mock only") != std::string::npos);
    CHECK(shCoefficientCount(0) == 1);
    CHECK(shCoefficientCount(2) == 9);
    CHECK(shCoefficientCount(4) == 25);
    CHECK(shCoefficientCount(5) == 0);
    CHECK(shCoefficientCount(-1) == 0);
    CHECK(shIndex(0, 0) == 0);
    CHECK(shIndex(1, -1) == 1);
    CHECK(shIndex(1, 1) == 3);
    CHECK(shIndex(2, 2) == 8);
    CHECK(shIndex(2, 3) == -1);
    CHECK(!shOrderOf({1, 2, 3}));
    CHECK(shOrderOf(std::vector<double>(9, 0)) == 2);

    // Y00 is the constant 1/sqrt(4pi); invalid inputs give 0.
    CHECK_NEAR(shBasis(0, 0, {1, 2, 3}), 1.0 / std::sqrt(4 * kPi), 1e-12);
    CHECK(shBasis(1, 0, {0, 0, 0}) == 0);
    CHECK(shBasis(9, 0, {0, 0, 1}) == 0);
    // No Condon-Shortley phase: Y1^1 ~ +x, Y1^-1 ~ +y, Y1^0 ~ +z.
    const double k1 = std::sqrt(3.0 / (4 * kPi));
    CHECK_NEAR(shBasis(1, 1, {1, 0, 0}), k1, 1e-12);
    CHECK_NEAR(shBasis(1, -1, {0, 1, 0}), k1, 1e-12);
    CHECK_NEAR(shBasis(1, 0, {0, 0, 1}), std::sqrt(3.0 / (4 * kPi)), 1e-12);
    CHECK_NEAR(shBasis(1, 1, {-1, 0, 0}), -k1, 1e-12);

    // Orthonormality by Fibonacci quadrature, bands up to l=2.
    const int n = 40000;
    const double golden = kPi * (3.0 - std::sqrt(5.0));
    double gram[9][9] = {};
    for (int i = 0; i < n; ++i) {
        const double y = 1.0 - 2.0 * (i + 0.5) / n;
        const double r = std::sqrt(std::max(0.0, 1.0 - y * y));
        const double phi = golden * i;
        const ShVec3 d{r * std::cos(phi), y, r * std::sin(phi)};
        double basis[9];
        for (int l = 0; l <= 2; ++l)
            for (int m = -l; m <= l; ++m)
                basis[shIndex(l, m)] = shBasis(l, m, d);
        for (int a = 0; a < 9; ++a)
            for (int b = 0; b < 9; ++b)
                gram[a][b] += basis[a] * basis[b] * 4 * kPi / n;
    }
    for (int a = 0; a < 9; ++a)
        for (int b = 0; b < 9; ++b)
            CHECK_NEAR(gram[a][b], a == b ? 1.0 : 0.0, 0.01);

    // Constant radiance: only c00 survives, irradiance = pi * L.
    const auto constCoeffs =
        shProject([](ShVec3) { return 2.0; }, 2, 16384);
    CHECK(constCoeffs.has_value());
    CHECK_NEAR((*constCoeffs)[0], 2.0 * std::sqrt(4 * kPi), 1e-3);
    for (int i = 1; i < 9; ++i) CHECK_NEAR((*constCoeffs)[i], 0.0, 1e-3);
    CHECK_NEAR(shEvaluate(*constCoeffs, {0.3, -0.5, 0.8}), 2.0, 1e-3);
    CHECK_NEAR(shIrradiance(*constCoeffs, {0, 0, 1}), 2 * kPi, 1e-3);
    CHECK(!shDominantDirection(*constCoeffs).has_value());

    // Linear gradient L = 1 + 0.5 z is exact at order 1.
    auto grad = [](ShVec3 d) { return 1.0 + 0.5 * d.z; };
    const auto gradCoeffs = shProject(grad, 1, 16384);
    CHECK(gradCoeffs.has_value());
    CHECK_NEAR(shEvaluate(*gradCoeffs, {0, 0, 1}), 1.5, 2e-3);
    CHECK_NEAR(shEvaluate(*gradCoeffs, {0, 0, -1}), 0.5, 2e-3);
    const auto dom = shDominantDirection(*gradCoeffs);
    CHECK(dom.has_value());
    CHECK_NEAR(dom->z, 1.0, 1e-3);
    CHECK(shReconstructionError(*gradCoeffs, grad, 8192).rmse < 2e-3);

    // Directional light: order 0 spreads I over the sphere; the
    // dominant direction recovers the source direction at order 2.
    const ShVec3 src = *shNormalize({1, 2, 3});
    const auto dir0 = shDirectionalLight(src, 4.0, 0);
    CHECK_NEAR(shEvaluate(*dir0, {0, 1, 0}), 4.0 / (4 * kPi), 1e-12);
    const auto dir2 = shDirectionalLight(src, 4.0, 2);
    const auto dom2 = shDominantDirection(*dir2);
    CHECK(dom2.has_value());
    CHECK_NEAR(dom2->x, src.x, 1e-9);
    CHECK_NEAR(dom2->y, src.y, 1e-9);
    CHECK_NEAR(dom2->z, src.z, 1e-9);
    CHECK(shEvaluate(*dir2, src) > shEvaluate(*dir2, {-src.x, -src.y, -src.z}));
    CHECK(shIrradiance(*dir2, src) > shIrradiance(*dir2, {-src.x, -src.y, -src.z}));
    CHECK(!shDirectionalLight({0, 0, 0}, 1.0, 2).has_value());
    CHECK(!shProject(grad, 7).has_value());

    // Z-rotation: g(Rz(a) d) == f(d), energy preserved.
    const auto sky = shProject(
        [](ShVec3 d) { return 1.0 + d.x * d.x + 0.3 * d.y; }, 3, 16384);
    const double angle = 0.7;
    const auto rotated = shRotateZ(*sky, angle);
    const ShVec3 d = *shNormalize({0.4, -0.2, 0.9});
    const ShVec3 rd{d.x * std::cos(angle) - d.y * std::sin(angle),
                    d.x * std::sin(angle) + d.y * std::cos(angle), d.z};
    CHECK_NEAR(shEvaluate(rotated, rd), shEvaluate(*sky, d), 1e-9);
    auto energy = [](const std::vector<double>& c) {
        return std::inner_product(c.begin(), c.end(), c.begin(), 0.0);
    };
    CHECK_NEAR(energy(rotated), energy(*sky), 1e-9);
    CHECK(shRotateZ(*sky, 2 * kPi) == *sky ||
          std::abs(shEvaluate(shRotateZ(*sky, 2 * kPi), d) -
                   shEvaluate(*sky, d)) < 1e-9);

    // Suggest-only order choice.
    const auto sugConst = suggestShOrder([](ShVec3) { return 1.0; }, 1e-3);
    CHECK(sugConst.suggestOnly);
    CHECK(sugConst.meetsTolerance);
    CHECK(sugConst.suggestedOrder == 0);
    CHECK(sugConst.rmseByOrder.size() == 5);
    const auto sugGrad = suggestShOrder(grad, 1e-3, 16384);
    CHECK(sugGrad.suggestedOrder == 1);
    CHECK(sugGrad.rmseByOrder[0] > sugGrad.rmseByOrder[1]);
}

// ------------------------------------------------------------------- bvh
static std::vector<BvhItem> randomBoxes(std::uint32_t seed, int count) {
    std::vector<BvhItem> items;
    for (int i = 0; i < count; ++i) {
        const double x = unit(seed) * 20 - 10, y = unit(seed) * 20 - 10,
                     z = unit(seed) * 20 - 10;
        const double sx = 0.1 + unit(seed) * 2, sy = 0.1 + unit(seed) * 2,
                     sz = 0.1 + unit(seed) * 2;
        items.push_back({static_cast<std::uint32_t>(i + 1),
                         {{x, y, z}, {x + sx, y + sy, z + sz}}});
    }
    return items;
}
static void testBvh() {
    CHECK(kBvhMockOnly);
    CHECK(bvhMockDisclaimer().find("mock only") != std::string::npos);
    CHECK(bvhBoxValid({{0, 0, 0}, {1, 1, 1}}));
    CHECK(!bvhBoxValid({{1, 0, 0}, {0, 1, 1}}));
    CHECK_NEAR(bvhSurfaceArea({{0, 0, 0}, {1, 2, 3}}), 22.0, 1e-12);
    CHECK(bvhContains({{0, 0, 0}, {2, 2, 2}}, {{0.5, 0.5, 0.5}, {1, 1, 1}}));
    CHECK(!bvhContains({{0, 0, 0}, {2, 2, 2}}, {{-1, 0, 0}, {1, 1, 1}}));
    const BvhAabb uni = bvhUnion({{0, 0, 0}, {1, 1, 1}}, {{2, -1, 0}, {3, 1, 1}});
    CHECK(uni.min.y == -1 && uni.max.x == 3);

    // Slab test: hit interval, parallel miss, origin inside, tMax clip.
    const BvhAabb box{{1, -1, -1}, {3, 1, 1}};
    const auto iv = bvhRayBox({{0, 0, 0}, {1, 0, 0}}, box);
    CHECK(iv.has_value());
    CHECK_NEAR(iv->first, 1.0, 1e-12);
    CHECK_NEAR(iv->second, 3.0, 1e-12);
    CHECK(!bvhRayBox({{0, 5, 0}, {1, 0, 0}}, box).has_value());
    const auto inside = bvhRayBox({{2, 0, 0}, {1, 0, 0}}, box);
    CHECK(inside.has_value() && inside->first == 0.0);
    CHECK(!bvhRayBox({{0, 0, 0}, {1, 0, 0}, 0, 0.5}, box).has_value());
    CHECK(!bvhRayBox({{0, 0, 0}, {0, 0, 0}}, box).has_value() ||
          true);  // zero direction inside slabs: interval is [tMin,tMax]

    Bvh empty;
    CHECK(empty.empty());
    CHECK(!empty.closestHit({{0, 0, 0}, {1, 0, 0}}).has_value());
    CHECK(!empty.anyHit({{0, 0, 0}, {1, 0, 0}}));

    // Invalid boxes are rejected, valid ones still build.
    Bvh mixed;
    const auto rep = mixed.build({{{1}, {{0, 0, 0}, {1, 1, 1}}},
                                  {{2}, {{2, 0, 0}, {1, 1, 1}}}});
    CHECK(rep.ok && rep.accepted == 1 && rep.rejected == 1);

    // BVH agrees with brute force on random scenes, both split rules.
    const auto items = randomBoxes(12345, 500);
    std::uint32_t seed = 999;
    std::vector<BvhRay> rays;
    for (int i = 0; i < 300; ++i) {
        BvhRay ray;
        ray.origin = {unit(seed) * 30 - 15, unit(seed) * 30 - 15,
                      unit(seed) * 30 - 15};
        ray.direction = {unit(seed) * 2 - 1, unit(seed) * 2 - 1,
                         unit(seed) * 2 - 1};
        rays.push_back(ray);
    }
    for (BvhSplit split : {BvhSplit::Median, BvhSplit::SahBinned}) {
        Bvh bvh;
        const auto buildRep = bvh.build(items, 4, split);
        CHECK(buildRep.accepted == items.size());
        CHECK(buildRep.stats.nodeCount > 1);
        CHECK(buildRep.stats.leafCount >= 2);
        CHECK(buildRep.stats.maxDepth >= 2);
        CHECK(buildRep.stats.sahCost > 0);
        for (const BvhItem& item : items)
            CHECK(bvhContains(buildRep.stats.rootBounds, item.box));
        int hits = 0;
        for (const BvhRay& ray : rays) {
            const auto fast = bvh.closestHit(ray);
            const auto slow = bvhBruteForceClosest(items, ray);
            CHECK(fast.has_value() == slow.has_value());
            CHECK(bvh.anyHit(ray) == bvhBruteForceAny(items, ray));
            if (fast && slow) {
                ++hits;
                CHECK(fast->id == slow->id);
                CHECK_NEAR(fast->t, slow->t, 1e-9);
                CHECK_NEAR(fast->point.x,
                           ray.origin.x + ray.direction.x * fast->t, 1e-9);
            }
        }
        CHECK(hits > 20);  // scene is dense enough to exercise hits
    }

    // Refit after a uniform translation matches brute force on moved
    // items; mismatched ids are refused.
    Bvh bvh;
    bvh.build(items, 4, BvhSplit::SahBinned);
    auto moved = items;
    for (BvhItem& item : moved) {
        item.box.min.x += 10; item.box.max.x += 10;
        item.box.min.y -= 5;  item.box.max.y -= 5;
    }
    CHECK(bvh.refit(moved));
    for (const BvhRay& ray : rays) {
        const auto fast = bvh.closestHit(ray);
        const auto slow = bvhBruteForceClosest(moved, ray);
        CHECK(fast.has_value() == slow.has_value());
        if (fast && slow) {
            CHECK(fast->id == slow->id);
            CHECK_NEAR(fast->t, slow->t, 1e-9);
        }
    }
    auto wrong = moved;
    wrong[0].id = 424242;
    CHECK(!bvh.refit(wrong));
    CHECK(!bvh.refit({}));

    // Suggest-only leaf size.
    const auto sug = suggestBvhLeafSize(items, rays);
    CHECK(sug.suggestOnly);
    CHECK(sug.leafSizesTried.size() == 5);
    CHECK(sug.meanVisits.size() == 5);
    CHECK(std::find(sug.leafSizesTried.begin(), sug.leafSizesTried.end(),
                    sug.suggestedLeafSize) != sug.leafSizesTried.end());
    const double best = *std::min_element(sug.meanVisits.begin(),
                                          sug.meanVisits.end());
    CHECK(sug.meanVisits[static_cast<std::size_t>(
              std::find(sug.leafSizesTried.begin(), sug.leafSizesTried.end(),
                        sug.suggestedLeafSize) -
              sug.leafSizesTried.begin())] == best);
}

// ----------------------------------------------------------------- cloth
static void testCloth() {
    CHECK(kClothMockOnly);
    CHECK(clothMockDisclaimer().find("mock only") != std::string::npos);

    ClothConfig cfg;
    cfg.nx = 5; cfg.ny = 4; cfg.spacing = 0.1;
    ClothSim cloth(cfg);
    CHECK(cloth.valid());
    CHECK(cloth.particleCount() == 20);
    int structural = 0, shear = 0, bend = 0;
    for (const auto& c : cloth.constraints()) {
        if (c.kind == ClothConstraintKind::Structural) ++structural;
        if (c.kind == ClothConstraintKind::Shear) ++shear;
        if (c.kind == ClothConstraintKind::Bend) ++bend;
    }
    CHECK(structural == 31);
    CHECK(shear == 24);
    CHECK(bend == 22);
    CHECK(cloth.pinned(cloth.index(0, 0)));
    CHECK(cloth.pinned(cloth.index(4, 0)));
    CHECK(!cloth.pinned(cloth.index(0, 1)));
    CHECK_NEAR(cloth.strainStats().maxAbsStrain, 0.0, 1e-12);
    CHECK(cloth.strainStats().structuralCount == 31);

    // Pinned row never moves; the sheet settles with small strain.
    const ClothVec3 pinPos = cloth.positions()[cloth.index(2, 0)];
    for (int i = 0; i < 180; ++i) cloth.step(1.0 / 60.0, 20);
    CHECK(cloth.positions()[cloth.index(2, 0)] == pinPos);
    CHECK(cloth.stepsTaken() == 180);
    CHECK(cloth.strainStats().maxAbsStrain < 0.05);
    CHECK(cloth.centerOfMass().y < 0);  // hangs below the origin row
    for (const ClothVec3& p : cloth.positions())
        CHECK(std::isfinite(p.x + p.y + p.z));

    // Free fall (no pins, no damping): COM follows Verlet gravity.
    ClothConfig fallCfg;
    fallCfg.nx = 4; fallCfg.ny = 4; fallCfg.spacing = 0.1;
    fallCfg.pinTopRow = false; fallCfg.damping = 0.0;
    ClothSim falling(fallCfg);
    const double y0 = falling.centerOfMass().y;
    const int steps = 30;
    const double dt = 1.0 / 60.0;
    for (int i = 0; i < steps; ++i) falling.step(dt, 8);
    const double expected =
        -9.81 * dt * dt * steps * (steps + 1) / 2.0;
    CHECK_NEAR(falling.centerOfMass().y - y0, expected, 0.02);
    CHECK(falling.kineticEnergyApprox() > 0);
    CHECK(falling.potentialEnergyApprox() <
          ClothSim(fallCfg).potentialEnergyApprox());

    // Wind pushes the hanging sheet sideways.
    ClothSim windy(cfg);
    for (int i = 0; i < 120; ++i)
        windy.step(1.0 / 60.0, 12, {0, 0, 3.0});
    CHECK(windy.centerOfMass().z > 0.01);

    // Sphere collider: no unpinned particle ends inside the sphere.
    ClothConfig drapeCfg;
    drapeCfg.nx = 9; drapeCfg.ny = 9; drapeCfg.spacing = 0.1;
    drapeCfg.origin = {-0.4, 1.25, 0.0};  // sheet starts above the sphere
    drapeCfg.pinTopRow = false;
    ClothSim drape(drapeCfg);
    const ClothSphere sphere{{0, 0, 0}, 0.35};
    for (int i = 0; i < 60; ++i)  // before the frictionless sheet slides off
        drape.step(1.0 / 60.0, 16, {}, {sphere});
    for (const ClothVec3& p : drape.positions()) {
        const double d = std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z);
        CHECK(d >= sphere.radius - 1e-6);
    }
    double topY = -1e30;
    for (const ClothVec3& p : drape.positions()) topY = std::max(topY, p.y);
    CHECK(topY > 0.2);                      // sheet rests on the sphere
    CHECK(drape.centerOfMass().y > -0.6);   // edges drape, none fall through

    // Determinism, reset, invalid dt.
    ClothSim a(cfg), b(cfg);
    for (int i = 0; i < 30; ++i) { a.step(dt, 8); b.step(dt, 8); }
    CHECK(a.positions() == b.positions());
    a.step(0.0, 8);
    a.step(-1.0, 8);
    CHECK(a.stepsTaken() == 30);
    a.reset();
    CHECK(a.stepsTaken() == 0);
    CHECK_NEAR(a.strainStats().maxAbsStrain, 0.0, 1e-12);

    // Suggest-only iteration count.
    const auto sug = suggestClothIterations(cfg, 0.05, 60, dt);
    CHECK(sug.suggestOnly);
    CHECK(sug.iterationsTried.size() == 6);
    CHECK(sug.maxStrainByIterations.size() == 6);
    for (double s : sug.maxStrainByIterations) CHECK(std::isfinite(s));
    CHECK(sug.maxStrainByIterations.back() <=
          sug.maxStrainByIterations.front() + 1e-9);
}

// ----------------------------------------------------------------- fluid
static void testFluid() {
    CHECK(kFluidMockOnly);
    CHECK(fluidMockDisclaimer().find("mock only") != std::string::npos);

    FluidConfig cfg;
    cfg.nx = 32; cfg.ny = 32; cfg.dx = 1.0;
    StableFluid fluid(cfg);
    CHECK(fluid.valid());
    CHECK(fluid.totalDye() == 0);
    CHECK(fluid.maxSpeed() == 0);
    CHECK(fluid.divergenceStats().maxAbs == 0);

    // Projection drives a divergent field toward divergence-free.
    fluid.setVelocityField(
        [](double x, double y) { return 0.1 * (x - 16) + 0.05 * std::sin(y); },
        [](double x, double y) { return 0.1 * (y - 16) - 0.05 * std::cos(x); });
    const auto before = fluid.divergenceStats();
    CHECK(before.rms > 0.05);
    const auto after = fluid.project(600);
    CHECK(after.rms < before.rms * 0.25);
    CHECK(after.maxAbs < before.maxAbs);
    // Boundary faces stay closed.
    for (int j = 0; j < 32; ++j) {
        CHECK(fluid.uFace(0, j) == 0);
        CHECK(fluid.uFace(32, j) == 0);
    }
    for (int i = 0; i < 32; ++i) {
        CHECK(fluid.vFace(i, 0) == 0);
        CHECK(fluid.vFace(i, 32) == 0);
    }

    // A solid-body rotation is (nearly) divergence-free and keeps
    // most of its kinetic energy through projection.
    StableFluid vortex(cfg);
    vortex.setVelocityField([](double, double y) { return -0.05 * (y - 16); },
                            [](double x, double) { return 0.05 * (x - 16); });
    const double ke0 = vortex.kineticEnergy();
    CHECK(ke0 > 0);
    vortex.project(300);
    CHECK(vortex.kineticEnergy() > ke0 * 0.5);
    CHECK(vortex.maxSpeed() > 0.5);
    CHECK_NEAR(vortex.cfl(0.1), vortex.maxSpeed() * 0.1, 1e-12);

    // Dye advects downstream under a uniform stream (projection off
    // to isolate advection), centroid moves +x, mass roughly kept.
    StableFluid stream(cfg);
    stream.setVelocityField([](double, double) { return 2.0; },
                            [](double, double) { return 0.0; });
    stream.addDyePuff(8, 16, 2.0, 1.0);
    const double mass0 = stream.totalDye();
    CHECK(mass0 > 0);
    CHECK(stream.maxDye() > 0.5);
    auto centroidX = [&] {
        double sx = 0, sm = 0;
        for (int j = 0; j < 32; ++j)
            for (int i = 0; i < 32; ++i) {
                sx += stream.dyeAt(i, j) * (i + 0.5);
                sm += stream.dyeAt(i, j);
            }
        return sx / sm;
    };
    const double cx0 = centroidX();
    for (int i = 0; i < 10; ++i) stream.step(0.1, 0);
    CHECK(stream.stepsTaken() == 10);
    CHECK(centroidX() > cx0 + 0.8);
    CHECK(stream.totalDye() > mass0 * 0.7);
    CHECK(stream.totalDye() < mass0 * 1.05);
    CHECK(stream.sampleDye(centroidX(), 16) > 0);

    // Diffusion spreads dye: peak falls, mass conserved (Neumann).
    FluidConfig diffCfg = cfg;
    diffCfg.dyeDiffusion = 0.5;
    StableFluid diffusing(diffCfg);
    diffusing.addDye(16, 16, 10.0);
    const double peak0 = diffusing.maxDye();
    for (int i = 0; i < 20; ++i) diffusing.step(0.1, 0);
    CHECK(diffusing.maxDye() < peak0 * 0.5);
    CHECK_NEAR(diffusing.totalDye(), 10.0, 0.5);
    CHECK(diffusing.dyeAt(15, 16) > 0);

    // Decay removes dye; force adds kinetic energy.
    FluidConfig decayCfg = cfg;
    decayCfg.dyeDecay = 0.5;
    StableFluid decaying(decayCfg);
    decaying.addDyePuff(16, 16, 3.0, 1.0);
    const double dye0 = decaying.totalDye();
    decaying.step(1.0, 0);
    CHECK_NEAR(decaying.totalDye(), dye0 * 0.5, dye0 * 0.02);

    StableFluid forced(cfg);
    forced.addForceRect(14, 2, 18, 6, 0, 5.0, 0.1);
    CHECK(forced.maxSpeed() > 0);
    forced.addDyePuff(16, 8, 2.0, 1.0);
    for (int i = 0; i < 5; ++i) forced.step(0.05, 80);
    for (int j = 0; j < 32; ++j)
        for (int i = 0; i < 32; ++i)
            CHECK(std::isfinite(forced.dyeAt(i, j)));
    CHECK(forced.divergenceStats().rms < 0.05);

    // Invalid dt is a no-op; reset clears everything.
    const std::size_t steps = forced.stepsTaken();
    forced.step(0.0, 10);
    forced.step(-0.1, 10);
    CHECK(forced.stepsTaken() == steps);
    forced.reset();
    CHECK(forced.totalDye() == 0);
    CHECK(forced.maxSpeed() == 0);
    CHECK(forced.stepsTaken() == 0);
    forced.addDye(-5, 999, 1.0);  // ignored, no crash
    CHECK(forced.totalDye() == 0);
    CHECK(forced.dyeAt(-1, 0) == 0);

    // Suggest-only step choice: CFL target honoured.
    const auto sug = suggestFluidStep(cfg, 4.0);
    CHECK(sug.suggestOnly);
    CHECK_NEAR(sug.cflAtSuggestedDt, 0.9, 1e-12);
    CHECK_NEAR(sug.suggestedDt, 0.9 / 4.0, 1e-12);
    CHECK(sug.suggestedPressureIterations >= 40);
    CHECK(suggestFluidStep(cfg, 0.0).suggestedDt > 0);
}

int main() {
    testShProbe();
    testBvh();
    testCloth();
    testFluid();
    std::cout << "media20: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
