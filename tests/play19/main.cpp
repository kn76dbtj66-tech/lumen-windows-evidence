// LUMEN play19 tests: conformal prediction, UCB bandit, Shapley,
// Huber regression, GARCH, Bloom filter, reservoir sampling,
// Gale-Shapley stable matching.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play19/play19.cpp
//        tests/play19/main.cpp -o /tmp/play19_tests
#include "lumen/play19/play19.hpp"
#include <bit>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <set>

using namespace lumen::play19;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v) {
    Cue c; c.number = n; c.values = std::move(v); return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static Sequence dimStack(std::vector<double> vals) {
    Sequence s; s.tracking = false;
    for (std::size_t i = 0; i < vals.size(); ++i)
        s.cues.push_back(cue(static_cast<double>(i + 1), {{100, dim(vals[i])}}));
    return s;
}

static void testConformal() {
    // Calibration residuals 0.01..0.10 (n=10), alpha=0.1:
    // rank = ceil(11*0.9) = 10 -> q = largest residual = 0.10.
    std::vector<double> pred(10, 0.0), act;
    for (int i = 1; i <= 10; ++i) act.push_back(0.01 * i);
    ConformalOptions o; o.alpha = 0.1;
    auto r = analyzeConformal(pred, act, {1.0, 2.0}, {1.05, 2.2}, o);
    CHECK(r.valid && !r.unbounded);
    CHECK(r.quantileRank == 10);
    CHECK_NEAR(r.halfWidth, 0.10, 1e-12);
    CHECK_NEAR(r.lower[0], 0.90, 1e-12);
    CHECK_NEAR(r.upper[1], 2.10, 1e-12);
    CHECK_NEAR(r.coverage, 0.5, 1e-12);
    CHECK(r.missIndices.size() == 1 && r.missIndices[0] == 1);
    CHECK_NEAR(r.meanWidth, 0.20, 1e-12);
    CHECK(r.describe().find("conformal") != std::string::npos);
    // alpha=0.5: rank = ceil(11*0.5)=6 -> q = 0.06.
    ConformalOptions o2; o2.alpha = 0.5;
    auto r2 = analyzeConformal(pred, act, {0.0}, {}, o2);
    CHECK(r2.quantileRank == 6);
    CHECK_NEAR(r2.halfWidth, 0.06, 1e-12);
    CHECK(r2.coverage == -1.0);  // no actuals supplied
    // Too-small calibration for alpha=0.01: rank=ceil(11*.99)=11 > 10.
    ConformalOptions o3; o3.alpha = 0.01;
    auto r3 = analyzeConformal(pred, act, {0.0}, {5.0}, o3);
    CHECK(r3.valid && r3.unbounded);
    CHECK(std::isinf(r3.halfWidth));
    CHECK_NEAR(r3.coverage, 1.0, 1e-12);  // infinite interval covers
    CHECK(!r3.warnings.empty());
    // Exact coverage guarantee sanity: residuals uniform-ish, fresh
    // deterministic pseudo-sample coverage near 1-alpha.
    std::vector<double> cp, ca, qp, qa;
    for (int i = 0; i < 999; ++i) {
        cp.push_back(0.0);
        ca.push_back(std::sin(12.9898 * i) * 0.5);
    }
    for (int i = 0; i < 2000; ++i) {
        qp.push_back(0.0);
        qa.push_back(std::sin(78.233 * i + 3.0) * 0.5);
    }
    auto r4 = analyzeConformal(cp, ca, qp, qa, o);
    CHECK(r4.valid && r4.coverage > 0.85 && r4.coverage < 0.96);
    // Invalid inputs.
    CHECK(!analyzeConformal({}, {}, {}, {}, o).valid);
    CHECK(!analyzeConformal(pred, {1.0}, {}, {}, o).valid);
    ConformalOptions bad; bad.alpha = 1.0;
    CHECK(!analyzeConformal(pred, act, {}, {}, bad).valid);
    CHECK(!analyzeConformal(pred, act, {0.0}, {1.0, 2.0}, o).valid);
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!analyzeConformal({nan}, {0.0}, {}, {}, o).valid);
}

static void testCueConformal() {
    // Alternating 0.2/0.8: every persistence residual is 0.6.
    std::vector<double> vals;
    for (int i = 0; i < 20; ++i) vals.push_back(i % 2 ? 0.8 : 0.2);
    auto r = analyzeCueConformal(dimStack(vals));
    CHECK(r.valid);
    CHECK_NEAR(r.halfWidth, 0.6, 1e-12);
    CHECK_NEAR(r.coverage, 1.0, 1e-12);
    CHECK(r.missCueNumbers.empty());
    CHECK(r.calibrationCount + r.queryCount == 19);
    for (std::size_t i = 0; i < r.lower.size(); ++i) {
        CHECK(r.lower[i] >= 0.0 && r.upper[i] <= 1.0);
    }
    CHECK(r.describe().find("cue-conformal") != std::string::npos);
    // Constant stack: q = 0, perfect coverage, zero-width intervals.
    auto rc = analyzeCueConformal(dimStack(std::vector<double>(30, 0.5)));
    CHECK(rc.valid);
    CHECK_NEAR(rc.halfWidth, 0.0, 1e-12);
    CHECK_NEAR(rc.coverage, 1.0, 1e-12);
    // Finale jump in the query half is missed and named.
    std::vector<double> build(20, 0.1);
    build[19] = 1.0;
    auto rb = analyzeCueConformal(dimStack(build));
    CHECK(rb.valid && rb.missCueNumbers.size() == 1);
    CHECK_NEAR(rb.missCueNumbers[0], 20.0, 1e-12);
    // Invalid: too few cues / bad fraction / duplicate numbers.
    CHECK(!analyzeCueConformal(dimStack({0.1, 0.2, 0.3})).valid);
    CueConformalOptions bad; bad.calibrationFraction = 1.0;
    CHECK(!analyzeCueConformal(dimStack(vals), bad).valid);
    Sequence dup = dimStack(vals);
    dup.cues[1].number = dup.cues[0].number;
    CHECK(!analyzeCueConformal(dup).valid);
}

static void testBandit() {
    // Unpulled arm wins the recommendation.
    auto r = analyzeBandit({{"a", 10, 9.0}, {"b", 10, 5.0}, {"c", 0, 0.0}});
    CHECK(r.valid);
    CHECK(r.recommendedIndex == 2);
    CHECK(r.bestMeanIndex == 0);
    CHECK(std::isinf(r.entries[2].ucb));
    CHECK_NEAR(r.entries[0].mean, 0.9, 1e-12);
    // bonus = sqrt(2)*sqrt(ln(20)/10)
    CHECK_NEAR(r.entries[0].bonus,
               std::sqrt(2.0) * std::sqrt(std::log(20.0) / 10.0), 1e-12);
    CHECK_NEAR(r.entries[1].empiricalRegret, 10.0 * 0.4, 1e-12);
    CHECK_NEAR(r.totalEmpiricalRegret, 4.0, 1e-12);
    CHECK(r.describe().find("bandit") != std::string::npos);
    // Exploration beats a slightly better mean with far more pulls:
    // a: mean .9 n=1000, b: mean .8 n=5 -> b's bonus dominates.
    auto r2 = analyzeBandit({{"a", 1000, 900.0}, {"b", 5, 4.0}});
    CHECK(r2.recommendedIndex == 1);
    CHECK(r2.bestMeanIndex == 0);
    // Greedy (exploration 0) picks the best mean.
    BanditOptions greedy; greedy.exploration = 0.0;
    auto r3 = analyzeBandit({{"a", 1000, 900.0}, {"b", 5, 4.0}}, greedy);
    CHECK(r3.recommendedIndex == 0);
    CHECK(!r3.warnings.empty());
    // No trials at all.
    auto r4 = analyzeBandit({{"a", 0, 0.0}, {"b", 0, 0.0}});
    CHECK(r4.valid && r4.recommendedIndex == 0 && r4.bestMeanIndex == -1);
    // Out-of-range rewards warned, still computed.
    auto r5 = analyzeBandit({{"a", 4, 40.0}});
    CHECK(r5.valid && !r5.warnings.empty());
    // Invalid.
    CHECK(!analyzeBandit({}).valid);
    CHECK(!analyzeBandit({{"a", -1, 0.0}}).valid);
    CHECK(!analyzeBandit({{"a", 0, 1.0}}).valid);
    BanditOptions bad; bad.exploration = -1.0;
    CHECK(!analyzeBandit({{"a", 1, 1.0}}, bad).valid);
}

static void testShapley() {
    // Additive game v(S) = sum of weights: phi = weights exactly.
    // weights {1,2,3}: table by bitmask.
    std::vector<double> add(8, 0.0);
    const double w[3] = {1.0, 2.0, 3.0};
    for (int mask = 0; mask < 8; ++mask)
        for (int i = 0; i < 3; ++i)
            if (mask & (1 << i)) add[static_cast<std::size_t>(mask)] += w[i];
    auto r = analyzeShapley(add, {"a", "b", "c"});
    CHECK(r.valid && r.playerCount == 3);
    CHECK_NEAR(r.values[0], 1.0, 1e-12);
    CHECK_NEAR(r.values[1], 2.0, 1e-12);
    CHECK_NEAR(r.values[2], 3.0, 1e-12);
    CHECK_NEAR(r.efficiencyResidual, 0.0, 1e-12);
    CHECK(r.ranking[0] == 2 && r.ranking[2] == 0);
    CHECK_NEAR(r.shares[2], 0.5, 1e-12);
    CHECK(r.dummyIndices.empty());
    CHECK(r.describe().find("shapley") != std::string::npos);
    // Unanimity game (only grand coalition scores): phi = 1/n each.
    std::vector<double> un(16, 0.0);
    un[15] = 1.0;
    auto ru = analyzeShapley(un);
    for (double v : ru.values) CHECK_NEAR(v, 0.25, 1e-12);
    // Dummy player: player 2 never changes anything.
    std::vector<double> dum(8, 0.0);
    for (int mask = 0; mask < 8; ++mask)
        dum[static_cast<std::size_t>(mask)] =
            ((mask & 1) ? 1.0 : 0.0) + ((mask & 2) ? 1.0 : 0.0) +
            ((mask & 3) == 3 ? 2.0 : 0.0);  // synergy between 0 and 1
    auto rd = analyzeShapley(dum);
    CHECK(rd.dummyIndices.size() == 1 && rd.dummyIndices[0] == 2);
    CHECK_NEAR(rd.values[2], 0.0, 1e-12);
    CHECK_NEAR(rd.values[0], rd.values[1], 1e-12);  // symmetric
    CHECK_NEAR(rd.values[0], 2.0, 1e-12);            // (1 + synergy/2 + ... )
    CHECK_NEAR(rd.grandValue, 4.0, 1e-12);
    // Single player.
    auto r1 = analyzeShapley({0.5, 2.5});
    CHECK(r1.valid);
    CHECK_NEAR(r1.values[0], 2.0, 1e-12);
    // Invalid sizes / names / NaN.
    CHECK(!analyzeShapley({1.0, 2.0, 3.0}).valid);
    CHECK(!analyzeShapley({1.0}).valid);
    CHECK(!analyzeShapley(add, {"only"}).valid);
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!analyzeShapley({0.0, nan}).valid);
}

static void testHuber() {
    // Clean line y = 2x + 1: Huber == OLS exactly.
    std::vector<double> x, y;
    for (int i = 0; i < 20; ++i) {
        x.push_back(i);
        y.push_back(2.0 * i + 1.0);
    }
    auto r = fitHuber(x, y);
    CHECK(r.valid && r.converged);
    CHECK_NEAR(r.slope, 2.0, 1e-9);
    CHECK_NEAR(r.intercept, 1.0, 1e-9);
    CHECK(r.downweightedIndices.empty());
    CHECK_NEAR(r.rSquared, 1.0, 1e-9);
    CHECK(r.describe().find("huber") != std::string::npos);
    // One gross outlier: OLS chases it, Huber barely moves.
    std::vector<double> xo = x, yo = y;
    yo[10] += 100.0;
    auto ro = fitHuber(xo, yo);
    CHECK(ro.valid && ro.converged);
    CHECK(std::abs(ro.slope - 2.0) < 0.05);
    CHECK(std::abs(ro.olsSlope - 2.0) > std::abs(ro.slope - 2.0));
    CHECK(ro.weights[10] < 0.5);
    CHECK(std::find(ro.downweightedIndices.begin(),
                    ro.downweightedIndices.end(), 10) !=
          ro.downweightedIndices.end());
    // No-intercept fit through the origin with an outlier.
    HuberOptions noInt; noInt.fitIntercept = false;
    std::vector<double> x2, y2;
    for (int i = 1; i <= 30; ++i) {
        x2.push_back(i);
        y2.push_back(3.0 * i + 0.01 * std::sin(i * 2.7));
    }
    y2[5] -= 50.0;
    auto r2 = fitHuber(x2, y2, noInt);
    CHECK(r2.valid);
    CHECK_NEAR(r2.intercept, 0.0, 1e-12);
    CHECK(std::abs(r2.slope - 3.0) < 0.02);
    // Noisy data: Huber slope near truth, weights in (0,1].
    std::vector<double> x3, y3;
    for (int i = 0; i < 200; ++i) {
        x3.push_back(i * 0.1);
        y3.push_back(1.0 + 0.5 * x3.back() + 0.05 * std::sin(i * 12.9898));
    }
    auto r3 = fitHuber(x3, y3);
    CHECK(r3.valid && std::abs(r3.slope - 0.5) < 0.02);
    for (double wgt : r3.weights) CHECK(wgt > 0.0 && wgt <= 1.0);
    // Invalid.
    CHECK(!fitHuber({1, 2}, {1, 2}).valid);
    CHECK(!fitHuber({1, 1, 1}, {1, 2, 3}).valid);  // constant x
    CHECK(!fitHuber(x, {1.0}).valid);
    HuberOptions bad; bad.delta = 0.0;
    CHECK(!fitHuber(x, y, bad).valid);
}

static void testGarch() {
    // alpha=beta=0: variance pinned at omega, exact Gaussian loglik.
    GarchOptions o;
    o.omega = 0.04; o.alpha = 0.0; o.beta = 0.0; o.forecastHorizon = 3;
    auto r = analyzeGarch({0.1, -0.2, 0.0, 0.3}, o);
    CHECK(r.valid && r.stationary);
    for (double v : r.variances) CHECK_NEAR(v, 0.04, 1e-15);
    CHECK_NEAR(r.unconditionalVariance, 0.04, 1e-15);
    CHECK_NEAR(r.halfLife, 0.0, 1e-15);
    const double ll = -0.5 * (4 * (std::log(2.0 * std::acos(-1.0)) + std::log(0.04)) +
                              (0.01 + 0.04 + 0.0 + 0.09) / 0.04);
    CHECK_NEAR(r.logLikelihood, ll, 1e-9);
    CHECK(r.forecastVariances.size() == 3);
    for (double v : r.forecastVariances) CHECK_NEAR(v, 0.04, 1e-15);
    CHECK_NEAR(r.standardized[1], -1.0, 1e-12);  // -0.2 / 0.2
    CHECK(r.describe().find("garch") != std::string::npos);
    // Volatility clustering: calm, then shocks -> stdDev rises and
    // the forecast mean-reverts toward the unconditional variance.
    GarchOptions o2;
    o2.omega = 0.01; o2.alpha = 0.15; o2.beta = 0.8;
    o2.forecastHorizon = 50;
    std::vector<double> s(60, 0.01);
    for (int i = 30; i < 40; ++i) s[static_cast<std::size_t>(i)] = (i % 2 ? 1.0 : -1.0);
    auto r2 = analyzeGarch(s, o2);
    CHECK(r2.valid && r2.stationary);
    CHECK_NEAR(r2.persistence, 0.95, 1e-12);
    CHECK_NEAR(r2.unconditionalVariance, 0.2, 1e-12);
    CHECK_NEAR(r2.halfLife, std::log(0.5) / std::log(0.95), 1e-9);
    CHECK(r2.maxStdDevIndex >= 30 && r2.maxStdDevIndex < 45);
    CHECK(r2.stdDevs[35] > r2.stdDevs[10]);
    // Forecast converges to unconditional variance.
    CHECK_NEAR(r2.forecastVariances.back(), 0.2, 0.02);
    // IGARCH boundary: flagged, no unconditional variance.
    GarchOptions o3;
    o3.omega = 0.01; o3.alpha = 0.2; o3.beta = 0.8;
    auto r3 = analyzeGarch(s, o3);
    CHECK(r3.valid && !r3.stationary);
    CHECK(r3.unconditionalVariance == -1.0 && r3.halfLife == -1.0);
    CHECK(!r3.warnings.empty());
    // Mean subtraction + explicit initial variance.
    GarchOptions o4;
    o4.mean = 1.0; o4.initialVariance = 0.25;
    auto r4 = analyzeGarch({1.0, 1.0, 1.0}, o4);
    CHECK(r4.valid);
    CHECK_NEAR(r4.variances[0], 0.25, 1e-15);
    CHECK_NEAR(r4.standardized[0], 0.0, 1e-15);
    // Invalid.
    CHECK(!analyzeGarch({}, o).valid);
    GarchOptions bad = o; bad.omega = 0.0;
    CHECK(!analyzeGarch({1.0}, bad).valid);
    bad = o; bad.alpha = -0.1;
    CHECK(!analyzeGarch({1.0}, bad).valid);
    bad = o; bad.forecastHorizon = 1001;
    CHECK(!analyzeGarch({1.0}, bad).valid);
}

static void testBloom() {
    BloomOptions o;
    o.expectedItems = 1000;
    o.targetFpr = 0.01;
    BloomFilter bf(o);
    CHECK(bf.valid());
    // Sizing: m ~ -1000*ln(.01)/ln2^2 ~ 9585 bits, k ~ 7.
    CHECK(bf.bits() > 9000 && bf.bits() < 10200);
    CHECK(bf.hashCount() >= 6 && bf.hashCount() <= 8);
    for (int i = 0; i < 1000; ++i)
        CHECK(bf.insert("cue-" + std::to_string(i)));
    // No false negatives, ever.
    for (int i = 0; i < 1000; ++i)
        CHECK(bf.contains("cue-" + std::to_string(i)));
    // Empirical FPR on disjoint keys near the 1% target.
    int fp = 0;
    for (int i = 0; i < 20000; ++i)
        if (bf.contains("other-" + std::to_string(i))) ++fp;
    CHECK(fp > 0 && fp < 600);  // ~200 expected, generous band
    CHECK(bf.estimatedFpr() > 0.003 && bf.estimatedFpr() < 0.03);
    CHECK(bf.estimatedItems() > 800 && bf.estimatedItems() < 1250);
    CHECK(bf.fillRatio() > 0.3 && bf.fillRatio() < 0.7);
    CHECK(bf.describe().find("bloom") != std::string::npos);
    // Merge: union membership, insert counts add.
    BloomFilter a(o), b(o);
    a.insert("alpha");
    b.insert("beta");
    CHECK(a.merge(b));
    CHECK(a.contains("alpha") && a.contains("beta"));
    CHECK(a.insertCalls() == 2);
    // Mismatched geometry refuses to merge.
    BloomOptions oBig;
    oBig.expectedItems = 5000;
    BloomFilter big(oBig);
    CHECK(!a.merge(big));
    // Explicit geometry override.
    BloomOptions ex;
    ex.bits = 1024;
    ex.hashCount = 3;
    BloomFilter bf2(ex);
    CHECK(bf2.valid() && bf2.bits() == 1024 && bf2.hashCount() == 3);
    CHECK(bf2.insert("x") && bf2.contains("x"));
    // Invalid options -> invalid filter, insert refuses.
    BloomOptions bad;
    bad.expectedItems = 0;
    BloomFilter badBf(bad);
    CHECK(!badBf.valid());
    CHECK(!badBf.insert("x"));
    CHECK(!badBf.contains("x"));
    BloomOptions bad2;
    bad2.targetFpr = 1.5;
    CHECK(!BloomFilter(bad2).valid());
    // Empty string is a legitimate key.
    BloomFilter bf3(o);
    CHECK(bf3.insert("") && bf3.contains(""));
}

static void testReservoir() {
    auto r = reservoirSampleIndices(1000, 10, 42);
    CHECK(r.valid && r.indices.size() == 10);
    std::set<long long> uniq(r.indices.begin(), r.indices.end());
    CHECK(uniq.size() == 10);
    for (long long i : r.indices) CHECK(i >= 0 && i < 1000);
    CHECK(std::is_sorted(r.sortedIndices.begin(), r.sortedIndices.end()));
    CHECK_NEAR(r.inclusionProbability, 0.01, 1e-15);
    // Deterministic: same seed, same sample; different seed differs.
    auto rSame = reservoirSampleIndices(1000, 10, 42);
    CHECK(rSame.indices == r.indices);
    auto rDiff = reservoirSampleIndices(1000, 10, 43);
    CHECK(rDiff.indices != r.indices);
    CHECK(r.describe().find("reservoir") != std::string::npos);
    // Capacity >= stream: whole stream, warned.
    auto rAll = reservoirSampleIndices(5, 10, 1);
    CHECK(rAll.valid && rAll.indices.size() == 5);
    CHECK_NEAR(rAll.inclusionProbability, 1.0, 1e-15);
    CHECK(!rAll.warnings.empty());
    // Empty stream.
    auto rEmpty = reservoirSampleIndices(0, 10, 1);
    CHECK(rEmpty.valid && rEmpty.indices.empty());
    // Uniformity sanity: over many seeds each decile is hit ~equally.
    std::vector<int> decile(10, 0);
    for (std::uint64_t seed = 1; seed <= 400; ++seed) {
        auto s = reservoirSampleIndices(100, 1, seed);
        decile[static_cast<std::size_t>(s.indices[0] / 10)]++;
    }
    for (int c : decile) CHECK(c > 15 && c < 70);  // mean 40
    // Weighted: an overwhelming weight is (essentially) always picked.
    std::vector<double> w(100, 1.0);
    w[77] = 1e12;
    auto rw = weightedReservoirIndices(w, 1, 7);
    CHECK(rw.valid && rw.indices.size() == 1 && rw.indices[0] == 77);
    CHECK(rw.inclusionProbability == -1.0);
    // Equal weights: distinct indices, deterministic.
    std::vector<double> we(500, 2.0);
    auto rw2 = weightedReservoirIndices(we, 25, 9);
    CHECK(rw2.valid && rw2.indices.size() == 25);
    CHECK(std::set<long long>(rw2.indices.begin(), rw2.indices.end()).size() == 25);
    CHECK(weightedReservoirIndices(we, 25, 9).indices == rw2.indices);
    // Invalid.
    CHECK(!reservoirSampleIndices(-1, 10).valid);
    CHECK(!reservoirSampleIndices(100, 0).valid);
    CHECK(!weightedReservoirIndices({1.0, 0.0}, 1).valid);
    CHECK(!weightedReservoirIndices({1.0, -2.0}, 1).valid);
}

static void testMatching() {
    // Classic 3x3: proposer-optimal stable matching is identity here.
    auto r = stableMatching({{0, 1, 2}, {1, 0, 2}, {0, 1, 2}},
                            {{0, 1, 2}, {1, 0, 2}, {0, 1, 2}});
    CHECK(r.valid && r.stable && r.blockingPairs.empty());
    CHECK(r.matchedPairs == 3);
    CHECK(r.proposerMatch[0] == 0 && r.proposerMatch[1] == 1 &&
          r.proposerMatch[2] == 2);
    CHECK(r.describe().find("matching") != std::string::npos);
    // Contested: both proposers want receiver 0; receiver prefers 1.
    auto r2 = stableMatching({{0, 1}, {0, 1}}, {{1, 0}, {0, 1}});
    CHECK(r2.valid && r2.stable);
    CHECK(r2.proposerMatch[1] == 0 && r2.proposerMatch[0] == 1);
    CHECK(r2.proposals == 3);
    // Unequal sides: 3 proposers, 2 receivers -> one unmatched.
    auto r3 = stableMatching({{0, 1}, {0, 1}, {1, 0}}, {{0, 1, 2}, {2, 1, 0}});
    CHECK(r3.valid && r3.stable && r3.matchedPairs == 2);
    CHECK(r3.unmatchedProposers.size() == 1);
    CHECK(!r3.warnings.empty());
    // Incomplete lists: proposer 0 finds only receiver 1 acceptable,
    // receiver 1 finds proposer 0 unacceptable -> 0 stays unmatched.
    auto r4 = stableMatching({{1}, {0, 1}}, {{1, 0}, {1}});
    CHECK(r4.valid && r4.stable);
    CHECK(r4.proposerMatch[0] == -1);
    CHECK(r4.proposerMatch[1] == 0);
    // Empty sides are valid and trivially stable.
    auto r5 = stableMatching({}, {});
    CHECK(r5.valid && r5.stable && r5.matchedPairs == 0);
    // Larger deterministic pseudo-random instance: stable, perfect.
    const int n = 60;
    std::vector<std::vector<int>> pp(static_cast<std::size_t>(n)),
        rp(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            pp[static_cast<std::size_t>(i)].push_back((j * 37 + i * 11) % n);
            rp[static_cast<std::size_t>(i)].push_back((j * 53 + i * 7) % n);
        }
    }
    // (j*37+i*11)%n is a permutation since gcd(37,60)=1; same for 53.
    auto r6 = stableMatching(pp, rp);
    CHECK(r6.valid && r6.stable && r6.matchedPairs == n);
    CHECK(r6.blockingPairs.empty());
    // Inverse consistency.
    for (int p = 0; p < n; ++p)
        CHECK(r6.receiverMatch[static_cast<std::size_t>(
                  r6.proposerMatch[static_cast<std::size_t>(p)])] == p);
    // Invalid: out of range / duplicate.
    CHECK(!stableMatching({{0, 5}}, {{0}, {0}}).valid);
    CHECK(!stableMatching({{0, 0}}, {{0}, {0}}).valid);
    CHECK(!stableMatching({{0}}, {{0, 0}}).valid);
}

static void testPerf() {
    const auto t0 = std::chrono::steady_clock::now();
    // Shapley n=17: 131072 coalitions.
    std::vector<double> table(std::size_t{1} << 17);
    for (std::size_t mask = 0; mask < table.size(); ++mask)
        table[mask] = std::sqrt(static_cast<double>(
            std::popcount(static_cast<unsigned long long>(mask))));
    auto rs = analyzeShapley(table);
    CHECK(rs.valid);
    CHECK(std::abs(rs.efficiencyResidual) < 1e-9);
    // Bloom 50k inserts + 50k lookups.
    BloomOptions bo;
    bo.expectedItems = 50000;
    bo.targetFpr = 0.01;
    BloomFilter bf(bo);
    for (int i = 0; i < 50000; ++i) bf.insert("key-" + std::to_string(i));
    int found = 0;
    for (int i = 0; i < 50000; ++i)
        if (bf.contains("key-" + std::to_string(i))) ++found;
    CHECK(found == 50000);
    // GARCH 50k points.
    std::vector<double> series(50000);
    for (std::size_t i = 0; i < series.size(); ++i)
        series[i] = 0.1 * std::sin(0.37 * static_cast<double>(i));
    CHECK(analyzeGarch(series, GarchOptions{}).valid);
    // Huber 50k points.
    std::vector<double> x(50000), y(50000);
    for (std::size_t i = 0; i < x.size(); ++i) {
        x[i] = static_cast<double>(i) * 0.01;
        y[i] = 1.0 + x[i] + 0.01 * std::sin(static_cast<double>(i));
    }
    CHECK(fitHuber(x, y).valid);
    // Conformal 50k calibration.
    std::vector<double> cp(50000, 0.0), ca(50000);
    for (std::size_t i = 0; i < ca.size(); ++i)
        ca[i] = std::sin(0.61 * static_cast<double>(i));
    CHECK(analyzeConformal(cp, ca, {0.0}, {0.0}).valid);
    // Reservoir over a 1M stream.
    auto rr = reservoirSampleIndices(1000000, 1000, 3);
    CHECK(rr.valid && rr.indices.size() == 1000);
    // Gale-Shapley 250x250.
    const int n = 250;
    std::vector<std::vector<int>> pp(static_cast<std::size_t>(n)),
        rp(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j) {
            pp[static_cast<std::size_t>(i)].push_back((j * 197 + i * 31) % n);
            rp[static_cast<std::size_t>(i)].push_back((j * 211 + i * 17) % n);
        }
    auto rm = stableMatching(pp, rp);
    CHECK(rm.valid && rm.stable && rm.matchedPairs == n);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    std::cout << "perf: " << ms << " ms\n";
    CHECK(ms < 2000);
}

int main() {
    testConformal();
    testCueConformal();
    testBandit();
    testShapley();
    testHuber();
    testGarch();
    testBloom();
    testReservoir();
    testMatching();
    testPerf();
    std::cout << "play19: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
