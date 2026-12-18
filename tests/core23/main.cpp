// LUMEN core23 tests: exact cover, graph colouring, sequence
// alignment. Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core23/*.cpp tests/core23/main.cpp -o build/tmp/core23_tests
//   build/tmp/core23_tests
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core23/exact_cover.hpp"
#include "lumen/core23/graph_coloring.hpp"
#include "lumen/core23/sequence_alignment.hpp"

using namespace lumen::core23;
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
    int range(int lo, int hi) {
        return lo + static_cast<int>(below(static_cast<std::uint32_t>(hi - lo + 1)));
    }
    bool chance(int pct) { return static_cast<int>(below(100)) < pct; }
};
static double elapsed(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0)
        .count();
}
static json::Value& field(json::Value& v, const char* key) {
    for (auto& [k, val] : v.objectRef())
        if (k == key) return val;
    throw std::runtime_error("no field");
}

// ---------------------------------------------------------- exact cover
static void testCoverBasics() {
    ExactCover ec;
    for (const char* e : {"a", "b", "c", "d"}) ec.addElement(e);
    ec.addRow("r1", {"a", "b"});
    ec.addRow("r2", {"c", "d"});
    ec.addRow("r3", {"a", "c"});
    ec.addRow("r4", {"b", "d"});
    auto r = ec.solve(10);
    CHECK(r.status == CoverStatus::Multiple);
    CHECK(r.solutionsFound == 2 && r.exhausted && !r.countCapped);
    CHECK(ec.verifySolution(r.firstSolution));
    CHECK(ec.verifyResult(r));
    auto capped = ec.solve(1);
    CHECK(capped.status == CoverStatus::UnknownCapped);
    CHECK(capped.countCapped && !capped.exhausted);
    CHECK(capped.solutionsFound == 1);
    CHECK(ec.verifySolution(capped.firstSolution));
    auto capped2 = ec.solve(2);
    CHECK(capped2.status == CoverStatus::Multiple && capped2.countCapped);

    ec.setBlocked("r3", true);
    ec.setBlocked("r4", true);
    auto u = ec.solve(10);
    CHECK(u.status == CoverStatus::Unique && u.solutionsFound == 1);
    CHECK((u.firstSolution == std::vector<std::string>{"r1", "r2"}));
    CHECK(!ec.verifySolution({"r3", "r4"}));       // blocked
    CHECK(!ec.verifySolution({"r1"}));             // gap
    CHECK(!ec.verifySolution({"r1", "r2", "r1"})); // duplicate
    CHECK(!ec.verifySolution({"r1", "nope"}));
    auto tampered = u;
    tampered.solutionsFound = 5;
    CHECK(!ec.verifyResult(tampered));
    CHECK_THROWS(ec.solve(0));
    CHECK_THROWS(ec.solve(10001));
    CHECK_THROWS(ec.addElement("a"));
    CHECK_THROWS(ec.addRow("r1", {"a"}));
    CHECK_THROWS(ec.addRow("r9", {}));
    CHECK_THROWS(ec.addRow("r9", {"a", "a"}));
    CHECK_THROWS(ec.addRow("r9", {"zzz"}));
    CHECK_THROWS(ec.addRow("r9", {"a"}, true, true));
    CHECK_THROWS(ec.removeElement("a"));  // referenced
    CHECK_THROWS(ec.setMandatory("r3", true));  // blocked
    ec.setBlocked("r3", false);
    ec.setMandatory("r3", true);
    CHECK_THROWS(ec.setBlocked("r3", true));
    auto m = ec.solve(10);  // r3 mandatory, r4 blocked: no cover
    CHECK(m.status == CoverStatus::NoSolution && m.solutionsFound == 0);
    CHECK(m.firstSolution.empty() && m.mandatoryConflict.empty());
    CHECK(!ec.verifySolution({"r1", "r2"}));  // mandatory missing

    ExactCover conflict;
    conflict.addElement("x");
    conflict.addElement("y");
    conflict.addRow("p", {"x", "y"}, true);
    conflict.addRow("q", {"x"}, true);
    auto c = conflict.solve();
    CHECK(c.status == CoverStatus::NoSolution);
    CHECK((c.mandatoryConflict == std::vector<std::string>{"p", "q"}));

    ExactCover empty;
    auto e = empty.solve();
    CHECK(e.status == CoverStatus::Unique && e.solutionsFound == 1);
    CHECK(e.firstSolution.empty() && empty.verifySolution({}));

    // JSON round-trip + tamper.
    auto j = ec.toJson();
    auto back = ExactCover::fromJson(j);
    CHECK(back.solve(10).status == ec.solve(10).status);
    CHECK(back.rows().size() == ec.rows().size());
    auto bad = j;
    field(bad, "schema") = json::Value("nope");
    CHECK_THROWS(ExactCover::fromJson(bad));
    bad = j;
    field(field(bad, "stats"), "rowsAdded") = json::Value(999.0);
    CHECK_THROWS(ExactCover::fromJson(bad));
    bad = j;
    bad.set("surprise", json::Value(1));
    CHECK_THROWS(ExactCover::fromJson(bad));
    bad = j;
    auto& elems = field(bad, "elements").arrayRef();
    std::swap(elems[0], elems[1]);  // unsorted
    CHECK_THROWS(ExactCover::fromJson(bad));
    CHECK(ec.stats().rejected > 0);
    ec.clear();
    CHECK(ec.elementCount() == 0 && ec.rowCount() == 0);
    CHECK(ec.stats().elementsAdded == ec.stats().elementsRemoved);
    CHECK(ec.stats().rowsAdded == ec.stats().rowsRemoved);
}

static void testCoverRandom() {
    Lcg rng{0xC023};
    for (int trial = 0; trial < 300; ++trial) {
        int ne = rng.range(0, 8);
        int nr = rng.range(0, 12);
        ExactCover ec;
        for (int i = 0; i < ne; ++i) ec.addElement("e" + std::to_string(i));
        struct Row {
            std::set<int> elems;
            bool mand, blocked;
        };
        std::vector<Row> rows;
        for (int i = 0; i < nr && ne > 0; ++i) {
            std::set<int> elems;
            int sz = rng.range(1, ne);
            while (static_cast<int>(elems.size()) < sz)
                elems.insert(rng.range(0, ne - 1));
            bool mand = rng.chance(15);
            bool blocked = !mand && rng.chance(15);
            std::vector<std::string> names;
            for (int x : elems) names.push_back("e" + std::to_string(x));
            ec.addRow("r" + std::to_string(i), names, mand, blocked);
            rows.push_back({elems, mand, blocked});
        }
        // Oracle: exhaustive subsets.
        std::uint64_t oracle = 0;
        int R = static_cast<int>(rows.size());
        for (std::uint64_t mask = 0; mask < (1ULL << R); ++mask) {
            std::vector<int> cover(static_cast<std::size_t>(ne), 0);
            bool ok = true;
            for (int i = 0; i < R; ++i) {
                bool in = (mask >> i) & 1ULL;
                if (rows[static_cast<std::size_t>(i)].mand && !in) ok = false;
                if (rows[static_cast<std::size_t>(i)].blocked && in) ok = false;
                if (in)
                    for (int x : rows[static_cast<std::size_t>(i)].elems)
                        if (++cover[static_cast<std::size_t>(x)] > 1) ok = false;
            }
            for (int c : cover) ok &= c == 1;
            oracle += ok ? 1 : 0;
        }
        auto r = ec.solve(10000);
        CHECK(r.exhausted && !r.countCapped);
        CHECK(r.solutionsFound == oracle);
        CHECK(r.status == (oracle == 0   ? CoverStatus::NoSolution
                           : oracle == 1 ? CoverStatus::Unique
                                         : CoverStatus::Multiple));
        if (oracle > 0) CHECK(ec.verifySolution(r.firstSolution));
        CHECK(ec.verifyResult(r));
        auto r1 = ec.solve(1);
        CHECK(r1.solutionsFound == std::min<std::uint64_t>(oracle, 1));
        if (oracle == 0) CHECK(r1.status == CoverStatus::NoSolution);
        if (oracle >= 1 && r1.countCapped)
            CHECK(r1.status == CoverStatus::UnknownCapped);
    }
}

// ---------------------------------------------------------- colouring
static void testColorBasics() {
    GraphColoring g;
    for (int i = 0; i < 5; ++i) g.addNode("v" + std::to_string(i));
    for (int i = 0; i < 5; ++i)
        g.addEdge("v" + std::to_string(i), "v" + std::to_string((i + 1) % 5));
    auto r = g.solve();  // odd cycle
    CHECK(r.feasible && r.chromaticNumber == 3 && r.cliqueLowerBound == 2);
    CHECK(g.verifyColoring(r.coloring));
    CHECK(g.verifyResult(r));
    auto bad = r.coloring;
    bad[1].second = bad[0].second;
    CHECK(!g.verifyColoring(bad));
    CHECK_THROWS(g.addEdge("v0", "v0"));
    CHECK_THROWS(g.addEdge("v0", "v1"));  // duplicate (either order)
    CHECK_THROWS(g.addEdge("v1", "v0"));
    CHECK_THROWS(g.addEdge("v0", "nope"));
    CHECK_THROWS(g.addNode("v0"));
    CHECK_THROWS(g.setPinned("v0", 64));
    CHECK_THROWS(g.setPinned("v0", -2));

    g.setPinned("v0", 7);  // pin forces 8 colours
    auto p = g.solve();
    CHECK(p.feasible && p.chromaticNumber == 8);
    CHECK(g.verifyColoring(p.coloring));
    g.setPinned("v1", 7);  // adjacent equal pins
    auto cf = g.solve();
    CHECK(!cf.feasible && cf.chromaticNumber == 0);
    CHECK((cf.pinConflict == std::vector<std::string>{"v0", "v1"}));
    CHECK(g.verifyResult(cf));
    g.setPinned("v1", -1);
    g.setPinned("v0", -1);
    g.setBlocked("v0", true);  // remaining graph is a path
    auto b = g.solve();
    CHECK(b.chromaticNumber == 2);
    CHECK((b.blockedNodes == std::vector<std::string>{"v0"}));
    CHECK(b.coloring.size() == 4);
    CHECK(g.verifyColoring(b.coloring));

    GraphColoring clique;
    for (int i = 0; i < 6; ++i) clique.addNode("k" + std::to_string(i));
    for (int i = 0; i < 6; ++i)
        for (int j = i + 1; j < 6; ++j)
            clique.addEdge("k" + std::to_string(i), "k" + std::to_string(j));
    auto kr = clique.solve();
    CHECK(kr.chromaticNumber == 6 && kr.cliqueLowerBound == 6);

    GraphColoring empty;
    auto er = empty.solve();
    CHECK(er.feasible && er.chromaticNumber == 0 && er.coloring.empty());
    empty.addNode("solo");
    CHECK(empty.solve().chromaticNumber == 1);
    empty.removeNode("solo");
    CHECK(empty.nodeCount() == 0);
    CHECK(empty.stats().nodesAdded == empty.stats().nodesRemoved);

    auto j = g.toJson();
    auto back = GraphColoring::fromJson(j);
    CHECK(back.solve().chromaticNumber == g.solve().chromaticNumber);
    auto badj = j;
    field(badj, "schema") = json::Value("nope");
    CHECK_THROWS(GraphColoring::fromJson(badj));
    badj = j;
    field(field(badj, "stats"), "edgesAdded") = json::Value(999.0);
    CHECK_THROWS(GraphColoring::fromJson(badj));
    badj = j;
    auto& edges = field(badj, "edges").arrayRef();
    std::swap(field(edges[0], "a"), field(edges[0], "b"));  // unsorted pair
    CHECK_THROWS(GraphColoring::fromJson(badj));
}

static void testColorRandom() {
    Lcg rng{0xC010};
    for (int trial = 0; trial < 300; ++trial) {
        int n = rng.range(0, 8);
        GraphColoring g;
        std::vector<bool> blocked(static_cast<std::size_t>(n));
        std::vector<int> pin(static_cast<std::size_t>(n), -1);
        for (int i = 0; i < n; ++i) {
            blocked[static_cast<std::size_t>(i)] = rng.chance(15);
            if (rng.chance(25)) pin[static_cast<std::size_t>(i)] = rng.range(0, 2);
            g.addNode("n" + std::to_string(i), blocked[static_cast<std::size_t>(i)],
                      pin[static_cast<std::size_t>(i)]);
        }
        std::vector<std::pair<int, int>> edges;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                if (rng.chance(40)) {
                    g.addEdge("n" + std::to_string(i), "n" + std::to_string(j));
                    edges.emplace_back(i, j);
                }
        // Oracle over active nodes.
        std::vector<int> active;
        for (int i = 0; i < n; ++i)
            if (!blocked[static_cast<std::size_t>(i)]) active.push_back(i);
        bool pinConflict = false;
        for (auto [i, j] : edges)
            if (!blocked[static_cast<std::size_t>(i)] &&
                !blocked[static_cast<std::size_t>(j)] &&
                pin[static_cast<std::size_t>(i)] >= 0 &&
                pin[static_cast<std::size_t>(i)] == pin[static_cast<std::size_t>(j)])
                pinConflict = true;
        int oracleChrom = -1;
        if (!pinConflict) {
            int maxPin = -1;
            for (int i : active) maxPin = std::max(maxPin, pin[static_cast<std::size_t>(i)]);
            for (int k = active.empty() ? 0 : 1; oracleChrom < 0; ++k) {
                if (k <= maxPin) continue;
                std::vector<int> col(static_cast<std::size_t>(n), -1);
                std::function<bool(std::size_t)> go = [&](std::size_t t) {
                    if (t == active.size()) return true;
                    int v = active[t];
                    for (int c = 0; c < k; ++c) {
                        if (pin[static_cast<std::size_t>(v)] >= 0 &&
                            pin[static_cast<std::size_t>(v)] != c)
                            continue;
                        bool ok = true;
                        for (auto [i, j] : edges) {
                            if (i == v && col[static_cast<std::size_t>(j)] == c) ok = false;
                            if (j == v && col[static_cast<std::size_t>(i)] == c) ok = false;
                        }
                        if (!ok) continue;
                        col[static_cast<std::size_t>(v)] = c;
                        if (go(t + 1)) return true;
                        col[static_cast<std::size_t>(v)] = -1;
                    }
                    return false;
                };
                if (go(0)) oracleChrom = k;
            }
        }
        int oracleClique = 0;
        int A = static_cast<int>(active.size());
        for (std::uint64_t mask = 0; mask < (1ULL << A); ++mask) {
            std::vector<int> sub;
            for (int t = 0; t < A; ++t)
                if ((mask >> t) & 1ULL) sub.push_back(active[static_cast<std::size_t>(t)]);
            bool ok = true;
            for (std::size_t x = 0; x < sub.size(); ++x)
                for (std::size_t y = x + 1; y < sub.size(); ++y) {
                    bool has = false;
                    for (auto [i, j] : edges)
                        has |= (i == sub[x] && j == sub[y]) ||
                               (i == sub[y] && j == sub[x]);
                    ok &= has;
                }
            if (ok) oracleClique = std::max(oracleClique, static_cast<int>(sub.size()));
        }
        auto r = g.solve();
        CHECK(r.cliqueLowerBound == oracleClique);
        CHECK(r.feasible == !pinConflict);
        if (!pinConflict) {
            CHECK(r.chromaticNumber == oracleChrom);
            CHECK(g.verifyColoring(r.coloring));
            CHECK(r.coloring.size() == active.size());
            for (auto& [id, c] : r.coloring) CHECK(c >= 0 && c < std::max(oracleChrom, 1));
        } else {
            CHECK(r.pinConflict.size() == 2);
        }
        CHECK(g.verifyResult(r));
    }
}

// ---------------------------------------------------------- alignment
// Oracle: memoised recursion over (i,j,prevOp) — prevOp 0 none/diag,
// 1 Delete run, 2 Insert run. Independent of the Gotoh matrices.
static std::int64_t oracleGlobal(const std::vector<std::string>& a,
                                 const std::vector<std::string>& b,
                                 const AlignmentScoring& s) {
    int n = static_cast<int>(a.size()), m = static_cast<int>(b.size());
    std::map<std::tuple<int, int, int>, std::int64_t> memo;
    std::function<std::int64_t(int, int, int)> go =
        [&](int i, int j, int prev) -> std::int64_t {
        if (i == n && j == m) return 0;
        auto key = std::make_tuple(i, j, prev);
        auto it = memo.find(key);
        if (it != memo.end()) return it->second;
        std::int64_t best = -(std::int64_t{1} << 50);
        if (i < n && j < m)
            best = std::max(best, (a[static_cast<std::size_t>(i)] ==
                                           b[static_cast<std::size_t>(j)]
                                       ? s.match
                                       : s.mismatch) +
                                      go(i + 1, j + 1, 0));
        if (i < n)
            best = std::max(best, (prev == 1 ? s.gapExtend : s.gapOpen) +
                                      go(i + 1, j, 1));
        if (j < m)
            best = std::max(best, (prev == 2 ? s.gapExtend : s.gapOpen) +
                                      go(i, j + 1, 2));
        return memo[key] = best;
    };
    return go(0, 0, 0);
}
static std::int64_t oracleLocal(const std::vector<std::string>& a,
                                const std::vector<std::string>& b,
                                const AlignmentScoring& s) {
    std::int64_t best = 0;
    for (std::size_t i0 = 0; i0 <= a.size(); ++i0)
        for (std::size_t i1 = i0; i1 <= a.size(); ++i1)
            for (std::size_t j0 = 0; j0 <= b.size(); ++j0)
                for (std::size_t j1 = j0; j1 <= b.size(); ++j1) {
                    std::vector<std::string> sa(a.begin() + static_cast<long>(i0),
                                                a.begin() + static_cast<long>(i1));
                    std::vector<std::string> sb(b.begin() + static_cast<long>(j0),
                                                b.begin() + static_cast<long>(j1));
                    best = std::max(best, oracleGlobal(sa, sb, s));
                }
    return best;
}

static void testAlignBasics() {
    SequenceAlignment al;
    al.addSequence("show", {"intro", "verse", "chorus", "outro"});
    al.addSequence("recorded", {"intro", "chorus", "outro"});
    auto r = al.alignGlobal("show", "recorded");
    CHECK(r.score == 2 * 3 - 3);  // 3 matches, one gap-open
    CHECK(r.matches == 3 && r.gapRuns == 1 && r.gapResidues == 1);
    CHECK(r.identityPermille == 750);
    CHECK(al.verifyAlignment(al.sequence("show"), al.sequence("recorded"), r));
    CHECK(al.verifyResult(al.sequence("show"), al.sequence("recorded"), r));
    auto tampered = r;
    tampered.score += 1;
    CHECK(!al.verifyAlignment(al.sequence("show"), al.sequence("recorded"),
                              tampered));
    CHECK(!al.verifyResult(al.sequence("show"), al.sequence("recorded"),
                           tampered));

    // Affine: one 3-token dropped block (-3 + 2*-1 = -5) beats
    // three separate drops; check the run is a single run.
    auto block = al.alignGlobalTokens({"a", "x", "y", "z", "b"}, {"a", "b"});
    CHECK(block.score == 4 - 5);
    CHECK(block.gapRuns == 1 && block.gapResidues == 3);

    auto loc = al.alignLocalTokens({"p", "q", "a", "b", "c", "r"},
                                   {"s", "a", "b", "c", "t"});
    CHECK(loc.score == 6 && loc.matches == 3);
    CHECK(loc.beginA == 2 && loc.endA == 5 && loc.beginB == 1 && loc.endB == 4);
    auto none = al.alignLocalTokens({"a"}, {"b"});
    CHECK(none.score == 0 && none.ops.empty());
    CHECK(none.beginA == none.endA && none.beginB == none.endB);
    auto emptyG = al.alignGlobalTokens({}, {});
    CHECK(emptyG.score == 0 && emptyG.ops.empty());
    auto oneSide = al.alignGlobalTokens({"a", "b"}, {});
    CHECK(oneSide.score == -3 - 1 && oneSide.gapRuns == 1);
    CHECK(al.verifyAlignment({"a", "b"}, {}, oneSide));

    CHECK_THROWS(al.addSequence("show", {"x"}));
    CHECK_THROWS(al.addSequence("bad", {""}));
    CHECK_THROWS(al.alignGlobal("show", "nope"));
    CHECK_THROWS(al.setScoring({0, -1, -3, -1}));
    CHECK_THROWS(al.setScoring({2, 2, -3, -1}));
    CHECK_THROWS(al.setScoring({2, -1, -1, -3}));  // open > extend
    CHECK_THROWS(al.setScoring({2, -1, 1, 1}));    // positive gaps
    CHECK(al.scoring().match == 2);  // unchanged after rejects

    auto j = al.toJson();
    auto back = SequenceAlignment::fromJson(j);
    CHECK(back.alignGlobal("show", "recorded").score == r.score);
    auto badj = j;
    field(badj, "schema") = json::Value("nope");
    CHECK_THROWS(SequenceAlignment::fromJson(badj));
    badj = j;
    field(field(badj, "stats"), "sequencesAdded") = json::Value(999.0);
    CHECK_THROWS(SequenceAlignment::fromJson(badj));
    badj = j;
    field(field(badj, "scoring"), "match") = json::Value(-5.0);
    CHECK_THROWS(SequenceAlignment::fromJson(badj));
}

static void testAlignRandom() {
    Lcg rng{0xA116};
    const std::vector<AlignmentScoring> schemes = {
        {2, -1, -3, -1}, {3, -2, -5, -1}, {1, -1, -2, -2},
        {5, -4, -10, 0}, {2, 0, -4, -1}};
    for (int trial = 0; trial < 300; ++trial) {
        AlignmentScoring s = schemes[rng.below(
            static_cast<std::uint32_t>(schemes.size()))];
        SequenceAlignment al(s);
        auto randSeq = [&] {
            std::vector<std::string> v;
            int len = rng.range(0, 7);
            for (int i = 0; i < len; ++i)
                v.push_back(std::string(1, static_cast<char>('a' + rng.below(3))));
            return v;
        };
        auto a = randSeq(), b = randSeq();
        auto g = al.alignGlobalTokens(a, b);
        CHECK(g.score == oracleGlobal(a, b, s));
        CHECK(al.verifyAlignment(a, b, g));
        CHECK(al.verifyResult(a, b, g));
        auto l = al.alignLocalTokens(a, b);
        CHECK(l.score == oracleLocal(a, b, s));
        CHECK(al.verifyAlignment(a, b, l));
        CHECK(al.verifyResult(a, b, l));
    }
}

static void testPerfSmoke() {
    auto t0 = std::chrono::steady_clock::now();
    {
        ExactCover ec;  // 60 elements, planted partition + decoys
        for (int i = 0; i < 60; ++i) ec.addElement("e" + std::to_string(i));
        for (int r = 0; r < 20; ++r)
            ec.addRow("planted" + std::to_string(r),
                      {"e" + std::to_string(3 * r),
                       "e" + std::to_string(3 * r + 1),
                       "e" + std::to_string(3 * r + 2)});
        Lcg rng{7};
        for (int r = 0; r < 200; ++r) {
            std::set<std::string> els;
            while (els.size() < 3)
                els.insert("e" + std::to_string(rng.below(60)));
            ec.addRow("decoy" + std::to_string(r),
                      std::vector<std::string>(els.begin(), els.end()));
        }
        auto r = ec.solve(2);
        CHECK(r.solutionsFound >= 1);
        CHECK(ec.verifySolution(r.firstSolution));
        std::cout << "exactcover 60el/220rows: " << elapsed(t0) << "s\n";
    }
    t0 = std::chrono::steady_clock::now();
    {
        GraphColoring g;  // 100-cycle + a 30-clique elsewhere
        for (int i = 0; i < 100; ++i) g.addNode("c" + std::to_string(i));
        for (int i = 0; i < 100; ++i)
            g.addEdge("c" + std::to_string(i),
                      "c" + std::to_string((i + 1) % 100));
        auto r = g.solve();
        CHECK(r.chromaticNumber == 2 && r.cliqueLowerBound == 2);
        GraphColoring k;
        for (int i = 0; i < 30; ++i) k.addNode("k" + std::to_string(i));
        for (int i = 0; i < 30; ++i)
            for (int j = i + 1; j < 30; ++j)
                k.addEdge("k" + std::to_string(i), "k" + std::to_string(j));
        CHECK(k.solve().chromaticNumber == 30);
        std::cout << "coloring 100-cycle + 30-clique: " << elapsed(t0)
                  << "s\n";
    }
    t0 = std::chrono::steady_clock::now();
    {
        SequenceAlignment al;
        Lcg rng{9};
        std::vector<std::string> a, b;
        for (int i = 0; i < 512; ++i)
            a.push_back("t" + std::to_string(rng.below(40)));
        b = a;
        for (int i = 0; i < 512; i += 17) b[static_cast<std::size_t>(i)] = "zz";
        auto r = al.alignGlobalTokens(a, b);
        CHECK(al.verifyAlignment(a, b, r));
        std::cout << "alignment 512x512: " << elapsed(t0) << "s\n";
    }
}

int main() {
    testCoverBasics();
    testCoverRandom();
    testColorBasics();
    testColorRandom();
    testAlignBasics();
    testAlignRandom();
    testPerfSmoke();
    std::cout << "core23: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
