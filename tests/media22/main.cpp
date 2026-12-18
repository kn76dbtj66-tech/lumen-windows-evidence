// LUMEN media22 tests: tiny self-contained harness (no gtest dependency).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/media22/*.cpp
//        src/ledvideo/frame.cpp tests/media22/main.cpp -o /tmp/media22_tests
#include "lumen/media22/media22.hpp"

#include <cmath>
#include <iostream>
#include <limits>

using namespace lumen::media22;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static constexpr double kPi = 3.14159265358979323846;

// ------------------------------------------------------------------ ising
static void testIsing() {
    CHECK(kIsingMockOnly);
    CHECK(isingMockDisclaimer().find("mock only") != std::string::npos);

    IsingConfig bad;
    bad.width = 3;
    CHECK(!IsingLattice(bad).valid());
    bad = {};
    bad.temperature = 0;
    CHECK(!IsingLattice(bad).valid());
    bad = {};
    bad.coupling = -1;
    CHECK(!IsingLattice(bad).valid());
    bad = {};
    bad.upFraction = 1.5;
    CHECK(!IsingLattice(bad).valid());
    CHECK(IsingLattice(bad).render().width() == 0);
    CHECK(IsingLattice(bad).spinAt(0, 0) == 0);

    // Onsager reference values.
    CHECK_NEAR(IsingLattice::criticalTemperature(1.0), 2.26918531421, 1e-9);
    CHECK_NEAR(IsingLattice::criticalTemperature(2.0),
               2 * IsingLattice::criticalTemperature(1.0), 1e-12);
    CHECK(IsingLattice::criticalTemperature(0) == 0);
    CHECK(IsingLattice::spontaneousMagnetization(3.0, 1.0) == 0);
    CHECK(IsingLattice::spontaneousMagnetization(
              IsingLattice::criticalTemperature(1.0), 1.0) < 1e-6);
    CHECK_NEAR(IsingLattice::spontaneousMagnetization(1.0, 1.0), 0.99928,
               1e-4);
    CHECK_NEAR(IsingLattice::spontaneousMagnetization(2.0, 1.0), 0.9113,
               1e-3);

    IsingConfig cfg;
    cfg.width = cfg.height = 16;
    cfg.init = IsingInit::AllUp;
    IsingLattice up(cfg);
    CHECK(up.valid());
    CHECK_NEAR(up.energy(), -512.0, 1e-12); // -J * 2N bonds
    CHECK_NEAR(up.magnetization(), 1.0, 1e-12);
    CHECK_NEAR(up.deltaEnergyForFlip(3, 3), 8.0, 1e-12);
    auto stats = up.stats();
    CHECK(stats.domainWallFraction == 0);
    CHECK(stats.largestClusterFraction == 1);
    CHECK(stats.binaryEntropy == 0);
    CHECK(stats.upFraction == 1);
    // Toroidal access wraps.
    CHECK(up.spinAt(-1, 0) == up.spinAt(15, 0));
    CHECK(up.spinAt(16, 16) == up.spinAt(0, 0));

    cfg.init = IsingInit::Checkerboard;
    IsingLattice checker(cfg);
    CHECK_NEAR(checker.energy(), 512.0, 1e-12);
    CHECK_NEAR(checker.magnetization(), 0.0, 1e-12);
    CHECK_NEAR(checker.deltaEnergyForFlip(0, 0), -8.0, 1e-12);
    stats = checker.stats();
    CHECK(stats.domainWallFraction == 1);
    CHECK_NEAR(stats.largestClusterFraction, 1.0 / 256, 1e-12);
    CHECK_NEAR(stats.binaryEntropy, 1.0, 1e-12);

    // Field contribution to a flip: all-down, h = 0.5 -> dE = 8 - 2h.
    cfg.init = IsingInit::AllDown;
    cfg.field = 0.5;
    IsingLattice down(cfg);
    CHECK_NEAR(down.deltaEnergyForFlip(0, 0), 7.0, 1e-12);
    CHECK_NEAR(down.energy(), -512.0 + 0.5 * 256, 1e-12);
    CHECK(!down.setField(6.0));
    CHECK(down.setField(0.0));
    CHECK(!down.setTemperature(0));
    CHECK(!down.setSpin(0, 0, 0));
    CHECK(down.setSpin(0, 0, 1));
    CHECK(down.spinAt(0, 0) == 1);

    // Determinism and seed sensitivity.
    IsingConfig rcfg;
    rcfg.width = rcfg.height = 32;
    rcfg.seed = 42;
    IsingLattice a(rcfg), b(rcfg);
    a.sweep(20);
    b.sweep(20);
    CHECK(a.checksum() == b.checksum());
    CHECK(a.sweeps() == 20);
    IsingConfig other = rcfg;
    other.seed = 43;
    IsingLattice c(other);
    c.sweep(20);
    CHECK(c.checksum() != a.checksum());
    stats = a.stats();
    CHECK(stats.attemptedFlips == 20ULL * 32 * 32);
    CHECK(stats.acceptanceRate > 0 && stats.acceptanceRate < 1);
    CHECK(stats.energyPerSpin >= -2 && stats.energyPerSpin <= 2);

    // Low T keeps order, high T destroys it.
    IsingConfig cold;
    cold.width = cold.height = 32;
    cold.temperature = 0.5;
    cold.init = IsingInit::AllUp;
    IsingLattice coldSim(cold);
    coldSim.sweep(30);
    CHECK(coldSim.magnetization() > 0.9);
    IsingConfig hot = cold;
    hot.temperature = 10.0;
    IsingLattice hotSim(hot);
    hotSim.sweep(60);
    CHECK(std::abs(hotSim.magnetization()) < 0.3);
    CHECK(hotSim.stats().domainWallFraction > 0.3);

    // Suggest-only temperature inverts the Onsager curve, applies nothing.
    IsingLattice sim(rcfg);
    const double before = sim.config().temperature;
    const auto suggestion = sim.suggestTemperatureForMagnetization(0.5);
    CHECK_NEAR(IsingLattice::spontaneousMagnetization(suggestion.temperature,
                                                      1.0),
               0.5, 1e-6);
    CHECK(suggestion.temperature < suggestion.criticalTemperature);
    CHECK(suggestion.confidence > 0 && suggestion.confidence <= 1);
    CHECK(sim.config().temperature == before);
    const auto disordered = sim.suggestTemperatureForMagnetization(0.0);
    CHECK(disordered.temperature > disordered.criticalTemperature);
    const auto invalid = sim.suggestTemperatureForMagnetization(2.0);
    CHECK(invalid.confidence == 0);
    CHECK(sim.config().temperature == before);

    const auto frame = up.render();
    CHECK(frame.width() == 16 && frame.height() == 16);
    const auto px = frame.at(0, 0);
    CHECK(px && px->r == 34 && px->g == 211 && px->b == 238);
    const auto frameDown = IsingLattice(cfg).render();
    const auto pxDown = frameDown.at(1, 1);
    CHECK(pxDown && pxDown->r == 38 && pxDown->b == 84);
}

// --------------------------------------------------------------- kuramoto
static void testKuramoto() {
    CHECK(kKuramotoMockOnly);
    CHECK(kuramotoMockDisclaimer().find("mock only") != std::string::npos);

    KuramotoConfig bad;
    bad.oscillators = 1;
    CHECK(!KuramotoEnsemble(bad).valid());
    bad = {};
    bad.coupling = -1;
    CHECK(!KuramotoEnsemble(bad).valid());
    bad = {};
    bad.frequencySpread = std::numeric_limits<double>::quiet_NaN();
    CHECK(!KuramotoEnsemble(bad).valid());
    CHECK(KuramotoEnsemble(bad).render().width() == 0);

    // Aligned identical oscillators rotate rigidly: r stays 1.
    KuramotoConfig cfg;
    cfg.oscillators = 64;
    cfg.distribution = KuramotoFreqDist::Identical;
    cfg.phaseInit = KuramotoPhaseInit::Aligned;
    cfg.meanFrequency = 2.0;
    cfg.coupling = 0;
    KuramotoEnsemble rigid(cfg);
    CHECK_NEAR(rigid.orderParameter().r, 1.0, 1e-12);
    CHECK(rigid.step(0.01, 100));
    CHECK_NEAR(rigid.time(), 1.0, 1e-12);
    CHECK(rigid.steps() == 100);
    CHECK_NEAR(rigid.orderParameter().r, 1.0, 1e-9);
    CHECK_NEAR(rigid.orderParameter().psi, 2.0, 1e-9);
    CHECK(rigid.coherenceHistory().size() == 100);

    // Splayed phases cancel.
    cfg.phaseInit = KuramotoPhaseInit::Splayed;
    cfg.meanFrequency = 0;
    KuramotoEnsemble splayed(cfg);
    CHECK(splayed.orderParameter().r < 1e-9);
    CHECK(splayed.stats().phaseEntropy > 0.9);
    CHECK_NEAR(splayed.stats().circularVariance, 1.0, 1e-9);

    // Mean-field critical couplings.
    KuramotoConfig kc;
    kc.frequencySpread = 2.0;
    kc.distribution = KuramotoFreqDist::Gaussian;
    CHECK_NEAR(KuramotoEnsemble(kc).criticalCouplingApprox(),
               std::sqrt(8 / kPi) * 2, 1e-12);
    kc.distribution = KuramotoFreqDist::Lorentzian;
    kc.frequencySpread = 0.5;
    CHECK_NEAR(KuramotoEnsemble(kc).criticalCouplingApprox(), 1.0, 1e-12);
    kc.distribution = KuramotoFreqDist::Uniform;
    kc.frequencySpread = 2.0;
    CHECK_NEAR(KuramotoEnsemble(kc).criticalCouplingApprox(), 8 / kPi, 1e-12);
    kc.distribution = KuramotoFreqDist::Identical;
    CHECK(KuramotoEnsemble(kc).criticalCouplingApprox() == 0);

    // Strong coupling synchronises identical frequencies from random.
    KuramotoConfig sync;
    sync.oscillators = 128;
    sync.distribution = KuramotoFreqDist::Identical;
    sync.coupling = 5.0;
    sync.seed = 7;
    KuramotoEnsemble syncSim(sync);
    CHECK(syncSim.orderParameter().r < 0.5);
    CHECK(syncSim.step(0.01, 500));
    CHECK(syncSim.orderParameter().r > 0.99);
    CHECK(syncSim.stats().lockedFraction == 1);

    // Strong coupling beats Gaussian spread; zero coupling does not sync.
    KuramotoConfig gauss;
    gauss.oscillators = 256;
    gauss.frequencySpread = 0.5;
    gauss.coupling = 10.0;
    gauss.seed = 3;
    KuramotoEnsemble gaussSim(gauss);
    CHECK(gaussSim.step(0.01, 1000));
    CHECK(gaussSim.orderParameter().r > 0.9);
    auto gstats = gaussSim.stats();
    CHECK(gstats.meanR >= gstats.minR && gstats.meanR <= gstats.maxR);
    CHECK(gstats.frequencyStdDev > 0.3 && gstats.frequencyStdDev < 0.7);
    gauss.coupling = 0;
    KuramotoEnsemble freeSim(gauss);
    CHECK(freeSim.step(0.01, 500));
    CHECK(freeSim.orderParameter().r < 0.35);
    CHECK(freeSim.stats().lockedFraction == 0);

    // Determinism.
    KuramotoEnsemble d1(gauss), d2(gauss);
    d1.step(0.02, 50);
    d2.step(0.02, 50);
    CHECK(d1.checksum() == d2.checksum());

    // Invalid steps leave state untouched; kicks wrap.
    const auto checksum = d1.checksum();
    CHECK(!d1.step(0));
    CHECK(!d1.step(0.01, 0));
    CHECK(!d1.step(2.0));
    CHECK(d1.checksum() == checksum);
    CHECK(d1.setPhase(0, 3 * kPi));
    CHECK_NEAR(d1.phases()[0], kPi, 1e-12);
    CHECK(d1.applyPhaseKick(0, kPi));
    CHECK_NEAR(std::abs(d1.phases()[0]), 0.0, 1e-12);
    CHECK(!d1.setPhase(9999, 0));
    CHECK(!d1.setCoupling(-1));

    // Suggest-only coupling: Lorentzian gamma=1, Kc=2, r=0.8 -> K=5.556.
    KuramotoConfig lor;
    lor.distribution = KuramotoFreqDist::Lorentzian;
    lor.frequencySpread = 1.0;
    lor.coupling = 0.25;
    KuramotoEnsemble lorSim(lor);
    const auto suggestion = lorSim.suggestCouplingForCoherence(0.8);
    CHECK_NEAR(suggestion.criticalCoupling, 2.0, 1e-12);
    CHECK_NEAR(suggestion.coupling, 2.0 / (1 - 0.64), 1e-9);
    CHECK(suggestion.confidence > 0 && suggestion.confidence <= 1);
    CHECK(lorSim.config().coupling == 0.25); // nothing applied
    CHECK(lorSim.suggestCouplingForCoherence(0).coupling == 0);
    CHECK(lorSim.suggestCouplingForCoherence(1.5).confidence == 0);
    CHECK(lorSim.config().coupling == 0.25);

    const auto frame = rigid.render(64, 64);
    CHECK(frame.width() == 64 && frame.height() == 64);
    const auto centre = frame.at(31, 31);
    CHECK(centre && centre->r == 245 && centre->g == 158); // amber vector
    CHECK(rigid.render(4, 99999).width() == 16);           // clamped
}

// ----------------------------------------------------------------- nbody
static void testNBody() {
    CHECK(kNBodyMockOnly);
    CHECK(nbodyMockDisclaimer().find("mock only") != std::string::npos);

    NBodyConfig bad;
    bad.gravitationalConstant = 0;
    CHECK(!NBodySystem(bad).valid());
    bad = {};
    bad.timeStep = 2;
    CHECK(!NBodySystem(bad).valid());
    bad = {};
    bad.maxBodies = 1;
    CHECK(!NBodySystem(bad).valid());

    NBodyConfig cfg;
    cfg.softening = 0;
    cfg.timeStep = 0.001;
    NBodySystem binary(cfg);
    CHECK(binary.loadBinaryPreset(2.0, 1.0));
    CHECK(binary.bodies().size() == 2);
    CHECK_NEAR(binary.bodies()[0].velocity.y, -0.5, 1e-12);
    auto diag = binary.diagnostics();
    CHECK_NEAR(diag.kineticEnergy, 0.25, 1e-12);
    CHECK_NEAR(diag.potentialEnergy, -0.5, 1e-12);
    CHECK_NEAR(diag.totalEnergy, -0.25, 1e-12);
    CHECK_NEAR(diag.virialRatio, 1.0, 1e-12);
    CHECK_NEAR(diag.angularMomentum, 1.0, 1e-12);
    CHECK_NEAR(diag.linearMomentum.x, 0.0, 1e-12);
    CHECK_NEAR(diag.centerOfMass.x, 0.0, 1e-12);
    CHECK_NEAR(diag.minPairDistance, 2.0, 1e-12);
    CHECK_NEAR(diag.rmsRadius, 1.0, 1e-12);
    const auto acc = binary.accelerations();
    CHECK_NEAR(acc[0].x, 0.25, 1e-12); // G*m/d^2 toward partner
    CHECK_NEAR(acc[0].y, 0.0, 1e-12);
    CHECK_NEAR(acc[1].x, -0.25, 1e-12);

    // Leapfrog: energy stays put, orbit closes after one period
    // (each body: radius 1, speed 0.5 -> period 4*pi).
    const auto start = binary.bodies()[0].position;
    CHECK(binary.step(2000));
    CHECK_NEAR(binary.diagnostics().totalEnergy, -0.25, 1e-5);
    CHECK(binary.step(10566)); // total t = 12.566 ~ 4*pi
    CHECK_NEAR(binary.time(), 12.566, 1e-9);
    const auto end = binary.bodies()[0].position;
    CHECK(std::hypot(end.x - start.x, end.y - start.y) < 0.05);
    CHECK_NEAR(binary.diagnostics().angularMomentum, 1.0, 1e-9);

    // Suggest-only dt: 0.02*sqrt(d^3/(G*2m)) = 0.04 for this binary.
    NBodySystem fresh(cfg);
    CHECK(fresh.loadBinaryPreset(2.0, 1.0));
    const auto suggestion = fresh.suggestTimeStep();
    CHECK_NEAR(suggestion.timeStep, 0.04, 1e-12);
    CHECK(suggestion.confidence > 0 && suggestion.confidence <= 1);
    CHECK(fresh.config().timeStep == 0.001); // nothing applied
    CHECK(!fresh.setTimeStep(0));
    CHECK(fresh.setTimeStep(0.002));

    // Single body: straight line, no potential.
    NBodySystem single(cfg);
    CHECK(single.addBody({{0, 0}, {1, 0.5}, 2.0}));
    CHECK(!single.addBody({{0, 0}, {0, 0}, 0})); // mass must be > 0
    CHECK(!single.addBody(
        {{std::numeric_limits<double>::quiet_NaN(), 0}, {0, 0}, 1}));
    CHECK(single.setTimeStep(0.1));
    CHECK(single.step(10));
    CHECK_NEAR(single.bodies()[0].position.x, 1.0, 1e-12);
    CHECK_NEAR(single.bodies()[0].position.y, 0.5, 1e-12);
    diag = single.diagnostics();
    CHECK(diag.potentialEnergy == 0);
    CHECK(diag.virialRatio == 0);
    CHECK(single.suggestTimeStep().confidence == 0);
    CHECK(single.removeBody(0));
    CHECK(!single.removeBody(0));
    CHECK(!single.step(1)); // empty

    // Ring and disc presets: counts, mass, ~zero total momentum.
    NBodySystem ring(cfg);
    CHECK(ring.loadRingPreset(8, 2.0, 10.0, 0.01));
    CHECK(ring.bodies().size() == 9);
    diag = ring.diagnostics();
    CHECK_NEAR(diag.totalMass, 10.08, 1e-12);
    CHECK(std::hypot(diag.linearMomentum.x, diag.linearMomentum.y) < 1e-9);
    CHECK(!ring.loadRingPreset(0, 2.0, 10.0, 0.01));
    CHECK(ring.bodies().size() == 9); // untouched on failure

    NBodySystem disc1(cfg), disc2(cfg), disc3(cfg);
    CHECK(disc1.loadDiscPreset(50, 3.0, 10.0, 0.01, 42));
    CHECK(disc2.loadDiscPreset(50, 3.0, 10.0, 0.01, 42));
    CHECK(disc3.loadDiscPreset(50, 3.0, 10.0, 0.01, 43));
    CHECK(disc1.checksum() == disc2.checksum());
    CHECK(disc1.checksum() != disc3.checksum());
    diag = disc1.diagnostics();
    CHECK(std::hypot(diag.linearMomentum.x, diag.linearMomentum.y) < 1e-9);
    CHECK(diag.totalEnergy < 0); // bound preset
    CHECK(disc1.step(100));
    CHECK(std::isfinite(disc1.diagnostics().totalEnergy));

    // Recenter puts COM at origin at rest.
    NBodySystem offset(cfg);
    CHECK(offset.addBody({{5, 5}, {1, 0}, 1.0}));
    CHECK(offset.addBody({{7, 5}, {1, 0}, 1.0}));
    offset.recenter();
    diag = offset.diagnostics();
    CHECK_NEAR(diag.centerOfMass.x, 0.0, 1e-12);
    CHECK_NEAR(diag.centerOfMassVelocity.x, 0.0, 1e-12);
    CHECK_NEAR(diag.minPairDistance, 2.0, 1e-12);
    offset.clear();
    CHECK(offset.bodies().empty());
    CHECK(offset.time() == 0);

    const auto frame = fresh.render(64, 64, 2.0);
    CHECK(frame.width() == 64 && frame.height() == 64);
    const auto centre = frame.at(32, 32); // COM (0,0) maps to centre px
    CHECK(centre && centre->r == 245 && centre->g == 158); // amber COM
    CHECK(fresh.render(64, 64, -1).width() == 0);
}

// ------------------------------------------------------------- discsample
static void testDiscSample() {
    CHECK(kDiscSampleMockOnly);
    CHECK(discSampleMockDisclaimer().find("mock only") != std::string::npos);

    DiscSampleConfig bad;
    bad.radius = 0;
    CHECK(!BridsonDiscSampler(bad).valid());
    bad = {};
    bad.radius = 200; // > min(width, height)
    CHECK(!BridsonDiscSampler(bad).valid());
    bad = {};
    bad.candidates = 0;
    CHECK(!BridsonDiscSampler(bad).valid());
    CHECK(BridsonDiscSampler(bad).generate() == 0);
    CHECK(BridsonDiscSampler(bad).render().width() == 0);

    DiscSampleConfig cfg;
    cfg.width = cfg.height = 100;
    cfg.radius = 5;
    cfg.seed = 42;
    BridsonDiscSampler sampler(cfg);
    const std::size_t count = sampler.generate();
    CHECK(count > 200 && count < 450);
    CHECK(sampler.validateMinDistance());
    auto stats = sampler.stats();
    CHECK(stats.count == count);
    CHECK(stats.minNearest >= 5 - 1e-9);
    CHECK(stats.meanNearest >= stats.minNearest);
    CHECK(stats.maxNearest >= stats.meanNearest);
    CHECK(stats.uniformity > 0 && stats.uniformity <= 1);
    CHECK(stats.coverageEstimate > 0.35 && stats.coverageEstimate < 0.9);
    CHECK_NEAR(stats.density, double(count) / 10000.0, 1e-12);
    for (const auto& p : sampler.points())
        CHECK(p.x >= 0 && p.x <= 100 && p.y >= 0 && p.y <= 100);

    // Determinism / seed sensitivity.
    BridsonDiscSampler again(cfg), other(cfg);
    again.generate();
    other.generate(43);
    CHECK(again.checksum() == sampler.checksum());
    CHECK(other.checksum() != sampler.checksum());
    CHECK(other.validateMinDistance());

    // Fixed points honoured, invalid ones rejected.
    BridsonDiscSampler fixed(cfg);
    CHECK(fixed.addFixedPoint({10, 10}));
    CHECK(fixed.addFixedPoint({90, 90}));
    CHECK(!fixed.addFixedPoint({12, 10}));   // closer than r
    CHECK(!fixed.addFixedPoint({-1, 50}));   // outside
    CHECK(!fixed.addFixedPoint({50, 101}));  // outside
    fixed.generate();
    CHECK(fixed.points().size() >= 2);
    CHECK(fixed.points()[0] == DiscPoint({10, 10}));
    CHECK(fixed.points()[1] == DiscPoint({90, 90}));
    CHECK(fixed.validateMinDistance());
    const auto frame = fixed.render(101, 101, 1);
    const auto amber = frame.at(10, 10);
    CHECK(amber && amber->r == 245 && amber->g == 158);
    fixed.clearFixedPoints();
    CHECK(fixed.fixedPoints().empty());

    // Relaxation preserves (near-)separation and fixed points.
    BridsonDiscSampler relaxed(cfg);
    CHECK(relaxed.addFixedPoint({50, 50}));
    relaxed.generate();
    relaxed.relax(3);
    CHECK(relaxed.validateMinDistance(0.01));
    CHECK(relaxed.points()[0] == DiscPoint({50, 50}));
    CHECK(relaxed.relax(0) == 0);

    // Queries.
    CHECK(sampler.pointsInRect(0, 0, 100, 100).size() == count);
    CHECK(sampler.pointsInRect(200, 200, 300, 300).empty());
    CHECK(sampler.pointsInRect(100, 100, 0, 0).size() == count);
    const auto nearest =
        sampler.nearestPoint(sampler.points()[0].x, sampler.points()[0].y);
    CHECK(nearest && nearest->index == 0 && nearest->distance == 0);
    BridsonDiscSampler empty(cfg);
    CHECK(!empty.nearestPoint(0, 0).has_value());
    CHECK(empty.stats().count == 0);

    // Huge radius -> handful of points; cap honoured; k=1 still valid.
    DiscSampleConfig sparse = cfg;
    sparse.radius = 60;
    BridsonDiscSampler sparseSampler(sparse);
    const std::size_t sparseCount = sparseSampler.generate();
    CHECK(sparseCount >= 1 && sparseCount <= 6);
    CHECK(sparseSampler.validateMinDistance());
    DiscSampleConfig capped = cfg;
    capped.maxPoints = 10;
    BridsonDiscSampler cappedSampler(capped);
    CHECK(cappedSampler.generate() == 10);
    DiscSampleConfig lowK = cfg;
    lowK.candidates = 1;
    BridsonDiscSampler lowKSampler(lowK);
    CHECK(lowKSampler.generate() > 0);
    CHECK(lowKSampler.validateMinDistance());

    // Suggest-only radius inverts the density estimate, applies nothing.
    CHECK_NEAR(BridsonDiscSampler::expectedCount(100, 100, 5), 312.0, 1e-9);
    CHECK(BridsonDiscSampler::expectedCount(100, 100, 0) == 0);
    const auto suggestion = sampler.suggestRadiusForCount(312);
    CHECK_NEAR(suggestion.radius, 5.0, 1e-9);
    CHECK_NEAR(suggestion.expectedCount, 312.0, 1e-6);
    CHECK(suggestion.confidence > 0 && suggestion.confidence <= 1);
    CHECK(sampler.config().radius == 5); // nothing applied
    CHECK_NEAR(sampler.suggestRadiusForCount(78).radius, 10.0, 1e-9);
    CHECK(sampler.suggestRadiusForCount(0).confidence == 0);
    CHECK(sampler.config().radius == 5);
    // Suggested radius actually lands near the target count.
    DiscSampleConfig trial = cfg;
    trial.radius = sampler.suggestRadiusForCount(150).radius;
    BridsonDiscSampler trialSampler(trial);
    const std::size_t trialCount = trialSampler.generate();
    CHECK(trialCount > 100 && trialCount < 210);
}

int main() {
    testIsing();
    testKuramoto();
    testNBody();
    testDiscSample();
    std::cout << "media22: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures ? 1 : 0;
}
