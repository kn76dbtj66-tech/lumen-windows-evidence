// LUMEN play20 tests: Holt-Winters, logistic regression, HyperLogLog,
// Count-Min, Fenwick tree, SCC/condensation, Levenshtein/fuzzy,
// Nelder-Mead.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play20/play20.cpp
//        tests/play20/main.cpp -o /tmp/play20_tests
#include "lumen/play20/play20.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <set>

using namespace lumen::play20;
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

static void testHoltWinters() {
    // Perfect linear trend: Holt init L=x0, B=1 -> exact fit/forecast.
    std::vector<double> lin;
    for (int i = 0; i < 20; ++i) lin.push_back(1.0 + i);
    HoltWintersOptions o; o.horizon = 3;
    auto r = analyzeHoltWinters(lin, o);
    CHECK(r.valid && r.period == 0 && r.fittedStart == 1);
    CHECK(r.residuals.size() == 19);
    CHECK_NEAR(r.sse, 0.0, 1e-20);
    CHECK_NEAR(r.forecast[0], 21.0, 1e-9);
    CHECK_NEAR(r.forecast[2], 23.0, 1e-9);
    CHECK_NEAR(r.trend, 1.0, 1e-9);
    CHECK(r.describe().find("holt-winters") != std::string::npos);
    // Constant series: flat forecast, zero band.
    auto rc = analyzeHoltWinters(std::vector<double>(30, 0.5), o);
    CHECK(rc.valid);
    CHECK_NEAR(rc.forecast[0], 0.5, 1e-12);
    CHECK_NEAR(rc.forecastUpper[0] - rc.forecastLower[0], 0.0, 1e-12);
    // Perfect seasonal pattern, period 4: exact one-step fits and the
    // forecast repeats the pattern.
    std::vector<double> pat;
    const double base[4] = {0.2, 0.8, 0.4, 0.6};
    for (int i = 0; i < 40; ++i) pat.push_back(base[i % 4]);
    HoltWintersOptions os; os.period = 4; os.horizon = 8;
    auto rs = analyzeHoltWinters(pat, os);
    CHECK(rs.valid && rs.fittedStart == 4);
    CHECK(rs.seasonal.size() == 4);
    double sSum = 0.0;
    for (double s : rs.seasonal) sSum += s;
    CHECK_NEAR(sSum, 0.0, 1e-9);
    CHECK_NEAR(rs.sse, 0.0, 1e-20);
    for (int h = 0; h < 8; ++h) CHECK_NEAR(rs.forecast[h], base[h % 4], 1e-9);
    // Trend + seasonal: forecast continues both.
    std::vector<double> ts;
    for (int i = 0; i < 60; ++i) ts.push_back(10.0 + 0.1 * i + base[i % 4]);
    auto rt = analyzeHoltWinters(ts, os);
    CHECK(rt.valid);
    CHECK(rt.rmse < 0.05);
    CHECK_NEAR(rt.forecast[0], 10.0 + 0.1 * 60 + base[0], 0.1);
    // Grid search never does worse than the default parameters.
    std::vector<double> noisy;
    for (int i = 0; i < 200; ++i)
        noisy.push_back(5.0 + 0.02 * i + std::sin(i * 1.7) * 0.3 +
                        std::sin(i * 12.9898) * 0.1);
    HoltWintersOptions og; og.period = 0; og.horizon = 5;
    auto rDef = analyzeHoltWinters(noisy, og);
    og.gridSearch = true;
    auto rGrid = analyzeHoltWinters(noisy, og);
    CHECK(rGrid.valid && rGrid.gridSearched);
    CHECK(rGrid.gridEvaluations == 81);  // 9x9, gamma unused
    CHECK(rGrid.sse <= rDef.sse + 1e-12);
    HoltWintersOptions ogs; ogs.period = 4; ogs.gridSearch = true;
    auto rGridS = analyzeHoltWinters(pat, ogs);
    CHECK(rGridS.valid && rGridS.gridEvaluations == 729);
    CHECK_NEAR(rGridS.sse, 0.0, 1e-20);
    // Invalid inputs.
    CHECK(!analyzeHoltWinters({1.0, 2.0}, o).valid);          // n < 3
    HoltWintersOptions bad = o; bad.alpha = 1.0;
    CHECK(!analyzeHoltWinters(lin, bad).valid);
    bad = o; bad.period = 8;                                   // n < 2p? 20>=16 ok
    CHECK(analyzeHoltWinters(lin, bad).valid);
    bad.period = 11;                                           // 20 < 22
    CHECK(!analyzeHoltWinters(lin, bad).valid);
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!analyzeHoltWinters({1.0, nan, 3.0}, o).valid);
    bad = o; bad.horizon = 1001;
    CHECK(!analyzeHoltWinters(lin, bad).valid);
}

static void testCueForecast() {
    // Building finale: intensity climbs 0.1 per cue, forecast clips.
    std::vector<double> vals;
    for (int i = 0; i < 10; ++i) vals.push_back(0.1 * i);
    HoltWintersOptions o; o.horizon = 5;
    auto r = analyzeCueForecast(dimStack(vals), o);
    CHECK(r.valid);
    CHECK(r.trace.size() == 10);
    CHECK_NEAR(r.trace[9], 0.9, 1e-12);
    CHECK(r.forecastClipped.size() == 5);
    for (double f : r.forecastClipped) CHECK(f >= 0.0 && f <= 1.0);
    CHECK(r.model.forecast.back() > 1.0);   // raw keeps climbing
    CHECK(!r.warnings.empty());             // clipping is warned
    CHECK(r.describe().find("cue-forecast") != std::string::npos);
    // Empty sequence invalid; too-short stack invalid via the model.
    Sequence empty;
    CHECK(!analyzeCueForecast(empty, o).valid);
    CHECK(!analyzeCueForecast(dimStack({0.5, 0.6}), o).valid);
}

static void testLogistic() {
    // 1-D separable: label = x > 0, symmetric -> intercept ~ 0,
    // positive coefficient, perfect accuracy, monotone probabilities.
    std::vector<std::vector<double>> x;
    std::vector<int> y;
    for (int i = -20; i <= 20; ++i) {
        if (i == 0) continue;
        x.push_back({static_cast<double>(i) / 4.0});
        y.push_back(i > 0 ? 1 : 0);
    }
    auto r = fitLogistic(x, y);
    CHECK(r.valid && r.converged);
    CHECK(r.featureCount == 1 && r.positives == 20);
    CHECK(r.coefficients[0] > 0.0);
    CHECK_NEAR(r.intercept, 0.0, 1e-6);
    CHECK_NEAR(r.accuracy, 1.0, 1e-12);
    CHECK(r.truePositives == 20 && r.trueNegatives == 20);
    CHECK(r.falsePositives == 0 && r.falseNegatives == 0);
    CHECK_NEAR(r.sensitivity, 1.0, 1e-12);
    CHECK_NEAR(r.precision, 1.0, 1e-12);
    for (std::size_t i = 1; i < r.probabilities.size(); ++i)
        CHECK(r.probabilities[i] >= r.probabilities[i - 1]);
    CHECK(r.logLoss > 0.0 && r.logLoss < 0.2);
    CHECK(r.brier >= 0.0 && r.brier < 0.05);
    CHECK(r.gradientNorm < 1e-8);
    // predict() agrees with the training probabilities (raw space).
    CHECK_NEAR(predictLogisticProbability(r, x[0]), r.probabilities[0], 1e-12);
    CHECK_NEAR(predictLogisticProbability(r, {0.0}), 0.5, 1e-6);
    CHECK(std::isnan(predictLogisticProbability(r, {1.0, 2.0})));
    CHECK(r.describe().find("logistic") != std::string::npos);
    // Stronger L2 shrinks the standardised coefficient.
    LogisticOptions strong; strong.lambda = 1000.0;
    auto rStrong = fitLogistic(x, y, strong);
    CHECK(rStrong.valid);
    CHECK(std::abs(rStrong.standardizedCoefficients[0]) <
          std::abs(r.standardizedCoefficients[0]));
    // 2-D problem with a known direction: y = 1 iff x1 - 2*x2 > 0
    // (with margin), coefficients recover the sign pattern.
    std::vector<std::vector<double>> x2;
    std::vector<int> y2;
    for (int i = 0; i < 400; ++i) {
        const double a = std::sin(i * 12.9898) * 3.0;
        const double b = std::cos(i * 78.233) * 3.0;
        if (std::abs(a - 2.0 * b) < 0.5) continue;
        x2.push_back({a, b});
        y2.push_back(a - 2.0 * b > 0 ? 1 : 0);
    }
    auto r2 = fitLogistic(x2, y2);
    CHECK(r2.valid && r2.accuracy > 0.98);
    CHECK(r2.coefficients[0] > 0.0 && r2.coefficients[1] < 0.0);
    // Constant feature: warned, coefficient pinned to 0, still fits.
    std::vector<std::vector<double>> x3;
    std::vector<int> y3;
    for (int i = 0; i < 40; ++i) {
        x3.push_back({static_cast<double>(i - 20), 7.0});
        y3.push_back(i >= 20 ? 1 : 0);
    }
    auto r3 = fitLogistic(x3, y3);
    CHECK(r3.valid && !r3.warnings.empty());
    CHECK_NEAR(r3.coefficients[1], 0.0, 1e-15);
    CHECK_NEAR(r3.accuracy, 1.0, 1e-12);
    // Invalid inputs.
    CHECK(!fitLogistic(x, std::vector<int>(x.size(), 1)).valid);  // one class
    CHECK(!fitLogistic({{1.0}, {2.0}}, {0, 1}).valid);            // n < 4
    CHECK(!fitLogistic(x, {0, 1}).valid);                         // mismatch
    auto xBad = x; xBad[0][0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(!fitLogistic(xBad, y).valid);
    LogisticOptions badO; badO.lambda = -1.0;
    CHECK(!fitLogistic(x, y, badO).valid);
}

static void testHyperLogLog() {
    HyperLogLog h;  // p = 12, m = 4096
    CHECK(h.valid() && h.registers() == 4096);
    CHECK_NEAR(h.estimate(), 0.0, 1e-12);
    CHECK_NEAR(h.standardError(), 1.04 / 64.0, 1e-12);
    // Duplicates do not move the estimate.
    for (int i = 0; i < 100; ++i) CHECK(h.add("cue-1"));
    const double oneEst = h.estimate();
    CHECK(oneEst > 0.5 && oneEst < 1.5);
    CHECK(h.insertCalls() == 100);
    // 10000 distinct: within 5% (standard error ~1.6%).
    HyperLogLog h2;
    for (int i = 0; i < 10000; ++i) h2.add("preset-" + std::to_string(i));
    CHECK(std::abs(h2.estimate() - 10000.0) < 500.0);
    // Merge of halves equals the whole (same registers).
    HyperLogLog ha, hb;
    for (int i = 0; i < 5000; ++i) ha.add("k" + std::to_string(i));
    for (int i = 5000; i < 10000; ++i) hb.add("k" + std::to_string(i));
    HyperLogLog whole;
    for (int i = 0; i < 10000; ++i) whole.add("k" + std::to_string(i));
    CHECK(ha.merge(hb));
    CHECK_NEAR(ha.estimate(), whole.estimate(), 1e-9);
    CHECK(ha.insertCalls() == 10000);
    // Mismatched precision rejected; invalid precision rejected.
    HyperLogLogOptions p10; p10.precision = 10;
    HyperLogLog hSmall(p10);
    CHECK(hSmall.valid() && hSmall.registers() == 1024);
    CHECK(!ha.merge(hSmall));
    HyperLogLogOptions badP; badP.precision = 3;
    HyperLogLog hBad(badP);
    CHECK(!hBad.valid() && !hBad.add("x"));
    CHECK(std::isnan(hBad.estimate()));
    CHECK(h2.describe().find("hyperloglog") != std::string::npos);
    // Small counts use linear counting: 100 distinct, tight estimate.
    HyperLogLog h3;
    for (int i = 0; i < 100; ++i) h3.add("s" + std::to_string(i));
    CHECK(std::abs(h3.estimate() - 100.0) < 5.0);
    CHECK(h3.zeroRegisters() > 3900);
}

static void testCountMin() {
    CountMinOptions o; o.epsilon = 0.001; o.delta = 0.01;
    CountMinSketch cms(o);
    CHECK(cms.valid());
    CHECK(cms.width() == 2719);  // ceil(e / 0.001)
    CHECK(cms.depth() == 5);     // ceil(ln 100)
    CHECK(cms.add("blackout", 50));
    CHECK(cms.add("finale", 30));
    for (int i = 0; i < 20; ++i) cms.add("cue-" + std::to_string(i), 1);
    CHECK(cms.totalCount() == 100);
    // Never underestimates; with this width the error is tiny.
    CHECK(cms.estimate("blackout") >= 50);
    CHECK(cms.estimate("blackout") <= 50 + cms.errorBound() + 1);
    CHECK(cms.estimate("finale") >= 30);
    CHECK(cms.estimate("never-seen") >= 0);
    CHECK_NEAR(cms.errorBound(), cms.effectiveEpsilon() * 100.0, 1e-9);
    // Heavy hitters over candidates, descending.
    auto hh = cms.heavyHitters({"cue-1", "finale", "blackout", "cue-2"}, 10);
    CHECK(hh.size() == 2);
    CHECK(hh[0].first == "blackout" && hh[1].first == "finale");
    // Merge equals combined stream.
    CountMinSketch a(o), b(o);
    a.add("x", 7); b.add("x", 5); b.add("y", 3);
    CHECK(a.merge(b));
    CHECK(a.totalCount() == 15);
    CHECK(a.estimate("x") >= 12);
    CHECK(a.estimate("y") >= 3);
    // Rejections: non-positive counts, mismatched merge, bad sizing.
    CHECK(!cms.add("bad", 0));
    CHECK(!cms.add("bad", -3));
    CountMinOptions ow; ow.width = 100; ow.depth = 3;
    CountMinSketch small(ow);
    CHECK(small.valid() && small.width() == 100 && small.depth() == 3);
    CHECK(!cms.merge(small));
    CountMinOptions badO; badO.epsilon = 2.0;
    CHECK(!CountMinSketch(badO).valid());
    CHECK(cms.describe().find("count-min") != std::string::npos);
    // Skewed stream: the heavy key's estimate stays within bound.
    CountMinSketch big(o);
    for (int i = 0; i < 50000; ++i) big.add("hot");
    for (int i = 0; i < 50000; ++i) big.add("cold-" + std::to_string(i));
    CHECK(big.estimate("hot") >= 50000);
    CHECK(big.estimate("hot") <= 50000 + big.errorBound() + 1);
}

static void testFenwick() {
    auto t = FenwickTree::fromValues({1, 2, 3, 4, 5});
    CHECK(t.valid() && t.size() == 5);
    CHECK_NEAR(t.total(), 15.0, 1e-12);
    CHECK_NEAR(t.prefixSum(0), 0.0, 1e-12);
    CHECK_NEAR(t.prefixSum(3), 6.0, 1e-12);
    CHECK_NEAR(t.prefixSum(99), 15.0, 1e-12);   // clamped
    CHECK_NEAR(t.rangeSum(1, 4), 9.0, 1e-12);
    CHECK_NEAR(t.rangeSum(4, 1), 0.0, 1e-12);   // inverted
    CHECK_NEAR(t.pointValue(2), 3.0, 1e-12);
    CHECK(std::isnan(t.pointValue(9)));
    // Updates.
    CHECK(t.add(0, 10.0));
    CHECK_NEAR(t.total(), 25.0, 1e-12);
    CHECK_NEAR(t.prefixSum(1), 11.0, 1e-12);
    CHECK(t.set(0, 1.0));
    CHECK_NEAR(t.total(), 15.0, 1e-12);
    CHECK(!t.add(9, 1.0));
    CHECK(!t.set(0, std::numeric_limits<double>::quiet_NaN()));
    // findByCumulative: prefix reaches 1 at 0, 6 at 2, 15 at 4.
    CHECK(t.findByCumulative(0.5) == 0);
    CHECK(t.findByCumulative(1.0) == 0);
    CHECK(t.findByCumulative(1.5) == 1);
    CHECK(t.findByCumulative(6.0) == 2);
    CHECK(t.findByCumulative(15.0) == 4);
    CHECK(t.findByCumulative(15.5) == -1);
    CHECK(t.findByCumulative(0.0) == -1);
    // Zeros are skipped correctly.
    auto tz = FenwickTree::fromValues({0, 0, 5, 0, 5});
    CHECK(tz.findByCumulative(1.0) == 2);
    CHECK(tz.findByCumulative(5.0) == 2);
    CHECK(tz.findByCumulative(5.5) == 4);
    // Negative values: sums still work, findByCumulative refuses.
    auto tn = FenwickTree::fromValues({3, -1, 2});
    CHECK_NEAR(tn.total(), 4.0, 1e-12);
    CHECK(tn.findByCumulative(1.0) == -1);
    // Non-finite build is invalid; empty tree is invalid.
    CHECK(!FenwickTree::fromValues(
               {1.0, std::numeric_limits<double>::infinity()}).valid());
    CHECK(!FenwickTree().valid());
    CHECK(t.describe().find("fenwick") != std::string::npos);
    // Cross-check against naive sums on a deterministic pseudo-random set.
    std::vector<double> vals;
    for (int i = 0; i < 500; ++i)
        vals.push_back(std::abs(std::sin(i * 12.9898)) * 10.0);
    auto tr = FenwickTree::fromValues(vals);
    double naive = 0.0;
    for (int i = 0; i < 250; ++i) naive += vals[static_cast<std::size_t>(i)];
    CHECK_NEAR(tr.prefixSum(250), naive, 1e-6);
    CHECK(tr.findByCumulative(naive) <= 249);
}

static void testCueRangeIndex() {
    Sequence s = dimStack({0.2, 0.4, 0.6, 0.8});
    s.cues[0].timing.fadeIn = 2.0;
    s.cues[1].timing.delayIn = 1.0;
    s.cues[1].timing.fadeIn = 3.0;
    s.cues[2].timing.fadeIn = 5.0;
    auto r = buildCueRangeIndex(s);
    CHECK(r.valid);
    CHECK_NEAR(r.rangeMeanIntensity(0, 3), 0.5, 1e-12);
    CHECK_NEAR(r.rangeMeanIntensity(2, 3), 0.7, 1e-12);
    CHECK(r.rangeMeanIntensity(3, 9) == -1.0);
    CHECK_NEAR(r.cumulativeFadeBefore(0), 0.0, 1e-12);
    CHECK_NEAR(r.cumulativeFadeBefore(2), 6.0, 1e-12);  // 2 + (1+3)
    CHECK_NEAR(r.cumulativeFadeBefore(4), 11.0, 1e-12);
    // First cue crossing 6s of accumulated fade is index 2 (2+4+5).
    CHECK(r.fadeIndex.findByCumulative(6.5) == 2);
    CHECK(r.describe().find("cue-range-index") != std::string::npos);
    Sequence empty;
    CHECK(!buildCueRangeIndex(empty).valid);
}

static void testDependencies() {
    // 0->1->2->0 cycle, 2->3, 3->4, 5 self-loop, 6 isolated.
    auto r = analyzeDependencies(
        7, {{0, 1}, {1, 2}, {2, 0}, {2, 3}, {3, 4}, {5, 5}});
    CHECK(r.valid && !r.isDag);
    CHECK(r.componentCount == 5);  // {0,1,2} {3} {4} {5} {6}
    CHECK(r.components[0] == std::vector<int>({0, 1, 2}));
    CHECK(r.cyclicComponents.size() == 2);  // the cycle + self-loop
    CHECK(r.selfLoopNodes == std::vector<int>({5}));
    CHECK(r.componentOf[0] == r.componentOf[2]);
    CHECK(r.componentOf[3] != r.componentOf[4]);
    // Topological order respects every condensation edge.
    std::vector<int> pos(static_cast<std::size_t>(r.componentCount));
    for (std::size_t i = 0; i < r.topologicalOrder.size(); ++i)
        pos[static_cast<std::size_t>(r.topologicalOrder[i])] =
            static_cast<int>(i);
    for (auto& [u, v] : r.condensationEdges)
        CHECK(pos[static_cast<std::size_t>(u)] <
              pos[static_cast<std::size_t>(v)]);
    // Longest chain: {0,1,2} -> {3} -> {4} = 3 components.
    CHECK(r.longestChainLength == 3);
    CHECK(r.longestChain.size() == 3);
    CHECK(r.longestChain[0] == r.componentOf[0]);
    CHECK(r.longestChain[2] == r.componentOf[4]);
    CHECK(std::find(r.sourceComponents.begin(), r.sourceComponents.end(),
                    r.componentOf[6]) != r.sourceComponents.end());
    CHECK(std::find(r.sinkComponents.begin(), r.sinkComponents.end(),
                    r.componentOf[4]) != r.sinkComponents.end());
    CHECK(r.describe().find("CYCLIC") != std::string::npos);
    // Pure DAG: diamond 0->{1,2}->3.
    auto dag = analyzeDependencies(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}});
    CHECK(dag.valid && dag.isDag && dag.componentCount == 4);
    CHECK(dag.longestChainLength == 3);
    CHECK(dag.topologicalOrder.front() == dag.componentOf[0]);
    CHECK(dag.topologicalOrder.back() == dag.componentOf[3]);
    // Duplicate edges deduped and warned.
    auto dup = analyzeDependencies(2, {{0, 1}, {0, 1}, {0, 1}});
    CHECK(dup.valid && dup.edgeCount == 3 && dup.uniqueEdgeCount == 1);
    CHECK(!dup.warnings.empty());
    // Single node, no edges.
    auto one = analyzeDependencies(1, {});
    CHECK(one.valid && one.isDag && one.longestChainLength == 1);
    // Invalid inputs.
    CHECK(!analyzeDependencies(0, {}).valid);
    CHECK(!analyzeDependencies(3, {{0, 3}}).valid);
    CHECK(!analyzeDependencies(3, {{-1, 0}}).valid);
    // Long chain: iterative DFS must not blow the stack.
    std::vector<std::pair<int, int>> chain;
    for (int i = 0; i + 1 < 50000; ++i) chain.emplace_back(i, i + 1);
    auto big = analyzeDependencies(50000, chain);
    CHECK(big.valid && big.isDag);
    CHECK(big.longestChainLength == 50000);
}

static void testEditDistance() {
    auto r = editDistance("kitten", "sitting");
    CHECK(r.valid);
    CHECK_NEAR(r.cost, 3.0, 1e-12);
    CHECK(r.lengthA == 6 && r.lengthB == 7);
    CHECK_NEAR(r.similarity, 1.0 - 3.0 / 7.0, 1e-12);
    // Alignment reconstructs both strings.
    std::string ra, rb;
    for (auto& op : r.alignment) { ra += op.a; rb += op.b; }
    CHECK(ra == "kitten" && rb == "sitting");
    CHECK(r.describe().find("edit-distance") != std::string::npos);
    // Identity / empty edges.
    CHECK_NEAR(editDistance("finale", "finale").cost, 0.0, 1e-12);
    CHECK_NEAR(editDistance("", "").similarity, 1.0, 1e-12);
    CHECK_NEAR(editDistance("", "abc").cost, 3.0, 1e-12);
    CHECK_NEAR(editDistance("abc", "").cost, 3.0, 1e-12);
    // UTF-8: é is one codepoint, so café->cafe is one substitution.
    auto ru = editDistance("caf\xC3\xA9", "cafe");
    CHECK(ru.valid && ru.lengthA == 4);
    CHECK_NEAR(ru.cost, 1.0, 1e-12);
    // Case folding (ASCII) when requested.
    EditOptions ci; ci.caseSensitive = false;
    CHECK_NEAR(editDistance("BLACKOUT", "blackout", ci).cost, 0.0, 1e-12);
    CHECK_NEAR(editDistance("BLACKOUT", "blackout").cost, 8.0, 1e-12);
    // Weighted costs: expensive substitution loses to delete+insert.
    EditOptions w; w.substituteCost = 5.0;
    auto rw = editDistance("a", "b", w);
    CHECK_NEAR(rw.cost, 2.0, 1e-12);
    bool sawSub = false;
    for (auto& op : rw.alignment)
        if (op.kind == EditOpKind::Substitute) sawSub = true;
    CHECK(!sawSub);
    // Invalid costs.
    EditOptions bad; bad.insertCost = 0.0;
    CHECK(!editDistance("a", "b", bad).valid);
    // Fuzzy search ranks the typo'd cue first.
    std::vector<std::string> names = {"blackout", "finale", "blackuout",
                                      "house half", "finale reprise"};
    auto f = fuzzySearchNames("blackout", names);
    CHECK(f.valid && f.evaluated == 5);
    CHECK(f.matches[0].candidate == "blackout");
    CHECK_NEAR(f.matches[0].cost, 0.0, 1e-12);
    CHECK(f.matches[1].candidate == "blackuout");
    CHECK(f.describe().find("fuzzy-search") != std::string::npos);
    FuzzyOptions fo; fo.maxCost = 1.0; fo.topK = 1;
    auto f2 = fuzzySearchNames("blackou", names, fo);
    CHECK(f2.valid && f2.matches.size() == 1);
    CHECK(f2.matches[0].candidate == "blackout");
    FuzzyOptions badF; badF.topK = 0;
    CHECK(!fuzzySearchNames("x", names, badF).valid);
    auto fEmpty = fuzzySearchNames("x", {});
    CHECK(fEmpty.valid && fEmpty.matches.empty() && !fEmpty.warnings.empty());
}

static void testNelderMead() {
    // Quadratic bowl, minimum (1,-2), value 0.
    auto quad = [](const std::vector<double>& x) {
        return (x[0] - 1.0) * (x[0] - 1.0) + (x[1] + 2.0) * (x[1] + 2.0);
    };
    NelderMeadOptions o; o.tolerance = 1e-10; o.maxIterations = 500;
    auto r = minimizeNelderMead(quad, {5.0, 5.0}, o);
    CHECK(r.valid && r.converged && r.feasible);
    CHECK_NEAR(r.best[0], 1.0, 1e-4);
    CHECK_NEAR(r.best[1], -2.0, 1e-4);
    CHECK(r.bestValue < 1e-8);
    CHECK(r.evaluations > r.iterations);
    // Best-history is non-increasing.
    for (std::size_t i = 1; i < r.bestHistory.size(); ++i)
        CHECK(r.bestHistory[i] <= r.bestHistory[i - 1] + 1e-15);
    CHECK(r.describe().find("nelder-mead") != std::string::npos);
    // Rosenbrock from (-1, 1): minimum (1,1).
    auto rosen = [](const std::vector<double>& x) {
        const double a = 1.0 - x[0];
        const double b = x[1] - x[0] * x[0];
        return a * a + 100.0 * b * b;
    };
    NelderMeadOptions o2; o2.tolerance = 1e-10; o2.maxIterations = 2000;
    o2.maxEvaluations = 100000;
    auto r2 = minimizeNelderMead(rosen, {-1.0, 1.0}, o2);
    CHECK(r2.valid);
    CHECK_NEAR(r2.best[0], 1.0, 1e-3);
    CHECK_NEAR(r2.best[1], 1.0, 1e-3);
    CHECK(r2.bestValue < 1e-6);
    // Bounded: unconstrained min at x=5, box [0,2] -> optimum x=2.
    auto line = [](const std::vector<double>& x) {
        return (x[0] - 5.0) * (x[0] - 5.0);
    };
    NelderMeadOptions o3; o3.lowerBounds = {0.0}; o3.upperBounds = {2.0};
    o3.tolerance = 1e-10; o3.maxIterations = 500;
    auto r3 = minimizeNelderMead(line, {0.5}, o3);
    CHECK(r3.valid && r3.feasible);
    CHECK_NEAR(r3.best[0], 2.0, 1e-3);
    CHECK_NEAR(r3.bestValue, 9.0, 1e-2);
    // Non-finite regions are treated as +infinity, not fatal.
    auto holey = [](const std::vector<double>& x) {
        if (x[0] < 0.0) return std::numeric_limits<double>::quiet_NaN();
        return (x[0] - 1.0) * (x[0] - 1.0);
    };
    auto r4 = minimizeNelderMead(holey, {0.2}, o);
    CHECK(r4.valid);
    CHECK_NEAR(r4.best[0], 1.0, 1e-3);
    // Invalid inputs.
    CHECK(!minimizeNelderMead(quad, {}, o).valid);
    CHECK(!minimizeNelderMead({}, {1.0}, o).valid);
    NelderMeadOptions badO; badO.steps = {0.0, 1.0};
    CHECK(!minimizeNelderMead(quad, {0.0, 0.0}, badO).valid);
    NelderMeadOptions badB; badB.lowerBounds = {2.0, 0.0};
    badB.upperBounds = {1.0, 1.0};
    CHECK(!minimizeNelderMead(quad, {0.0, 0.0}, badB).valid);
    auto nanObj = [](const std::vector<double>&) {
        return std::numeric_limits<double>::quiet_NaN();
    };
    CHECK(!minimizeNelderMead(nanObj, {0.0}, o).valid);
}

static void testPerf() {
    const auto t0 = std::chrono::steady_clock::now();
    // HLL + Count-Min: 200k inserts each.
    HyperLogLog h;
    CountMinSketch cms;
    for (int i = 0; i < 200000; ++i) {
        const std::string k = "cue-" + std::to_string(i % 50000);
        h.add(k);
        cms.add(k);
    }
    CHECK(std::abs(h.estimate() - 50000.0) < 2500.0);
    CHECK(cms.estimate("cue-1") >= 4);
    // Fenwick: 200k mixed ops.
    auto ft = FenwickTree::fromValues(std::vector<double>(100000, 1.0));
    double acc = 0.0;
    for (int i = 0; i < 100000; ++i) {
        ft.add(static_cast<std::size_t>(i), 0.5);
        acc += ft.prefixSum(static_cast<std::size_t>(i + 1));
    }
    CHECK(acc > 0.0);
    CHECK(ft.findByCumulative(75000.0) == 49999);
    // SCC: 50k nodes, 200k edges.
    std::vector<std::pair<int, int>> edges;
    for (int i = 0; i < 200000; ++i)
        edges.emplace_back(i % 50000, (i * 7 + 1) % 50000);
    auto dep = analyzeDependencies(50000, edges);
    CHECK(dep.valid);
    // Logistic: n=5000, d=8.
    std::vector<std::vector<double>> x;
    std::vector<int> y;
    for (int i = 0; i < 5000; ++i) {
        std::vector<double> row;
        double score = 0.0;
        for (int j = 0; j < 8; ++j) {
            const double v = std::sin(i * 12.9898 + j * 78.233);
            row.push_back(v);
            score += (j % 2 ? -1.0 : 1.0) * v;
        }
        x.push_back(row);
        y.push_back(score > 0 ? 1 : 0);
    }
    auto lr = fitLogistic(x, y);
    CHECK(lr.valid && lr.accuracy > 0.9);
    // Holt-Winters grid search, n=2000 seasonal.
    std::vector<double> series;
    for (int i = 0; i < 2000; ++i)
        series.push_back(1.0 + 0.001 * i + std::sin(i * 0.7853981));
    HoltWintersOptions hw; hw.period = 8; hw.gridSearch = true;
    auto hwr = analyzeHoltWinters(series, hw);
    CHECK(hwr.valid && hwr.gridEvaluations == 729);
    // Edit distance 1500x1500.
    const std::string big1(1500, 'a'), big2(1500, 'b');
    auto ed = editDistance(big1, big2);
    CHECK(ed.valid);
    CHECK_NEAR(ed.cost, 1500.0, 1e-9);
    const auto t1 = std::chrono::steady_clock::now();
    const double ms =
        std::chrono::duration<double, std::milli>(t1 - t0).count();
    std::cout << "play20 perf: " << ms << " ms\n";
    CHECK(ms < 5000.0);
}

int main() {
    testHoltWinters();
    testCueForecast();
    testLogistic();
    testHyperLogLog();
    testCountMin();
    testFenwick();
    testCueRangeIndex();
    testDependencies();
    testEditDistance();
    testNelderMead();
    testPerf();
    std::cout << "play20: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
