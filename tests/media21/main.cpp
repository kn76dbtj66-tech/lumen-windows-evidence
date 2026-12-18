// LUMEN media21 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/media21/*.cpp
//        src/ledvideo/frame.cpp tests/media21/main.cpp -o /tmp/media21_tests
#include "lumen/media21/media21.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

using namespace lumen::media21;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static constexpr double kPi = 3.14159265358979323846;

// ------------------------------------------------------------- physarum
static void testPhysarum() {
    CHECK(kPhysarumMockOnly);
    CHECK(physarumMockDisclaimer().find("mock only") != std::string::npos);

    PhysarumConfig bad;
    bad.width = 4;
    CHECK(!Physarum(bad).valid());
    bad = {};
    bad.agents = 0;
    CHECK(!Physarum(bad).valid());
    bad = {};
    bad.decay = 1.0;
    CHECK(!Physarum(bad).valid());
    bad = {};
    bad.sensorAngle = 0;
    CHECK(!Physarum(bad).valid());
    CHECK(Physarum(bad).render().width() == 0);

    PhysarumConfig cfg;
    cfg.width = cfg.height = 48;
    cfg.agents = 800;
    cfg.seed = 42;
    Physarum a(cfg), b(cfg);
    CHECK(a.valid());
    CHECK(a.agents().size() == 800);
    a.step(30);
    b.step(30);
    CHECK(a.steps() == 30);
    CHECK(a.trailChecksum() == b.trailChecksum()); // deterministic
    PhysarumConfig other = cfg;
    other.seed = 43;
    Physarum c(other);
    c.step(30);
    CHECK(c.trailChecksum() != a.trailChecksum());

    const auto stats = a.stats();
    CHECK(stats.totalTrail > 0);
    CHECK(stats.maxTrail >= stats.meanTrail);
    CHECK(stats.coverage > 0 && stats.coverage <= 1);
    CHECK(stats.entropy >= 0 && stats.entropy <= 1);
    CHECK(stats.coherence >= 0 && stats.coherence <= 1);
    CHECK(stats.centroidX >= 0 && stats.centroidX <= 48);
    CHECK(stats.steps == 30);
    for (const auto& agent : a.agents()) {
        CHECK(agent.x >= 0 && agent.x < 48 && agent.y >= 0 && agent.y < 48);
    }
    // Toroidal access wraps.
    CHECK(a.trailAt(-1, 0) == a.trailAt(47, 0));
    CHECK(a.trailAt(48, 48) == a.trailAt(0, 0));
    CHECK_NEAR(a.sampleTrail(10.5, 10.5), a.trailAt(10, 10), 1e-12);

    // Decay-only field: puff then no agents depositing much... use a
    // fresh sim, puff, and check the peak sits at the puff centre.
    Physarum puff(cfg);
    puff.addTrailPuff(24, 24, 3.0, 100.0);
    CHECK(puff.trailAt(24, 24) > puff.trailAt(24, 30));
    CHECK(puff.trailAt(24, 24) > 50);
    const double before = puff.stats().totalTrail;
    puff.step(1);
    CHECK(puff.stats().totalTrail < before + 800 * cfg.deposit);

    // Ring seeding places agents on the ring (no wrap at centre).
    Physarum ring(cfg);
    ring.seedRing(24, 24, 10.0);
    for (const auto& agent : ring.agents()) {
        CHECK_NEAR(std::hypot(agent.x - 24, agent.y - 24), 10.0, 1e-9);
    }
    ring.seedDisc(24, 24, 8.0);
    for (const auto& agent : ring.agents()) {
        CHECK(std::hypot(agent.x - 24, agent.y - 24) <= 8.0 + 1e-9);
    }

    // Food attractants validate and render amber.
    Physarum fed(cfg);
    CHECK(fed.addFood({10, 10, 4, 20}));
    CHECK(!fed.addFood({10, 10, 0, 20}));
    CHECK(fed.food().size() == 1);
    fed.step(5);
    const auto frame = fed.render();
    CHECK(frame.width() == 48 && frame.height() == 48);
    const auto foodPixel = frame.at(10, 10);
    CHECK(foodPixel && foodPixel->r == 245 && foodPixel->g == 158);
    fed.clearFood();
    CHECK(fed.food().empty());

    // Suggest-only: fresh sim has zero coverage.
    Physarum fresh(cfg);
    const auto grow = fresh.suggestForCoverage(0.5);
    CHECK(grow.decay < cfg.decay);
    CHECK(grow.deposit > cfg.deposit);
    CHECK(grow.confidence > 0 && grow.confidence <= 1);
    CHECK(fresh.config().decay == cfg.decay); // nothing applied
    const auto keep = fresh.suggestForCoverage(0.0);
    CHECK(keep.confidence == 0.9);
    CHECK(keep.decay == cfg.decay);
    const auto shrink = a.suggestForCoverage(0.0);
    if (a.stats().coverage > 0.02) CHECK(shrink.decay > cfg.decay);
}

// --------------------------------------------------------------- waveeq
static void testWaveEq() {
    CHECK(kWaveEqMockOnly);
    CHECK(waveEqMockDisclaimer().find("mock only") != std::string::npos);
    CHECK(toString(WaveBoundary::Absorb) == "absorb");

    CHECK_NEAR(waveCflLimit(8.0, 1.0), 1.0 / (8.0 * std::sqrt(2.0)), 1e-15);
    CHECK(waveCflLimit(0, 1) == 0);
    CHECK(waveCflLimit(8, -1) == 0);
    CHECK(waveStepStable(8, 1, waveCflLimit(8, 1)));
    CHECK(!waveStepStable(8, 1, waveCflLimit(8, 1) * 1.01));
    CHECK(!waveStepStable(8, 1, 0));
    CHECK(!waveStepStable(8, 1, -0.1));

    WaveConfig bad;
    bad.nx = 2;
    CHECK(!WaveTank(bad).valid());
    bad = {};
    bad.waveSpeed = 0;
    CHECK(!WaveTank(bad).valid());

    WaveConfig cfg;
    cfg.nx = cfg.ny = 64;
    cfg.waveSpeed = 16.0;
    cfg.damping = 0.0;
    WaveTank tank(cfg);
    CHECK(tank.valid());
    tank.drop(32, 32, 3.0, 1.0);
    CHECK(tank.heightAt(32, 32) > 0.9);
    CHECK(tank.heightAt(0, 0) < 1e-6); // not yet propagated
    CHECK_NEAR(tank.heightAt(28, 32), tank.heightAt(35, 32), 1e-9); // symmetry
    CHECK_NEAR(tank.sampleHeight(32.5, 32.5), tank.heightAt(32, 32), 1e-12);

    // CFL-violating step is rejected and leaves the state untouched.
    const double centreBefore = tank.heightAt(32, 32);
    CHECK(!tank.step(waveCflLimit(16, 1) * 2));
    CHECK(tank.heightAt(32, 32) == centreBefore);
    CHECK(tank.steps() == 0);

    CHECK(tank.stepStable(40) == 40);
    CHECK(tank.steps() == 40);
    CHECK(tank.time() > 0);
    CHECK(std::abs(tank.heightAt(8, 32)) > 1e-4); // wavefront arrived
    const auto stats = tank.stats();
    CHECK(stats.maxAbs > 0 && stats.maxAbs <= 1.5);
    CHECK(stats.rms > 0 && stats.rms <= stats.maxAbs);
    CHECK(stats.energy > 0);
    CHECK(stats.kinetic >= 0 && stats.potential >= 0);

    // Damping drains energy.
    WaveConfig dampedCfg = cfg;
    dampedCfg.damping = 2.0;
    WaveTank damped(dampedCfg);
    damped.drop(32, 32, 3.0, 1.0);
    damped.stepStable(20);
    const double early = damped.stats().energy;
    damped.stepStable(300);
    CHECK(damped.stats().energy < early * 0.2);
    CHECK(damped.stats().maxAbs < 0.2);

    // Absorbing boundary loses more energy than reflecting.
    WaveConfig absorbCfg = cfg;
    absorbCfg.boundary = WaveBoundary::Absorb;
    WaveTank reflect(cfg), absorb(absorbCfg);
    reflect.drop(32, 32, 3.0, 1.0);
    absorb.drop(32, 32, 3.0, 1.0);
    reflect.stepStable(400);
    absorb.stepStable(400);
    CHECK(absorb.stats().energy < reflect.stats().energy);

    // Fixed boundary differs from reflecting.
    WaveConfig fixedCfg = cfg;
    fixedCfg.boundary = WaveBoundary::Fixed;
    WaveTank fixed(fixedCfg);
    fixed.drop(32, 32, 3.0, 1.0);
    fixed.stepStable(200);
    WaveTank reflect2(cfg);
    reflect2.drop(32, 32, 3.0, 1.0);
    reflect2.stepStable(200);
    CHECK(std::abs(fixed.heightAt(0, 32) - reflect2.heightAt(0, 32)) > 1e-6);

    // Obstacles stay at zero and are counted/rendered.
    WaveTank walled(cfg);
    walled.addObstacleRect(30, 10, 33, 50);
    CHECK(walled.obstacleCount() == 4 * 41);
    CHECK(walled.obstacleAt(31, 30));
    CHECK(!walled.obstacleAt(10, 10));
    walled.drop(16, 32, 3.0, 1.0);
    walled.stepStable(60);
    CHECK(walled.heightAt(31, 30) == 0);
    const auto frame = walled.render();
    CHECK(frame.width() == 64 && frame.height() == 64);
    const auto wallPixel = frame.at(31, 30);
    CHECK(wallPixel && wallPixel->r == 55);
    walled.clearObstacles();
    CHECK(walled.obstacleCount() == 0);
    walled.addObstacleDisc(32, 32, 2.0);
    CHECK(walled.obstacleCount() > 0 && walled.obstacleCount() < 25);

    // Impulse and continuous source both excite the tank.
    WaveTank kicked(cfg);
    kicked.impulse(32, 32, 3.0, 5.0);
    kicked.stepStable(10);
    CHECK(kicked.stats().maxAbs > 0.01);
    WaveTank driven(cfg);
    driven.setSource(32, 32, 2.0, 0.5);
    driven.stepStable(100);
    CHECK(driven.stats().maxAbs > 0.01);
    driven.clearSource();
    driven.reset();
    CHECK(driven.stats().maxAbs == 0);
    CHECK(driven.steps() == 0);

    // Suggest-only values match the CFL / crossing maths, unapplied.
    const auto suggestion = tank.suggest(2.0, 0.9);
    CHECK_NEAR(suggestion.dt, waveCflLimit(16, 1) * 0.9, 1e-15);
    CHECK_NEAR(suggestion.waveSpeed, 64.0 / 2.0, 1e-12);
    CHECK(suggestion.confidence > 0.8);
    CHECK(tank.config().waveSpeed == 16.0);
}

// -------------------------------------------------------------- lsystem
static void testLSystem() {
    CHECK(kLSystemMockOnly);
    CHECK(lsystemMockDisclaimer().find("mock only") != std::string::npos);
    CHECK(toString(LSystemPreset::Plant) == "plant");

    const auto koch = lsystemPreset(LSystemPreset::Koch);
    const auto koch1 = lsystemExpand(koch, 1);
    CHECK(koch1 && *koch1 == "F+F--F+F");
    CHECK(lsystemExpand(koch, 0).value_or("") == "F");
    CHECK(lsystemRun(koch, 2).segments.size() == 16);       // 4^2
    CHECK_NEAR(lsystemRun(koch, 2).totalLength, 16.0, 1e-9);
    CHECK(lsystemRun(lsystemPreset(LSystemPreset::Sierpinski), 3)
              .segments.size() == 27);                       // 3^3
    CHECK(lsystemRun(lsystemPreset(LSystemPreset::Hilbert), 2)
              .segments.size() == 15);                       // 4^2 - 1
    CHECK(lsystemRun(lsystemPreset(LSystemPreset::Dragon), 4)
              .segments.size() == 16);                       // 2^4
    const auto plant = lsystemRun(lsystemPreset(LSystemPreset::Plant), 3);
    CHECK(plant.segments.size() > 20);
    CHECK(plant.maxDepth >= 2);
    CHECK(plant.maxY > 0); // grows upward from the origin
    CHECK(plant.unmatchedClose == 0 && plant.unclosedOpen == 0);

    // Caps and validation.
    CHECK(!lsystemExpand(koch, 30, 1000));      // would exceed cap
    CHECK(!lsystemExpand(koch, -1));
    CHECK(!lsystemExpand(koch, 65));
    LSystemSpec invalid;
    CHECK(!lsystemValidate(invalid).empty());   // empty axiom
    invalid = {"F", {{'F', "FF"}, {'F', "F"}}, 90, 1};
    CHECK(lsystemValidate(invalid).find("duplicate") != std::string::npos);
    CHECK(!lsystemExpand(invalid, 1));
    CHECK(lsystemValidate(koch).empty());

    // Turtle: closed square returns to the origin.
    const auto square = lsystemInterpret("F+F+F+F", 90, 2.0, 0.0);
    CHECK(square.segments.size() == 4);
    CHECK_NEAR(square.endX, 0.0, 1e-9);
    CHECK_NEAR(square.endY, 0.0, 1e-9);
    CHECK_NEAR(square.maxX, 2.0, 1e-9);
    CHECK_NEAR(square.maxY, 2.0, 1e-9);
    // f moves without drawing; | reverses.
    const auto moved = lsystemInterpret("FfF|F", 90, 1.0, 0.0);
    CHECK(moved.segments.size() == 3);
    CHECK_NEAR(moved.endX, 2.0, 1e-9);
    // Branch stack restores position/heading; depth is recorded.
    const auto branch = lsystemInterpret("F[+F]F", 90, 1.0, 90.0);
    CHECK(branch.segments.size() == 3);
    CHECK(branch.segments[1].depth == 1);
    CHECK(branch.maxDepth == 1);
    CHECK_NEAR(branch.endX, 0.0, 1e-9);
    CHECK_NEAR(branch.endY, 2.0, 1e-9);
    const auto sloppy = lsystemInterpret("F]F[", 90, 1.0, 0.0);
    CHECK(sloppy.unmatchedClose == 1);
    CHECK(sloppy.unclosedOpen == 1);
    CHECK(sloppy.segments.size() == 2);
    CHECK(lsystemInterpret("F", 90, 0).segments.empty()); // bad step

    // Fit keeps everything inside the frame, y flipped.
    const auto fitted = lsystemFit(plant.segments, 100, 80, 4.0);
    CHECK(fitted.size() == plant.segments.size());
    for (const auto& s : fitted) {
        CHECK(s.x1 >= 0 && s.x1 <= 100 && s.y1 >= 0 && s.y1 <= 80);
        CHECK(s.x2 >= 0 && s.x2 <= 100 && s.y2 >= 0 && s.y2 <= 80);
    }
    CHECK(lsystemFit({}, 100, 80).empty());
    const auto frame = lsystemRender(plant.segments, 96, 96);
    CHECK(frame.width() == 96 && frame.height() == 96);
    CHECK(frame.stats().nonBlackPixels > 50);

    // Suggest-only iteration budget: Koch draws 4^n segments.
    const auto suggestion = lsystemSuggestIterations(koch, 100);
    CHECK(suggestion.iterations == 3);
    CHECK(suggestion.estimatedSegments == 64);
    CHECK(suggestion.confidence > 0.9);
    const auto plantSpec = lsystemPreset(LSystemPreset::Plant);
    const auto plantSuggestion = lsystemSuggestIterations(plantSpec, 500);
    CHECK(plantSuggestion.estimatedSegments <= 500);
    CHECK(lsystemRun(plantSpec, plantSuggestion.iterations).segments.size() ==
          plantSuggestion.estimatedSegments);
    CHECK(lsystemSuggestIterations(koch, 0).confidence == 0);
}

// ----------------------------------------------------------- microfacet
static void testMicrofacet() {
    CHECK(kMicrofacetMockOnly);
    CHECK(microfacetMockDisclaimer().find("mock only") != std::string::npos);

    CHECK_NEAR(ggxAlpha(0.5), 0.25, 1e-15);
    CHECK(ggxAlpha(0.0) >= 0.001);
    CHECK(ggxAlpha(2.0) == 1.0);
    // D peak: alpha=0.25 -> 1/(pi*alpha^2).
    CHECK_NEAR(ggxDistribution(1.0, 0.5), 1.0 / (kPi * 0.0625), 1e-12);
    CHECK(ggxDistribution(0.9, 0.5) < ggxDistribution(1.0, 0.5));
    CHECK(ggxDistribution(0.0, 0.5) == 0);
    // Rougher = broader lobe (higher off-peak ratio).
    const double ratioSmooth = ggxDistribution(0.9, 0.2) / ggxDistribution(1.0, 0.2);
    const double ratioRough = ggxDistribution(0.9, 0.8) / ggxDistribution(1.0, 0.8);
    CHECK(ratioRough > ratioSmooth);

    CHECK_NEAR(ggxSmithG1(1.0, 0.5), 1.0, 1e-15);
    CHECK(ggxSmithG1(0.2, 0.5) < ggxSmithG1(0.8, 0.5));
    CHECK(ggxSmithG1(0.01, 1.0) < 0.1);
    CHECK(ggxSmithG(1.0, 1.0, 0.5) == 1.0);
    const double g = ggxSmithG(0.5, 0.5, 0.5);
    CHECK(g > 0 && g < 1);
    CHECK(ggxSmithG(0.5, 0.5, 0.1) > g); // smoother masks less

    CHECK_NEAR(fresnelSchlick(1.0, 0.04), 0.04, 1e-15);
    CHECK_NEAR(fresnelSchlick(0.0, 0.04), 1.0, 1e-15);
    CHECK(fresnelSchlick(0.5, 0.04) > 0.04);
    CHECK_NEAR(fresnelDielectric(1.0, 1.5), 0.04, 1e-12); // ((1-1.5)/2.5)^2
    CHECK_NEAR(fresnelDielectric(0.3, 1.0), 0.0, 1e-12);   // matched media
    CHECK(fresnelDielectric(0.5, 1.0 / 1.5) == 1.0);       // TIR
    CHECK(fresnelDielectric(1.0, 0.0) == 0);

    // Head-on BRDF closed form: D*G*F/4.
    const GgxVec3 up{0, 0, 1};
    CHECK_NEAR(ggxBrdf(up, up, up, 0.5, 0.04),
               ggxDistribution(1.0, 0.5) * 0.04 / 4.0, 1e-12);
    CHECK(ggxBrdf(up, {0, 0, -1}, up, 0.5, 0.04) == 0); // below horizon
    CHECK(ggxBrdf(up, {0, 0, 0}, up, 0.5, 0.04) == 0);  // degenerate
    // Reciprocity: swapping light and view changes nothing.
    const GgxVec3 light = ggxNormalize({0.4, 0.1, 1});
    const GgxVec3 view = ggxNormalize({-0.3, 0.2, 1});
    CHECK_NEAR(ggxBrdf(up, light, view, 0.4, 0.04),
               ggxBrdf(up, view, light, 0.4, 0.04), 1e-12);
    CHECK(ggxBrdf(up, light, view, 0.4, 0.04) > 0);

    // Importance sampling: unit half-vectors, u1=0 is the pole, and
    // the PDF integrates to 1 over the hemisphere.
    const auto pole = ggxSampleHalfVector(0.0, 0.3, 0.5);
    CHECK_NEAR(pole.z, 1.0, 1e-12);
    for (int i = 0; i < 20; ++i) {
        const auto h = ggxSampleHalfVector(i / 20.0, (i * 7 % 20) / 20.0, 0.6);
        CHECK_NEAR(ggxLength(h), 1.0, 1e-12);
        CHECK(h.z > 0 && h.z <= 1);
    }
    CHECK_NEAR(ggxHalfVectorPdf(1.0, 0.5), ggxDistribution(1.0, 0.5), 1e-12);
    double pdfIntegral = 0;
    const int strata = 256;
    for (int i = 0; i < strata; ++i) {
        pdfIntegral += ggxHalfVectorPdf((i + 0.5) / strata, 0.5) / strata;
    }
    CHECK_NEAR(pdfIntegral * 2 * kPi, 1.0, 0.02);

    // Furnace: single-scattering reflectance stays <= ~1, rises with F0.
    const double reflLow = ggxHemisphericalReflectance(0.3, 0.04);
    const double reflHigh = ggxHemisphericalReflectance(0.3, 1.0);
    CHECK(reflLow > 0 && reflLow < reflHigh);
    CHECK(reflHigh <= 1.02);
    CHECK(ggxHemisphericalReflectance(1.0, 1.0) <= 1.02);
    CHECK(ggxHemisphericalReflectance(0.1, 1.0) > 0.5);
    CHECK(ggxHemisphericalReflectance(0.3, 0.04, 0.0) == 0);

    // Sphere preview: transparent corners, opaque centre, highlight.
    const auto sphere = ggxRenderSphere(64, {0.3, 0.4, 1}, 0.25, 0.04);
    CHECK(sphere.width() == 64 && sphere.height() == 64);
    const auto corner = sphere.at(0, 0);
    CHECK(corner && corner->a == 0);
    const auto centre = sphere.at(32, 32);
    CHECK(centre && centre->a == 255);
    CHECK(sphere.stats().maxLuminance > 0.5);
    CHECK(ggxRenderSphere(0, {0, 0, 1}, 0.5, 0.04).width() == 0);

    // Suggest-only roughness hits the target half-angle, monotonic.
    const auto narrow = ggxSuggestRoughness(5.0);
    const auto wide = ggxSuggestRoughness(25.0);
    CHECK_NEAR(narrow.achievedHalfAngleDeg, 5.0, 0.5);
    CHECK_NEAR(wide.achievedHalfAngleDeg, 25.0, 0.5);
    CHECK(wide.roughness > narrow.roughness);
    CHECK(narrow.confidence > 0.9);
    CHECK(ggxSuggestRoughness(0).confidence == 0);
    CHECK(ggxSuggestRoughness(95).confidence == 0);
}

int main() {
    testPhysarum();
    testWaveEq();
    testLSystem();
    testMicrofacet();
    std::cout << "media21: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
