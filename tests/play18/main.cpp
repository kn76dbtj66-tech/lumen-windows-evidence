// LUMEN play18 tests: lasso, Pareto, particle filter, Hawkes,
// Lempel-Ziv, recurrence quantification, KLL quantile sketch,
// Reed-Solomon erasure coding.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play18/play18.cpp
//        tests/play18/main.cpp -o /tmp/play18_tests
#include "lumen/play18/play18.hpp"
#include <bit>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <limits>
#include <numeric>

using namespace lumen::play18;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v) {
    Cue c; c.number = n; c.values = std::move(v); return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static ParamValue pos(double v) { return {v, AttrClass::Position}; }
static Sequence dimStack(std::vector<double> vals) {
    Sequence s; s.tracking = false;
    for (std::size_t i = 0; i < vals.size(); ++i)
        s.cues.push_back(cue(static_cast<double>(i + 1), {{100, dim(vals[i])}}));
    return s;
}

static void testLasso() {
    // Identity: soft-threshold the target by lambda.
    LassoProblem p;
    p.matrix = {{1, 0}, {0, 1}};
    p.target = {2.0, -0.05};
    LassoOptions o; o.lambda = 0.1;
    auto r = solveLasso(p, o);
    CHECK(r.valid && r.converged);
    CHECK_NEAR(r.x[0], 1.9, 1e-12);
    CHECK_NEAR(r.x[1], 0.0, 1e-12);
    CHECK(r.activeIndices.size() == 1 && r.activeIndices[0] == 0);
    CHECK_NEAR(r.objective, 0.19625, 1e-12);
    CHECK_NEAR(r.lambdaMax, 2.0, 1e-12);
    CHECK(r.kktViolation < 1e-12);
    CHECK(r.describe().find("lasso") != std::string::npos);
    // lambda >= lambdaMax switches everything off.
    LassoOptions big; big.lambda = 3.0;
    auto rb = solveLasso(p, big);
    CHECK(rb.valid && rb.x[0] == 0.0 && rb.x[1] == 0.0);
    CHECK(!rb.warnings.empty());
    // Symmetric split: min 0.5(2x-1)^2 + 0.2x -> x = 0.45 each.
    LassoProblem sym;
    sym.matrix = {{1, 1}};
    sym.target = {1.0};
    auto rs = solveLasso(sym, o);
    CHECK_NEAR(rs.x[0], 0.45, 1e-9);
    CHECK_NEAR(rs.x[1], 0.45, 1e-9);
    CHECK_NEAR(rs.objective, 0.095, 1e-9);
    // Negative weights allowed unconstrained, clamped when nonNegative.
    LassoProblem neg;
    neg.matrix = {{1, 0}, {0, 1}};
    neg.target = {2.0, -2.0};
    CHECK_NEAR(solveLasso(neg, o).x[1], -1.9, 1e-12);
    LassoOptions nn = o; nn.nonNegative = true;
    auto rn = solveLasso(neg, nn);
    CHECK_NEAR(rn.x[0], 1.9, 1e-12);
    CHECK_NEAR(rn.x[1], 0.0, 1e-12);
    CHECK(rn.kktViolation < 1e-12);
    // Deterministic pseudo-random problem: KKT certificate + sparsity
    // grows with lambda.
    LassoProblem big2;
    for (int i = 0; i < 30; ++i) {
        std::vector<double> row;
        for (int j = 0; j < 12; ++j)
            row.push_back(std::sin(0.7 * i + 1.3 * j) + 0.5 * std::cos(0.3 * i * j + 1));
        big2.matrix.push_back(row);
    }
    for (int i = 0; i < 30; ++i) big2.target.push_back(std::cos(0.9 * i));
    LassoOptions lo; lo.lambda = 0.05; lo.tolerance = 1e-9;
    auto rl = solveLasso(big2, lo);
    CHECK(rl.valid && rl.kktViolation < 1e-6);
    LassoOptions hi; hi.lambda = 2.0; hi.tolerance = 1e-9;
    auto rh = solveLasso(big2, hi);
    CHECK(rh.activeIndices.size() <= rl.activeIndices.size());
    CHECK(rh.l1Norm <= rl.l1Norm + 1e-9);
    // Zero column warned and kept at 0.
    LassoProblem z;
    z.matrix = {{1, 0}, {0, 0}};
    z.target = {0.5, 0.5};
    auto rz = solveLasso(z, o);
    CHECK(rz.valid && !rz.warnings.empty());
    CHECK_NEAR(rz.x[1], 0.0, 1e-12);
    // Invalid.
    LassoProblem bad; bad.matrix = {{1, 2}, {3}}; bad.target = {1, 1};
    CHECK(!solveLasso(bad, o).valid);
    LassoOptions badLambda; badLambda.lambda = -1.0;
    CHECK(!solveLasso(p, badLambda).valid);
    CHECK(!solveLasso(LassoProblem{}, o).valid);
}

static void testPareto() {
    std::vector<ParetoPoint> pts = {
        {"A", {0, 2}}, {"B", {1, 1}}, {"C", {2, 0}},
        {"D", {2, 2}}, {"E", {1, 2}},
    };
    ParetoOptions o;
    o.reference = {3, 3};
    auto r = analyzePareto(pts, o);
    CHECK(r.valid);
    CHECK(r.frontSizes.size() == 3);
    CHECK(r.frontSizes[0] == 3 && r.frontSizes[1] == 1 && r.frontSizes[2] == 1);
    CHECK(r.frontierIndices.size() == 3);
    CHECK(r.entries[0].rank == 0 && r.entries[1].rank == 0 &&
          r.entries[2].rank == 0);
    CHECK(r.entries[4].rank == 1);  // E, dominated by A and B
    CHECK(r.entries[3].rank == 2);  // D, dominated by everyone
    CHECK(r.entries[3].dominatedByCount == 4);
    CHECK(r.entries[1].dominatesCount == 2);  // B dominates D and E
    CHECK_NEAR(r.entries[1].crowdingDistance, 2.0, 1e-12);
    CHECK(std::isinf(r.entries[0].crowdingDistance));
    CHECK(std::isinf(r.entries[2].crowdingDistance));
    CHECK_NEAR(r.hypervolume, 6.0, 1e-12);
    CHECK(r.describe().find("pareto") != std::string::npos);
    // Maximise both: neither point dominates.
    ParetoOptions mx; mx.maximize = {true, true};
    auto rm = analyzePareto({{"P", {2, 0}}, {"Q", {1, 1}}}, mx);
    CHECK(rm.valid && rm.frontierIndices.size() == 2);
    CHECK(rm.hypervolume == -1.0);  // no reference supplied
    // Equal points dominate neither each other.
    auto req = analyzePareto({{"P", {1, 1}}, {"Q", {1, 1}}});
    CHECK(req.frontierIndices.size() == 2);
    CHECK(req.entries[0].dominatedByCount == 0);
    // Cue wrapper, hand-computed in the test design.
    Sequence s; s.tracking = false;
    s.cues.push_back(cue(1, {{100, dim(0.5)}}));
    Cue c2 = cue(2, {{100, dim(1.0)}, {200, pos(1.0)}});
    c2.timing.fadeIn = 2.0;
    s.cues.push_back(c2);
    s.cues.push_back(cue(3, {{100, dim(0.5)}, {200, pos(0.5)}}));
    s.cues.push_back(cue(4, {{100, dim(0.25)}}));
    auto rc = analyzeCuePareto(s);
    CHECK(rc.valid);
    CHECK_NEAR(rc.entries[0].brightness, 0.5, 1e-12);
    CHECK_NEAR(rc.entries[0].shock, 0.5, 1e-12);
    CHECK_NEAR(rc.entries[1].shock, 0.75, 1e-12);
    CHECK_NEAR(rc.entries[2].shock, 0.5, 1e-12);
    CHECK_NEAR(rc.entries[3].shock, 0.375, 1e-12);
    CHECK(rc.frontierCueNumbers.size() == 3);
    CHECK(rc.frontierCueNumbers[0] == 1 && rc.frontierCueNumbers[1] == 2 &&
          rc.frontierCueNumbers[2] == 4);
    CHECK(rc.entries[2].rank == 1 && rc.entries[2].dominatedByCount == 1);
    CHECK_NEAR(rc.hypervolumeBrightnessShock, 0.40625, 1e-12);
    // Tracking: the empty cue inherits the look with zero shock and
    // zero stored values, so it dominates its parent.
    Sequence tr; tr.tracking = true;
    tr.cues.push_back(cue(1, {{100, dim(0.8)}}));
    tr.cues.push_back(cue(2, {}));
    auto rt = analyzeCuePareto(tr);
    CHECK(rt.frontierCueNumbers.size() == 1 && rt.frontierCueNumbers[0] == 2);
    // Invalid.
    CHECK(!analyzePareto({}).valid);
    ParetoOptions badMx; badMx.maximize = {true};
    CHECK(!analyzePareto(pts, badMx).valid);
    CHECK(!analyzeCuePareto(Sequence{}).valid);
}

static void testParticle() {
    ParticleOptions o;
    o.particles = 4000; o.seed = 42;
    o.processStd = 0.01; o.observationStd = 0.05;
    o.initialMean = 0.0; o.initialStd = 1.0;
    std::vector<double> obs(50, 0.5);
    auto r = runParticleFilter(obs, o);
    CHECK(r.valid && r.steps.size() == 50);
    CHECK_NEAR(r.finalMean, 0.5, 0.05);
    CHECK(r.finalStdDev < 0.05);
    CHECK(r.steps.back().lower <= r.finalMean &&
          r.finalMean <= r.steps.back().upper);
    CHECK(std::isfinite(r.logLikelihood));
    for (auto& st : r.steps) {
        CHECK(st.ess >= 1.0 && st.ess <= 4000.0);
        CHECK(st.maxWeight > 0.0 && st.maxWeight <= 1.0);
    }
    // Exactly reproducible under the same seed.
    CHECK(runParticleFilter(obs, o).finalMean == r.finalMean);
    // Tracks a ramp.
    std::vector<double> ramp;
    for (int i = 0; i < 50; ++i) ramp.push_back(0.02 * i);
    ParticleOptions ro = o; ro.processStd = 0.05;
    CHECK_NEAR(runParticleFilter(ramp, ro).finalMean, 0.98, 0.15);
    // Square model on the positive branch.
    ParticleOptions so = o;
    so.model = ObservationModel::Square;
    so.initialMean = 1.0; so.initialStd = 0.3;
    auto rsq = runParticleFilter(std::vector<double>(30, 1.0), so);
    CHECK(rsq.valid);
    CHECK_NEAR(rsq.finalMean, 1.0, 0.1);
    CHECK(!rsq.warnings.empty());
    // Saturating model recovers the latent level through tanh.
    ParticleOptions to = o;
    to.model = ObservationModel::Saturating;
    auto rtan = runParticleFilter(
        std::vector<double>(50, std::tanh(0.7)), to);
    CHECK_NEAR(rtan.finalMean, 0.7, 0.2);
    CHECK(std::string(toString(ObservationModel::Square)) == "square");
    // Invalid.
    CHECK(!runParticleFilter({}, o).valid);
    ParticleOptions bad = o; bad.particles = 5;
    CHECK(!runParticleFilter(obs, bad).valid);
    bad = o; bad.observationStd = 0.0;
    CHECK(!runParticleFilter(obs, bad).valid);
    bad = o; bad.credibleLevel = 1.0;
    CHECK(!runParticleFilter(obs, bad).valid);
    CHECK(!runParticleFilter({std::numeric_limits<double>::quiet_NaN()}, o).valid);
}

static void testHawkes() {
    // Poisson limit, hand-computed.
    HawkesOptions o;
    o.mu = 0.5; o.alpha = 0.0; o.beta = 1.0;
    o.queryTimes = {0.0, 3.0};
    o.forecastDuration = 2.0;
    auto r = analyzeHawkes({1, 2, 4}, 5.0, o);
    CHECK(r.valid && r.stable);
    CHECK_NEAR(r.branchingRatio, 0.0, 1e-12);
    CHECK_NEAR(r.stationaryMeanIntensity, 0.5, 1e-12);
    CHECK_NEAR(r.compensator, 2.5, 1e-12);
    CHECK_NEAR(r.logLikelihood, 3 * std::log(0.5) - 2.5, 1e-12);
    CHECK(r.residuals.size() == 3);
    CHECK_NEAR(r.residuals[0], 0.5, 1e-12);
    CHECK_NEAR(r.residuals[1], 0.5, 1e-12);
    CHECK_NEAR(r.residuals[2], 1.0, 1e-12);
    CHECK_NEAR(r.meanResidual, 2.0 / 3.0, 1e-12);
    CHECK_NEAR(r.intensityAtQueries[0], 0.5, 1e-12);
    CHECK_NEAR(r.expectedForecastCount, 1.0, 1e-12);
    // One event: excitation jump, decay, forecast integral.
    HawkesOptions h;
    h.mu = 0.1; h.alpha = 0.5; h.beta = 1.0;
    h.queryTimes = {0.0, 1.0};
    h.forecastDuration = 1.0;
    auto rh = analyzeHawkes({0.0}, 1.0, h);
    const double e1 = std::exp(-1.0), e2 = std::exp(-2.0);
    CHECK_NEAR(rh.branchingRatio, 0.5, 1e-12);
    CHECK_NEAR(rh.stationaryMeanIntensity, 0.2, 1e-12);
    CHECK_NEAR(rh.intensityAtEvents[0], 0.1, 1e-12);   // before the jump
    CHECK_NEAR(rh.intensityAtQueries[0], 0.6, 1e-12);  // just after
    CHECK_NEAR(rh.intensityAtQueries[1], 0.1 + 0.5 * e1, 1e-12);
    CHECK_NEAR(rh.compensator, 0.1 + 0.5 * (1 - e1), 1e-12);
    CHECK_NEAR(rh.logLikelihood, std::log(0.1) - rh.compensator, 1e-12);
    CHECK_NEAR(rh.expectedForecastCount, 0.1 + 0.5 * (e1 - e2), 1e-12);
    // Two events, recursive excitation + compensator.
    HawkesOptions t;
    t.mu = 1.0; t.alpha = 1.0; t.beta = 1.0;
    auto rt = analyzeHawkes({0.0, 1.0}, 2.0, t);
    CHECK_NEAR(rt.intensityAtEvents[1], 1.0 + e1, 1e-12);
    CHECK_NEAR(rt.residuals[0], 0.0, 1e-12);
    CHECK_NEAR(rt.residuals[1], 2.0 - e1, 1e-12);
    CHECK_NEAR(rt.compensator, 4.0 - e2 - e1, 1e-12);
    // Residuals at exact Exp(1) quantiles -> tiny KS under Poisson.
    std::vector<double> events;
    double acc = 0.0;
    for (int i = 0; i < 10; ++i) {
        acc += -std::log(1.0 - (i + 0.5) / 10.0);
        events.push_back(acc);
    }
    HawkesOptions po; po.mu = 1.0; po.alpha = 0.0; po.beta = 1.0;
    auto rp = analyzeHawkes(events, acc + 1.0, po);
    CHECK(rp.ksStatistic < 0.1);
    // Unstable branching still evaluates, flagged.
    HawkesOptions u; u.mu = 0.1; u.alpha = 2.0; u.beta = 1.0;
    auto ru = analyzeHawkes({0.5, 0.6}, 1.0, u);
    CHECK(ru.valid && !ru.stable);
    CHECK(ru.stationaryMeanIntensity == -1.0);
    CHECK(std::isfinite(ru.logLikelihood));
    CHECK(!ru.warnings.empty());
    // Invalid.
    CHECK(!analyzeHawkes({2, 1}, 5.0, o).valid);
    CHECK(!analyzeHawkes({6}, 5.0, o).valid);
    HawkesOptions badMu = o; badMu.mu = 0.0;
    CHECK(!analyzeHawkes({1}, 5.0, badMu).valid);
    HawkesOptions badQ = o; badQ.queryTimes = {9.0};
    CHECK(!analyzeHawkes({1}, 5.0, badQ).valid);
}

static void testLempelZiv() {
    auto r = analyzeLempelZivSymbols({0, 0, 0, 0}, 2);
    CHECK(r.valid && r.phraseCount == 3);
    CHECK(r.phraseLengths[0] == 1 && r.phraseLengths[1] == 2 &&
          r.phraseLengths[2] == 1);
    auto ra = analyzeLempelZivSymbols({0, 1, 0, 1, 0, 1}, 2);
    CHECK(ra.phraseCount == 4);
    CHECK(ra.phraseLengths[2] == 2 && ra.phraseLengths[3] == 2);
    // Constant stream: phrase lengths 1,2,...,13 then a remainder.
    auto rc = analyzeLempelZivSymbols(std::vector<int>(100, 0), 2);
    CHECK(rc.phraseCount == 14);
    CHECK(rc.compressionRatio < 1.0);
    // Pseudo-random stream is far less compressible than a constant
    // one of the same length.
    std::vector<int> rnd;
    std::uint64_t state = 12345;
    for (int i = 0; i < 2000; ++i) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        rnd.push_back(static_cast<int>((state >> 33) % 4));
    }
    auto rr = analyzeLempelZivSymbols(rnd, 4);
    auto rk = analyzeLempelZivSymbols(std::vector<int>(2000, 0), 4);
    CHECK(rr.normalizedComplexity > 0.7);
    CHECK(rr.normalizedComplexity > rk.normalizedComplexity);
    CHECK(rr.entropyRateBits > rk.entropyRateBits);
    // Sequence form: alternating stack, 2 bins.
    LzOptions o; o.bins = 2;
    auto rs = analyzeLempelZiv(dimStack({0, 1, 0, 1, 0, 1}), o);
    CHECK(rs.valid && rs.phraseCount == 4 && rs.trace.size() == 6);
    CHECK(rs.symbols[0] == 0 && rs.symbols[1] == 1);
    CHECK(rs.describe().find("lempel-ziv") != std::string::npos);
    // Invalid.
    CHECK(!analyzeLempelZivSymbols({0, 2}, 2).valid);
    CHECK(!analyzeLempelZivSymbols({0, 1}, 1).valid);
    CHECK(!analyzeLempelZivSymbols({}, 2).valid);
    LzOptions bad; bad.bins = 1;
    CHECK(!analyzeLempelZiv(dimStack({0, 1}), bad).valid);
}

static void testRecurrence() {
    RqaOptions o; o.epsilon = 0.0;
    auto rc = analyzeRecurrence(dimStack(std::vector<double>(8, 0.5)), o);
    CHECK(rc.valid && rc.vectorCount == 8);
    CHECK_NEAR(rc.recurrenceRate, 1.0, 1e-12);
    // Diagonal lines of length >= 2 cover 54 of 56 off-diagonal
    // points (the two corner points sit on length-1 lines).
    CHECK_NEAR(rc.determinism, 54.0 / 56.0, 1e-12);
    CHECK_NEAR(rc.laminarity, 1.0, 1e-12);
    CHECK(rc.longestDiagonal == 7 && rc.longestVertical == 8);
    CHECK_NEAR(rc.meanDiagonalLength, 4.5, 1e-12);
    CHECK_NEAR(rc.diagonalEntropy, std::log(6.0), 1e-12);
    CHECK_NEAR(rc.trappingTime, 8.0, 1e-12);
    CHECK_NEAR(rc.divergence, 1.0 / 7.0, 1e-12);
    // Alternating: deterministic diagonals, no laminar runs.
    RqaOptions a; a.epsilon = 0.1;
    auto ra = analyzeRecurrence(dimStack({0, 1, 0, 1}), a);
    CHECK_NEAR(ra.recurrenceRate, 0.5, 1e-12);
    CHECK_NEAR(ra.determinism, 1.0, 1e-12);
    CHECK_NEAR(ra.laminarity, 0.0, 1e-12);
    CHECK(ra.longestDiagonal == 2 && ra.longestVertical == 1);
    CHECK_NEAR(ra.meanDiagonalLength, 2.0, 1e-12);
    CHECK_NEAR(ra.diagonalEntropy, 0.0, 1e-12);
    // Monotone ramp: only the line of identity recurs.
    auto rr = analyzeRecurrence(dimStack({0, 0.25, 0.5, 0.75, 1.0}), a);
    CHECK_NEAR(rr.recurrenceRate, 0.2, 1e-12);
    CHECK_NEAR(rr.determinism, 0.0, 1e-12);
    CHECK(rr.longestDiagonal == 0);
    // Target recurrence rate picks epsilon from the distance quantile.
    RqaOptions t; t.targetRecurrenceRate = 0.5;
    auto rt = analyzeRecurrence(dimStack({0, 1, 0, 1}), t);
    CHECK_NEAR(rt.epsilonUsed, 0.0, 1e-12);
    CHECK_NEAR(rt.recurrenceRate, 0.5, 1e-12);
    // Delay embedding shrinks the vector count.
    RqaOptions emb; emb.embeddingDim = 2; emb.delay = 1; emb.epsilon = 0.0;
    auto re = analyzeRecurrence(dimStack(std::vector<double>(8, 0.5)), emb);
    CHECK(re.vectorCount == 7);
    CHECK_NEAR(re.recurrenceRate, 1.0, 1e-12);
    // Invalid.
    RqaOptions bad; bad.embeddingDim = 6;
    CHECK(!analyzeRecurrence(dimStack({0, 1}), bad).valid);
    bad = RqaOptions{}; bad.epsilon = -1.0;
    CHECK(!analyzeRecurrence(dimStack({0, 1}), bad).valid);
    bad = RqaOptions{}; bad.targetRecurrenceRate = 1.5;
    CHECK(!analyzeRecurrence(dimStack({0, 1}), bad).valid);
    RqaOptions shortEmb; shortEmb.embeddingDim = 5; shortEmb.delay = 2;
    CHECK(!analyzeRecurrence(dimStack({0, 1, 0}), shortEmb).valid);
}

static void testQuantileSketch() {
    QuantileSketch small;
    for (double v : {5.0, 1.0, 4.0, 2.0, 3.0}) CHECK(small.insert(v));
    CHECK(small.count() == 5 && small.retainedItems() == 5);
    CHECK_NEAR(small.quantile(0.0), 1.0, 1e-12);
    CHECK_NEAR(small.quantile(0.5), 3.0, 1e-12);
    CHECK_NEAR(small.quantile(1.0), 5.0, 1e-12);
    CHECK_NEAR(small.cdf(3.0), 0.6, 1e-12);
    CHECK_NEAR(small.cdf(0.0), 0.0, 1e-12);
    CHECK_NEAR(small.cdf(99.0), 1.0, 1e-12);
    CHECK(!small.insert(std::numeric_limits<double>::quiet_NaN()));
    CHECK(small.count() == 5);
    // 1..10000 in a coprime-stride permutation, bounded memory.
    QuantileSketch sk(256);
    for (int i = 0; i < 10000; ++i)
        CHECK(sk.insert(static_cast<double>((i * 7919) % 10000 + 1)));
    CHECK(sk.count() == 10000);
    CHECK(sk.retainedItems() < 2000);
    CHECK_NEAR(sk.minValue(), 1.0, 1e-12);
    CHECK_NEAR(sk.maxValue(), 10000.0, 1e-12);
    CHECK_NEAR(sk.quantile(0.5), 5000.0, 200.0);
    CHECK_NEAR(sk.quantile(0.9), 9000.0, 200.0);
    CHECK_NEAR(sk.quantile(0.1), 1000.0, 200.0);
    CHECK_NEAR(sk.cdf(5000.0), 0.5, 0.02);
    CHECK(sk.describe().find("quantile-sketch") != std::string::npos);
    // Merge two halves.
    QuantileSketch left(256), right(256);
    for (int i = 0; i < 5000; ++i) {
        left.insert(static_cast<double>((i * 7919) % 5000 + 1));
        right.insert(static_cast<double>(5000 + (i * 7919) % 5000 + 1));
    }
    CHECK(left.merge(right));
    CHECK(left.count() == 10000);
    CHECK_NEAR(left.quantile(0.5), 5000.0, 250.0);
    CHECK_NEAR(left.minValue(), 1.0, 1e-12);
    CHECK_NEAR(left.maxValue(), 10000.0, 1e-12);
    // Mismatched capacity refuses to merge.
    QuantileSketch other(128);
    other.insert(1.0);
    CHECK(!left.merge(other));
    // All-equal stream stays exact.
    QuantileSketch eq(64);
    for (int i = 0; i < 1000; ++i) eq.insert(2.5);
    CHECK_NEAR(eq.quantile(0.5), 2.5, 1e-12);
    // Empty / invalid.
    QuantileSketch empty;
    CHECK(std::isnan(empty.quantile(0.5)));
    CHECK(std::isnan(empty.cdf(1.0)));
    QuantileSketch invalidCap(7);
    CHECK(!invalidCap.valid());
    CHECK(!invalidCap.insert(1.0));
}

static void testReedSolomon() {
    std::vector<std::uint8_t> data(100);
    for (std::size_t i = 0; i < data.size(); ++i)
        data[i] = static_cast<std::uint8_t>((i * 37 + 11) % 256);
    auto enc = reedSolomonEncode(data, 4, 3);
    CHECK(enc.valid && enc.shards.size() == 7 && enc.shardSize == 25);
    // Systematic: data shards are the data itself.
    CHECK(std::equal(enc.shards[0].begin(), enc.shards[0].end(), data.begin()));
    // Every choice of 4 surviving shards rebuilds the data exactly.
    int combos = 0;
    for (int mask = 0; mask < (1 << 7); ++mask) {
        if (std::popcount(static_cast<unsigned>(mask)) != 4) continue;
        ++combos;
        std::vector<std::optional<std::vector<std::uint8_t>>> shards(7);
        for (int i = 0; i < 7; ++i)
            if (mask & (1 << i)) shards[static_cast<std::size_t>(i)] = enc.shards[static_cast<std::size_t>(i)];
        auto dec = reedSolomonDecode(shards, 4, 3, data.size());
        CHECK(dec.valid && dec.data == data);
        CHECK(dec.missingCount == 3);
    }
    CHECK(combos == 35);
    // One loss too many is an honest failure.
    std::vector<std::optional<std::vector<std::uint8_t>>> few(7);
    few[0] = enc.shards[0]; few[1] = enc.shards[1]; few[6] = enc.shards[6];
    CHECK(!reedSolomonDecode(few, 4, 3, data.size()).valid);
    // k = 1: a single parity shard alone rebuilds the blob.
    auto enc1 = reedSolomonEncode(data, 1, 3);
    CHECK(enc1.valid && enc1.shardSize == 100);
    std::vector<std::optional<std::vector<std::uint8_t>>> only(4);
    only[3] = enc1.shards[3];
    auto dec1 = reedSolomonDecode(only, 1, 3, data.size());
    CHECK(dec1.valid && dec1.data == data);
    // Larger blob, first k losses are the data shards themselves.
    std::vector<std::uint8_t> big(10000);
    for (std::size_t i = 0; i < big.size(); ++i)
        big[i] = static_cast<std::uint8_t>((i * 131 + (i >> 3)) % 256);
    auto encBig = reedSolomonEncode(big, 16, 4);
    CHECK(encBig.valid);
    std::vector<std::optional<std::vector<std::uint8_t>>> shards(20);
    for (int i = 4; i < 20; ++i)
        shards[static_cast<std::size_t>(i)] = encBig.shards[static_cast<std::size_t>(i)];
    auto decBig = reedSolomonDecode(shards, 16, 4, big.size());
    CHECK(decBig.valid && decBig.data == big);
    CHECK(decBig.describe().find("reed-solomon") != std::string::npos);
    // Single byte, mostly padding.
    auto encTiny = reedSolomonEncode({0xAB}, 4, 2);
    CHECK(encTiny.valid && encTiny.shardSize == 1);
    std::vector<std::optional<std::vector<std::uint8_t>>> tiny(6);
    tiny[4] = encTiny.shards[4]; tiny[5] = encTiny.shards[5];
    tiny[0] = encTiny.shards[0]; tiny[1] = encTiny.shards[1];
    auto decTiny = reedSolomonDecode(tiny, 4, 2, 1);
    CHECK(decTiny.valid && decTiny.data.size() == 1 && decTiny.data[0] == 0xAB);
    // Invalid.
    CHECK(!reedSolomonEncode(data, 0, 3).valid);
    CHECK(!reedSolomonEncode(data, 4, 0).valid);
    CHECK(!reedSolomonEncode(data, 200, 100).valid);
    CHECK(!reedSolomonEncode({}, 4, 3).valid);
    auto wrongSize = shards;
    wrongSize[4] = std::vector<std::uint8_t>(3, 0);
    CHECK(!reedSolomonDecode(wrongSize, 16, 4, big.size()).valid);
    CHECK(!reedSolomonDecode(shards, 16, 5, big.size()).valid);
}

static void testPerf() {
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    const std::clock_t cpu0 = std::clock();
    LassoProblem lp;
    for (int i = 0; i < 60; ++i) {
        std::vector<double> row;
        for (int j = 0; j < 40; ++j) row.push_back(std::sin(0.3 * i + 0.7 * j) + 1.0);
        lp.matrix.push_back(row);
    }
    for (int i = 0; i < 60; ++i) lp.target.push_back(std::cos(0.2 * i) + 1.0);
    LassoOptions lo; lo.lambda = 0.05; lo.tolerance = 1e-8;
    CHECK(solveLasso(lp, lo).valid);
    std::vector<ParetoPoint> pts;
    for (int i = 0; i < 2000; ++i)
        pts.push_back({"p", {std::sin(0.01 * i), std::cos(0.013 * i),
                             std::sin(0.007 * i + 1), std::cos(0.011 * i + 2)}});
    CHECK(analyzePareto(pts).valid);
    ParticleOptions po;
    po.particles = 20000; po.processStd = 0.02; po.observationStd = 0.1;
    std::vector<double> obs;
    for (int i = 0; i < 200; ++i) obs.push_back(std::sin(0.05 * i));
    CHECK(runParticleFilter(obs, po).valid);
    std::vector<double> events;
    for (int i = 0; i < 50000; ++i) events.push_back(i * 0.02);
    HawkesOptions ho; ho.mu = 1.0; ho.alpha = 0.5; ho.beta = 2.0;
    CHECK(analyzeHawkes(events, 1000.0, ho).valid);
    std::vector<int> syms;
    std::uint64_t state = 999;
    for (int i = 0; i < 100000; ++i) {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        syms.push_back(static_cast<int>((state >> 33) % 8));
    }
    CHECK(analyzeLempelZivSymbols(syms, 8).valid);
    std::vector<double> trace;
    for (int i = 0; i < 1000; ++i) trace.push_back(0.5 + 0.5 * std::sin(0.05 * i));
    RqaOptions ro; ro.epsilon = 0.05;
    CHECK(analyzeRecurrence(dimStack(trace), ro).valid);
    QuantileSketch sk(256);
    for (int i = 0; i < 200000; ++i) sk.insert(std::sin(0.001 * i));
    CHECK(sk.count() == 200000);
    std::vector<std::uint8_t> blob(256 * 1024);
    for (std::size_t i = 0; i < blob.size(); ++i)
        blob[i] = static_cast<std::uint8_t>((i * 31 + (i >> 5)) % 256);
    auto enc = reedSolomonEncode(blob, 16, 4);
    CHECK(enc.valid);
    std::vector<std::optional<std::vector<std::uint8_t>>> shards(20);
    for (int i = 4; i < 20; ++i)
        shards[static_cast<std::size_t>(i)] = enc.shards[static_cast<std::size_t>(i)];
    auto dec = reedSolomonDecode(shards, 16, 4, blob.size());
    CHECK(dec.valid && dec.data == blob);
    const double secs =
        std::chrono::duration<double>(Clock::now() - t0).count();
    // Budget is CPU work, not wall time: under parallel agents the
    // scheduler inflates wall time several-fold (observed 6.6 s wall
    // for ~0.6 s CPU), which says nothing about this layer.
    const double cpuSecs =
        static_cast<double>(std::clock() - cpu0) / CLOCKS_PER_SEC;
    std::cout << "play18 perf: " << secs << " s wall, " << cpuSecs
              << " s cpu\n";
    CHECK(cpuSecs < 2.0);
}

int main() {
    testLasso();
    testPareto();
    testParticle();
    testHawkes();
    testLempelZiv();
    testRecurrence();
    testQuantileSketch();
    testReedSolomon();
    testPerf();
    std::cout << "play18: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
