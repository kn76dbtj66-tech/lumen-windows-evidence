// LUMEN play23 tests: DBSCAN, AdaBoost, trie, convex hull,
// Hopcroft-Karp, string structure, modularity communities, MinHash.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play23/play23.cpp
//        tests/play23/main.cpp -o /tmp/play23_tests
#include "lumen/play23/play23.hpp"
#include <bit>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <ctime>
#include <iostream>
#include <limits>
#include <numeric>
#include <set>

using namespace lumen::play23;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v, const std::string& name = "") {
    Cue c; c.number = n; c.values = std::move(v); c.name = name; return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }

// Deterministic splitmix64 stream in [0,1).
struct Rnd {
    std::uint64_t s;
    explicit Rnd(std::uint64_t seed) : s(seed) {}
    double operator()() {
        s += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = s;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        z = z ^ (z >> 31);
        return static_cast<double>(z >> 11) * (1.0 / 9007199254740992.0);
    }
};

static void testDbscan() {
    std::vector<std::vector<double>> pts = {
        {0, 0}, {0, 0.1}, {0.1, 0}, {0.1, 0.1},
        {5, 5}, {5, 5.1}, {5.1, 5}, {5.1, 5.1},
        {2.5, 2.5}};
    DbscanOptions o; o.eps = 0.2; o.minPts = 3;
    auto r = fitDbscan(pts, o);
    CHECK(r.valid && r.clusterCount == 2 && r.noiseCount == 1);
    CHECK(r.coreCount == 8 && r.borderCount == 0);
    CHECK(r.clusterSizes == std::vector<int>({4, 4}));
    CHECK(r.labels[0] == r.labels[3] && r.labels[0] != r.labels[4]);
    CHECK(r.labels[8] == -1);
    CHECK(r.neighborCounts[0] == 4);
    CHECK(r.describe().find("dbscan") != std::string::npos);
    // Determinism.
    CHECK(fitDbscan(pts, o).labels == r.labels);
    // Border points: line ends have only 2 neighbours at minPts=3.
    DbscanOptions ob; ob.eps = 0.15; ob.minPts = 3;
    auto rb = fitDbscan({{0, 0}, {0.1, 0}, {0.2, 0}, {0.3, 0}, {9, 9}}, ob);
    CHECK(rb.valid && rb.clusterCount == 1 && rb.clusterSizes[0] == 4);
    CHECK(rb.coreCount == 2 && rb.borderCount == 2 && rb.noiseCount == 1);
    CHECK(!rb.isCore[0] && rb.isCore[1] && rb.labels[0] == 0);
    // Density-connected chain: one elongated cluster, no centroid.
    std::vector<std::vector<double>> chain;
    for (int i = 0; i < 20; ++i) chain.push_back({i * 0.1, 0.0});
    DbscanOptions oc; oc.eps = 0.15; oc.minPts = 2;
    auto rc = fitDbscan(chain, oc);
    CHECK(rc.valid && rc.clusterCount == 1 && rc.noiseCount == 0);
    // Clusters reordered by size: bigger (later) cluster gets id 0.
    DbscanOptions oo; oo.eps = 0.2; oo.minPts = 2;
    auto ro = fitDbscan({{0, 0}, {0, 0.1},
                         {5, 5}, {5, 5.1}, {5.1, 5}, {5.1, 5.1}}, oo);
    CHECK(ro.valid && ro.clusterSizes == std::vector<int>({4, 2}));
    CHECK(ro.labels[2] == 0 && ro.labels[0] == 1);
    // minPts=1: everything core; isolated points are own clusters.
    DbscanOptions o1; o1.eps = 0.5; o1.minPts = 1;
    auto r1 = fitDbscan({{0, 0}, {3, 3}, {3.1, 3}}, o1);
    CHECK(r1.valid && r1.noiseCount == 0 && r1.clusterCount == 2);
    CHECK(!r1.warnings.empty());
    // Tiny eps: all noise, warned.
    DbscanOptions ot; ot.eps = 1e-6; ot.minPts = 2;
    auto rt = fitDbscan(pts, ot);
    CHECK(rt.valid && rt.clusterCount == 0 && rt.noiseCount == 9);
    CHECK(!rt.warnings.empty());
    // Invalid inputs.
    CHECK(!fitDbscan({}, o).valid);
    CHECK(!fitDbscan({{1, 2}, {3}}, o).valid);
    DbscanOptions bad = o; bad.eps = 0.0;
    CHECK(!fitDbscan(pts, bad).valid);
    bad = o; bad.minPts = 0;
    CHECK(!fitDbscan(pts, bad).valid);
    CHECK(!fitDbscan({{std::numeric_limits<double>::quiet_NaN()}}, o).valid);
    // Cue wrapper: two look families + one odd look as noise.
    Sequence s; s.tracking = false;
    s.cues.push_back(cue(1, {{100, dim(0.9)}, {101, dim(0.1)}}));
    s.cues.push_back(cue(2, {{100, dim(1.0)}, {101, dim(0.0)}}));
    s.cues.push_back(cue(3, {{100, dim(0.95)}, {101, dim(0.05)}}));
    s.cues.push_back(cue(4, {{100, dim(0.0)}, {101, dim(0.9)}}));
    s.cues.push_back(cue(5, {{100, dim(0.05)}, {101, dim(1.0)}}));
    s.cues.push_back(cue(6, {{100, dim(0.0)}, {101, dim(0.95)}}));
    s.cues.push_back(cue(7, {{100, dim(0.5)}, {101, dim(0.5)}}));
    DbscanOptions ow; ow.eps = 0.2; ow.minPts = 2;
    auto rw = densityClusterCueLooks(s, ow);
    CHECK(rw.valid && rw.model.clusterCount == 2);
    CHECK(rw.model.labels[6] == -1);
    CHECK(rw.model.labels[0] == rw.model.labels[1]);
    CHECK(rw.model.labels[0] != rw.model.labels[3]);
    CHECK(rw.describe().find("cue-dbscan") != std::string::npos);
    Sequence empty;
    CHECK(!densityClusterCueLooks(empty, ow).valid);
}

static void testAdaBoost() {
    // Perfectly separable by one stump.
    std::vector<std::vector<double>> x = {{0}, {1}, {2}, {10}, {11}, {12}};
    std::vector<int> y = {0, 0, 0, 1, 1, 1};
    auto r = fitAdaBoost(x, y);
    CHECK(r.valid && r.accuracy == 1.0 && r.stumps.size() == 1);
    CHECK(r.stoppedEarly);
    CHECK(r.stumps[0].weightedError == 0.0);
    CHECK(r.stumps[0].threshold == 10.0 && r.stumps[0].polarity == 1);
    CHECK(r.predicted == y);
    double wsum = 0.0;
    for (double w : r.sampleWeights) wsum += w;
    CHECK_NEAR(wsum, 1.0, 1e-12);
    auto p = predictAdaBoost(r, {5.0});
    CHECK(p.valid && p.label == 0 && p.margin < 0.0);
    CHECK(predictAdaBoost(r, {50.0}).label == 1);
    CHECK(!predictAdaBoost(r, {1.0, 2.0}).valid);
    CHECK(r.describe().find("adaboost") != std::string::npos);
    // Interval class in 1-D: no single stump separates, boosting does.
    std::vector<std::vector<double>> xi;
    std::vector<int> yi;
    for (int i = 0; i <= 8; ++i) {
        xi.push_back({static_cast<double>(i)});
        yi.push_back(i >= 3 && i <= 5 ? 7 : 3);  // arbitrary label values
    }
    AdaBoostOptions oi; oi.rounds = 60;
    auto ri = fitAdaBoost(xi, yi, oi);
    CHECK(ri.valid && ri.classes == std::vector<int>({3, 7}));
    CHECK(ri.stumps.size() > 1);
    CHECK(ri.accuracy == 1.0);
    for (std::size_t i = 0; i < xi.size(); ++i) {
        CHECK((ri.margins[i] > 0.0) == (ri.predicted[i] == 7));
        CHECK(std::abs(ri.margins[i]) <= 1.0);
    }
    // Exponential loss below the trivial 1.0 once it fits.
    CHECK(ri.exponentialLoss < 1.0);
    // Determinism.
    CHECK(fitAdaBoost(xi, yi, oi).stumps.size() == ri.stumps.size());
    // Learning rate scales alpha.
    AdaBoostOptions olr; olr.learningRate = 0.5;
    auto rlr = fitAdaBoost(x, y, olr);
    CHECK_NEAR(rlr.stumps[0].alpha, 0.5 * r.stumps[0].alpha, 1e-12);
    // No signal: constant feature, balanced classes -> majority model.
    auto rn = fitAdaBoost({{1}, {1}, {1}, {1}}, {0, 0, 1, 1});
    CHECK(rn.valid && rn.stumps.empty() && rn.stoppedEarly);
    CHECK(rn.accuracy == 0.5);
    CHECK(predictAdaBoost(rn, {1.0}).label == 0);  // tie -> classes[0]
    CHECK(!rn.warnings.empty());
    // Hard examples end up with more weight than easy ones.
    std::vector<std::vector<double>> xh;
    std::vector<int> yh;
    for (int i = 0; i < 20; ++i) { xh.push_back({0.0}); yh.push_back(0); }
    for (int i = 0; i < 20; ++i) { xh.push_back({10.0}); yh.push_back(1); }
    xh.push_back({0.0}); yh.push_back(1);  // label noise, index 40
    AdaBoostOptions oh; oh.rounds = 20;
    auto rh = fitAdaBoost(xh, yh, oh);
    CHECK(rh.valid && rh.accuracy > 0.95);
    CHECK(rh.sampleWeights[40] > rh.sampleWeights[0]);
    // Invalid inputs.
    CHECK(!fitAdaBoost(x, {0, 0, 1, 1, 2, 2}).valid);  // three classes
    CHECK(!fitAdaBoost(x, {0, 0, 0, 0, 0, 0}).valid);  // one class
    CHECK(!fitAdaBoost(x, {0, 1}).valid);
    AdaBoostOptions bad; bad.rounds = 0;
    CHECK(!fitAdaBoost(x, y, bad).valid);
    bad.rounds = 10; bad.learningRate = 0.0;
    CHECK(!fitAdaBoost(x, y, bad).valid);
}

static void testTrie() {
    Trie t;
    CHECK(t.insert("intro"));
    CHECK(t.insert("intro", 2.0));
    CHECK(t.insert("interlude"));
    CHECK(t.insert("verse"));
    CHECK(t.insert("verse 2"));
    CHECK(!t.insert(""));
    CHECK(!t.insert("bad", 0.0));
    CHECK(!t.insert("bad", std::numeric_limits<double>::quiet_NaN()));
    CHECK(t.distinctWords() == 4 && t.totalInsertions() == 5);
    CHECK(t.contains("intro") && !t.contains("intr"));
    CHECK(t.countOf("intro") == 2 && t.countOf("nope") == 0);
    CHECK(t.prefixWordCount("in") == 2);
    CHECK(t.prefixWordCount("") == 4);
    CHECK(t.prefixInsertions("in") == 3);
    CHECK(t.prefixWordCount("xyz") == 0);
    // Autocomplete ranks by weight: intro (1+2) before interlude (1).
    auto comp = t.autocomplete("in", 10);
    CHECK(comp.valid && comp.totalMatches == 2 && !comp.truncated);
    CHECK(comp.entries.size() == 2 && comp.entries[0].word == "intro");
    CHECK_NEAR(comp.entries[0].weight, 3.0, 1e-12);
    CHECK(comp.entries[0].count == 2);
    auto comp1 = t.autocomplete("", 1);
    CHECK(comp1.truncated && comp1.totalMatches == 4);
    CHECK(comp1.entries[0].word == "intro");
    CHECK(!t.autocomplete("in", 0).valid);
    CHECK(t.autocomplete("zzz").entries.empty());
    CHECK(t.longestStoredPrefix("intro reprise") == "intro");
    CHECK(t.longestStoredPrefix("verse 2 (alt)") == "verse 2");
    CHECK(t.longestStoredPrefix("chorus").empty());
    // Lexicographic word list.
    auto words = t.words();
    CHECK(words.size() == 4 && words[0].word == "interlude");
    CHECK(words[1].word == "intro" && words[3].word == "verse 2");
    // Erase: decrement, then removal + pruning.
    const std::size_t nodesBefore = t.nodeCount();
    CHECK(t.erase("intro"));
    CHECK(t.contains("intro") && t.countOf("intro") == 1);
    CHECK(t.erase("intro"));
    CHECK(!t.contains("intro") && t.distinctWords() == 3);
    CHECK(t.nodeCount() < nodesBefore);  // "intro"-only tail pruned
    CHECK(t.prefixWordCount("in") == 1);
    CHECK(!t.erase("intro"));
    CHECK(!t.erase(""));
    // Reinsert after erase works.
    CHECK(t.insert("intro") && t.contains("intro"));
    CHECK(t.describe().find("trie") != std::string::npos);
    t.clear();
    CHECK(t.distinctWords() == 0 && t.nodeCount() == 1);
    // Cue-name wrapper.
    Sequence s;
    s.cues.push_back(cue(1, {}, "intro"));
    s.cues.push_back(cue(2, {}, "verse"));
    s.cues.push_back(cue(3, {}, "intro"));
    s.cues.push_back(cue(4, {}, ""));
    auto rw = buildCueNameTrie(s);
    CHECK(rw.valid && rw.namedCues == 3 && rw.unnamedCues == 1);
    CHECK(rw.duplicateNames == 1);
    CHECK(rw.trie.autocomplete("in").entries[0].word == "intro");
    CHECK(rw.describe().find("cue-name-trie") != std::string::npos);
    Sequence dup;
    dup.cues.push_back(cue(1, {}, "a"));
    dup.cues.push_back(cue(1, {}, "b"));
    CHECK(!buildCueNameTrie(dup).valid);
}

static void testHull() {
    auto r = computeConvexHull({{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0.5, 0.5}});
    CHECK(r.valid && !r.degenerate && r.hull.size() == 4);
    CHECK(r.hull[0] == Point2({0, 0}) && r.hull[1] == Point2({1, 0}));
    CHECK(r.hull[2] == Point2({1, 1}) && r.hull[3] == Point2({0, 1}));
    CHECK_NEAR(r.area, 1.0, 1e-12);
    CHECK_NEAR(r.perimeter, 4.0, 1e-12);
    CHECK_NEAR(r.centroid.x, 0.5, 1e-12);
    CHECK_NEAR(r.centroid.y, 0.5, 1e-12);
    CHECK_NEAR(r.diameter, std::sqrt(2.0), 1e-12);
    CHECK(pointInConvexHull(r, {0.5, 0.5}));
    CHECK(pointInConvexHull(r, {0.0, 0.5}));   // boundary
    CHECK(!pointInConvexHull(r, {1.5, 0.5}));
    CHECK(!pointInConvexHull(r, {-0.1, -0.1}));
    CHECK(r.describe().find("hull") != std::string::npos);
    // Triangle.
    auto tri = computeConvexHull({{0, 0}, {4, 0}, {0, 3}});
    CHECK_NEAR(tri.area, 6.0, 1e-12);
    CHECK_NEAR(tri.perimeter, 12.0, 1e-12);  // 3-4-5
    CHECK_NEAR(tri.diameter, 5.0, 1e-12);
    CHECK_NEAR(tri.centroid.x, 4.0 / 3.0, 1e-12);
    CHECK_NEAR(tri.centroid.y, 1.0, 1e-12);
    // Collinear boundary points: kept only on request.
    std::vector<Point2> sq = {{0, 0}, {0.5, 0}, {1, 0}, {1, 0.5},
                              {1, 1}, {0.5, 1}, {0, 1}, {0, 0.5}};
    CHECK(computeConvexHull(sq).hull.size() == 4);
    HullOptions hc; hc.includeCollinearBoundary = true;
    auto rcb = computeConvexHull(sq, hc);
    CHECK(rcb.hull.size() == 8);
    CHECK_NEAR(rcb.area, 1.0, 1e-12);
    // All collinear.
    auto col = computeConvexHull({{0, 0}, {1, 1}, {2, 2}, {3, 3}});
    CHECK(col.valid && col.degenerate && col.hull.size() == 2);
    CHECK_NEAR(col.diameter, 3.0 * std::sqrt(2.0), 1e-12);
    CHECK_NEAR(col.perimeter, 2.0 * col.diameter, 1e-12);
    CHECK_NEAR(col.centroid.x, 1.5, 1e-12);
    CHECK(computeConvexHull({{0, 0}, {1, 1}, {2, 2}, {3, 3}}, hc)
              .hull.size() == 4);
    CHECK(pointInConvexHull(col, {1.5, 1.5}));
    CHECK(!pointInConvexHull(col, {1.5, 1.6}));
    // Single / duplicate points keep the first index.
    auto one = computeConvexHull({{2, 3}, {2, 3}, {2, 3}});
    CHECK(one.valid && one.hull.size() == 1 && one.uniqueCount == 1);
    CHECK(one.hullIndices[0] == 0 && one.diameter == 0.0);
    CHECK(pointInConvexHull(one, {2, 3}));
    CHECK(!pointInConvexHull(one, {2.1, 3}));
    auto dup = computeConvexHull({{1, 1}, {0, 0}, {1, 0}, {0, 0}});
    CHECK(dup.uniqueCount == 3 && !dup.warnings.empty());
    // Random points: diameter matches brute force, all points inside.
    Rnd rnd(42);
    std::vector<Point2> pts;
    for (int i = 0; i < 300; ++i) pts.push_back({rnd(), rnd()});
    auto rr = computeConvexHull(pts);
    double brute = 0.0;
    for (auto& a : pts)
        for (auto& b : pts)
            brute = std::max(brute, std::hypot(a.x - b.x, a.y - b.y));
    CHECK_NEAR(rr.diameter, brute, 1e-9);
    for (auto& p : pts) CHECK(pointInConvexHull(rr, p, 1e-9));
    // Hull vertices are CCW (positive signed area).
    double twice = 0.0;
    for (std::size_t i = 0; i < rr.hull.size(); ++i) {
        auto& a = rr.hull[i];
        auto& b = rr.hull[(i + 1) % rr.hull.size()];
        twice += a.x * b.y - b.x * a.y;
    }
    CHECK(twice > 0.0);
    CHECK(!computeConvexHull({}).valid);
    CHECK(!computeConvexHull(
               {{0, 0}, {std::numeric_limits<double>::infinity(), 1}})
               .valid);
}

static void checkMatchingCertificates(
    const MatchingReport& r,
    const std::vector<std::pair<int, int>>& edges) {
    CHECK(static_cast<int>(r.minCoverLeft.size() + r.minCoverRight.size()) ==
          r.matchingSize);
    std::set<int> coverL(r.minCoverLeft.begin(), r.minCoverLeft.end());
    std::set<int> coverR(r.minCoverRight.begin(), r.minCoverRight.end());
    std::set<int> indL(r.maxIndependentLeft.begin(),
                       r.maxIndependentLeft.end());
    std::set<int> indR(r.maxIndependentRight.begin(),
                       r.maxIndependentRight.end());
    CHECK(static_cast<int>(coverL.size() + indL.size()) == r.leftCount);
    CHECK(static_cast<int>(coverR.size() + indR.size()) == r.rightCount);
    for (auto& [u, v] : edges) {
        CHECK(coverL.count(u) || coverR.count(v));       // cover hits edge
        CHECK(!(indL.count(u) && indR.count(v)));        // independent
    }
    std::set<std::pair<int, int>> edgeSet(edges.begin(), edges.end());
    std::set<int> usedL, usedR;
    for (auto& [u, v] : r.pairs) {
        CHECK(edgeSet.count({u, v}) == 1);
        CHECK(usedL.insert(u).second && usedR.insert(v).second);
        CHECK(r.matchLeft[static_cast<std::size_t>(u)] == v);
        CHECK(r.matchRight[static_cast<std::size_t>(v)] == u);
    }
    CHECK(static_cast<int>(r.pairs.size()) == r.matchingSize);
}

static void testMatching() {
    // Augmenting path needed: greedy L0->R0 would strand L1.
    auto r = maximumBipartiteMatching(2, 2, {{0, 0}, {0, 1}, {1, 0}});
    CHECK(r.valid && r.matchingSize == 2 && r.perfectLeft && r.perfectRight);
    CHECK(r.matchLeft[1] == 0 && r.matchLeft[0] == 1);
    checkMatchingCertificates(r, {{0, 0}, {0, 1}, {1, 0}});
    CHECK(r.describe().find("matching") != std::string::npos);
    // Hall deficiency: three left nodes share one right node.
    auto h = maximumBipartiteMatching(3, 3, {{0, 0}, {1, 0}, {2, 0}});
    CHECK(h.valid && h.matchingSize == 1);
    CHECK(h.minCoverRight == std::vector<int>({0}));
    CHECK(h.unmatchedLeft.size() == 2);
    checkMatchingCertificates(h, {{0, 0}, {1, 0}, {2, 0}});
    // Duplicates removed and counted.
    auto d = maximumBipartiteMatching(1, 1, {{0, 0}, {0, 0}, {0, 0}});
    CHECK(d.valid && d.edgeCount == 1 && d.duplicateEdges == 2);
    CHECK(!d.warnings.empty());
    // Empty sides / no edges.
    auto e = maximumBipartiteMatching(0, 3, {});
    CHECK(e.valid && e.matchingSize == 0 && e.perfectLeft);
    CHECK(e.unmatchedRight.size() == 3);
    auto ne = maximumBipartiteMatching(2, 2, {});
    CHECK(ne.valid && ne.matchingSize == 0);
    CHECK(ne.minCoverLeft.empty() && ne.minCoverRight.empty());
    CHECK(ne.maxIndependentLeft.size() == 2);
    // Chain graph has a perfect matching.
    std::vector<std::pair<int, int>> chain;
    for (int i = 0; i < 50; ++i) {
        chain.emplace_back(i, i);
        if (i + 1 < 50) chain.emplace_back(i, i + 1);
    }
    auto ch = maximumBipartiteMatching(50, 50, chain);
    CHECK(ch.valid && ch.matchingSize == 50);
    checkMatchingCertificates(ch, chain);
    // Random small graphs vs brute-force DP over right subsets.
    Rnd rnd(7);
    for (int trial = 0; trial < 60; ++trial) {
        const int L = 7, R = 7;
        std::vector<std::pair<int, int>> edges;
        std::vector<std::vector<int>> adj(static_cast<std::size_t>(L));
        for (int u = 0; u < L; ++u)
            for (int v = 0; v < R; ++v)
                if (rnd() < 0.35) {
                    edges.emplace_back(u, v);
                    adj[static_cast<std::size_t>(u)].push_back(v);
                }
        auto m = maximumBipartiteMatching(L, R, edges);
        CHECK(m.valid);
        // dp[mask] = reachable using first popcount(mask) left nodes
        // is not quite it; use dp over left index x mask instead.
        std::vector<std::vector<char>> dp(
            static_cast<std::size_t>(L + 1),
            std::vector<char>(1u << R, 0));
        dp[0][0] = 1;
        for (int u = 0; u < L; ++u)
            for (int mask = 0; mask < (1 << R); ++mask) {
                if (!dp[static_cast<std::size_t>(u)]
                       [static_cast<std::size_t>(mask)])
                    continue;
                dp[static_cast<std::size_t>(u + 1)]
                  [static_cast<std::size_t>(mask)] = 1;  // skip u
                for (int v : adj[static_cast<std::size_t>(u)])
                    if (!(mask & (1 << v)))
                        dp[static_cast<std::size_t>(u + 1)]
                          [static_cast<std::size_t>(mask | (1 << v))] = 1;
            }
        int brute = 0;
        for (int mask = 0; mask < (1 << R); ++mask)
            if (dp[static_cast<std::size_t>(L)]
                  [static_cast<std::size_t>(mask)])
                brute = std::max(brute, std::popcount(
                                            static_cast<unsigned>(mask)));
        CHECK(m.matchingSize == brute);
        checkMatchingCertificates(m, edges);
    }
    CHECK(!maximumBipartiteMatching(2, 2, {{0, 2}}).valid);
    CHECK(!maximumBipartiteMatching(-1, 2, {}).valid);
}

static void testStringStructure() {
    auto r = analyzeStringStructure("ababab");
    CHECK(r.valid);
    CHECK(r.prefixFunction == std::vector<int>({0, 0, 1, 2, 3, 4}));
    CHECK(r.borders == std::vector<int>({4, 2}));
    CHECK(r.smallestPeriod == 2 && r.exactPeriod);
    CHECK(r.zArray == std::vector<int>({6, 0, 4, 0, 2, 0}));
    CHECK(r.longestPalindromeLength == 5 && r.longestPalindromeStart == 0);
    CHECK(r.longestPalindrome == "ababa");
    CHECK(r.palindromicSubstrings == 12);
    CHECK(r.describe().find("string-structure") != std::string::npos);
    auto a = analyzeStringStructure("aaaa");
    CHECK(a.borders == std::vector<int>({3, 2, 1}));
    CHECK(a.smallestPeriod == 1 && a.exactPeriod);
    CHECK(a.longestPalindrome == "aaaa" && a.palindromicSubstrings == 10);
    auto b = analyzeStringStructure("abcab");
    CHECK(b.borders == std::vector<int>({2}));
    CHECK(b.smallestPeriod == 3 && !b.exactPeriod);
    auto p = analyzeStringStructure("babad");
    CHECK(p.longestPalindromeLength == 3 && p.longestPalindrome == "bab");
    CHECK(p.palindromicSubstrings == 7);
    auto e = analyzeStringStructure("abba");
    CHECK(e.longestPalindrome == "abba" && e.palindromicSubstrings == 6);
    auto z = analyzeStringStructure("aaabaaa");
    CHECK(z.zArray == std::vector<int>({7, 2, 1, 0, 3, 2, 1}));
    auto one = analyzeStringStructure("x");
    CHECK(one.valid && one.smallestPeriod == 1 && one.exactPeriod);
    CHECK(one.borders.empty() && one.palindromicSubstrings == 1);
    CHECK(!analyzeStringStructure("").valid);
    // KMP overlapping search.
    auto k = findKmpOccurrences("aaaa", "aa");
    CHECK(k.valid && k.count == 3);
    CHECK(k.occurrences == std::vector<int>({0, 1, 2}));
    CHECK(k.patternPrefixFunction == std::vector<int>({0, 1}));
    auto k2 = findKmpOccurrences("abcabcabc", "abcab");
    CHECK(k2.count == 2 && k2.occurrences == std::vector<int>({0, 3}));
    KmpSearchOptions cap; cap.maxOccurrences = 1;
    auto k3 = findKmpOccurrences("aaaa", "aa", cap);
    CHECK(k3.count == 3 && k3.occurrences.size() == 1 && k3.truncated);
    CHECK(findKmpOccurrences("abc", "abcd").count == 0);
    CHECK(findKmpOccurrences("", "a").valid);
    CHECK(findKmpOccurrences("", "a").count == 0);
    CHECK(!findKmpOccurrences("abc", "").valid);
    CHECK(k.describe().find("kmp") != std::string::npos);
    // Random text: KMP count vs naive scan.
    Rnd rnd(99);
    std::string text;
    for (int i = 0; i < 5000; ++i)
        text.push_back(static_cast<char>('a' + static_cast<int>(rnd() * 3)));
    const std::string pat = "abcab";
    long long naive = 0;
    for (std::size_t i = 0; i + pat.size() <= text.size(); ++i)
        if (text.compare(i, pat.size(), pat) == 0) ++naive;
    CHECK(findKmpOccurrences(text, pat).count == naive);
}

static double bruteModularity(
    int n, const std::vector<WeightedEdge>& edges,
    const std::vector<int>& assignment) {
    double m = 0.0;
    std::vector<double> degree(static_cast<std::size_t>(n), 0.0);
    for (auto& e : edges) {
        if (e.u == e.v) continue;
        m += e.weight;
        degree[static_cast<std::size_t>(e.u)] += e.weight;
        degree[static_cast<std::size_t>(e.v)] += e.weight;
    }
    if (m == 0.0) return 0.0;
    double q = 0.0;
    std::set<int> comms(assignment.begin(), assignment.end());
    for (int c : comms) {
        double internal = 0.0, kc = 0.0;
        for (auto& e : edges)
            if (e.u != e.v && assignment[static_cast<std::size_t>(e.u)] == c &&
                assignment[static_cast<std::size_t>(e.v)] == c)
                internal += e.weight;
        for (int i = 0; i < n; ++i)
            if (assignment[static_cast<std::size_t>(i)] == c)
                kc += degree[static_cast<std::size_t>(i)];
        const double a = kc / (2.0 * m);
        q += internal / m - a * a;
    }
    return q;
}

static void testCommunities() {
    // Two triangles joined by a weak bridge.
    std::vector<WeightedEdge> edges = {
        {0, 1, 1}, {1, 2, 1}, {0, 2, 1},
        {3, 4, 1}, {4, 5, 1}, {3, 5, 1},
        {2, 3, 0.1}};
    auto r = detectCommunities(6, edges);
    CHECK(r.valid && r.communities.size() == 2);
    CHECK(r.communities[0] == std::vector<int>({0, 1, 2}));
    CHECK(r.communities[1] == std::vector<int>({3, 4, 5}));
    CHECK_NEAR(r.totalWeight, 6.1, 1e-12);
    CHECK_NEAR(r.modularity, 2.0 * (3.0 / 6.1 - 0.25), 1e-9);
    CHECK_NEAR(r.modularity, bruteModularity(6, edges, r.assignment), 1e-9);
    CHECK(r.merges.size() == 4);
    for (std::size_t i = 1; i < r.merges.size(); ++i)
        CHECK(r.merges[i].modularityAfter >=
              r.merges[i - 1].modularityAfter - 1e-12);
    CHECK_NEAR(r.merges.back().modularityAfter, r.modularity, 1e-12);
    CHECK(r.describe().find("communities") != std::string::npos);
    // No edges: singletons, Q = 0.
    auto ne = detectCommunities(4, {});
    CHECK(ne.valid && ne.communities.size() == 4 && ne.modularity == 0.0);
    // Isolated node stays singleton beside a merged pair.
    auto iso = detectCommunities(3, {{0, 1, 5.0}});
    CHECK(iso.valid && iso.communities.size() == 2);
    CHECK(iso.assignment[2] != iso.assignment[0]);
    // Self-loops ignored, parallel edges merged.
    auto sp = detectCommunities(2, {{0, 0, 3.0}, {0, 1, 1.0}, {1, 0, 2.0}});
    CHECK(sp.valid && sp.ignoredSelfLoops == 1);
    CHECK(sp.mergedParallelEdges == 1 && sp.edgeCount == 1);
    CHECK_NEAR(sp.totalWeight, 3.0, 1e-12);
    CHECK(sp.warnings.size() == 2);
    // Random graph: partition is valid, Q matches brute force, and
    // greedy Q beats both trivial partitions.
    Rnd rnd(1234);
    const int n = 60;
    std::vector<WeightedEdge> re;
    for (int i = 0; i < n; ++i)
        for (int j = i + 1; j < n; ++j) {
            const bool sameBlock = (i / 20) == (j / 20);
            if (rnd() < (sameBlock ? 0.4 : 0.01))
                re.push_back({i, j, 0.5 + rnd()});
        }
    auto rr = detectCommunities(n, re);
    CHECK(rr.valid);
    std::vector<int> seen(static_cast<std::size_t>(n), 0);
    for (auto& c : rr.communities)
        for (int v : c) ++seen[static_cast<std::size_t>(v)];
    for (int c : seen) CHECK(c == 1);
    CHECK_NEAR(rr.modularity, bruteModularity(n, re, rr.assignment), 1e-9);
    std::vector<int> singletons(static_cast<std::size_t>(n));
    std::iota(singletons.begin(), singletons.end(), 0);
    std::vector<int> allOne(static_cast<std::size_t>(n), 0);
    CHECK(rr.modularity >= bruteModularity(n, re, singletons) - 1e-9);
    CHECK(rr.modularity >= bruteModularity(n, re, allOne) - 1e-9);
    CHECK(rr.communities.size() >= 2 && rr.communities.size() <= 6);
    CHECK(!detectCommunities(0, {}).valid);
    CHECK(!detectCommunities(2, {{0, 2, 1.0}}).valid);
    CHECK(!detectCommunities(2, {{0, 1, -1.0}}).valid);
    CHECK(!detectCommunities(2, {{0, 1, 0.0}}).valid);
    // Cue wrapper: two parameter groups that fire together.
    Sequence s; s.tracking = false;
    for (int i = 1; i <= 3; ++i)
        s.cues.push_back(cue(i, {{100, dim(0.9)}, {101, dim(0.8)}}));
    for (int i = 4; i <= 6; ++i)
        s.cues.push_back(cue(i, {{200, dim(0.9)}, {201, dim(0.8)}}));
    auto rw = detectCueParameterCommunities(s, 0.01, 1);
    CHECK(rw.valid && rw.model.communities.size() == 2);
    CHECK(rw.communityParams(0) == std::vector<ParamId>({100, 101}));
    CHECK(rw.communityParams(1) == std::vector<ParamId>({200, 201}));
    CHECK(rw.communityParams(99).empty());
    CHECK(rw.describe().find("cue-communities") != std::string::npos);
    CHECK(!detectCueParameterCommunities(s, 1.0).valid);
}

static void testMinHash() {
    std::vector<std::vector<std::string>> sets = {
        {"a", "b", "c", "d"}, {"a", "b", "c", "d"}, {"w", "x", "y", "z"}};
    auto r = buildMinHash(sets);
    CHECK(r.valid && r.setCount == 3);
    CHECK_NEAR(estimateJaccard(r, 0, 1), 1.0, 1e-12);
    CHECK(estimateJaccard(r, 0, 2) < 0.1);
    bool foundIdentical = false;
    for (auto& c : r.candidates)
        if (c.a == 0 && c.b == 1) {
            foundIdentical = true;
            CHECK_NEAR(c.exactJaccard, 1.0, 1e-12);
            CHECK_NEAR(c.estimatedJaccard, 1.0, 1e-12);
        }
    CHECK(foundIdentical);
    CHECK(r.describe().find("minhash") != std::string::npos);
    // Known Jaccard 50/150 = 1/3, estimate within sampling error.
    std::vector<std::string> A, B;
    for (int i = 0; i < 100; ++i) A.push_back("item" + std::to_string(i));
    for (int i = 50; i < 150; ++i) B.push_back("item" + std::to_string(i));
    auto r2 = buildMinHash({A, B});
    CHECK(r2.valid);
    CHECK_NEAR(estimateJaccard(r2, 0, 1), 1.0 / 3.0, 0.15);
    // High-similarity pair is an LSH candidate, exact value verified.
    std::vector<std::string> C = A;
    C[0] = "other0";
    C[1] = "other1";
    auto r3 = buildMinHash({A, C});
    CHECK(r3.candidates.size() == 1);
    CHECK_NEAR(r3.candidates[0].exactJaccard, 98.0 / 102.0, 1e-12);
    // Empty sets: J(empty, empty) = 1 by definition.
    auto r4 = buildMinHash({{}, {}, {"a"}});
    CHECK(r4.valid && r4.emptySets == std::vector<int>({0, 1}));
    CHECK_NEAR(estimateJaccard(r4, 0, 1), 1.0, 1e-12);
    CHECK(estimateJaccard(r4, 0, 2) < 0.1);
    bool emptyPair = false;
    for (auto& c : r4.candidates)
        if (c.a == 0 && c.b == 1 && c.exactJaccard == 1.0) emptyPair = true;
    CHECK(emptyPair);
    // Duplicate items count once.
    auto r5 = buildMinHash({{"a", "a", "b"}});
    CHECK(r5.setSizes[0] == 2);
    // Candidate cap truncates honestly.
    std::vector<std::vector<std::string>> many(50, {"a", "b", "c"});
    MinHashOptions cap; cap.maxCandidates = 5;
    auto r6 = buildMinHash(many, cap);
    CHECK(r6.valid && r6.truncated && r6.candidates.size() == 5);
    CHECK(!r6.warnings.empty());
    // Invalid options / indices.
    MinHashOptions bad; bad.bands = 32;  // 32*8 > 128
    CHECK(!buildMinHash(sets, bad).valid);
    bad = MinHashOptions{}; bad.numHashes = 8;
    CHECK(!buildMinHash(sets, bad).valid);
    CHECK(!buildMinHash({}, MinHashOptions{}).valid);
    CHECK(std::isnan(estimateJaccard(r, 0, 99)));
    CHECK(std::isnan(estimateJaccard(MinHashReport{}, 0, 1)));
    // Determinism under the same seed.
    CHECK(buildMinHash({A, B}).signatures == r2.signatures);
    // Cue wrapper: near-duplicate looks surface as candidates.
    Sequence s; s.tracking = false;
    s.cues.push_back(cue(1, {{100, dim(0.9)}, {101, dim(0.8)},
                             {102, dim(0.7)}, {103, dim(0.6)}}));
    s.cues.push_back(cue(2, {{100, dim(0.85)}, {101, dim(0.8)},
                             {102, dim(0.7)}, {103, dim(0.6)}}));
    s.cues.push_back(cue(3, {{200, dim(0.9)}, {201, dim(0.8)}}));
    auto rw = findSimilarCueLooks(s);
    CHECK(rw.valid && rw.cueNumbers.size() == 3);
    bool pair12 = false;
    for (auto& c : rw.model.candidates)
        if (c.a == 0 && c.b == 1 && c.exactJaccard == 1.0) pair12 = true;
    CHECK(pair12);
    CHECK(rw.describe().find("cue-minhash") != std::string::npos);
    CHECK(!findSimilarCueLooks(s, MinHashOptions{}, 1.5).valid);
}

static void testPerf() {
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    const std::clock_t cpu0 = std::clock();
    Rnd rnd(2026);
    // DBSCAN 4000 x 4 in blobs.
    std::vector<std::vector<double>> pts;
    for (int i = 0; i < 4000; ++i) {
        const double c = (i % 8) * 2.0;
        pts.push_back({c + rnd() * 0.2, c + rnd() * 0.2,
                       rnd() * 0.2, rnd() * 0.2});
    }
    DbscanOptions dob; dob.eps = 0.3; dob.minPts = 5;
    auto db = fitDbscan(pts, dob);
    CHECK(db.valid && db.clusterCount == 8);
    // AdaBoost 20000 x 8, 60 rounds.
    std::vector<std::vector<double>> x;
    std::vector<int> y;
    for (int i = 0; i < 20000; ++i) {
        std::vector<double> row(8);
        for (double& v : row) v = rnd() * 2.0 - 1.0;
        x.push_back(row);
        y.push_back(row[0] + row[1] > 0.0 ? 1 : 0);
    }
    AdaBoostOptions abo; abo.rounds = 60;
    auto ab = fitAdaBoost(x, y, abo);
    CHECK(ab.valid && ab.accuracy > 0.9);
    // Trie 50000 words + autocomplete.
    Trie trie;
    for (int i = 0; i < 50000; ++i)
        trie.insert("cue" + std::to_string(i % 500) + "/" +
                    std::to_string(i));
    CHECK(trie.distinctWords() == 50000);
    CHECK(trie.autocomplete("cue42/", 10).totalMatches == 100);
    // Hull 200k points.
    std::vector<Point2> hp;
    for (int i = 0; i < 200000; ++i) hp.push_back({rnd(), rnd()});
    auto hull = computeConvexHull(hp);
    CHECK(hull.valid && hull.area > 0.9);
    // Matching 20000-node chain.
    std::vector<std::pair<int, int>> edges;
    for (int i = 0; i < 20000; ++i) {
        edges.emplace_back(i, i);
        if (i + 1 < 20000) edges.emplace_back(i, i + 1);
        if (i > 0) edges.emplace_back(i, i - 1);
    }
    auto match = maximumBipartiteMatching(20000, 20000, edges);
    CHECK(match.valid && match.matchingSize == 20000);
    // String structure + KMP on 500 KB.
    std::string big;
    big.reserve(500000);
    for (int i = 0; i < 250000; ++i) big += "ab";
    auto ss = analyzeStringStructure(big);
    CHECK(ss.valid && ss.smallestPeriod == 2 && ss.exactPeriod);
    CHECK(findKmpOccurrences(big, "ababab").count == 249998);
    // Communities: 1000 nodes, 4 blocks, ring+chord edges inside.
    std::vector<WeightedEdge> ce;
    for (int block = 0; block < 4; ++block)
        for (int i = 0; i < 250; ++i) {
            const int u = block * 250 + i;
            ce.push_back({u, block * 250 + (i + 1) % 250, 1.0});
            ce.push_back({u, block * 250 + (i + 7) % 250, 0.5});
        }
    ce.push_back({0, 250, 0.01});
    ce.push_back({250, 500, 0.01});
    ce.push_back({500, 750, 0.01});
    auto comm = detectCommunities(1000, ce);
    CHECK(comm.valid && comm.communities.size() == 4);
    // MinHash 2000 sets x 20 items.
    std::vector<std::vector<std::string>> sets;
    for (int i = 0; i < 2000; ++i) {
        std::vector<std::string> set;
        for (int j = 0; j < 20; ++j)
            set.push_back("p" + std::to_string((i * 7 + j * 13) % 500));
        sets.push_back(std::move(set));
    }
    auto mh = buildMinHash(sets);
    CHECK(mh.valid && mh.setCount == 2000);
    const auto wallMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Clock::now() - t0)
                            .count();
    const long long cpuMs = static_cast<long long>(
        1000.0 * static_cast<double>(std::clock() - cpu0) /
        static_cast<double>(CLOCKS_PER_SEC));
    std::cout << "perf: " << cpuMs << " ms cpu (" << wallMs
              << " ms wall)\n";
    CHECK(cpuMs < 5000);
}

int main() {
    testDbscan();
    testAdaBoost();
    testTrie();
    testHull();
    testMatching();
    testStringStructure();
    testCommunities();
    testMinHash();
    testPerf();
    std::cout << "play23: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
