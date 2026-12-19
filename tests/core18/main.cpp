// LUMEN core18 tests: roaring bitmap, max flow, convex hull.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core18/*.cpp tests/core18/main.cpp -o build/tmp/core18_tests
//   build/tmp/core18_tests
#include <iterator>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "lumen/core18/convex_hull.hpp"
#include "lumen/core18/max_flow.hpp"
#include "lumen/core18/roaring_bitmap.hpp"

using namespace lumen::core18;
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
    return std::abs(a - b) <= eps * std::max({1.0, std::abs(a), std::abs(b)});
}
struct Lcg {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(s >> 33);
    }
    std::uint32_t below(std::uint32_t n) { return next() % n; }
};

// ------------------------------------------------------------- Roaring
static void testRoaringBasics() {
    RoaringBitmap b;
    CHECK(b.empty() && b.cardinality() == 0);
    CHECK(!b.min() && !b.max() && !b.select(0));
    CHECK(b.add(5) && b.add(1) && b.add(70000));
    CHECK(!b.add(5));  // duplicate reported, not an error
    CHECK(b.cardinality() == 3 && b.contains(70000) && !b.contains(6));
    CHECK(b.min() == 1 && b.max() == 70000);
    CHECK(b.values() == (std::vector<std::uint32_t>{1, 5, 70000}));
    CHECK(b.rankLessThan(5) == 1 && b.rankAtMost(5) == 2);
    CHECK(b.rankLessThan(0) == 0 && b.rankAtMost(0xFFFFFFFFu) == 3);
    CHECK(b.select(0) == 1 && b.select(2) == 70000 && !b.select(3));
    CHECK(b.remove(5) && !b.remove(5));
    CHECK(b.values() == (std::vector<std::uint32_t>{1, 70000}));
    CHECK(b.verify());
    CHECK(b.explain().find("exact") != std::string::npos);

    // Ranges across chunk boundary, canonical container switch.
    RoaringBitmap r;
    CHECK(r.addRange(65530, 65545) == 16);
    CHECK(r.addRange(65535, 65540) == 0);  // already present
    CHECK(r.countInRange(65530, 65545) == 16);
    CHECK(r.valuesInRange(0, 0xFFFFFFFFu, 4).size() == 4);  // truncates visibly
    CHECK_THROWS(r.addRange(10, 9));
    CHECK_THROWS(r.valuesInRange(0, 10, 0));
    CHECK(r.removeRange(65535, 65536) == 2);
    CHECK(r.cardinality() == 14 && r.verify());

    RoaringBitmap dense;
    dense.addRange(0, 4999);  // > 4096 in chunk 0 -> bitmap container
    CHECK(dense.bitmapContainerCount() == 1);
    CHECK(dense.arrayContainerCount() == 0);
    CHECK(dense.byteSize() == 4 + 8192);
    CHECK(dense.select(4999) == 4999);
    dense.removeRange(0, 999);  // back to 4000 -> array container again
    CHECK(dense.arrayContainerCount() == 1 && dense.bitmapContainerCount() == 0);
    CHECK(dense.verify());
}

static void testRoaringAlgebraAndRandom() {
    Lcg rng{42};
    std::set<std::uint32_t> sa, sb;
    RoaringBitmap a, b;
    for (int i = 0; i < 3000; ++i) {
        const std::uint32_t v = rng.below(200000);
        a.add(v);
        sa.insert(v);
        const std::uint32_t w = rng.below(200000);
        b.add(w);
        sb.insert(w);
    }
    auto toVec = [](const std::set<std::uint32_t>& s) {
        return std::vector<std::uint32_t>(s.begin(), s.end());
    };
    CHECK(a.values() == toVec(sa));
    std::set<std::uint32_t> su = sa, si, sd, sx;
    su.insert(sb.begin(), sb.end());
    std::set_intersection(sa.begin(), sa.end(), sb.begin(), sb.end(),
                          std::inserter(si, si.begin()));
    std::set_difference(sa.begin(), sa.end(), sb.begin(), sb.end(),
                        std::inserter(sd, sd.begin()));
    std::set_symmetric_difference(sa.begin(), sa.end(), sb.begin(), sb.end(),
                                  std::inserter(sx, sx.begin()));
    CHECK(a.unite(b).values() == toVec(su));
    CHECK(a.intersect(b).values() == toVec(si));
    CHECK(a.difference(b).values() == toVec(sd));
    CHECK(a.symmetricDifference(b).values() == toVec(sx));
    CHECK(a.intersect(b).isSubsetOf(a));
    CHECK(a.equals(a) && !a.equals(b));
    const auto j = a.jaccard(b);
    CHECK(j && j->intersection == si.size() && j->unionSize == su.size());
    CHECK(near(j->ratio(),
               static_cast<double>(si.size()) / static_cast<double>(su.size())));
    RoaringBitmap empty1, empty2;
    CHECK(!empty1.jaccard(empty2));  // undefined, not 1
    CHECK(empty1.jaccard(a)->ratio() == 0.0);
    // Rank/select inverses on random members.
    for (std::uint32_t v : sa) {
        const std::size_t rank = a.rankLessThan(v);
        CHECK(a.select(rank) == v);
        break;  // spot-check first; loop below covers many
    }
    for (std::size_t k = 0; k < a.cardinality(); k += 97)
        CHECK(a.rankLessThan(*a.select(k)) == k);
    CHECK(a.verify() && a.unite(b).verify());
    a.clear();
    CHECK(a.empty() && a.verify());
}

static void testRoaringJson() {
    RoaringBitmap b;
    b.addRange(0, 5000);  // bitmap container
    b.add(100000);
    b.remove(7);
    const auto v = b.toJson();
    auto back = RoaringBitmap::fromJson(v);
    CHECK(back.equals(b) && back.verify());
    CHECK(back.toJson().dump() == v.dump());
    // Tamper: unknown key, non-canonical bitmap, broken stats.
    auto bad = v;
    bad.set("extra", json::Value(1));
    CHECK_THROWS(RoaringBitmap::fromJson(bad));
    auto bad2 = json::parse(
        R"({"format":"lumen-core18-roaring/1","containers":[{"high":0,"kind":"array","values":[3,3]}],"stats":{"adds":2,"removes":0,"cleared":0,"lookups":0,"rejected":0}})");
    CHECK(bad2.ok);
    CHECK_THROWS(RoaringBitmap::fromJson(bad2.value));
    auto bad3 = json::parse(
        R"({"format":"lumen-core18-roaring/1","containers":[{"high":0,"kind":"array","values":[3]}],"stats":{"adds":5,"removes":0,"cleared":0,"lookups":0,"rejected":0}})");
    CHECK_THROWS(RoaringBitmap::fromJson(bad3.value));
    // Materialisation cap refuses instead of truncating.
    RoaringBitmap big;
    big.addRange(0, 1000000);  // 1,000,001 values
    CHECK_THROWS(big.values());
    CHECK(big.valuesInRange(0, 2000000, 3).size() == 3);
}

// ------------------------------------------------------------- MaxFlow
static void testFlowBasics() {
    MaxFlow mf;
    for (const char* n : {"FOH", "A", "B", "STAGE", "ISO"}) mf.addNode(n);
    CHECK_THROWS(mf.addNode("FOH"));
    CHECK_THROWS(mf.addNode(""));
    CHECK_THROWS(mf.addEdge("FOH", "FOH", 1));
    CHECK_THROWS(mf.addEdge("FOH", "NOPE", 1));
    CHECK_THROWS(mf.addEdge("FOH", "A", 0));
    CHECK_THROWS(mf.addEdge("FOH", "A", -5));
    // Classic: FOH->A 10, FOH->B 10, A->B 2, A->STAGE 8, B->STAGE 10.
    mf.addEdge("FOH", "A", 10);
    mf.addEdge("FOH", "B", 10);
    mf.addEdge("A", "B", 2);
    mf.addEdge("A", "STAGE", 8);
    const auto last = mf.addEdge("B", "STAGE", 10);
    const auto r = mf.maxFlow("FOH", "STAGE");
    CHECK(r.value == 18 && r.complete);
    CHECK(r.cutCapacity == 18);
    CHECK(mf.verifyResult("FOH", "STAGE", r));
    // Unreachable: exact 0 with a cut, not an error.
    const auto r0 = mf.maxFlow("FOH", "ISO");
    CHECK(r0.value == 0 && r0.complete && r0.cutCapacity == 0);
    CHECK(mf.verifyResult("FOH", "ISO", r0));
    CHECK_THROWS(mf.maxFlow("FOH", "FOH"));
    CHECK_THROWS(mf.maxFlow("FOH", "NOPE"));
    // Limited: partial flow claims no cut; limit == max completes.
    const auto rl = mf.maxFlowLimited("FOH", "STAGE", 5);
    CHECK(rl.value == 5 && !rl.complete && !rl.cutCapacity);
    CHECK(mf.verifyResult("FOH", "STAGE", rl));
    const auto rEq = mf.maxFlowLimited("FOH", "STAGE", 18);
    CHECK(rEq.value == 18 && rEq.complete && rEq.cutCapacity == 18);
    CHECK_THROWS(mf.maxFlowLimited("FOH", "STAGE", 0));
    // Blocked edge what-if: kill B->STAGE, flow drops to 8.
    mf.setEdgeBlocked(last, true);
    const auto rb = mf.maxFlow("FOH", "STAGE");
    CHECK(rb.value == 8 && mf.verifyResult("FOH", "STAGE", rb));
    mf.setEdgeBlocked(last, false);
    // Blocked intermediate node; blocked source throws.
    mf.setNodeBlocked("B", true);
    CHECK(mf.maxFlow("FOH", "STAGE").value == 8);
    mf.setNodeBlocked("B", false);
    mf.setNodeBlocked("FOH", true);
    CHECK_THROWS(mf.maxFlow("FOH", "STAGE"));
    mf.setNodeBlocked("FOH", false);
    // Tampered result fails verification.
    auto fake = r;
    fake.value = 19;
    CHECK(!mf.verifyResult("FOH", "STAGE", fake));
    fake = r;
    fake.edgeFlows[0].second += 1;
    CHECK(!mf.verifyResult("FOH", "STAGE", fake));
    // removeNode refuses while edges touch it.
    CHECK_THROWS(mf.removeNode("A"));
    mf.removeNode("ISO");
    CHECK(!mf.hasNode("ISO"));
    CHECK(mf.explain().find("transmits") != std::string::npos);
}

// Brute-force min cut over subsets for small random graphs.
static void testFlowRandomVsBruteForce() {
    Lcg rng{7};
    for (int trial = 0; trial < 60; ++trial) {
        const int n = 6;
        MaxFlow mf;
        for (int i = 0; i < n; ++i) mf.addNode("n" + std::to_string(i));
        struct E { int u, v; long long c; };
        std::vector<E> edges;
        for (int i = 0; i < 14; ++i) {
            const int u = static_cast<int>(rng.below(n));
            const int v = static_cast<int>(rng.below(n));
            if (u == v) continue;
            const long long c = 1 + rng.below(20);
            mf.addEdge("n" + std::to_string(u), "n" + std::to_string(v), c);
            edges.push_back({u, v, c});
        }
        const auto r = mf.maxFlow("n0", "n5");
        long long bestCut = std::numeric_limits<long long>::max();
        for (int mask = 0; mask < (1 << n); ++mask) {
            if (!(mask & 1) || (mask & (1 << 5))) continue;
            long long cut = 0;
            for (const auto& e : edges)
                if ((mask >> e.u & 1) && !(mask >> e.v & 1)) cut += e.c;
            bestCut = std::min(bestCut, cut);
        }
        CHECK(r.value == bestCut);
        CHECK(mf.verifyResult("n0", "n5", r));
    }
    // Deep chain: iterative DFS must not blow the stack.
    MaxFlow chain;
    const int depth = 20000;
    for (int i = 0; i <= depth; ++i) chain.addNode("c" + std::to_string(i));
    for (int i = 0; i < depth; ++i)
        chain.addEdge("c" + std::to_string(i), "c" + std::to_string(i + 1),
                      3);
    CHECK(chain.maxFlow("c0", "c" + std::to_string(depth)).value == 3);
}

static void testFlowJson() {
    MaxFlow mf;
    mf.addNode("A");
    mf.addNode("B");
    const auto e = mf.addEdge("A", "B", 42);
    mf.setEdgeBlocked(e, true);
    const auto v = mf.toJson();
    auto back = MaxFlow::fromJson(v);
    CHECK(back.nodeIds() == mf.nodeIds());
    CHECK(back.edges().size() == 1 && back.edges()[0].blocked);
    CHECK(back.toJson().dump() == v.dump());
    // Ids never reused after restore.
    CHECK(back.addEdge("B", "A", 1) > e);
    auto bad = json::parse(
        R"({"format":"lumen-core18-maxflow/1","nodes":[{"id":"A","blocked":false}],"edges":[{"id":1,"from":"A","to":"ZZZ","capacity":1,"blocked":false}],"nextEdgeId":2,"stats":{"nodesAdded":1,"nodesRemoved":0,"edgesAdded":1,"edgesRemoved":0,"queries":0,"rejected":0}})");
    CHECK(bad.ok);
    CHECK_THROWS(MaxFlow::fromJson(bad.value));
    auto bad2 = v;
    bad2.set("nextEdgeId", json::Value(1));
    CHECK_THROWS(MaxFlow::fromJson(bad2));
}

// ------------------------------------------------------------- Hull
static void testHullBasics() {
    ConvexHull empty;
    CHECK(empty.vertices().empty() && empty.area() == 0);
    CHECK(!empty.diameter() && !empty.minAreaRectangle());
    CHECK(empty.locate({0, 0}) == PointLocation::Outside);
    CHECK(empty.verify());

    ConvexHull one({{3, 4}, {3, 4}});
    CHECK(one.uniqueCount() == 1 && one.stats().duplicates == 1);
    CHECK(one.diameter()->distance == 0);
    CHECK(one.locate({3, 4}) == PointLocation::OnBoundary);
    CHECK(one.locate({3, 5}) == PointLocation::Outside);
    CHECK(one.centroid() == Point2({3, 4}));

    // All collinear: segment endpoints, collinear middles excluded.
    ConvexHull seg({{0, 0}, {2, 0}, {5, 0}, {3, 0}});
    CHECK(seg.vertices().size() == 2);
    CHECK(seg.area() == 0 && near(seg.perimeter(), 10));
    CHECK(near(seg.diameter()->distance, 5));
    CHECK(seg.locate({2, 0}) == PointLocation::OnBoundary);
    CHECK(seg.locate({6, 0}) == PointLocation::Outside);
    CHECK(seg.locate({2, 1}) == PointLocation::Outside);
    const auto segRect = seg.minAreaRectangle();
    CHECK(segRect && near(segRect->width, 5) && segRect->height == 0);

    // Square with interior + edge-collinear points.
    ConvexHull sq({{0, 0}, {10, 0}, {10, 10}, {0, 10}, {5, 5}, {5, 0}, {0, 5}});
    CHECK(sq.vertices().size() == 4);  // collinear edge points excluded
    CHECK(sq.vertices()[0] == Point2({0, 0}));  // lex smallest, CCW
    CHECK(near(sq.area(), 100) && near(sq.perimeter(), 40));
    CHECK(near(sq.diameter()->distance, std::sqrt(200.0)));
    CHECK(sq.centroid() && near(sq.centroid()->x, 5) && near(sq.centroid()->y, 5));
    CHECK(sq.locate({5, 5}) == PointLocation::Inside);
    CHECK(sq.locate({0, 5}) == PointLocation::OnBoundary);
    CHECK(sq.locate({10, 10}) == PointLocation::OnBoundary);
    CHECK(sq.locate({-1, 5}) == PointLocation::Outside);
    CHECK(sq.contains({5, 5}) && !sq.contains({20, 5}));
    CHECK(near(sq.widthInDirection({1, 0}), 10));
    CHECK(near(sq.widthInDirection({1, 1}), std::sqrt(200.0)));
    CHECK_THROWS(sq.widthInDirection({0, 0}));
    const auto rect = sq.minAreaRectangle();
    CHECK(rect && near(rect->area(), 100));
    CHECK(sq.verify());
    CHECK_THROWS(ConvexHull({{0, 0}, {std::numeric_limits<double>::quiet_NaN(), 1}}));
    CHECK_THROWS(ConvexHull({{0, 0}, {2e6, 1}}));
    CHECK(sq.explain().find("collinear") != std::string::npos);
}

// Random cross-checks: diameter & min-area rect vs brute force,
// locate vs half-plane test, rect corners contain all points.
static void testHullRandom() {
    Lcg rng{99};
    for (int trial = 0; trial < 40; ++trial) {
        std::vector<Point2> pts;
        for (int i = 0; i < 60; ++i)
            pts.push_back({static_cast<double>(rng.below(1000)) / 10.0,
                           static_cast<double>(rng.below(1000)) / 10.0});
        ConvexHull h(pts);
        CHECK(h.verify());
        double bruteD = 0;
        for (auto a : pts)
            for (auto b : pts)
                bruteD = std::max(bruteD, std::hypot(a.x - b.x, a.y - b.y));
        CHECK(near(h.diameter()->distance, bruteD, 1e-9));
        // Brute min-area rect over hull edge directions, all points.
        double bruteArea = std::numeric_limits<double>::max();
        const auto& v = h.vertices();
        for (std::size_t i = 0; i < v.size(); ++i) {
            const Point2 e{v[(i + 1) % v.size()].x - v[i].x,
                           v[(i + 1) % v.size()].y - v[i].y};
            const double len = std::hypot(e.x, e.y);
            const Point2 u{e.x / len, e.y / len}, w{-u.y, u.x};
            double loU = 1e18, hiU = -1e18, loW = 1e18, hiW = -1e18;
            for (auto p : pts) {
                loU = std::min(loU, p.x * u.x + p.y * u.y);
                hiU = std::max(hiU, p.x * u.x + p.y * u.y);
                loW = std::min(loW, p.x * w.x + p.y * w.y);
                hiW = std::max(hiW, p.x * w.x + p.y * w.y);
            }
            bruteArea = std::min(bruteArea, (hiU - loU) * (hiW - loW));
        }
        const auto rect = h.minAreaRectangle();
        CHECK(rect && near(rect->area(), bruteArea, 1e-7));
        // Every input point inside the rectangle (with fp slack).
        const Point2 w{-rect->axisU.y, rect->axisU.x};
        for (auto p : pts) {
            const double du = std::abs((p.x - rect->centre.x) * rect->axisU.x +
                                       (p.y - rect->centre.y) * rect->axisU.y);
            const double dw = std::abs((p.x - rect->centre.x) * w.x +
                                       (p.y - rect->centre.y) * w.y);
            CHECK(du <= rect->width / 2 + 1e-7);
            CHECK(dw <= rect->height / 2 + 1e-7);
        }
        CHECK(rect->corners().size() == 4);
    }
}

static void testHullJson() {
    ConvexHull h({{0.1, 0.2}, {10.5, 0}, {10, 10.25}, {0, 10}, {5, 5}, {5, 5}});
    const auto v = h.toJson();
    auto back = ConvexHull::fromJson(v);
    CHECK(back.vertices() == h.vertices());
    CHECK(back.uniqueCount() == h.uniqueCount());
    CHECK(back.stats().duplicates == 1);
    CHECK(back.toJson().dump() == v.dump());  // raw-bit round trip
    // Tampered hull indices refused.
    auto bad = v;
    json::Value::Array fakeHull;
    fakeHull.push_back(json::Value(0));
    bad.set("hull", json::Value(std::move(fakeHull)));
    CHECK_THROWS(ConvexHull::fromJson(bad));
    auto bad2 = v;
    bad2.set("extra", json::Value(1));
    CHECK_THROWS(ConvexHull::fromJson(bad2));
}

int main() {
    testRoaringBasics();
    testRoaringAlgebraAndRandom();
    testRoaringJson();
    testFlowBasics();
    testFlowRandomVsBruteForce();
    testFlowJson();
    testHullBasics();
    testHullRandom();
    testHullJson();
    std::cout << "core18: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
