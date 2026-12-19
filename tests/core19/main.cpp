// LUMEN core19 tests: 2-SAT, bipartite matching, Reed–Solomon.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core19/*.cpp tests/core19/main.cpp -o build/tmp/core19_tests
//   build/tmp/core19_tests
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core19/bipartite_matching.hpp"
#include "lumen/core19/reed_solomon.hpp"
#include "lumen/core19/two_sat.hpp"

using namespace lumen::core19;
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
struct Lcg {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(s >> 33);
    }
    std::uint32_t below(std::uint32_t n) { return next() % n; }
    bool coin() { return next() & 1; }
};
static double elapsed(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(
               std::chrono::steady_clock::now() - t0)
        .count();
}

// ------------------------------------------------------------- 2-SAT
static void testTwoSatBasics() {
    TwoSat ts;
    for (const char* v : {"strobe", "haze", "laser"}) ts.addVariable(v);
    CHECK_THROWS(ts.addVariable("haze"));
    CHECK_THROWS(ts.addVariable(""));
    CHECK_THROWS(ts.addClause(pos("ghost"), pos("haze")));
    ts.addImplication(pos("strobe"), neg("laser"));  // strobe -> not laser
    ts.addUnit(pos("strobe"));
    const SatResult r = ts.solve();
    CHECK(r.satisfiable && r.conflictVariables.empty());
    CHECK(ts.verifyAssignment(r.assignment));
    const std::map<std::string, bool> a(r.assignment.begin(),
                                        r.assignment.end());
    CHECK(a.at("strobe") && !a.at("laser"));
    const auto forced = ts.forcedLiterals();
    CHECK(forced && forced->size() == 2);
    CHECK(forced && (*forced)[0] == neg("laser") &&
          (*forced)[1] == pos("strobe"));  // sorted by variable
    // Assumptions: laser on contradicts the implication chain.
    CHECK(!ts.solveWith({pos("laser")}).satisfiable);
    CHECK(ts.solveWith({pos("haze")}).satisfiable);
    CHECK(!ts.solveWith({pos("haze"), neg("haze")}).satisfiable);
    CHECK_THROWS(ts.solveWith({pos("ghost")}));
    // verifyAssignment rejects malformed / wrong assignments.
    CHECK(!ts.verifyAssignment({{"strobe", true}}));
    CHECK(!ts.verifyAssignment(
        {{"strobe", true}, {"haze", true}, {"laser", true}}));
    CHECK(!ts.verifyAssignment({{"strobe", true},
                                {"haze", true},
                                {"laser", false},
                                {"laser", false}}));
    // Removing a referenced variable refuses; clause removal frees it.
    CHECK_THROWS(ts.removeVariable("laser"));
    const auto clauseIds = ts.clauses();
    for (const auto& c : clauseIds)
        if (c.a.var == "laser" || c.b.var == "laser") ts.removeClause(c.id);
    ts.removeVariable("laser");
    CHECK(!ts.hasVariable("laser"));
    CHECK_THROWS(ts.removeClause(999999));
    CHECK(ts.explain().find("exact") != std::string::npos);
}

static void testTwoSatSugarAndUnsat() {
    TwoSat ts;
    ts.addVariable("a");
    ts.addVariable("b");
    ts.addVariable("c");
    ts.addXor(pos("a"), pos("b"));
    ts.addEquivalence(pos("b"), pos("c"));
    ts.addUnit(pos("a"));
    const SatResult r = ts.solve();
    CHECK(r.satisfiable && ts.verifyAssignment(r.assignment));
    const std::map<std::string, bool> m(r.assignment.begin(),
                                        r.assignment.end());
    CHECK(m.at("a") && !m.at("b") && !m.at("c"));
    const auto forced = ts.forcedLiterals();
    CHECK(forced && forced->size() == 3);

    TwoSat bad;
    bad.addVariable("x");
    bad.addVariable("y");
    bad.addClause(pos("x"), pos("y"));
    bad.addClause(neg("x"), pos("y"));
    bad.addClause(pos("x"), neg("y"));
    bad.addClause(neg("x"), neg("y"));
    const SatResult u = bad.solve();
    CHECK(!u.satisfiable && u.assignment.empty());
    CHECK(u.conflictVariables ==
          (std::vector<std::string>{"x", "y"}));
    CHECK(!bad.forcedLiterals().has_value());

    TwoSat unit;
    unit.addVariable("x");
    unit.addUnit(pos("x"));
    unit.addUnit(neg("x"));
    CHECK(unit.solve().conflictVariables ==
          (std::vector<std::string>{"x"}));

    TwoSat empty;
    const SatResult e = empty.solve();
    CHECK(e.satisfiable && e.assignment.empty());
    CHECK(empty.forcedLiterals() && empty.forcedLiterals()->empty());
}

static void testTwoSatVsBruteForce() {
    Lcg rng{12345};
    for (int trial = 0; trial < 300; ++trial) {
        const int n = 1 + static_cast<int>(rng.below(8));
        TwoSat ts;
        std::vector<std::string> names;
        for (int i = 0; i < n; ++i) {
            names.push_back("v" + std::to_string(i));
            ts.addVariable(names.back());
        }
        struct C {
            int a, b;
            bool pa, pb;
        };
        std::vector<C> clauses;
        const int nc = static_cast<int>(rng.below(20));
        for (int i = 0; i < nc; ++i) {
            C c{static_cast<int>(rng.below(static_cast<std::uint32_t>(n))),
                static_cast<int>(rng.below(static_cast<std::uint32_t>(n))),
                rng.coin(), rng.coin()};
            clauses.push_back(c);
            ts.addClause(Literal{names[static_cast<std::size_t>(c.a)], c.pa},
                         Literal{names[static_cast<std::size_t>(c.b)], c.pb});
        }
        std::vector<std::vector<bool>> solutions;
        for (int mask = 0; mask < (1 << n); ++mask) {
            std::vector<bool> asn(static_cast<std::size_t>(n));
            for (int i = 0; i < n; ++i)
                asn[static_cast<std::size_t>(i)] = (mask >> i) & 1;
            bool ok = true;
            for (const C& c : clauses) {
                const bool la =
                    asn[static_cast<std::size_t>(c.a)] == c.pa;
                const bool lb =
                    asn[static_cast<std::size_t>(c.b)] == c.pb;
                if (!la && !lb) ok = false;
            }
            if (ok) solutions.push_back(asn);
        }
        const SatResult r = ts.solve();
        CHECK(r.satisfiable == !solutions.empty());
        if (r.satisfiable) {
            CHECK(ts.verifyAssignment(r.assignment));
            CHECK(r.conflictVariables.empty());
            const auto forced = ts.forcedLiterals();
            CHECK(forced.has_value());
            std::set<std::pair<std::string, bool>> expect;
            for (int i = 0; i < n; ++i) {
                bool allTrue = true, allFalse = true;
                for (const auto& s : solutions) {
                    allTrue &= s[static_cast<std::size_t>(i)];
                    allFalse &= !s[static_cast<std::size_t>(i)];
                }
                if (allTrue) expect.emplace(names[static_cast<std::size_t>(i)], true);
                if (allFalse) expect.emplace(names[static_cast<std::size_t>(i)], false);
            }
            std::set<std::pair<std::string, bool>> got;
            if (forced)
                for (const Literal& lit : *forced)
                    got.emplace(lit.var, lit.positive);
            CHECK(got == expect);
        } else {
            CHECK(!r.conflictVariables.empty());
            CHECK(!ts.forcedLiterals().has_value());
        }
        // Random assumptions vs brute force.
        std::vector<Literal> assumptions;
        for (int i = 0; i < n; ++i)
            if (rng.below(3) == 0)
                assumptions.push_back(
                    Literal{names[static_cast<std::size_t>(i)], rng.coin()});
        bool bruteSat = false;
        for (const auto& s : solutions) {
            bool ok = true;
            for (const Literal& lit : assumptions) {
                const int idx = static_cast<int>(
                    std::find(names.begin(), names.end(), lit.var) -
                    names.begin());
                if (s[static_cast<std::size_t>(idx)] != lit.positive)
                    ok = false;
            }
            bruteSat |= ok;
        }
        CHECK(ts.solveWith(assumptions).satisfiable == bruteSat);
    }
}

static void testTwoSatJson() {
    TwoSat ts;
    ts.addVariable("a");
    ts.addVariable("b");
    ts.addImplication(pos("a"), neg("b"));
    const std::uint64_t dead = ts.addUnit(pos("b"));
    ts.removeClause(dead);
    (void)ts.solve();
    const json::Value v = ts.toJson();
    TwoSat back = TwoSat::fromJson(v);
    CHECK(back.variableIds() == ts.variableIds());
    CHECK(back.clauses().size() == 1);
    CHECK(back.toJson().dump() == v.dump());
    CHECK(back.solve().satisfiable == ts.solve().satisfiable);
    json::Value bad = v;
    bad.set("format", json::Value("lumen-core19-twosat/2"));
    CHECK_THROWS(TwoSat::fromJson(bad));
    bad = v;
    bad.objectRef().emplace_back("extra", json::Value(1));
    CHECK_THROWS(TwoSat::fromJson(bad));
    bad = v;
    json::Value stats = *v.find("stats");
    stats.set("clausesAdded", json::Value(99));
    bad.set("stats", stats);
    CHECK_THROWS(TwoSat::fromJson(bad));
    // Clause referencing an unknown variable is refused.
    bad = v;
    json::Value clauses = *v.find("clauses");
    json::Value first = clauses.asArray()[0];
    json::Value lit = *first.find("a");
    lit.set("var", json::Value("ghost"));
    first.set("a", lit);
    clauses.arrayRef()[0] = first;
    bad.set("clauses", clauses);
    CHECK_THROWS(TwoSat::fromJson(bad));
}

// ---------------------------------------------------------- Matching
static void testMatchingBasics() {
    BipartiteMatching bm;
    for (const char* id : {"fixA", "fixB", "fixC"}) bm.addLeft(id);
    for (const char* id : {"slotX", "slotY"}) bm.addRight(id);
    bm.addLeft("slotX");  // same name on both sides is allowed
    bm.removeLeft("slotX");
    CHECK_THROWS(bm.addLeft("fixA"));
    CHECK_THROWS(bm.addEdge("fixA", "ghost"));
    bm.addEdge("fixA", "slotX");
    bm.addEdge("fixA", "slotY");
    bm.addEdge("fixB", "slotX");
    bm.addEdge("fixB", "slotY");
    bm.addEdge("fixC", "slotX");
    bm.addEdge("fixC", "slotY");
    CHECK_THROWS(bm.addEdge("fixA", "slotX"));  // duplicate
    const MatchingResult r = bm.maximumMatching();
    CHECK(r.pairs.size() == 2);
    CHECK(r.unmatchedLeft.size() == 1);
    CHECK(r.coverLeft.size() + r.coverRight.size() == 2);
    CHECK(r.hall.has_value());
    CHECK(r.hall && r.hall->leftSet.size() == 3 &&
          r.hall->neighbors.size() == 2);
    CHECK(bm.verifyResult(r));
    // Tampered results are refused by the certificate check.
    MatchingResult tampered = r;
    tampered.pairs.pop_back();
    CHECK(!bm.verifyResult(tampered));
    tampered = r;
    tampered.hall.reset();
    CHECK(!bm.verifyResult(tampered));
    tampered = r;
    tampered.coverRight.clear();
    CHECK(!bm.verifyResult(tampered));

    // Blocking the only slots: blocked != unmatched, empty matching.
    bm.setRightBlocked("slotX", true);
    bm.setRightBlocked("slotY", true);
    const MatchingResult blocked = bm.maximumMatching();
    CHECK(blocked.pairs.empty());
    CHECK(blocked.unmatchedLeft.size() == 3);
    CHECK(blocked.blockedRight.size() == 2);
    CHECK(blocked.hall && blocked.hall->neighbors.empty());
    CHECK(bm.verifyResult(blocked));
    CHECK_THROWS(bm.removeLeft("fixA"));  // edges still touch it
    CHECK(bm.explain().find("Hall") != std::string::npos);

    BipartiteMatching perfect;
    perfect.addLeft("a");
    perfect.addLeft("b");
    perfect.addRight("x");
    perfect.addRight("y");
    perfect.addEdge("a", "x");
    perfect.addEdge("a", "y");
    perfect.addEdge("b", "x");
    const MatchingResult p = perfect.maximumMatching();
    CHECK(p.pairs.size() == 2 && !p.hall.has_value());
    CHECK(p.pairs[0] == std::make_pair(std::string("a"), std::string("y")));
    CHECK(perfect.verifyResult(p));

    BipartiteMatching empty;
    const MatchingResult e = empty.maximumMatching();
    CHECK(e.pairs.empty() && !e.hall.has_value());
    CHECK(empty.verifyResult(e));
}

static int bruteMatching(int L, int R,
                         const std::set<std::pair<int, int>>& edges) {
    // DP over right-side subsets.
    std::vector<int> dp(std::size_t{1} << R, -1000000);
    dp[0] = 0;
    for (int u = 0; u < L; ++u) {
        std::vector<int> next = dp;  // leave u unmatched
        for (int mask = 0; mask < (1 << R); ++mask) {
            if (dp[static_cast<std::size_t>(mask)] < 0) continue;
            for (int v = 0; v < R; ++v) {
                if ((mask >> v) & 1) continue;
                if (!edges.count({u, v})) continue;
                int& slot = next[static_cast<std::size_t>(mask | (1 << v))];
                slot = std::max(slot, dp[static_cast<std::size_t>(mask)] + 1);
            }
        }
        dp = next;
    }
    return *std::max_element(dp.begin(), dp.end());
}

static void testMatchingVsBruteForce() {
    Lcg rng{999};
    for (int trial = 0; trial < 300; ++trial) {
        const int L = static_cast<int>(rng.below(8));
        const int R = static_cast<int>(rng.below(8));
        BipartiteMatching bm;
        std::vector<std::string> ln, rn;
        for (int i = 0; i < L; ++i) {
            ln.push_back("L" + std::to_string(i));
            bm.addLeft(ln.back());
        }
        for (int i = 0; i < R; ++i) {
            rn.push_back("R" + std::to_string(i));
            bm.addRight(rn.back());
        }
        std::set<std::pair<int, int>> live;
        std::vector<char> lBlocked(static_cast<std::size_t>(L), 0);
        std::vector<char> rBlocked(static_cast<std::size_t>(R), 0);
        for (int i = 0; i < L; ++i)
            if (rng.below(5) == 0) {
                lBlocked[static_cast<std::size_t>(i)] = 1;
                bm.setLeftBlocked(ln[static_cast<std::size_t>(i)], true);
            }
        for (int i = 0; i < R; ++i)
            if (rng.below(5) == 0) {
                rBlocked[static_cast<std::size_t>(i)] = 1;
                bm.setRightBlocked(rn[static_cast<std::size_t>(i)], true);
            }
        for (int u = 0; u < L; ++u)
            for (int v = 0; v < R; ++v) {
                if (rng.below(3) != 0) continue;
                const std::uint64_t id = bm.addEdge(
                    ln[static_cast<std::size_t>(u)],
                    rn[static_cast<std::size_t>(v)]);
                if (rng.below(6) == 0) {
                    bm.setEdgeBlocked(id, true);
                } else if (!lBlocked[static_cast<std::size_t>(u)] &&
                           !rBlocked[static_cast<std::size_t>(v)]) {
                    live.emplace(u, v);
                }
            }
        const MatchingResult r = bm.maximumMatching();
        CHECK(static_cast<int>(r.pairs.size()) == bruteMatching(L, R, live));
        CHECK(bm.verifyResult(r));
    }
}

static void testMatchingJson() {
    BipartiteMatching bm;
    bm.addLeft("a");
    bm.addRight("x");
    bm.addRight("y");
    bm.addEdge("a", "x");
    const std::uint64_t dead = bm.addEdge("a", "y");
    bm.removeEdge(dead);
    bm.setRightBlocked("y", true);
    (void)bm.maximumMatching();
    const json::Value v = bm.toJson();
    BipartiteMatching back = BipartiteMatching::fromJson(v);
    CHECK(back.toJson().dump() == v.dump());
    CHECK(back.maximumMatching().pairs.size() == 1);
    json::Value bad = v;
    bad.set("format", json::Value("nope"));
    CHECK_THROWS(BipartiteMatching::fromJson(bad));
    bad = v;
    json::Value stats = *v.find("stats");
    stats.set("edgesAdded", json::Value(42));
    bad.set("stats", stats);
    CHECK_THROWS(BipartiteMatching::fromJson(bad));
    bad = v;
    json::Value edges = *v.find("edges");
    json::Value first = edges.asArray()[0];
    first.set("right", json::Value("ghost"));
    edges.arrayRef()[0] = first;
    bad.set("edges", edges);
    CHECK_THROWS(BipartiteMatching::fromJson(bad));
}

// ------------------------------------------------------- Reed–Solomon
static std::vector<ReedSolomon::Shard> randomData(Lcg& rng, std::size_t k,
                                                  std::size_t size) {
    std::vector<ReedSolomon::Shard> data(k, ReedSolomon::Shard(size));
    for (auto& shard : data)
        for (auto& byte : shard)
            byte = static_cast<std::uint8_t>(rng.next() & 0xFF);
    return data;
}

static void testReedSolomonBasics() {
    for (int a = 1; a < 256; ++a) {
        const auto x = static_cast<std::uint8_t>(a);
        CHECK(ReedSolomon::gfMul(x, ReedSolomon::gfInv(x)) == 1);
        CHECK(ReedSolomon::gfDiv(x, x) == 1);
        CHECK(ReedSolomon::gfPow(x, 255) == 1);
    }
    CHECK(ReedSolomon::gfMul(0, 7) == 0);
    CHECK(ReedSolomon::gfPow(0, 0) == 1);
    CHECK_THROWS(ReedSolomon::gfInv(0));
    CHECK_THROWS(ReedSolomon::gfDiv(1, 0));
    CHECK_THROWS(ReedSolomon(0, 1));
    CHECK_THROWS(ReedSolomon(1, 0));
    CHECK_THROWS(ReedSolomon(200, 56));
    ReedSolomon edge(254, 1);
    CHECK(edge.totalShards() == 255);

    ReedSolomon rs(4, 3);
    Lcg rng{4242};
    const auto data = randomData(rng, 4, 37);
    const auto shards = rs.encode(data);
    CHECK(shards.size() == 7);
    for (std::size_t i = 0; i < 4; ++i) CHECK(shards[i] == data[i]);
    CHECK(rs.verify(shards));
    // Exhaustive: every subset of up to 3 missing shards recovers.
    for (int mask = 0; mask < (1 << 7); ++mask) {
        const int missing = std::popcount(static_cast<unsigned>(mask));
        std::vector<std::optional<ReedSolomon::Shard>> slots(7);
        for (int i = 0; i < 7; ++i)
            if (!((mask >> i) & 1))
                slots[static_cast<std::size_t>(i)] =
                    shards[static_cast<std::size_t>(i)];
        if (missing <= 3) {
            CHECK(rs.decode(slots) == data);
            CHECK(rs.reconstruct(slots) == shards);
        } else {
            CHECK_THROWS(rs.decode(slots));
        }
    }
    // verify() catches a flipped byte anywhere.
    auto corrupted = shards;
    corrupted[5][0] ^= 0xFF;
    CHECK(!rs.verify(corrupted));
    corrupted = shards;
    corrupted[1][10] ^= 0x01;
    CHECK(!rs.verify(corrupted));
    // Documented limit: a corrupted-but-present shard poisons
    // decode (erasure coding only; callers must checksum).
    std::vector<std::optional<ReedSolomon::Shard>> slots(7);
    slots[0] = shards[0];
    slots[1] = shards[1];
    slots[2] = shards[2];
    auto badParity = shards[4];
    badParity[0] ^= 0xFF;
    slots[4] = badParity;
    CHECK(rs.decode(slots) != data);
    // Shape refusals.
    CHECK_THROWS(rs.encode({data[0]}));
    CHECK_THROWS(rs.encode({data[0], data[1], data[2],
                            ReedSolomon::Shard(3)}));
    CHECK_THROWS(rs.encode(std::vector<ReedSolomon::Shard>(
        4, ReedSolomon::Shard())));
    CHECK(!rs.verify({shards[0]}));
    CHECK(rs.explain().find("Erasures only") != std::string::npos);
}

static void testReedSolomonLarger() {
    Lcg rng{777};
    ReedSolomon rs(10, 4);
    const auto data = randomData(rng, 10, 1024);
    const auto shards = rs.encode(data);
    for (int trial = 0; trial < 50; ++trial) {
        std::vector<std::optional<ReedSolomon::Shard>> slots(14);
        std::set<int> missing;
        while (missing.size() < 4)
            missing.insert(static_cast<int>(rng.below(14)));
        for (int i = 0; i < 14; ++i)
            if (!missing.count(i))
                slots[static_cast<std::size_t>(i)] =
                    shards[static_cast<std::size_t>(i)];
        CHECK(rs.decode(slots) == data);
        CHECK(rs.reconstruct(slots) == shards);
    }
    ReedSolomon one(1, 1);
    const auto single = randomData(rng, 1, 5);
    const auto enc = one.encode(single);
    CHECK(enc[0] == single[0] && enc[1] == single[0]);
    CHECK(one.decode({std::nullopt, enc[1]}) == single);

    const json::Value v = rs.toJson();
    ReedSolomon back = ReedSolomon::fromJson(v);
    CHECK(back.dataShards() == 10 && back.parityShards() == 4);
    CHECK(back.toJson().dump() == v.dump());
    json::Value bad = v;
    bad.set("dataShards", json::Value(0));
    CHECK_THROWS(ReedSolomon::fromJson(bad));
    bad = v;
    bad.objectRef().emplace_back("shards", json::Value(1));
    CHECK_THROWS(ReedSolomon::fromJson(bad));
}

// ------------------------------------------------------------- Perf
static void testPerfSmoke() {
    {
        TwoSat ts;
        const int n = 50000;
        for (int i = 0; i < n; ++i)
            ts.addVariable("x" + std::to_string(i));
        for (int i = 0; i + 1 < n; ++i)
            ts.addImplication(pos("x" + std::to_string(i)),
                              pos("x" + std::to_string(i + 1)));
        ts.addUnit(pos("x0"));
        const auto t0 = std::chrono::steady_clock::now();
        const SatResult r = ts.solve();
        const double secs = elapsed(t0);
        std::cout << "core19 perf: twosat chain 50k solve " << secs
                  << " s\n";
        CHECK(r.satisfiable && secs < 5.0);
        CHECK_THROWS(ts.forcedLiterals());  // work cap, stated
    }
    {
        BipartiteMatching bm;
        const int n = 4000;
        for (int i = 0; i < n; ++i) bm.addLeft("L" + std::to_string(i));
        for (int i = 0; i < n; ++i) bm.addRight("R" + std::to_string(i));
        Lcg rng{31337};
        for (int i = 0; i < n; ++i) {
            std::set<int> targets{i};  // guarantee a perfect matching
            while (targets.size() < 8)
                targets.insert(static_cast<int>(rng.below(
                    static_cast<std::uint32_t>(n))));
            for (const int t : targets)
                bm.addEdge("L" + std::to_string(i),
                           "R" + std::to_string(t));
        }
        const auto t0 = std::chrono::steady_clock::now();
        const MatchingResult r = bm.maximumMatching();
        const double secs = elapsed(t0);
        std::cout << "core19 perf: matching 4000+4000/32k edges " << secs
                  << " s\n";
        CHECK(r.pairs.size() == static_cast<std::size_t>(n));
        CHECK(secs < 5.0);
    }
    {
        ReedSolomon rs(16, 4);
        Lcg rng{2718};
        const auto data = randomData(rng, 16, 64 * 1024);
        const auto t0 = std::chrono::steady_clock::now();
        const auto shards = rs.encode(data);
        std::vector<std::optional<ReedSolomon::Shard>> slots(20);
        for (int i = 0; i < 20; ++i)
            if (i % 5 != 0)
                slots[static_cast<std::size_t>(i)] =
                    shards[static_cast<std::size_t>(i)];
        const auto back = rs.decode(slots);
        const double secs = elapsed(t0);
        std::cout << "core19 perf: reedsolomon 16+4 x 64KiB enc+dec "
                  << secs << " s\n";
        CHECK(back == data && secs < 5.0);
    }
}

int main() {
    testTwoSatBasics();
    testTwoSatSugarAndUnsat();
    testTwoSatVsBruteForce();
    testTwoSatJson();
    testMatchingBasics();
    testMatchingVsBruteForce();
    testMatchingJson();
    testReedSolomonBasics();
    testReedSolomonLarger();
    testPerfSmoke();
    std::cout << "core19: " << (g_checks - g_failures) << "/" << g_checks
              << " checks passed\n";
    return g_failures == 0 ? 0 : 1;
}
