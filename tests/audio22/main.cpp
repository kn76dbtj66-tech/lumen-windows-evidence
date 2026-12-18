// LUMEN audio22 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio22/*.cpp
//       tests/audio22/main.cpp -o /tmp/audio22_tests
#include "lumen/audio22/audio22.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <numeric>
#include <set>
#include <vector>
using namespace lumen::audio22;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 20261217;
static double uni() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 16777216.0;
}
static bool hasIntent(const Session22Report& r, const char* kind) {
    for (const auto& i : r.intents)
        if (i.kind == kind && i.previewOnly) return true;
    return false;
}
static bool monotoneHistory(const MetaResult22& r) {
    for (std::size_t i = 1; i < r.history.size(); ++i)
        if (r.history[i] > r.history[i - 1] + 1e-12) return false;
    return true;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();

    // ---- Benchmarks ---------------------------------------------------------
    CHECK(near(sphere22({3, 4}), 25, 1e-12), "sphere");
    CHECK(near(rosenbrock22({1, 1}), 0, 1e-12), "rosenbrock min");
    CHECK(near(rosenbrock22({0, 0}), 1, 1e-12), "rosenbrock origin");
    CHECK(near(rastrigin22({0, 0, 0}), 0, 1e-9), "rastrigin min");
    CHECK(near(rastrigin22({1, 0}), 1, 1e-9), "rastrigin lattice");
    CHECK(near(ackley22({0, 0}), 0, 1e-9), "ackley min");
    CHECK(ackley22({1, 1}) > 2 && ackley22({1, 1}) < 5, "ackley value");
    CHECK(std::isnan(sphere22({})), "sphere empty nan");

    // ---- Metaheuristics -------------------------------------------------------
    {
        Box22 box{{-5, -5, -5}, {5, 5, 5}};
        auto ga = genetic22(sphere22, box, 40, 120, 7);
        CHECK(ga.valid && ga.bestF < 1e-3, "GA sphere converges");
        CHECK(monotoneHistory(ga), "GA history monotone");
        CHECK(ga.evals == 40 + 120 * (40 - 2), "GA evals counted");
        auto ga2 = genetic22(sphere22, box, 40, 120, 7);
        CHECK(ga.bestF == ga2.bestF && ga.bestX == ga2.bestX, "GA deterministic");
        auto de = diffEvolution22(rastrigin22, {{-5.12, -5.12}, {5.12, 5.12}},
                                  30, 150, 3);
        CHECK(de.valid && de.bestF < 0.05, "DE rastrigin near global");
        CHECK(monotoneHistory(de), "DE history monotone");
        auto pso = particleSwarm22(sphere22, box, 30, 120, 5);
        CHECK(pso.valid && pso.bestF < 1e-4, "PSO sphere converges");
        auto sa = simulatedAnnealing22(sphere22, {{-3, -3}, {3, 3}}, 8000, 9);
        CHECK(sa.valid && sa.bestF < 1e-3, "SA sphere converges");
        auto cma = cmaEs22(sphere22, box, 0, 80, 11);
        CHECK(cma.valid && cma.bestF < 1e-6, "CMA sphere converges");
        auto cmaR = cmaEs22(rosenbrock22, {{-2, -2}, {2, 2}}, 0, 200, 13);
        CHECK(cmaR.valid && cmaR.bestF < 1e-3, "CMA rosenbrock converges");
        CHECK(near(cmaR.bestX[0], 1.0, 0.05) && near(cmaR.bestX[1], 1.0, 0.1),
              "CMA rosenbrock location");
        // Shifted optimum off-centre, recovered by DE.
        auto shifted = [](const Vec22& x) {
            return (x[0] - 1.7) * (x[0] - 1.7) + 3 * (x[1] + 2.2) * (x[1] + 2.2);
        };
        auto deS = diffEvolution22(shifted, {{-5, -5}, {5, 5}}, 24, 100, 17);
        CHECK(near(deS.bestX[0], 1.7, 1e-3) && near(deS.bestX[1], -2.2, 1e-3),
              "DE shifted optimum");
        // Invalid inputs.
        CHECK(!genetic22(sphere22, {{5}, {5}}).valid, "GA bad box invalid");
        CHECK(!diffEvolution22(sphere22, box, 2, 10).valid, "DE small pop invalid");
        CHECK(!particleSwarm22(sphere22, box, 1, 10).valid, "PSO small invalid");
        CHECK(!simulatedAnnealing22(sphere22, box, 0).valid, "SA zero iters invalid");
        CHECK(!cmaEs22(sphere22, {{0, 0}, {1}}).valid, "CMA ragged box invalid");
        auto nanObj = [](const Vec22&) {
            return std::numeric_limits<double>::quiet_NaN();
        };
        CHECK(!diffEvolution22(nanObj, box, 10, 5).valid, "DE NaN objective invalid");
        CHECK(metaJson22(de).find("differential-evolution") != std::string::npos,
              "meta json method");
        CHECK(metaExplain22(de).find("preview") != std::string::npos, "meta explain");
    }

    // ---- GF(256) ---------------------------------------------------------------
    {
        CHECK(gfMul22(0, 53) == 0 && gfMul22(1, 53) == 53, "gf mul identity");
        bool invOk = true, divOk = true, powOk = true;
        for (int a = 1; a < 256; ++a) {
            if (gfMul22(std::uint8_t(a), gfInv22(std::uint8_t(a))) != 1) invOk = false;
            if (gfDiv22(gfMul22(std::uint8_t(a), 37), 37) != a) divOk = false;
        }
        for (int e = 0; e < 255; ++e)
            if (gfPow22(2, e) == 1 && e != 0) powOk = false;  // 2 is primitive
        CHECK(invOk, "gf inverses");
        CHECK(divOk, "gf division");
        CHECK(powOk && gfPow22(2, 255) == 1, "gf generator order 255");
        CHECK(gfPow22(7, -1) == gfInv22(7), "gf negative pow");
        CHECK(gfInv22(0) == 0 && gfDiv22(5, 0) == 0, "gf zero guards");
    }

    // ---- Reed-Solomon --------------------------------------------------------------
    {
        Bytes22 data{0x48, 0x65, 0x6c, 0x6c, 0x6f, 0x20, 0x4c, 0x55,
                     0x4d, 0x45, 0x4e, 0x21, 0x00, 0xff, 0x42, 0x99};
        auto code = rsEncode22(data, 10);
        CHECK(code.size() == 26, "rs codeword length");
        CHECK(std::equal(data.begin(), data.end(), code.begin()), "rs systematic");
        CHECK(rsCheck22(code, 10), "rs check valid");
        auto clean = rsDecode22(code, 10);
        CHECK(clean.ok && clean.data == data && clean.errorsCorrected == 0,
              "rs clean decode");
        // 5 errors = nsym/2.
        Bytes22 damaged = code;
        for (int p : {0, 5, 11, 17, 25}) damaged[p] ^= 0xA5;
        CHECK(!rsCheck22(damaged, 10), "rs check detects damage");
        auto fixed = rsDecode22(damaged, 10);
        CHECK(fixed.ok && fixed.data == data && fixed.errorsCorrected == 5,
              "rs corrects 5 errors");
        // 10 erasures.
        std::vector<int> erasures{0, 1, 2, 3, 4, 20, 21, 22, 23, 24};
        Bytes22 erased = code;
        for (int p : erasures) erased[p] = 0;
        auto fixedE = rsDecode22(erased, 10, erasures);
        CHECK(fixedE.ok && fixedE.data == data && fixedE.erasures == 10,
              "rs corrects 10 erasures");
        // Mixed: 3 errors + 4 erasures (2*3+4 = 10).
        Bytes22 mixed = code;
        for (int p : {2, 9, 15}) mixed[p] ^= 0x3C;
        std::vector<int> er4{0, 7, 20, 25};
        for (int p : er4) mixed[p] = 0xEE;
        auto fixedM = rsDecode22(mixed, 10, er4);
        CHECK(fixedM.ok && fixedM.data == data && fixedM.errorsCorrected == 3,
              "rs mixed errors+erasures");
        // Beyond radius: too many erasures must fail, not guess.
        std::vector<int> er11{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        CHECK(!rsDecode22(code, 10, er11).ok, "rs excess erasures fail");
        CHECK(rsEncode22({}, 4).empty(), "rs empty data invalid");
        CHECK(rsEncode22(data, 0).empty(), "rs zero nsym invalid");
        CHECK(!rsDecode22(code, 10, {99}).ok, "rs bad erasure pos invalid");
        // Larger random block, nsym=32, 16 errors.
        Bytes22 big(100);
        for (auto& b : big) b = std::uint8_t(uni() * 256);
        auto bigCode = rsEncode22(big, 32);
        Bytes22 bigDamaged = bigCode;
        std::set<int> pos;
        while (pos.size() < 16) pos.insert(int(uni() * bigCode.size()));
        for (int p : pos) bigDamaged[p] ^= std::uint8_t(1 + uni() * 255);
        auto bigFixed = rsDecode22(bigDamaged, 32);
        CHECK(bigFixed.ok && bigFixed.data == big, "rs big block 16 errors");
        CHECK(codeJson22(fixed, 10).find("\"ok\":true") != std::string::npos,
              "code json");
        CHECK(codeExplain22().find("not") != std::string::npos, "code explain honest");
    }

    // ---- SECDED -----------------------------------------------------------------------
    {
        bool cleanOk = true, singleOk = true, doubleOk = true;
        for (int nib = 0; nib < 16; ++nib) {
            auto code = hammingEncode22(nib);
            auto dec = hammingDecode22(code);
            if (dec.status != HammingStatus22::Clean || dec.data != nib) cleanOk = false;
            for (int bit = 0; bit < 8; ++bit) {
                auto d1 = hammingDecode22(std::uint8_t(code ^ (1u << bit)));
                if (d1.status != HammingStatus22::Corrected || d1.data != nib ||
                    d1.errorPos != bit + 1)
                    singleOk = false;
                for (int bit2 = bit + 1; bit2 < 8; ++bit2) {
                    auto d2 = hammingDecode22(
                        std::uint8_t(code ^ (1u << bit) ^ (1u << bit2)));
                    if (d2.status != HammingStatus22::DoubleError) doubleOk = false;
                }
            }
        }
        CHECK(cleanOk, "secded clean all nibbles");
        CHECK(singleOk, "secded corrects all single-bit errors");
        CHECK(doubleOk, "secded detects all double-bit errors");
        // Minimum distance of the code is 4.
        int minDist = 99;
        for (int a = 0; a < 16; ++a)
            for (int b = a + 1; b < 16; ++b)
                minDist = std::min(minDist, hammingDistance22(
                    {hammingEncode22(a)}, {hammingEncode22(b)}));
        CHECK(minDist == 4, "secded min distance 4");
    }

    // ---- Convolutional code --------------------------------------------------------------
    {
        std::vector<int> bits{1, 0, 1, 1, 0, 0, 1, 0, 1, 1, 1, 0};
        auto enc = convEncode22(bits);
        CHECK(enc.size() == 2 * (bits.size() + 2), "conv encoded length");
        auto dec = convDecode22(enc);
        CHECK(dec.valid && dec.bits == bits && dec.metric == 0, "conv clean decode");
        // Single channel-bit errors anywhere are corrected (d_free = 5).
        bool singleOk = true;
        for (std::size_t i = 0; i < enc.size(); ++i) {
            auto damaged = enc;
            damaged[i] ^= 1;
            auto d = convDecode22(damaged);
            if (!d.valid || d.bits != bits || d.metric != 1) singleOk = false;
        }
        CHECK(singleOk, "conv corrects all single-bit errors");
        // Two well-separated errors.
        auto damaged = enc;
        damaged[1] ^= 1; damaged[20] ^= 1;
        auto d2 = convDecode22(damaged);
        CHECK(d2.valid && d2.bits == bits && d2.metric == 2, "conv two errors");
        CHECK(!convDecode22({1, 0, 1}).valid, "conv odd length invalid");
        CHECK(!convDecode22({}).valid, "conv empty invalid");
        CHECK(bitDistance22({1, 0, 1}, {1, 1, 1}) == 1, "bit distance");
        CHECK(hammingDistance22({0xFF}, {0x0F}) == 4, "byte hamming distance");
        CHECK(hammingDistance22({1}, {1, 2}) == -1, "distance mismatch");
        CHECK(near(binaryEntropy22(0.5), 1.0, 1e-12), "binary entropy max");
        CHECK(near(binaryEntropy22(0.0), 0.0, 1e-12), "binary entropy zero");
        CHECK(near(bscCapacity22(0.0), 1.0, 1e-12), "bsc capacity clean");
        CHECK(near(bscCapacity22(0.5), 0.0, 1e-12), "bsc capacity useless");
        CHECK(std::isnan(bscCapacity22(1.5)), "bsc capacity invalid");
        CHECK(near(codeRate22(4, 8), 0.5, 1e-12), "code rate");
    }

    // ---- Geometry ----------------------------------------------------------------------------
    {
        std::vector<Point22> pts{{0, 0}, {2, 0}, {2, 2}, {0, 2}, {1, 1}, {1, 0}};
        auto hull = convexHull22(pts);
        CHECK(hull.size() == 4, "hull square corners");
        CHECK(near(std::abs(polygonSignedArea22(hull)), 4.0, 1e-12), "hull area");
        CHECK(polygonSignedArea22(hull) > 0, "hull CCW");
        auto centroid = polygonCentroid22(hull);
        CHECK(near(centroid.x, 1, 1e-12) && near(centroid.y, 1, 1e-12), "centroid");
        CHECK(pointInPolygon22({1, 1}, hull), "point inside");
        CHECK(!pointInPolygon22({3, 1}, hull), "point outside");
        CHECK(pointInPolygon22({0, 1}, hull), "point on boundary inside");
        CHECK(convexHull22({{0, 0}, {1, 1}, {2, 2}}).size() == 2, "hull collinear");
        CHECK(segmentsIntersect22({0, 0}, {2, 2}, {0, 2}, {2, 0}), "segments cross");
        CHECK(!segmentsIntersect22({0, 0}, {1, 0}, {0, 1}, {1, 1}), "segments parallel");
        CHECK(segmentsIntersect22({0, 0}, {2, 0}, {1, 0}, {3, 0}), "segments collinear overlap");
        CHECK(!segmentsIntersect22({0, 0}, {1, 0}, {2, 0}, {3, 0}), "segments collinear disjoint");
        CHECK(segmentsIntersect22({0, 0}, {1, 1}, {1, 1}, {2, 0}), "segments endpoint touch");
        // Closest pair vs brute force on random points.
        std::vector<Point22> rnd;
        for (int i = 0; i < 200; ++i) rnd.push_back({uni() * 10, uni() * 10});
        auto cp = closestPair22(rnd);
        double brute = 1e100;
        for (std::size_t i = 0; i < rnd.size(); ++i)
            for (std::size_t j = i + 1; j < rnd.size(); ++j)
                brute = std::min(brute, dist22(rnd[i], rnd[j]));
        CHECK(cp.valid && near(cp.distance, brute, 1e-9), "closest pair vs brute");
        CHECK(near(dist22(rnd[cp.i], rnd[cp.j]), cp.distance, 1e-9), "closest pair indices");
        CHECK(!closestPair22({{0, 0}}).valid, "closest pair single invalid");
        // MEC cases.
        auto mec2 = minEnclosingCircle22({{0, 0}, {4, 0}});
        CHECK(mec2.valid && near(mec2.radius, 2, 1e-9) && near(mec2.centre.x, 2, 1e-9),
              "mec two points");
        auto mecSq = minEnclosingCircle22({{0, 0}, {2, 0}, {2, 2}, {0, 2}});
        CHECK(near(mecSq.radius, std::sqrt(2.0), 1e-9), "mec square");
        auto mecTri = minEnclosingCircle22({{0, 0}, {4, 0}, {0, 3}});
        CHECK(near(mecTri.radius, 2.5, 1e-9), "mec right triangle hypotenuse");
        bool mecContains = true;
        auto mecRnd = minEnclosingCircle22(rnd);
        for (auto& p : rnd)
            if (dist22(mecRnd.centre, p) > mecRnd.radius + 1e-7) mecContains = false;
        CHECK(mecContains, "mec contains all random points");
        auto cc = circumcircle22({0, 0}, {4, 0}, {0, 3});
        CHECK(cc.valid && near(cc.radius, 2.5, 1e-9) &&
              near(cc.centre.x, 2, 1e-9) && near(cc.centre.y, 1.5, 1e-9),
              "circumcircle right triangle");
        CHECK(!circumcircle22({0, 0}, {1, 1}, {2, 2}).valid, "circumcircle collinear");
    }
    {
        // kd-tree exactness vs brute force.
        Matrix22 pts;
        for (int i = 0; i < 300; ++i) pts.push_back({uni() * 10, uni() * 10, uni() * 10});
        KdTree22 tree(pts);
        CHECK(tree.valid() && tree.size() == 300 && tree.dim() == 3, "kdtree built");
        bool knnOk = true, radiusOk = true;
        for (int q = 0; q < 25; ++q) {
            Vec22 query{uni() * 10, uni() * 10, uni() * 10};
            auto got = tree.knn(query, 7);
            std::vector<Neighbour22> brute;
            for (int i = 0; i < 300; ++i) {
                double s = 0;
                for (int d = 0; d < 3; ++d) { double v = query[d] - pts[i][d]; s += v * v; }
                brute.push_back({i, std::sqrt(s)});
            }
            std::sort(brute.begin(), brute.end(), [](const Neighbour22& a, const Neighbour22& b) {
                return a.distance < b.distance ||
                       (a.distance == b.distance && a.index < b.index);
            });
            if (got.size() != 7) knnOk = false;
            for (int i = 0; i < 7 && i < int(got.size()); ++i)
                if (got[i].index != brute[i].index ||
                    !near(got[i].distance, brute[i].distance, 1e-9))
                    knnOk = false;
            auto inR = tree.radius(query, 2.0);
            std::size_t bruteCount = 0;
            for (auto& b : brute) if (b.distance <= 2.0) ++bruteCount;
            if (inR.size() != bruteCount) radiusOk = false;
            for (auto& nb : inR) if (nb.distance > 2.0) radiusOk = false;
        }
        CHECK(knnOk, "kdtree knn exact vs brute");
        CHECK(radiusOk, "kdtree radius exact vs brute");
        CHECK(tree.knn({0, 0}, 3).empty(), "kdtree bad query dim");
        CHECK(tree.knn({0, 0, 0}, 0).empty(), "kdtree k=0 empty");
        CHECK(tree.knn({0, 0, 0}, 10000).size() == 300, "kdtree k capped");
        CHECK(!KdTree22({{1, 2}, {3}}).valid(), "kdtree ragged invalid");
    }
    {
        std::vector<Point22> sites{{0, 0}, {4, 0}, {0, 4}, {4, 4}};
        double margin = -1;
        CHECK(voronoiSite22(sites, {0.4, 0.3}, &margin) == 0, "voronoi nearest site");
        CHECK(margin > 3.0, "voronoi margin large near site");
        CHECK(voronoiSite22(sites, {2, 2}) == 0, "voronoi tie lowest index");
        // Cells tile the box: areas sum to box area.
        double totalArea = 0;
        for (int i = 0; i < 4; ++i) {
            auto cell = voronoiCell22(sites, i, {-1, -1}, {5, 5});
            CHECK(cell.size() >= 3, "voronoi cell polygon");
            totalArea += std::abs(polygonSignedArea22(cell));
            CHECK(pointInPolygon22(sites[i], cell), "voronoi cell contains site");
        }
        CHECK(near(totalArea, 36.0, 1e-6), "voronoi cells tile box");
        CHECK(voronoiCell22(sites, 9, {-1, -1}, {5, 5}).empty(), "voronoi bad index");
        // Delaunay: square + centre -> 4 triangles; empty-circle property.
        std::vector<Point22> sq{{0, 0}, {2, 0}, {2, 2}, {0, 2}, {1, 1}};
        auto tris = delaunay22(sq);
        CHECK(tris.size() == 4, "delaunay square+centre count");
        std::vector<Point22> rnd;
        for (int i = 0; i < 60; ++i) rnd.push_back({uni() * 10, uni() * 10});
        auto rtris = delaunay22(rnd);
        CHECK(rtris.size() > 50, "delaunay random triangle count sane");
        bool emptyCircle = true;
        for (auto& t : rtris) {
            auto circle = circumcircle22(rnd[t.a], rnd[t.b], rnd[t.c]);
            if (!circle.valid) { emptyCircle = false; break; }
            for (int i = 0; i < int(rnd.size()); ++i) {
                if (i == t.a || i == t.b || i == t.c) continue;
                if (dist22(circle.centre, rnd[i]) < circle.radius - 1e-6)
                    emptyCircle = false;
            }
        }
        CHECK(emptyCircle, "delaunay empty circumcircle property");
        CHECK(delaunay22({{0, 0}, {1, 1}}).empty(), "delaunay too few");
        CHECK(delaunay22({{0, 0}, {1, 1}, {2, 2}, {3, 3}}).empty(),
              "delaunay collinear empty");
        CHECK(geomJson22(convexHull22(sq), minEnclosingCircle22(sq))
                  .find("hullArea") != std::string::npos, "geom json");
        CHECK(geomExplain22().find("preview") != std::string::npos, "geom explain");
    }

    // ---- Fuzzy ----------------------------------------------------------------------------
    {
        CHECK(near(fuzzyTri22(0.5, 0, 0.5, 1), 1, 1e-12), "fuzzy tri peak");
        CHECK(near(fuzzyTri22(0.25, 0, 0.5, 1), 0.5, 1e-12), "fuzzy tri slope");
        CHECK(fuzzyTri22(2, 0, 0.5, 1) == 0, "fuzzy tri outside");
        CHECK(near(fuzzyTrap22(0.5, 0, 0.3, 0.7, 1), 1, 1e-12), "fuzzy trap plateau");
        CHECK(near(fuzzyTrap22(0.15, 0, 0.3, 0.7, 1), 0.5, 1e-12), "fuzzy trap slope");
        CHECK(near(fuzzyGauss22(1, 1, 0.5), 1, 1e-12), "fuzzy gauss peak");
        CHECK(near(fuzzyGauss22(1.5, 1, 0.5), std::exp(-0.5), 1e-12), "fuzzy gauss value");
        CHECK(near(fuzzySigmoid22(0, 0, 5), 0.5, 1e-12), "fuzzy sigmoid centre");
        CHECK(fuzzySigmoid22(10, 0, 5) > 0.999, "fuzzy sigmoid saturates");
        CHECK(near(fuzzyAnd22(0.3, 0.7), 0.3, 1e-12), "fuzzy and min");
        CHECK(near(fuzzyOr22(0.3, 0.7), 0.7, 1e-12), "fuzzy or max");
        CHECK(near(fuzzyNot22(0.3), 0.7, 1e-12), "fuzzy not");
        CHECK(near(fuzzyProduct22(0.5, 0.5), 0.25, 1e-12), "fuzzy product");
        CHECK(near(fuzzyProbSum22(0.5, 0.5), 0.75, 1e-12), "fuzzy prob sum");
        CHECK(near(fuzzyAnd22(0.4, 1.0), 0.4, 1e-12) &&
              near(fuzzyOr22(0.4, 0.0), 0.4, 1e-12), "fuzzy identity laws");

        auto rule = [](double centre, double out) {
            FuzzyRule22 r;
            r.centres = {centre};
            r.widths = {0.5};
            r.consequentCentre = out;
            r.consequentWidth = 0.3;
            r.sugenoValue = out;
            return r;
        };
        std::vector<FuzzyRule22> rules{rule(0.0, 0.1), rule(0.5, 0.5), rule(1.0, 0.9)};
        auto mid = fuzzyInfer22(rules, {0.5}, 0, 1);
        CHECK(mid.valid && near(mid.mamdani, 0.5, 0.02), "mamdani midpoint");
        CHECK(near(mid.sugeno, 0.5, 1e-9), "sugeno midpoint");
        CHECK(near(mid.firing[1], 1.0, 1e-12), "firing strength peak");
        auto low = fuzzyInfer22(rules, {0.0}, 0, 1);
        auto high = fuzzyInfer22(rules, {1.0}, 0, 1);
        CHECK(low.mamdani < 0.25 && high.mamdani > 0.75, "mamdani extremes");
        CHECK(low.mamdani < mid.mamdani && mid.mamdani < high.mamdani,
              "mamdani monotone");
        auto none = fuzzyInfer22(rules, {5.0}, 0, 1);
        CHECK(none.valid && std::isnan(none.mamdani) && std::isnan(none.sugeno),
              "fuzzy no rule fires NaN");
        CHECK(!fuzzyInfer22({}, {0.5}, 0, 1).valid, "fuzzy no rules invalid");
        CHECK(!fuzzyInfer22(rules, {0.5, 0.5}, 0, 1).valid, "fuzzy dim mismatch");
    }

    // ---- Apriori --------------------------------------------------------------------------------
    {
        // Classic basket example.
        std::vector<Transaction22> txns{
            {1, 2, 5}, {2, 4}, {2, 3}, {1, 2, 4}, {1, 3},
            {2, 3}, {1, 3}, {1, 2, 3, 5}, {1, 2, 3}};
        auto freq = apriori22(txns, 0.2);  // min count 2
        auto findSet = [&](std::vector<int> items) -> const Itemset22* {
            for (auto& f : freq) if (f.items == items) return &f;
            return nullptr;
        };
        CHECK(findSet({2}) && findSet({2})->count == 7, "apriori support item 2");
        CHECK(findSet({1, 2}) && findSet({1, 2})->count == 4, "apriori pair support");
        CHECK(findSet({1, 2, 3}) && findSet({1, 2, 3})->count == 2, "apriori triple");
        CHECK(findSet({4, 5}) == nullptr, "apriori infrequent absent");
        CHECK(findSet({5}) && findSet({5})->count == 2, "apriori item 5");
        bool supportOk = true;
        for (auto& f : freq)
            if (f.support < 0.2 - 1e-9 ||
                !near(f.support, f.count / 9.0, 1e-12))
                supportOk = false;
        CHECK(supportOk, "apriori supports consistent");
        auto rules = associationRules22(txns, 0.2, 0.6);
        bool foundRule = false;
        for (auto& r : rules) {
            CHECK(r.confidence >= 0.6 - 1e-9, "rule confidence floor");
            if (r.antecedent == std::vector<int>{5} &&
                r.consequent == std::vector<int>{1, 2}) {
                foundRule = true;
                CHECK(near(r.confidence, 1.0, 1e-12), "rule 5->{1,2} confidence 1");
                CHECK(r.lift > 2.0, "rule lift > 2");
            }
        }
        CHECK(foundRule, "association rule found");
        CHECK(apriori22({}, 0.5).empty(), "apriori empty txns");
        CHECK(apriori22(txns, 0).empty(), "apriori zero support invalid");
        CHECK(associationRules22(txns, 0.2, 1.1).empty(), "rules impossible confidence");
    }

    // ---- Isolation forest / LOF ----------------------------------------------------------------------
    {
        CHECK(near(isolationC22(1), 0, 1e-12), "isolation c(1)");
        CHECK(near(isolationC22(2), 1, 1e-12), "isolation c(2)");
        CHECK(isolationC22(256) > 9 && isolationC22(256) < 11, "isolation c(256)");
        Matrix22 x;
        for (int i = 0; i < 120; ++i)
            x.push_back({uni() * 0.4, uni() * 0.4});
        x.push_back({8, 8});  // far outlier, index 120
        auto iso = isolationForest22(x, 200, 128, 42);
        CHECK(iso.valid && iso.scores.size() == 121, "isolation shape");
        double meanInlier = 0;
        for (int i = 0; i < 120; ++i) meanInlier += iso.scores[i];
        meanInlier /= 120;
        CHECK(iso.scores[120] > 0.65, "isolation outlier high score");
        CHECK(iso.scores[120] > meanInlier + 0.2, "isolation outlier above inliers");
        bool rangeOk = true;
        for (double s : iso.scores) if (!(s > 0 && s < 1)) rangeOk = false;
        CHECK(rangeOk, "isolation scores in (0,1)");
        auto iso2 = isolationForest22(x, 200, 128, 42);
        CHECK(iso.scores == iso2.scores, "isolation deterministic");
        CHECK(!isolationForest22({{1}, {2, 3}}).valid, "isolation ragged invalid");

        auto lof = localOutlierFactor22(x, 6);
        CHECK(lof.valid && lof.scores.size() == 121, "lof shape");
        double meanLof = 0;
        for (int i = 0; i < 120; ++i) meanLof += lof.scores[i];
        meanLof /= 120;
        CHECK(lof.scores[120] > 3.0, "lof outlier large");
        CHECK(meanLof > 0.7 && meanLof < 1.6, "lof inliers near 1");
        CHECK(!localOutlierFactor22({{0, 0}, {1, 1}}).valid, "lof too few invalid");
        // Uniform grid: no strong outliers.
        Matrix22 grid;
        for (int i = 0; i < 8; ++i)
            for (int j = 0; j < 8; ++j) grid.push_back({double(i), double(j)});
        auto lofGrid = localOutlierFactor22(grid, 4);
        double maxGrid = *std::max_element(lofGrid.scores.begin(), lofGrid.scores.end());
        CHECK(maxGrid < 1.8, "lof grid no strong outlier");
        CHECK(ruleJson22(FuzzyResult22{}, iso).find("maxIsolationScore") !=
              std::string::npos, "rule json");
        CHECK(ruleExplain22().find("not causation") != std::string::npos,
              "rule explain honest");
    }

    // ---- Session ----------------------------------------------------------------------------------------
    {
        Session22 session(48000);
        auto empty = session.analyze({});
        CHECK(!empty.valid && hasIntent(empty, "hold-safe"), "session empty hold-safe");
        std::vector<float> silence(48000, 0.0f);
        auto sil = session.analyze(silence);
        CHECK(sil.valid && hasIntent(sil, "hold-safe"), "session silence hold-safe");
        CHECK(sil.rsRoundTripOk && sil.hammingRoundTripOk, "session silence code roundtrips");

        std::vector<float> tone(48000);
        for (std::size_t i = 0; i < tone.size(); ++i)
            tone[i] = float(0.5 * std::sin(2 * PI * 440 * double(i) / 48000));
        auto ton = session.analyze(tone);
        CHECK(ton.valid && ton.frameDb.size() == 93, "session tone frames");
        CHECK(near(ton.rms, 0.5 / std::sqrt(2.0), 0.01), "session tone rms");
        CHECK(ton.rsRoundTripOk && ton.hammingRoundTripOk, "session tone code roundtrips");
        CHECK(ton.meta.valid, "session DE preview valid");
        CHECK(ton.lastNeighbours.size() == 4, "session kd neighbours");
        CHECK(ton.fuzzy.valid && ton.fuzzyEnergy01 >= 0 && ton.fuzzyEnergy01 <= 1,
              "session fuzzy energy range");
        CHECK(ton.diagnosticsJson.find("\"previewOnly\":true") != std::string::npos,
              "session json previewOnly");
        CHECK(session.explain(ton).find("preview") != std::string::npos,
              "session explain");

        // Loud bright signal -> fuzzy high energy intent.
        std::vector<float> loud(48000);
        for (std::size_t i = 0; i < loud.size(); ++i)
            loud[i] = float(0.95 * std::sin(2 * PI * 6000 * double(i) / 48000));
        auto loudRep = session.analyze(loud);
        CHECK(loudRep.fuzzyEnergy01 > ton.fuzzyEnergy01, "loud bright more fuzzy energy");

        // Pulses: quiet bed + one loud burst frame -> anomaly machinery runs.
        std::vector<float> pulses(48000, 0.0f);
        for (std::size_t i = 0; i < pulses.size(); ++i)
            pulses[i] = float(0.05 * std::sin(2 * PI * 220 * double(i) / 48000));
        for (std::size_t i = 24000; i < 24512; ++i)
            pulses[i] = float(0.99 * std::sin(2 * PI * 3000 * double(i) / 48000));
        auto pul = session.analyze(pulses);
        CHECK(pul.isolation.valid && pul.lof.valid, "session anomaly models valid");
        CHECK(pul.anomalyFrame >= 0 && pul.maxIsolation > 0.5,
              "session burst frame anomalous");
        CHECK(pul.hullArea > 0 && pul.mec.valid && pul.mec.radius > 0,
              "session hull/mec spread");
        CHECK(hasIntent(pul, "isolation-anomaly") || hasIntent(pul, "lof-outlier") ||
              hasIntent(pul, "clipping-risk"), "session burst intent raised");

        // Clipping.
        std::vector<float> clip(48000, 1.0f);
        auto clipRep = session.analyze(clip);
        CHECK(hasIntent(clipRep, "clipping-risk"), "session clipping intent");

        // 4 s cap.
        std::vector<float> longTone(48000 * 10, 0.1f);
        auto capped = session.analyze(longTone);
        CHECK(capped.samples == 48000 * 4, "session 4s cap");
        bool allPreview = true;
        for (auto& i : capped.intents) if (!i.previewOnly) allPreview = false;
        CHECK(allPreview && !capped.intents.empty(), "session intents preview-only");
    }

    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::printf("audio22: %d passed, %d failed (%.0f ms)\n", g_pass, g_fail, ms);
    return g_fail == 0 ? 0 : 1;
}
