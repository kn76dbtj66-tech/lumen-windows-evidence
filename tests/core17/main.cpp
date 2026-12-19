// LUMEN core17 tests: cable router, wavelet tree, ordered index.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core17/*.cpp tests/core17/main.cpp -o build/tmp/core17_tests
//   build/tmp/core17_tests
#include <iterator>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "lumen/core17/cable_router.hpp"
#include "lumen/core17/ordered_index.hpp"
#include "lumen/core17/wavelet_tree.hpp"

using namespace lumen::core17;
namespace json = lumen::core::json;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";               \
        }                                                                      \
    } while (0)
#define CHECK_THROWS(expr)                                                     \
    do {                                                                       \
        ++g_checks;                                                            \
        bool threw_ = false;                                                   \
        try { (void)(expr); } catch (const std::invalid_argument&) {           \
            threw_ = true;                                                     \
        }                                                                      \
        if (!threw_) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __LINE__ << ": expected throw: " #expr     \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
struct Lcg {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(s >> 33);
    }
    std::uint32_t below(std::uint32_t n) { return next() % n; }
};

// ---------------------------------------------------------------- Router
static void testRouterBasics() {
    CableRouter r;
    for (const char* n : {"FOH", "DIM", "TRUSS", "STAGE", "ISO"})
        r.addNode(n);
    CHECK(r.nodeCount() == 5);
    CHECK(r.nodeIds() ==
          (std::vector<std::string>{"DIM", "FOH", "ISO", "STAGE", "TRUSS"}));
    CHECK_THROWS(r.addNode("FOH"));
    CHECK_THROWS(r.addNode(""));
    CHECK_THROWS(r.addNode(std::string(129, 'x')));
    const auto e1 = r.addEdge("FOH", "DIM", 30);
    const auto e2 = r.addEdge("DIM", "TRUSS", 20);
    r.addEdge("FOH", "STAGE", 90);
    r.addEdge("STAGE", "TRUSS", 10);
    const auto e5 = r.addEdge("FOH", "TRUSS", 55);
    CHECK(e1 == 1 && e5 == 5);
    CHECK_THROWS(r.addEdge("FOH", "FOH", 1));       // self-loop
    CHECK_THROWS(r.addEdge("FOH", "NOPE", 1));      // unknown
    CHECK_THROWS(r.addEdge("FOH", "DIM", 0));       // zero cost
    CHECK_THROWS(r.addEdge("FOH", "DIM", -3));
    CHECK_THROWS(r.addEdge("FOH", "DIM",
                           std::numeric_limits<double>::quiet_NaN()));
    CHECK_THROWS(r.addEdge("FOH", "DIM", 1e10));
    CHECK(r.edgeCount() == 5);  // rejects changed nothing

    auto route = r.shortestPath("FOH", "TRUSS");
    CHECK(route && near(route->totalCost, 50));
    CHECK(route->nodes ==
          (std::vector<std::string>{"FOH", "DIM", "TRUSS"}));
    CHECK(route->edgeIds == (std::vector<std::uint64_t>{e1, e2}));
    CHECK(route->hops() == 2);
    auto self = r.shortestPath("FOH", "FOH");
    CHECK(self && self->totalCost == 0 && self->nodes.size() == 1);
    CHECK(!r.shortestPath("FOH", "ISO"));  // unreachable, not zero
    CHECK_THROWS(r.shortestPath("FOH", "NOPE"));

    auto ks = r.kShortestPaths("FOH", "TRUSS", 10);
    CHECK(ks.size() == 3);  // only 3 loopless routes exist
    CHECK(near(ks[0].totalCost, 50) && near(ks[1].totalCost, 55) &&
          near(ks[2].totalCost, 100));
    CHECK(r.kShortestPaths("FOH", "TRUSS", 2).size() == 2);
    CHECK(r.kShortestPaths("FOH", "ISO", 4).empty());
    CHECK_THROWS(r.kShortestPaths("FOH", "TRUSS", 0));
    CHECK_THROWS(r.kShortestPaths("FOH", "TRUSS", 33));

    auto dist = r.distancesFrom("FOH");
    CHECK(dist.size() == 5);
    std::map<std::string, std::optional<double>> dm(dist.begin(), dist.end());
    CHECK(dm["FOH"] && near(*dm["FOH"], 0));
    CHECK(dm["TRUSS"] && near(*dm["TRUSS"], 50));
    CHECK(!dm["ISO"]);
    CHECK(r.reachableFrom("FOH").size() == 4);

    auto forest = r.minimumSpanningForest();
    CHECK(forest.nodesCovered == 5 && forest.components == 2);
    CHECK(forest.edgeIds.size() == 3 && near(forest.totalCost, 60));
    CHECK(forest.directedExcluded == 0);

    // Blocking: what-if without DIM forces the direct run.
    r.setNodeBlocked("DIM", true);
    CHECK(r.isNodeBlocked("DIM"));
    route = r.shortestPath("FOH", "TRUSS");
    CHECK(route && near(route->totalCost, 55));
    CHECK(!r.shortestPath("DIM", "TRUSS"));  // blocked source
    CHECK(!r.shortestPath("FOH", "DIM"));    // blocked target
    CHECK(r.distancesFrom("DIM")[0].second == std::nullopt);
    r.setNodeBlocked("DIM", false);
    r.setEdgeBlocked(e5, true);
    r.setEdgeBlocked(e1, true);
    route = r.shortestPath("FOH", "TRUSS");
    CHECK(route && near(route->totalCost, 100));  // via STAGE
    CHECK_THROWS(r.setEdgeBlocked(999, true));
    CHECK_THROWS(r.isNodeBlocked("NOPE"));
    r.setEdgeBlocked(e1, false);
    r.setEdgeBlocked(e5, false);

    // Parallel edges: cheapest per hop, and K-paths stay distinct
    // by node sequence (same conduit is not a backup route).
    {
        CableRouter pr;
        pr.addNode("X"); pr.addNode("Y"); pr.addNode("Z");
        pr.addEdge("X", "Y", 10);
        const auto cheap = pr.addEdge("X", "Y", 4);
        pr.addEdge("Y", "Z", 1);
        pr.addEdge("X", "Z", 20);
        auto pks = pr.kShortestPaths("X", "Z", 5);
        CHECK(pks.size() == 2);
        CHECK(near(pks[0].totalCost, 5) && pks[0].edgeIds[0] == cheap);
        CHECK(near(pks[1].totalCost, 20));
    }
    // Directed edges: honoured by routing, excluded from forest.
    const auto e6 = r.addEdge("ISO", "FOH", 5, /*directed=*/true);
    CHECK(r.shortestPath("ISO", "TRUSS").has_value());
    CHECK(!r.shortestPath("FOH", "ISO"));
    forest = r.minimumSpanningForest();
    CHECK(forest.directedExcluded == 1 && forest.components == 2);

    // Removal: ids never reused, incident edges go with the node.
    r.removeEdge(e6);
    CHECK_THROWS(r.removeEdge(e6));
    CHECK(r.removeNode("STAGE") == 2);
    CHECK(!r.hasNode("STAGE") && r.edgeCount() == 3);
    const auto e7 = r.addEdge("FOH", "ISO", 7);
    CHECK(e7 == 7);
    CHECK(r.verify());
    CHECK(r.explain().find("planning") != std::string::npos);
    CHECK(r.stats().rejected > 0);
}

// Brute-force oracles: Bellman-Ford distances, exhaustive simple
// paths for Yen, Prim for the forest — all independent code.
struct BruteEdge {
    int a, b;
    double cost;
    bool directed;
};
static void testRouterRandom() {
    Lcg rng{12345};
    for (int trial = 0; trial < 60; ++trial) {
        const int n = 5 + static_cast<int>(rng.below(6));  // 5..10
        CableRouter r;
        std::vector<std::string> names;
        for (int i = 0; i < n; ++i) {
            names.push_back("n" + std::to_string(i));
            r.addNode(names.back());
        }
        std::vector<BruteEdge> edges;
        const int m = static_cast<int>(rng.below(18));
        for (int i = 0; i < m; ++i) {
            const int a = static_cast<int>(rng.below(n));
            const int b = static_cast<int>(rng.below(n));
            if (a == b) continue;
            const double cost = 1 + rng.below(20);
            const bool directed = rng.below(4) == 0;
            r.addEdge(names[a], names[b], cost, directed);
            edges.push_back({a, b, cost, directed});
        }
        // Bellman-Ford from every source vs distancesFrom.
        const double inf = std::numeric_limits<double>::infinity();
        for (int s = 0; s < n; ++s) {
            std::vector<double> dist(n, inf);
            dist[s] = 0;
            for (int iter = 0; iter < n; ++iter)
                for (const auto& e : edges) {
                    if (dist[e.a] + e.cost < dist[e.b])
                        dist[e.b] = dist[e.a] + e.cost;
                    if (!e.directed && dist[e.b] + e.cost < dist[e.a])
                        dist[e.a] = dist[e.b] + e.cost;
                }
            auto got = r.distancesFrom(names[s]);
            std::map<std::string, std::optional<double>> gm(got.begin(),
                                                            got.end());
            for (int t = 0; t < n; ++t) {
                if (dist[t] == inf) {
                    CHECK(!gm[names[t]]);
                } else {
                    CHECK(gm[names[t]] && near(*gm[names[t]], dist[t]));
                }
            }
        }
        // Exhaustive simple paths 0 -> n-1 vs Yen (edge-distinct).
        struct P {
            double cost;
            std::vector<int> nodes;
        };
        std::vector<P> all;
        std::vector<int> path{0};
        std::vector<bool> used(n, false);
        used[0] = true;
        std::function<void(int, double)> dfs = [&](int u, double c) {
            if (u == n - 1) {
                all.push_back({c, path});
                return;
            }
            for (const auto& e : edges) {
                int v = -1;
                if (e.a == u) v = e.b;
                if (!e.directed && e.b == u) v = e.a;
                if (v < 0 || used[v]) continue;
                used[v] = true;
                path.push_back(v);
                dfs(v, c + e.cost);
                path.pop_back();
                used[v] = false;
            }
        };
        dfs(0, 0);
        std::sort(all.begin(), all.end(),
                  [](const P& x, const P& y) { return x.cost < y.cost; });
        // Routes are distinct by node sequence (cheapest parallel
        // edge per hop): collapse the oracle the same way.
        {
            std::vector<P> dedup;
            std::set<std::vector<int>> seenPaths;
            for (const P& p : all)
                if (seenPaths.insert(p.nodes).second) dedup.push_back(p);
            all = std::move(dedup);
        }
        auto ks = r.kShortestPaths(names[0], names[n - 1], 8);
        CHECK(ks.size() == std::min<std::size_t>(all.size(), 8));
        for (std::size_t i = 0; i < ks.size(); ++i) {
            CHECK(near(ks[i].totalCost, all[i].cost));
            // Loopless and endpoints right.
            std::set<std::string> seen(ks[i].nodes.begin(),
                                       ks[i].nodes.end());
            CHECK(seen.size() == ks[i].nodes.size());
            CHECK(ks[i].nodes.front() == names[0] &&
                  ks[i].nodes.back() == names[n - 1]);
            if (i) CHECK(ks[i - 1].totalCost <= ks[i].totalCost + 1e-12);
        }
        // Prim forest (undirected edges only) vs Kruskal result.
        std::vector<bool> inTree(n, false);
        double primCost = 0;
        std::size_t primEdges = 0, components = 0;
        for (int start = 0; start < n; ++start) {
            if (inTree[start]) continue;
            ++components;
            inTree[start] = true;
            for (;;) {
                double best = inf;
                int bestV = -1;
                for (const auto& e : edges) {
                    if (e.directed) continue;
                    if (inTree[e.a] && !inTree[e.b] && e.cost < best) {
                        best = e.cost;
                        bestV = e.b;
                    }
                    if (inTree[e.b] && !inTree[e.a] && e.cost < best) {
                        best = e.cost;
                        bestV = e.a;
                    }
                }
                if (bestV < 0) break;
                inTree[bestV] = true;
                primCost += best;
                ++primEdges;
            }
        }
        auto forest = r.minimumSpanningForest();
        CHECK(forest.components == components);
        CHECK(forest.edgeIds.size() == primEdges);
        CHECK(near(forest.totalCost, primCost));
        CHECK(r.verify());
    }
}

static void testRouterJson() {
    CableRouter r;
    r.addNode("A");
    r.addNode("B");
    r.addNode("C");
    r.addEdge("A", "B", 2.5);
    r.addEdge("B", "C", 3, true);
    r.setNodeBlocked("C", true);
    (void)r.shortestPath("A", "B");
    auto restored = CableRouter::fromJson(r.toJson());
    CHECK(restored.nodeCount() == 3 && restored.edgeCount() == 2);
    CHECK(restored.isNodeBlocked("C"));
    CHECK(restored.verify());
    auto route = restored.shortestPath("A", "B");
    CHECK(route && near(route->totalCost, 2.5));
    // Dump/parse round-trip too.
    auto parsed = json::parse(r.toJson().dump());
    CHECK(parsed.ok);
    CHECK(CableRouter::fromJson(parsed.value).verify());
    // Tamper battery.
    auto bad = r.toJson();
    bad.set("format", json::Value("nope"));
    CHECK_THROWS(CableRouter::fromJson(bad));
    bad = r.toJson();
    bad.set("extra", json::Value(1));
    CHECK_THROWS(CableRouter::fromJson(bad));
    bad = r.toJson();
    bad.set("nextEdgeId", json::Value(2));  // not past edge id 2
    CHECK_THROWS(CableRouter::fromJson(bad));
    bad = r.toJson();
    {
        auto v = bad;
        auto& nodes = v.objectRef();
        for (auto& [k, val] : nodes)
            if (k == "nodes") std::swap(val.arrayRef()[0], val.arrayRef()[1]);
        CHECK_THROWS(CableRouter::fromJson(v));  // unsorted nodes
    }
    bad = r.toJson();
    {
        auto v = bad;
        for (auto& [k, val] : v.objectRef())
            if (k == "stats")
                for (auto& [sk, sv] : val.objectRef())
                    if (sk == "nodesAdded") sv = json::Value(99);
        CHECK_THROWS(CableRouter::fromJson(v));  // broken identity
    }
    bad = r.toJson();
    {
        auto v = bad;
        for (auto& [k, val] : v.objectRef())
            if (k == "edges")
                for (auto& [ek, ev] : val.arrayRef()[0].objectRef())
                    if (ek == "b") ev = json::Value("GHOST");
        CHECK_THROWS(CableRouter::fromJson(v));  // dangling endpoint
    }
}

// ---------------------------------------------------------------- Wavelet
static void testWaveletBasics() {
    WaveletTree empty({});
    CHECK(empty.empty() && empty.size() == 0 && empty.distinct() == 0);
    CHECK(!empty.min() && !empty.max());
    CHECK_THROWS(empty.countInRange(0, 0, 0, 255));
    CHECK_THROWS(empty.at(0));

    WaveletTree w({10, 200, 30, 200, 255, 0, 30, 128});
    CHECK(w.size() == 8 && w.distinct() == 6);
    CHECK(w.min() == 0u && w.max() == 255u);
    CHECK(w.at(3) == 200u);
    CHECK_THROWS(w.at(8));
    CHECK(w.countInRange(0, 7, 200, 255) == 3);
    CHECK(w.countInRange(0, 7, 0, 255) == 8);
    CHECK(w.countInRange(0, 7, 11, 29) == 0);     // gap in domain
    CHECK(w.countInRange(0, 7, 300, 400) == 0);   // above max
    CHECK(w.countValue(0, 7, 200) == 2);
    CHECK(w.countValue(0, 7, 201) == 0);
    CHECK(w.countLessThan(0, 7, 30) == 2);        // 10, 0
    CHECK(w.countLessThan(0, 7, 0) == 0);
    CHECK(w.countLessOrEqual(0, 7, 30) == 4);
    CHECK(w.kthSmallest(0, 7, 0) == 0u);
    CHECK(w.kthSmallest(0, 7, 7) == 255u);
    CHECK(w.kthSmallest(0, 7, 3) == 30u);         // sorted:0,10,30,30,...
    CHECK(w.quantileExact(0, 7, 0.0) == 0u);
    CHECK(w.quantileExact(0, 7, 1.0) == 255u);
    CHECK(w.quantileExact(0, 7, 0.5) == 30u);     // ceil(.5*8)-1 = 3
    CHECK_THROWS(w.countInRange(3, 2, 0, 9));     // l > r
    CHECK_THROWS(w.countInRange(0, 8, 0, 9));     // r OOB
    CHECK_THROWS(w.countInRange(0, 7, 9, 0));     // lo > hi
    CHECK_THROWS(w.kthSmallest(0, 7, 8));
    CHECK_THROWS(w.quantileExact(0, 7, -0.1));
    CHECK_THROWS(w.quantileExact(0, 7, 1.1));
    CHECK_THROWS(w.quantileExact(0, 7,
                                 std::numeric_limits<double>::quiet_NaN()));
    CHECK(w.stats().rejected >= 7);
    CHECK(w.explain().find("exact") != std::string::npos);

    WaveletTree one({42});
    CHECK(one.kthSmallest(0, 0, 0) == 42u);
    CHECK(one.countInRange(0, 0, 42, 42) == 1);
    WaveletTree same({7, 7, 7, 7});
    CHECK(same.distinct() == 1 && same.kthSmallest(1, 2, 1) == 7u);
    CHECK(same.countLessThan(0, 3, 7) == 0);
    // Full uint32 extremes.
    WaveletTree ext({0u, 4294967295u, 2147483648u});
    CHECK(ext.kthSmallest(0, 2, 2) == 4294967295u);
    CHECK(ext.countInRange(0, 2, 2147483648u, 4294967295u) == 2);
}

static void testWaveletRandom() {
    Lcg rng{777};
    for (int trial = 0; trial < 30; ++trial) {
        const std::size_t n = 1 + rng.below(300);
        std::vector<std::uint32_t> vals(n);
        const std::uint32_t domain = trial % 3 == 0 ? 4 : 256;
        for (auto& v : vals) v = rng.below(domain);
        WaveletTree w(vals);
        for (int q = 0; q < 200; ++q) {
            std::size_t l = rng.below(static_cast<std::uint32_t>(n));
            std::size_t r = rng.below(static_cast<std::uint32_t>(n));
            if (l > r) std::swap(l, r);
            std::vector<std::uint32_t> slice(vals.begin() + l,
                                             vals.begin() + r + 1);
            std::sort(slice.begin(), slice.end());
            const std::uint32_t lo = rng.below(domain + 10);
            const std::uint32_t hi = lo + rng.below(domain);
            const auto expect = static_cast<std::uint64_t>(
                std::count_if(slice.begin(), slice.end(),
                              [&](std::uint32_t v) {
                                  return v >= lo && v <= hi;
                              }));
            CHECK(w.countInRange(l, r, lo, hi) == expect);
            const std::size_t k = rng.below(
                static_cast<std::uint32_t>(slice.size()));
            CHECK(w.kthSmallest(l, r, k) == slice[k]);
            const double qq = rng.below(101) / 100.0;
            std::size_t rank = 0;
            if (qq > 0)
                rank = static_cast<std::size_t>(
                           std::ceil(qq * slice.size())) -
                       1;
            CHECK(w.quantileExact(l, r, qq) == slice[rank]);
            CHECK(w.countLessThan(l, r, lo) ==
                  static_cast<std::uint64_t>(std::count_if(
                      slice.begin(), slice.end(),
                      [&](std::uint32_t v) { return v < lo; })));
        }
        // Whole-range partition identity.
        CHECK(w.countLessThan(0, n - 1, 128) +
                  w.countInRange(0, n - 1, 128, 4294967295u) ==
              n);
    }
}

static void testWaveletJson() {
    WaveletTree w({5, 1, 4294967295u, 5});
    (void)w.countValue(0, 3, 5);
    auto restored = WaveletTree::fromJson(w.toJson());
    CHECK(restored.values() == w.values());
    CHECK(restored.kthSmallest(0, 3, 3) == 4294967295u);
    auto parsed = json::parse(w.toJson().dump());
    CHECK(parsed.ok && WaveletTree::fromJson(parsed.value).size() == 4);
    auto bad = w.toJson();
    bad.set("format", json::Value("x"));
    CHECK_THROWS(WaveletTree::fromJson(bad));
    bad = w.toJson();
    bad.set("extra", json::Value(1));
    CHECK_THROWS(WaveletTree::fromJson(bad));
    bad = w.toJson();
    for (auto& [k, val] : bad.objectRef())
        if (k == "values") val.arrayRef()[0] = json::Value(-1);
    CHECK_THROWS(WaveletTree::fromJson(bad));
    bad = w.toJson();
    for (auto& [k, val] : bad.objectRef())
        if (k == "values") val.arrayRef()[0] = json::Value(1.5);
    CHECK_THROWS(WaveletTree::fromJson(bad));
    bad = w.toJson();
    for (auto& [k, val] : bad.objectRef())
        if (k == "values") val.arrayRef()[0] = json::Value(4294967296.0);
    CHECK_THROWS(WaveletTree::fromJson(bad));
}

// ---------------------------------------------------------------- Index
static void testIndexBasics() {
    OrderedIndex idx;
    CHECK(idx.empty() && idx.size() == 0 && idx.maxLevel() == 0);
    CHECK(!idx.first() && !idx.last() && !idx.select(0));
    CHECK(!idx.get("a") && !idx.erase("a"));
    CHECK(idx.rank("a") == 0);
    CHECK(idx.upsert("cue.010", 10));
    CHECK(idx.upsert("cue.002", 2));
    CHECK(idx.upsert("cue.030", 30));
    CHECK(!idx.upsert("cue.010", 11));  // update
    CHECK(idx.size() == 3 && idx.get("cue.010") == 11);
    CHECK(idx.contains("cue.002") && !idx.contains("cue.003"));
    CHECK(idx.first()->first == "cue.002");
    CHECK(idx.last()->first == "cue.030");
    CHECK(idx.rank("cue.002") == 0 && idx.rank("cue.010") == 1);
    CHECK(idx.rank("cue.020") == 2);  // insertion position
    CHECK(idx.rank("zzz") == 3);
    CHECK(idx.select(1)->first == "cue.010");
    CHECK(!idx.select(3));
    CHECK(idx.floor("cue.020")->first == "cue.010");
    CHECK(idx.ceil("cue.020")->first == "cue.030");
    CHECK(idx.floor("cue.010")->first == "cue.010");
    CHECK(!idx.floor("aaa"));
    CHECK(!idx.ceil("zzz"));
    CHECK(idx.countInRange("cue.002", "cue.010") == 2);
    CHECK(idx.countInRange("cue.003", "cue.009") == 0);
    auto part = idx.range("cue.000", "cue.999", 2);
    CHECK(part.size() == 2 && part[0].first == "cue.002");
    CHECK(idx.countInRange("cue.000", "cue.999") == 3);  // truncation visible
    CHECK_THROWS(idx.range("b", "a", 1));
    CHECK_THROWS(idx.range("a", "b", 0));
    CHECK_THROWS(idx.countInRange("b", "a"));
    CHECK_THROWS(idx.upsert("", 1));
    CHECK_THROWS(idx.upsert(std::string(129, 'k'), 1));
    CHECK_THROWS(idx.upsert("ok", OrderedIndex::kMaxAbsValue + 1));
    CHECK(idx.upsert("neg", -OrderedIndex::kMaxAbsValue));
    CHECK(idx.erase("neg"));
    CHECK(idx.levelOf("cue.010").has_value());
    CHECK(!idx.levelOf("nope"));
    CHECK(idx.verify());
    CHECK(idx.erase("cue.010") && !idx.erase("cue.010"));
    CHECK(idx.size() == 2 && idx.verify());
    CHECK(idx.select(1)->first == "cue.030");
    idx.clear();
    CHECK(idx.empty() && idx.verify() && !idx.first());
    CHECK(idx.upsert("again", 1) && idx.verify());
    CHECK(idx.explain().find("deterministic") != std::string::npos);
    CHECK_THROWS(OrderedIndex(OrderedIndex::kMaxSeed + 1));

    // Determinism: insert order does not change structure.
    OrderedIndex a(42), b(42);
    std::vector<std::string> keys;
    for (int i = 0; i < 200; ++i) keys.push_back("k" + std::to_string(i));
    for (const auto& k : keys) a.upsert(k, 1);
    for (auto it = keys.rbegin(); it != keys.rend(); ++it) b.upsert(*it, 1);
    CHECK(a.maxLevel() == b.maxLevel());
    for (const auto& k : keys) CHECK(a.levelOf(k) == b.levelOf(k));
    CHECK(a.entries() == b.entries());
    // Move semantics.
    OrderedIndex moved(std::move(a));
    CHECK(moved.size() == 200 && moved.verify());
    OrderedIndex assigned;
    assigned = std::move(moved);
    CHECK(assigned.size() == 200 && assigned.verify());
}

static void testIndexRandom() {
    Lcg rng{4242};
    OrderedIndex idx(7);
    std::map<std::string, std::int64_t> model;
    for (int step = 0; step < 20000; ++step) {
        const std::string key =
            "key." + std::to_string(rng.below(2000));
        switch (rng.below(4)) {
            case 0:
            case 1: {
                const auto v = static_cast<std::int64_t>(rng.below(100000));
                const bool isNew = model.count(key) == 0;
                CHECK(idx.upsert(key, v) == isNew);
                model[key] = v;
                break;
            }
            case 2: {
                const bool existed = model.erase(key) > 0;
                CHECK(idx.erase(key) == existed);
                break;
            }
            default: {
                auto got = idx.get(key);
                auto it = model.find(key);
                CHECK(got.has_value() == (it != model.end()));
                if (got && it != model.end()) CHECK(*got == it->second);
                CHECK(idx.rank(key) ==
                      static_cast<std::size_t>(
                          std::distance(model.begin(),
                                        model.lower_bound(key))));
                break;
            }
        }
        if (step % 2000 == 1999) {
            CHECK(idx.size() == model.size());
            CHECK(idx.verify());
            std::size_t pos = 0;
            for (const auto& [k, v] : model) {
                auto sel = idx.select(pos);
                CHECK(sel && sel->first == k && sel->second == v);
                CHECK(idx.rank(k) == pos);
                ++pos;
            }
            CHECK(!idx.select(pos));
        }
    }
    CHECK(idx.verify());
    // Range queries vs model.
    for (int q = 0; q < 200; ++q) {
        std::string lo = "key." + std::to_string(rng.below(2000));
        std::string hi = "key." + std::to_string(rng.below(2000));
        if (lo > hi) std::swap(lo, hi);
        std::size_t expect = 0;
        for (const auto& [k, v] : model) {
            (void)v;
            if (k >= lo && k <= hi) ++expect;
        }
        CHECK(idx.countInRange(lo, hi) == expect);
        auto got = idx.range(lo, hi, 100000);
        CHECK(got.size() == expect);
        for (std::size_t i = 1; i < got.size(); ++i)
            CHECK(got[i - 1].first < got[i].first);
    }
    // Erase everything in random order; spans must stay exact.
    std::vector<std::string> keys;
    for (const auto& [k, v] : model) {
        (void)v;
        keys.push_back(k);
    }
    for (std::size_t i = keys.size(); i > 1; --i)
        std::swap(keys[i - 1], keys[rng.below(static_cast<std::uint32_t>(i))]);
    for (const auto& k : keys) CHECK(idx.erase(k));
    CHECK(idx.empty() && idx.verify() && idx.maxLevel() == 0);
}

static void testIndexJson() {
    OrderedIndex idx(99);
    idx.upsert("b", -5);
    idx.upsert("a", 9000000000000000LL);
    idx.upsert("c", 3);
    (void)idx.get("a");
    auto restored = OrderedIndex::fromJson(idx.toJson());
    CHECK(restored.entries() == idx.entries());
    CHECK(restored.seed() == 99);
    CHECK(restored.verify());
    for (const auto& [k, v] : idx.entries()) {
        (void)v;
        CHECK(restored.levelOf(k) == idx.levelOf(k));
    }
    auto parsed = json::parse(idx.toJson().dump());
    CHECK(parsed.ok && OrderedIndex::fromJson(parsed.value).verify());
    auto bad = idx.toJson();
    bad.set("format", json::Value("x"));
    CHECK_THROWS(OrderedIndex::fromJson(bad));
    bad = idx.toJson();
    bad.set("extra", json::Value(1));
    CHECK_THROWS(OrderedIndex::fromJson(bad));
    bad = idx.toJson();
    for (auto& [k, val] : bad.objectRef())
        if (k == "entries")
            std::swap(val.arrayRef()[0], val.arrayRef()[1]);
    CHECK_THROWS(OrderedIndex::fromJson(bad));  // unsorted
    bad = idx.toJson();
    for (auto& [k, val] : bad.objectRef())
        if (k == "entries")
            for (auto& [ek, ev] : val.arrayRef()[0].objectRef())
                if (ek == "value") ev = json::Value(1.5);
    CHECK_THROWS(OrderedIndex::fromJson(bad));
    bad = idx.toJson();
    for (auto& [k, val] : bad.objectRef())
        if (k == "stats")
            for (auto& [sk, sv] : val.objectRef())
                if (sk == "inserts") sv = json::Value(50);
    CHECK_THROWS(OrderedIndex::fromJson(bad));  // identity broken
}

// ---------------------------------------------------------------- Perf
static void testPerf() {
    const auto t0 = std::chrono::steady_clock::now();
    // Router: 20k nodes chain + shortcuts, Dijkstra + forest.
    {
        CableRouter r;
        const int n = 20000;
        for (int i = 0; i < n; ++i) r.addNode("n" + std::to_string(i));
        Lcg rng{9};
        for (int i = 0; i + 1 < n; ++i)
            r.addEdge("n" + std::to_string(i), "n" + std::to_string(i + 1),
                      1 + rng.below(10));
        for (int i = 0; i < 60000; ++i) {
            const int a = static_cast<int>(rng.below(n));
            const int b = static_cast<int>(rng.below(n));
            if (a != b)
                r.addEdge("n" + std::to_string(a), "n" + std::to_string(b),
                          1 + rng.below(100));
        }
        auto route = r.shortestPath("n0", "n19999");
        CHECK(route.has_value());
        auto forest = r.minimumSpanningForest();
        CHECK(forest.components == 1);
        CHECK(forest.edgeIds.size() == static_cast<std::size_t>(n - 1));
        auto ks = r.kShortestPaths("n0", "n50", 5);
        CHECK(ks.size() == 5);
    }
    // Wavelet: 500k values, 100k exact queries.
    {
        Lcg rng{11};
        std::vector<std::uint32_t> vals(500000);
        for (auto& v : vals) v = rng.below(256);
        WaveletTree w(vals);
        std::uint64_t acc = 0;
        for (int i = 0; i < 100000; ++i) {
            const std::size_t l = rng.below(400000);
            acc += w.countInRange(l, l + 99999, 100, 200);
            acc += w.kthSmallest(l, l + 99999, 50000);
        }
        CHECK(acc > 0);
    }
    // Index: 200k inserts + rank/select/get sweep.
    {
        OrderedIndex idx;
        for (int i = 0; i < 200000; ++i)
            idx.upsert("preset." + std::to_string(i * 7919 % 200000), i);
        CHECK(idx.size() == 200000);
        std::uint64_t acc = 0;
        for (int i = 0; i < 50000; ++i) {
            acc += idx.rank("preset." + std::to_string(i * 3));
            auto sel = idx.select(static_cast<std::size_t>(i * 4));
            if (sel) acc += sel->second > 0 ? 1 : 0;
        }
        CHECK(acc > 0);
        CHECK(idx.verify());
    }
    const double secs = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
    std::cout << "perf smoke: " << secs << " s\n";
    CHECK(secs < 10.0);
}

int main() {
    testRouterBasics();
    testRouterRandom();
    testRouterJson();
    testWaveletBasics();
    testWaveletRandom();
    testWaveletJson();
    testIndexBasics();
    testIndexRandom();
    testIndexJson();
    testPerf();
    std::cout << "core17: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
