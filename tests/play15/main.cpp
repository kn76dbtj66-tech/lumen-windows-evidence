// LUMEN play15 tests: Haar wavelet, changepoints, cross-correlation,
// cue centrality, knapsack, exact assignment, survival, AR forecast.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play15/play15.cpp
//        tests/play15/main.cpp -o /tmp/play15_tests
#include "lumen/play15/play15.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>
#include <numeric>
#include <set>

using namespace lumen::play15;
namespace pb = lumen::playback2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v, const std::string& name = "") {
    Cue c; c.number = n; c.values = std::move(v); c.name = name; return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static ParamValue pan(double v) { return {v, AttrClass::Position}; }

static Sequence dimStack(std::vector<double> vals) {
    Sequence s; s.tracking = false;
    for (std::size_t i = 0; i < vals.size(); ++i)
        s.cues.push_back(cue(static_cast<double>(i + 1), {{100, dim(vals[i])}}));
    return s;
}

static void testWavelet() {
    // [0,0,1,1]: finest detail 0, coarse detail -1, approx 1.
    auto r = analyzeWavelet(dimStack({0, 0, 1, 1}));
    CHECK(r.valid && r.paddedLength == 4 && r.levelsUsed == 2);
    CHECK_NEAR(r.approx[0], 1.0, 1e-12);
    CHECK_NEAR(r.details[0][0], 0.0, 1e-12);
    CHECK_NEAR(r.details[1][0], -1.0, 1e-12);
    CHECK_NEAR(r.totalEnergy, 2.0, 1e-12);          // Parseval
    CHECK_NEAR(r.approxEnergy + r.detailEnergy[0] + r.detailEnergy[1],
               r.totalEnergy, 1e-12);
    CHECK_NEAR(r.detailEnergyFraction, 0.5, 1e-12);
    CHECK(r.reconstructionMaxError < 1e-12);
    CHECK_NEAR(r.sigmaEstimate, 0.0, 1e-12);
    for (int i = 0; i < 4; ++i)
        CHECK_NEAR(r.denoised[i], r.trace[i], 1e-12);
    CHECK(r.describe().find("wavelet") != std::string::npos);

    // Impulse [1,0,0,0]: energies finest .5, coarse .25, approx .25.
    auto ri = analyzeWavelet(dimStack({1, 0, 0, 0}));
    CHECK_NEAR(ri.detailEnergy[0], 0.5, 1e-12);
    CHECK_NEAR(ri.detailEnergy[1], 0.25, 1e-12);
    CHECK_NEAR(ri.approxEnergy, 0.25, 1e-12);

    // Ripple on a level: universal threshold kills the finest detail.
    WaveletOptions wo; wo.keepTopK = 1;
    auto rr = analyzeWavelet(dimStack({0.6, 0.4, 0.6, 0.4}), wo);
    CHECK(rr.valid && rr.sigmaEstimate > 0.2 && rr.thresholdUsed > 0.14);
    for (double v : rr.denoised) CHECK_NEAR(v, 0.5, 1e-12);
    // Top-1 coefficient is the approx (=1): flat 0.5, energy 1/1.04.
    CHECK(rr.topKKept == 1);
    CHECK_NEAR(rr.topKEnergyFraction, 1.0 / 1.04, 1e-12);
    CHECK_NEAR(rr.topKMaxError, 0.1, 1e-12);
    for (double v : rr.topKReconstruction) CHECK_NEAR(v, 0.5, 1e-12);
    // Hard threshold above every detail also flattens; threshold 0
    // is the identity.
    WaveletOptions hard; hard.threshold = 10.0; hard.softThreshold = false;
    auto rh = analyzeWavelet(dimStack({0.6, 0.4, 0.6, 0.4}), hard);
    for (double v : rh.denoised) CHECK_NEAR(v, 0.5, 1e-12);
    WaveletOptions zero; zero.threshold = 0.0;
    auto rz = analyzeWavelet(dimStack({0.1, 0.9, 0.3, 0.7}), zero);
    for (int i = 0; i < 4; ++i) CHECK_NEAR(rz.denoised[i], rz.trace[i], 1e-12);

    // Padding: 3 cues -> 4, outputs trimmed, warning present.
    auto rp = analyzeWavelet(dimStack({0.0, 1.0, 0.0}));
    CHECK(rp.valid && rp.paddedLength == 4 && rp.denoised.size() == 3);
    CHECK(rp.reconstructionMaxError < 1e-12);
    CHECK(!rp.warnings.empty());
    // Single cue.
    auto r1 = analyzeWavelet(dimStack({0.7}));
    CHECK(r1.valid && r1.levelsUsed == 0 && r1.denoised.size() == 1);
    CHECK_NEAR(r1.denoised[0], 0.7, 1e-12);
    // Tracking settles into the trace.
    Sequence tr; tr.tracking = true;
    tr.cues.push_back(cue(1, {{100, dim(1.0)}}));
    tr.cues.push_back(cue(2, {}));
    tr.cues.push_back(cue(3, {{100, dim(0.0)}}));
    tr.cues.push_back(cue(4, {}));
    auto rt = analyzeWavelet(tr);
    CHECK(rt.valid && rt.trace[1] == 1.0 && rt.trace[3] == 0.0);
    // Invalid.
    WaveletOptions bad; bad.levels = 5;
    CHECK(!analyzeWavelet(dimStack({0.1, 0.2, 0.3, 0.4}), bad).valid);
    WaveletOptions badK; badK.keepTopK = 99;
    CHECK(!analyzeWavelet(dimStack({0.1, 0.2}), badK).valid);
    CHECK(!analyzeWavelet(Sequence{}).valid);
    Sequence dup = dimStack({0.1, 0.2});
    dup.cues[1].number = 1.0;
    CHECK(!analyzeWavelet(dup).valid);
}

static void testChangepoints() {
    std::vector<double> vals;
    for (int i = 0; i < 5; ++i) vals.push_back(0.0);
    for (int i = 0; i < 5; ++i) vals.push_back(1.0);
    for (int i = 0; i < 5; ++i) vals.push_back(0.0);
    ChangepointOptions o; o.penaltyPerSegment = 0.1;
    auto r = detectChangepoints(dimStack(vals), o);
    CHECK(r.valid && r.segments.size() == 3);
    CHECK(r.changepointCues.size() == 2 &&
          r.changepointCues[0] == 6.0 && r.changepointCues[1] == 11.0);
    CHECK_NEAR(r.totalSse, 0.0, 1e-12);
    CHECK_NEAR(r.sseReductionFraction, 1.0, 1e-12);
    CHECK_NEAR(r.segments[1].meanIntensity, 1.0, 1e-12);
    CHECK(r.describe().find("changepoints") != std::string::npos);
    // Huge penalty: one regime.
    ChangepointOptions big; big.penaltyPerSegment = 100.0;
    auto rb = detectChangepoints(dimStack(vals), big);
    CHECK(rb.valid && rb.segments.size() == 1 && rb.changepointCues.empty());
    // maxSegments caps the count even at zero penalty.
    ChangepointOptions cap; cap.penaltyPerSegment = 0.0; cap.maxSegments = 2;
    auto rc = detectChangepoints(dimStack(vals), cap);
    CHECK(rc.valid && rc.segments.size() == 2);
    // Automatic penalty on noisy two-regime stack finds the one jump.
    std::vector<double> noisy;
    for (int i = 0; i < 10; ++i) noisy.push_back(i % 2 ? 0.22 : 0.18);
    for (int i = 0; i < 10; ++i) noisy.push_back(i % 2 ? 0.82 : 0.78);
    auto rn = detectChangepoints(dimStack(noisy));
    CHECK(rn.valid && rn.segments.size() == 2);
    CHECK(rn.changepointCues.size() == 1 && rn.changepointCues[0] == 11.0);
    CHECK(rn.penaltyUsed > 0.0 && rn.sigma2Estimate > 0.0);
    // Multivariate: only pan changes -> still a changepoint.
    Sequence mv; mv.tracking = false;
    for (int i = 1; i <= 10; ++i)
        mv.cues.push_back(cue(i, {{100, dim(0.5)},
                                  {200, pan(i <= 5 ? 0.0 : 1.0)}}));
    auto rm = detectChangepoints(mv, o);
    CHECK(rm.valid && rm.dimensions == 2 && rm.segments.size() == 2);
    CHECK(rm.changepointCues[0] == 6.0);
    // Constant stack: one segment, zero SSE.
    auto rk = detectChangepoints(dimStack({0.5, 0.5, 0.5, 0.5}), o);
    CHECK(rk.valid && rk.segments.size() == 1);
    CHECK_NEAR(rk.singleSegmentSse, 0.0, 1e-12);
    // Invalid.
    ChangepointOptions bad; bad.minSegmentLength = 0;
    CHECK(!detectChangepoints(dimStack(vals), bad).valid);
    ChangepointOptions badP; badP.penaltyPerSegment = -0.5;
    CHECK(!detectChangepoints(dimStack(vals), badP).valid);
    std::vector<double> many(1001, 0.5);
    CHECK(!detectChangepoints(dimStack(many), o).valid);
}

static void testCrossCorrelation() {
    std::vector<double> a = {0.1, 0.9, 0.3, 0.7, 0.2, 0.8,
                             0.4, 0.6, 0.05, 0.95, 0.35, 0.65};
    // B delayed by 2 cues: B[t] = A[t-2].
    std::vector<double> b = {0.5, 0.5};
    b.insert(b.end(), a.begin(), a.begin() + 10);
    auto r = analyzeCrossCorrelation(dimStack(a), dimStack(b));
    CHECK(r.valid && r.bestLag == 2);
    CHECK_NEAR(r.bestCorrelation, 1.0, 1e-12);
    CHECK(r.overlapAtBest == 10 && r.significant);
    CHECK(r.describe().find("B lags A") != std::string::npos);
    // Swapped: B leads by 2.
    auto rs = analyzeCrossCorrelation(dimStack(b), dimStack(a));
    CHECK(rs.valid && rs.bestLag == -2);
    CHECK_NEAR(rs.bestCorrelation, 1.0, 1e-12);
    // Identical: lag 0, r = 1.
    auto ri = analyzeCrossCorrelation(dimStack(a), dimStack(a));
    CHECK(ri.valid && ri.bestLag == 0);
    CHECK_NEAR(ri.zeroLagCorrelation, 1.0, 1e-12);
    // Anti-phase at zero lag.
    std::vector<double> inv;
    for (double v : a) inv.push_back(1.0 - v);
    CrossCorrOptions only0; only0.maxLag = 1;
    auto ra = analyzeCrossCorrelation(dimStack(a), dimStack(inv), only0);
    CHECK(ra.valid);
    CHECK_NEAR(ra.zeroLagCorrelation, -1.0, 1e-12);
    // Constant side: correlations undefined -> 0 with warning.
    auto rk = analyzeCrossCorrelation(dimStack(a),
                                      dimStack(std::vector<double>(12, 0.5)));
    CHECK(rk.valid && rk.bestCorrelation == 0.0 && !rk.significant);
    CHECK(!rk.warnings.empty());
    // Invalid.
    CrossCorrOptions bad; bad.maxLag = 12;
    CHECK(!analyzeCrossCorrelation(dimStack(a), dimStack(b), bad).valid);
    CHECK(!analyzeCrossCorrelation(dimStack({0.5}), dimStack(b)).valid);
}

static void testCentrality() {
    // Two identical-look clusters, k=2: symmetric, PR uniform,
    // betweenness zero (no shortest path needs an intermediary).
    auto r = analyzeCueCentrality(dimStack({0, 0, 0, 1, 1, 1}),
                                  CentralityOptions{2});
    CHECK(r.valid && r.converged && r.edgeCount == 12);
    double prSum = 0.0;
    for (auto& c : r.cues) {
        prSum += c.pageRank;
        CHECK_NEAR(c.pageRank, 1.0 / 6.0, 1e-9);
        CHECK_NEAR(c.betweenness, 0.0, 1e-12);
        CHECK(c.inDegree == 2 && c.outDegree == 2);
        CHECK_NEAR(c.meanNeighborDeviation, 0.0, 1e-12);
    }
    CHECK_NEAR(prSum, 1.0, 1e-9);
    CHECK(r.topPageRankCue == 1.0);  // tie -> earliest
    // Line of looks, k=1, ties to earlier cue: edges (index) 0->1,
    // 1->0, 2->1, 3->2, 4->3, so cue 3 (index 2) is the bridge.
    auto rl = analyzeCueCentrality(dimStack({0.0, 0.25, 0.5, 0.75, 1.0}),
                                   CentralityOptions{1});
    CHECK(rl.valid && rl.edgeCount == 5);
    CHECK(rl.topBetweennessCue == 3.0);
    CHECK(rl.cues[2].betweenness > rl.cues[4].betweenness);
    double sum2 = 0.0;
    for (auto& c : rl.cues) sum2 += c.pageRank;
    CHECK_NEAR(sum2, 1.0, 1e-9);
    // Single cue trivial.
    auto r1 = analyzeCueCentrality(dimStack({0.5}));
    CHECK(r1.valid && r1.cues[0].pageRank == 1.0);
    // Invalid.
    CHECK(!analyzeCueCentrality(dimStack({0.1, 0.2}),
                                CentralityOptions{2}).valid);
    CentralityOptions badD; badD.damping = 1.0;
    CHECK(!analyzeCueCentrality(dimStack({0.1, 0.2, 0.3}), badD).valid);
    CHECK(r.describe().find("centrality") != std::string::npos);
}

static void testKnapsack() {
    std::vector<KnapsackItem> items = {
        {1, "a", 10, 60}, {2, "b", 20, 100}, {3, "c", 30, 120}};
    KnapsackOptions o; o.budget = 50;
    auto r = planKnapsack(items, o);
    CHECK(r.valid && r.totalCost == 50);
    CHECK_NEAR(r.totalValue, 220.0, 1e-12);
    CHECK(r.selectedCues == std::vector<double>({2, 3}));
    CHECK_NEAR(r.fractionalUpperBound, 240.0, 1e-12);
    CHECK_NEAR(r.boundGapFraction, 20.0 / 240.0, 1e-12);
    CHECK_NEAR(r.greedyValue, 160.0, 1e-12);  // density greedy fails here
    CHECK(r.unusedBudget == 0);
    // Tie on value prefers the cheaper selection.
    std::vector<KnapsackItem> tie = {{1, "x", 10, 10}, {2, "y", 5, 10}};
    KnapsackOptions o2; o2.budget = 10;
    auto rt = planKnapsack(tie, o2);
    CHECK(rt.valid && rt.selectedCues == std::vector<double>({2}));
    CHECK(rt.totalCost == 5 && rt.unusedBudget == 5);
    // Item over the whole budget is warned about, never selected.
    std::vector<KnapsackItem> over = {{1, "big", 100, 999}, {2, "s", 5, 5}};
    KnapsackOptions o3; o3.budget = 10;
    auto ro = planKnapsack(over, o3);
    CHECK(ro.valid && ro.selectedCues == std::vector<double>({2}));
    CHECK(!ro.warnings.empty());
    // Empty / zero budget.
    auto re = planKnapsack({}, o);
    CHECK(re.valid && re.totalValue == 0.0 && re.selectedIndices.empty());
    KnapsackOptions o0; o0.budget = 0;
    auto rz = planKnapsack(items, o0);
    CHECK(rz.valid && rz.totalValue == 0.0);
    // Brute-force cross-check on deterministic pseudo-random items.
    std::uint64_t state = 12345;
    auto rnd = [&]() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>((state >> 33) % 1000) / 1000.0;
    };
    std::vector<KnapsackItem> many;
    for (int i = 0; i < 18; ++i)
        many.push_back({static_cast<double>(i + 1), "",
                        1 + static_cast<long long>(rnd() * 20),
                        rnd() * 50});
    KnapsackOptions o4; o4.budget = 60;
    auto rm = planKnapsack(many, o4);
    double brute = 0.0;
    for (int mask = 0; mask < (1 << 18); ++mask) {
        long long c = 0; double v = 0.0;
        for (int i = 0; i < 18; ++i)
            if (mask & (1 << i)) { c += many[i].cost; v += many[i].value; }
        if (c <= 60) brute = std::max(brute, v);
    }
    CHECK(rm.valid && rm.totalCost <= 60);
    CHECK_NEAR(rm.totalValue, brute, 1e-9);
    CHECK(rm.fractionalUpperBound >= rm.totalValue - 1e-9);
    // Invalid.
    CHECK(!planKnapsack({{1, "z", 0, 5}}, o).valid);
    KnapsackOptions neg; neg.budget = -1;
    CHECK(!planKnapsack(items, neg).valid);
    KnapsackOptions huge; huge.budget = 3000000;
    CHECK(!planKnapsack(items, huge).valid);
}

static void testAssignment() {
    AssignmentProblem p;
    p.cost = {{1, 2}, {2, 100}};
    auto r = solveExactAssignment(p);
    CHECK(r.valid && r.feasible);
    CHECK_NEAR(r.totalCost, 4.0, 1e-12);       // anti-diagonal
    CHECK_NEAR(r.greedyTotalCost, 101.0, 1e-12);
    CHECK_NEAR(r.improvementVsGreedy, 97.0, 1e-12);
    CHECK(r.uniqueOptimal);
    CHECK_NEAR(r.uniquenessMargin, 97.0, 1e-9);  // 101 - 4
    CHECK(r.pairs.size() == 2 && r.pairs[0].col == 1 && r.pairs[1].col == 0);
    // Classic 3x3.
    AssignmentProblem p3;
    p3.cost = {{4, 1, 3}, {2, 0, 5}, {3, 2, 2}};
    auto r3 = solveExactAssignment(p3);
    CHECK(r3.feasible);
    CHECK_NEAR(r3.totalCost, 5.0, 1e-12);
    // Rectangular both ways.
    AssignmentProblem wide;
    wide.cost = {{5, 1, 9, 9}, {9, 9, 2, 9}};
    auto rw = solveExactAssignment(wide);
    CHECK(rw.feasible && rw.pairs.size() == 2);
    CHECK_NEAR(rw.totalCost, 3.0, 1e-12);
    CHECK(rw.unassignedCols.size() == 2);
    AssignmentProblem tall;
    tall.cost = {{5, 9}, {1, 9}, {9, 2}, {9, 9}};
    auto rt = solveExactAssignment(tall);
    CHECK(rt.feasible && rt.pairs.size() == 2);
    CHECK_NEAR(rt.totalCost, 3.0, 1e-12);
    CHECK(rt.unassignedRows.size() == 2);
    // Forbidden diagonal forces the expensive crossing.
    AssignmentProblem forb;
    forb.cost = {{1, 100}, {100, 1}};
    forb.forbidden = {{1, 0}, {0, 1}};
    auto rf = solveExactAssignment(forb);
    CHECK(rf.feasible);
    CHECK_NEAR(rf.totalCost, 200.0, 1e-12);
    // Infeasible: a whole row forbidden.
    AssignmentProblem infeas;
    infeas.cost = {{1, 2}, {3, 4}};
    infeas.forbidden = {{1, 1}, {0, 0}};
    auto ri = solveExactAssignment(infeas);
    CHECK(ri.valid && !ri.feasible && ri.pairs.empty());
    // Negative costs.
    AssignmentProblem neg;
    neg.cost = {{-5, 0}, {0, -1}};
    auto rn = solveExactAssignment(neg);
    CHECK(rn.feasible);
    CHECK_NEAR(rn.totalCost, -6.0, 1e-12);
    // Tie: margin ~0, not unique.
    AssignmentProblem tie;
    tie.cost = {{1, 1}, {1, 1}};
    auto rti = solveExactAssignment(tie);
    CHECK(rti.feasible && !rti.uniqueOptimal);
    CHECK_NEAR(rti.uniquenessMargin, 0.0, 1e-9);
    // Brute-force cross-check, deterministic 6x6.
    std::uint64_t state = 999;
    auto rnd = [&]() {
        state = state * 2862933555777941757ULL + 3037000493ULL;
        return static_cast<double>((state >> 33) % 100);
    };
    AssignmentProblem big;
    big.cost.assign(6, std::vector<double>(6));
    for (auto& row : big.cost) for (double& v : row) v = rnd();
    auto rbig = solveExactAssignment(big);
    std::vector<int> perm = {0, 1, 2, 3, 4, 5};
    double brute = 1e100;
    do {
        double s = 0.0;
        for (int i = 0; i < 6; ++i) s += big.cost[i][perm[i]];
        brute = std::min(brute, s);
    } while (std::next_permutation(perm.begin(), perm.end()));
    CHECK(rbig.feasible);
    CHECK_NEAR(rbig.totalCost, brute, 1e-9);
    std::set<int> usedCols;
    for (auto& pr : rbig.pairs) usedCols.insert(pr.col);
    CHECK(usedCols.size() == 6);
    // Invalid.
    AssignmentProblem ragged; ragged.cost = {{1, 2}, {3}};
    CHECK(!solveExactAssignment(ragged).valid);
    CHECK(!solveExactAssignment(AssignmentProblem{}).valid);
    AssignmentProblem badForb;
    badForb.cost = {{1, 2}, {3, 4}};
    badForb.forbidden = {{1}};
    CHECK(!solveExactAssignment(badForb).valid);
}

static void testSurvival() {
    std::vector<SurvivalEvent> ev = {
        {1, true, "a"}, {2, true, "b"}, {2, false, "c"},
        {3, true, "d"}, {4, true, "e"}};
    auto r = analyzeSurvival(ev);
    CHECK(r.valid && r.subjects == 5 && r.failures == 4 && r.censored == 1);
    CHECK(r.steps.size() == 4);
    CHECK_NEAR(r.steps[0].survival, 0.8, 1e-12);
    CHECK_NEAR(r.steps[1].survival, 0.6, 1e-12);
    CHECK(r.steps[1].atRisk == 4 && r.steps[1].censored == 1);
    CHECK_NEAR(r.steps[2].survival, 0.3, 1e-12);
    CHECK_NEAR(r.steps[3].survival, 0.0, 1e-12);
    CHECK_NEAR(r.steps[0].stdError, 0.8 * std::sqrt(1.0 / 20.0), 1e-12);
    CHECK(r.medianReached);
    CHECK_NEAR(r.medianSurvival, 3.0, 1e-12);
    CHECK_NEAR(r.restrictedMean, 2.7, 1e-12);  // 1+.8+.6+.3
    CHECK_NEAR(r.survivalAtHorizon, 0.0, 1e-12);
    CHECK(r.weibullShape > 0 && r.weibullScale > 0 && r.b10Life > 0);
    CHECK(r.describe().find("survival") != std::string::npos);
    // Horizon before the end.
    SurvivalOptions ho; ho.horizon = 2.5;
    auto rh = analyzeSurvival(ev, ho);
    CHECK_NEAR(rh.restrictedMean, 1.0 + 0.8 + 0.6 * 0.5, 1e-12);
    CHECK_NEAR(rh.survivalAtHorizon, 0.6, 1e-12);
    // No failures.
    auto rn = analyzeSurvival({{10, false, "x"}, {20, false, "y"}});
    CHECK(rn.valid && rn.steps.empty() && !rn.medianReached);
    CHECK_NEAR(rn.survivalAtHorizon, 1.0, 1e-12);
    CHECK(rn.weibullShape == 0.0);
    // Weibull recovery from deterministic quantiles, k=2, lambda=100.
    std::vector<SurvivalEvent> w;
    const int n = 2000;
    for (int i = 0; i < n; ++i) {
        double q = (i + 0.5) / n;
        double t = 100.0 * std::pow(-std::log(1.0 - q), 0.5);
        w.push_back({t, true, ""});
    }
    auto rw = analyzeSurvival(w);
    CHECK(rw.valid);
    CHECK_NEAR(rw.weibullShape, 2.0, 0.05);
    CHECK_NEAR(rw.weibullScale, 100.0, 2.0);
    CHECK_NEAR(rw.b10Life, 100.0 * std::pow(-std::log(0.9), 0.5), 1.5);
    CHECK_NEAR(rw.weibullMean, 100.0 * std::tgamma(1.5), 2.0);
    // Same population, right-censoring at t=80: fit survives it.
    std::vector<SurvivalEvent> wc;
    for (auto& e : w)
        wc.push_back(e.time > 80.0 ? SurvivalEvent{80.0, false, ""} : e);
    auto rc = analyzeSurvival(wc);
    CHECK(rc.valid && rc.censored > 0);
    CHECK_NEAR(rc.weibullShape, 2.0, 0.1);
    CHECK_NEAR(rc.weibullScale, 100.0, 4.0);
    // Degenerate: every failure at the maximum time -> no Weibull fit.
    auto rd = analyzeSurvival({{5, true, "a"}, {5, true, "b"},
                               {3, false, "c"}});
    CHECK(rd.valid && rd.weibullShape == 0.0 && !rd.warnings.empty());
    CHECK(rd.steps.size() == 1);
    CHECK_NEAR(rd.steps[0].survival, 0.0, 1e-12);
    // Invalid.
    CHECK(!analyzeSurvival({}).valid);
    CHECK(!analyzeSurvival({{0, true, "x"}}).valid);
    SurvivalOptions badH; badH.horizon = 0.0;
    CHECK(!analyzeSurvival(ev, badH).valid);
}

static void testAr() {
    // Noiseless AR(2) around 0.5: d = .5 d1 + .25 d2.
    std::vector<double> d = {0.4, 0.2};
    for (int i = 2; i < 30; ++i)
        d.push_back(0.5 * d[i - 1] + 0.25 * d[i - 2]);
    std::vector<double> vals;
    for (double v : d) vals.push_back(0.5 + v);
    ArOptions o; o.fixedOrder = 2; o.horizon = 4;
    auto r = forecastIntensityAr(dimStack(vals), o);
    CHECK(r.valid && r.selectedOrder == 2);
    CHECK_NEAR(r.coefficients[0], 0.5, 1e-6);
    CHECK_NEAR(r.coefficients[1], 0.25, 1e-6);
    CHECK(r.residualVariance < 1e-12);
    CHECK(r.stationary);
    CHECK_NEAR(r.maxRootModulus, (0.5 + std::sqrt(1.25)) / 2.0, 1e-6);
    double expectNext = 0.5 + 0.5 * d[29] + 0.25 * d[28];
    CHECK_NEAR(r.intercept, 0.125, 1e-6);  // 0.5*(1-.5-.25)
    CHECK_NEAR(r.forecast[0], expectNext, 1e-6);
    CHECK(r.forecast.size() == 4 && r.forecastStdError.size() == 4);
    CHECK(r.describe().find("AR forecast") != std::string::npos);

    // AR(1) with deterministic noise: BIC should find order >= 1 and
    // a phi near 0.85; interval width grows with horizon.
    std::uint64_t state = 4242;
    auto noise = [&]() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return (static_cast<double>((state >> 33) % 1000) / 1000.0 - 0.5) *
               0.04;
    };
    std::vector<double> ar1 = {0.5};
    for (int i = 1; i < 200; ++i)
        ar1.push_back(0.5 + 0.85 * (ar1[i - 1] - 0.5) + noise());
    ArOptions sel; sel.maxOrder = 5; sel.horizon = 8;
    auto rs = forecastIntensityAr(dimStack(ar1), sel);
    CHECK(rs.valid && rs.selectedOrder >= 1);
    CHECK(rs.orderScores.size() == 6);
    CHECK_NEAR(rs.coefficients[0], 0.85, 0.15);
    CHECK(rs.stationary);
    for (int h = 1; h < 8; ++h)
        CHECK(rs.forecastStdError[h] >= rs.forecastStdError[h - 1] - 1e-15);
    CHECK_NEAR(rs.forecastStdError[0], std::sqrt(rs.residualVariance),
               1e-12);
    // Forecast decays toward the mean.
    CHECK(std::abs(rs.forecast[7] - rs.mean) <=
          std::abs(rs.forecast[0] - rs.mean) + 0.05);

    // Constant trace.
    auto rk = forecastIntensityAr(dimStack({0.4, 0.4, 0.4, 0.4, 0.4}));
    CHECK(rk.valid && rk.selectedOrder == 0);
    for (double v : rk.forecast) CHECK_NEAR(v, 0.4, 1e-12);
    // Explosive (but still inside [0,1]): phi = 1.5 flagged.
    std::vector<double> boom;
    double dev = 1e-4;
    for (int i = 0; i < 12; ++i) { boom.push_back(0.5 + dev); dev *= 1.5; }
    ArOptions bo; bo.fixedOrder = 1;
    auto rb = forecastIntensityAr(dimStack(boom), bo);
    CHECK(rb.valid && !rb.stationary);
    CHECK(rb.maxRootModulus > 1.4);
    CHECK(!rb.warnings.empty());
    // Invalid.
    ArOptions badH; badH.horizon = 0;
    CHECK(!forecastIntensityAr(dimStack(ar1), badH).valid);
    ArOptions badO; badO.maxOrder = 13;
    CHECK(!forecastIntensityAr(dimStack(ar1), badO).valid);
    CHECK(!forecastIntensityAr(dimStack({0.1, 0.2, 0.3})).valid);
}

static void testPerf() {
    auto t0 = std::chrono::steady_clock::now();
    Sequence s; s.tracking = false;
    for (int i = 0; i < 500; ++i) {
        ValueMap v;
        for (int p = 0; p < 20; ++p)
            v[100 + p] = dim(((i / 4) + p) % 3 == 0 ? 0.9 : 0.1);
        s.cues.push_back(cue(i + 1, v));
    }
    WaveletOptions wo; wo.keepTopK = 32;
    CHECK(analyzeWavelet(s, wo).valid);
    CHECK(detectChangepoints(s).valid);
    CHECK(analyzeCrossCorrelation(s, s).valid);
    Sequence small; small.tracking = false;
    for (int i = 0; i < 200; ++i) small.cues.push_back(s.cues[i]);
    CHECK(analyzeCueCentrality(small, CentralityOptions{3}).valid);
    std::vector<KnapsackItem> items;
    for (int i = 0; i < 200; ++i)
        items.push_back({static_cast<double>(i + 1), "",
                         1 + (i * 37) % 90, 1.0 + (i * 53) % 70});
    KnapsackOptions ko; ko.budget = 10000;
    CHECK(planKnapsack(items, ko).valid);
    AssignmentProblem ap;
    ap.cost.assign(120, std::vector<double>(120));
    for (int i = 0; i < 120; ++i)
        for (int j = 0; j < 120; ++j)
            ap.cost[i][j] = static_cast<double>((i * 31 + j * 17) % 97);
    CHECK(solveExactAssignment(ap).feasible);
    std::vector<SurvivalEvent> ev;
    for (int i = 0; i < 5000; ++i)
        ev.push_back({1.0 + (i * 7919) % 5000, i % 4 != 0, ""});
    CHECK(analyzeSurvival(ev).valid);
    CHECK(forecastIntensityAr(s).valid);
    double sec = std::chrono::duration<double>(
                     std::chrono::steady_clock::now() - t0).count();
    std::cout << "play15 perf: " << sec << "s\n";
    CHECK(sec < 2.0);
}

int main() {
    testWavelet();
    testChangepoints();
    testCrossCorrelation();
    testCentrality();
    testKnapsack();
    testAssignment();
    testSurvival();
    testAr();
    testPerf();
    std::cout << "play15: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
