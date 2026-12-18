// LUMEN core26 tests: Kemeny rank aggregation, labelled graph
// isomorphism, optimal binary search tree. Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core26/*.cpp tests/core26/main.cpp -o build/tmp/core26_tests
//   build/tmp/core26_tests
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core26/graph_isomorphism.hpp"
#include "lumen/core26/kemeny_rank.hpp"
#include "lumen/core26/optimal_search_tree.hpp"

using namespace lumen::core26;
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
    template <typename T>
    void shuffle(std::vector<T>& v) {
        for (std::size_t i = v.size(); i > 1; --i)
            std::swap(v[i - 1], v[below(static_cast<std::uint32_t>(i))]);
    }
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
static std::string nid(const char* p, int i) {
    return std::string(p) + (i < 10 ? "0" : "") + std::to_string(i);
}

// ---------------------------------------------------------------- kemeny
static void testKemenyBasics() {
    KemenyRank k;
    auto empty = k.solve();
    CHECK(empty.feasible && empty.order.empty() && empty.score == 0);
    CHECK(!empty.condorcetWinner);
    CHECK(k.verifyResult(empty));
    // Condorcet cycle: a>b, b>c, c>a each 2-1. Every order
    // disagrees with 4 units; lower bound 3, gap 1, no winner.
    for (const char* c : {"a", "b", "c"}) k.addCandidate(c);
    k.addBallot("v1", {"a", "b", "c"});
    k.addBallot("v2", {"b", "c", "a"});
    k.addBallot("v3", {"c", "a", "b"});
    auto r = k.solve();
    CHECK(r.feasible && r.score == 4 && r.lowerBound == 3 && r.gap == 1);
    CHECK(r.totalPairWeight == 9 && r.agreement == 5);
    CHECK(!r.condorcetWinner);
    CHECK((r.order == std::vector<std::string>{"a", "b", "c"}));
    CHECK(k.scoreOf(r.order) == 4);
    CHECK(k.verifyOrder(r.order) && k.verifyResult(r));
    CHECK(k.pairWeight("a", "b") == 2 && k.pairWeight("b", "a") == 1);
    // Unanimous: zero score, Condorcet winner is the top.
    KemenyRank u;
    for (const char* c : {"x", "y", "z"}) u.addCandidate(c);
    u.addBallot("v1", {"y", "x", "z"}, 5);
    u.addBallot("v2", {"y", "z", "x"}, 1);
    auto ur = u.solve();
    CHECK(ur.order.front() == "y");
    CHECK(ur.condorcetWinner && *ur.condorcetWinner == "y");
    CHECK(ur.score == 1);  // only v2's z>x is overridden
    // Partial ballot: unranked pair expresses nothing.
    KemenyRank p;
    for (const char* c : {"a", "b", "c"}) p.addCandidate(c);
    p.addBallot("v1", {"c", "a"}, 7);
    auto pr = p.solve();
    CHECK(pr.totalPairWeight == 7 && pr.score == 0);
    CHECK(p.pairWeight("b", "a") == 0 && p.pairWeight("a", "b") == 0);
    CHECK(pr.order.front() == "b" || pr.order.front() == "c");
    // Lexicographically smallest among optima: b anywhere except
    // constrained c before a; smallest lex order is b,c,a.
    CHECK((pr.order == std::vector<std::string>{"b", "c", "a"}));
    // Pin forces position; pin past active end is infeasible.
    p.setPinnedPosition("a", 0);
    auto pinr = p.solve();
    CHECK(pinr.feasible && pinr.order.front() == "a" && pinr.score == 7);
    p.setPinnedPosition("a", std::nullopt);
    p.setPinnedPosition("a", 3);
    auto bad = p.solve();
    CHECK(!bad.feasible && bad.order.empty());
    CHECK(bad.infeasibleReason.find("'a'") != std::string::npos);
    CHECK(p.verifyResult(bad));
    // Blocked candidate/ballot are excluded and listed.
    KemenyRank bl;
    for (const char* c : {"a", "b", "c"}) bl.addCandidate(c);
    bl.addBallot("v1", {"a", "b", "c"}, 3);
    bl.addBallot("v2", {"c", "b", "a"}, 10, true);
    bl.setCandidateBlocked("c", true);
    auto br = bl.solve();
    CHECK((br.order == std::vector<std::string>{"a", "b"}));
    CHECK(br.score == 0 && br.totalPairWeight == 3);
    CHECK((br.blockedCandidates == std::vector<std::string>{"c"}));
    CHECK((br.blockedBallots == std::vector<std::string>{"v2"}));
    CHECK(bl.pairWeight("c", "a") == 0);
    // Rejections are atomic.
    auto before = bl.stats();
    CHECK_THROWS(bl.addCandidate("a"));
    CHECK_THROWS(bl.addBallot("v1", {"a"}));
    CHECK_THROWS(bl.addBallot("v9", {}));
    CHECK_THROWS(bl.addBallot("v9", {"a", "a"}));
    CHECK_THROWS(bl.addBallot("v9", {"nope"}));
    CHECK_THROWS(bl.addBallot("v9", {"a"}, 0));
    CHECK_THROWS(bl.removeCandidate("a"));  // still ranked
    CHECK_THROWS(bl.setPinnedPosition("c", 0));  // blocked
    bl.setPinnedPosition("a", 0);
    CHECK_THROWS(bl.setPinnedPosition("b", 0));  // position taken
    CHECK_THROWS(bl.setCandidateBlocked("a", true));  // pinned
    CHECK_THROWS(bl.scoreOf(std::vector<std::string>{"b", "a"}));
    CHECK_THROWS(bl.pairWeight("a", "a"));
    CHECK(bl.stats().rejected > before.rejected);
    CHECK(bl.candidateCount() == 3 && bl.ballotCount() == 2);
    // JSON round-trip + tamper.
    auto doc = bl.toJson();
    auto back = KemenyRank::fromJson(doc);
    CHECK(back.solve() == bl.solve());
    CHECK(back.stats().candidatesAdded == bl.stats().candidatesAdded);
    auto tampered = bl.toJson();
    field(tampered, "schema") = json::Value("lumen-core26-kemeny/2");
    CHECK_THROWS(KemenyRank::fromJson(tampered));
    tampered = bl.toJson();
    field(field(tampered, "stats"), "ballotsAdded") = json::Value(99);
    CHECK_THROWS(KemenyRank::fromJson(tampered));
    tampered = bl.toJson();
    auto& cands = field(tampered, "candidates").arrayRef();
    std::swap(cands[0], cands[1]);  // unsorted
    CHECK_THROWS(KemenyRank::fromJson(tampered));
    CHECK(!bl.explain().empty());
}

static void testKemenyRandom() {
    Lcg rng{0xC0FFEE};
    for (int trial = 0; trial < 300; ++trial) {
        int n = rng.range(1, 8);
        KemenyRank k;
        std::vector<std::string> ids;
        std::vector<bool> blocked(n, false);
        std::vector<int> pin(n, -1);
        for (int i = 0; i < n; ++i) {
            ids.push_back(nid("c", i));
            blocked[i] = rng.chance(15);
            k.addCandidate(ids[i], blocked[i]);
        }
        int nb = rng.range(0, 8);
        struct B { std::vector<int> rank; int w; bool blocked; };
        std::vector<B> ballots;
        for (int b = 0; b < nb; ++b) {
            std::vector<int> perm(n);
            std::iota(perm.begin(), perm.end(), 0);
            rng.shuffle(perm);
            int take = rng.range(1, n);  // partial ballots too
            perm.resize(static_cast<std::size_t>(take));
            std::vector<std::string> ranking;
            for (int x : perm) ranking.push_back(ids[x]);
            int w = rng.range(1, 5);
            bool bb = rng.chance(15);
            k.addBallot(nid("v", b), ranking, w, bb);
            ballots.push_back({perm, w, bb});
        }
        // Random pin on an unblocked candidate, sometimes past end.
        std::vector<int> active;
        for (int i = 0; i < n; ++i)
            if (!blocked[i]) active.push_back(i);
        if (!active.empty() && rng.chance(40)) {
            int c = active[rng.below(static_cast<std::uint32_t>(active.size()))];
            int pos = rng.range(0, static_cast<int>(active.size()));
            k.setPinnedPosition(ids[c], pos);
            pin[c] = pos;
        }
        auto r = k.solve();
        // Brute force over permutations of active candidates.
        std::vector<int> perm = active;
        std::int64_t best = std::numeric_limits<std::int64_t>::max();
        std::vector<std::string> bestOrder;
        bool anyFeasible = false;
        std::int64_t total = 0;
        for (const auto& b : ballots) {
            if (b.blocked) continue;
            std::vector<int> rk;
            for (int x : b.rank)
                if (!blocked[x]) rk.push_back(x);
            total += b.w * static_cast<std::int64_t>(rk.size() *
                                                     (rk.size() - 1) / 2);
        }
        do {
            bool ok = true;
            for (std::size_t i = 0; i < perm.size(); ++i)
                if (pin[perm[i]] >= 0 &&
                    pin[perm[i]] != static_cast<int>(i))
                    ok = false;
            if (!ok) continue;
            anyFeasible = true;
            std::map<int, int> pos;
            for (std::size_t i = 0; i < perm.size(); ++i)
                pos[perm[i]] = static_cast<int>(i);
            std::int64_t score = 0;
            for (const auto& b : ballots) {
                if (b.blocked) continue;
                std::vector<int> rk;
                for (int x : b.rank)
                    if (!blocked[x]) rk.push_back(x);
                for (std::size_t i = 0; i < rk.size(); ++i)
                    for (std::size_t j = i + 1; j < rk.size(); ++j)
                        if (pos[rk[i]] > pos[rk[j]]) score += b.w;
            }
            std::vector<std::string> order;
            for (int x : perm) order.push_back(ids[x]);
            if (score < best || (score == best && order < bestOrder)) {
                best = score;
                bestOrder = order;
            }
        } while (std::next_permutation(perm.begin(), perm.end()));
        CHECK(r.feasible == anyFeasible);
        if (anyFeasible) {
            CHECK(r.score == best);
            CHECK(r.order == bestOrder);
            CHECK(k.scoreOf(r.order) == best);
            CHECK(r.lowerBound <= r.score && r.gap == r.score - r.lowerBound);
            CHECK(r.totalPairWeight == total);
            CHECK(r.agreement == total - best);
        }
        CHECK(k.verifyResult(r));
        auto back = KemenyRank::fromJson(k.toJson());
        CHECK(back.solve() == r);
    }
}

// ------------------------------------------------------------- graph iso
static GraphIsomorphism makeIso(
    const std::vector<std::string>& labelsA,
    const std::vector<std::pair<int, int>>& edgesA,
    const std::vector<std::string>& labelsB,
    const std::vector<std::pair<int, int>>& edgesB) {
    GraphIsomorphism g;
    for (std::size_t i = 0; i < labelsA.size(); ++i)
        g.addNode(IsoSide::A, nid("a", static_cast<int>(i)), labelsA[i]);
    for (std::size_t i = 0; i < labelsB.size(); ++i)
        g.addNode(IsoSide::B, nid("b", static_cast<int>(i)), labelsB[i]);
    for (auto [x, y] : edgesA) g.addEdge(IsoSide::A, nid("a", x), nid("a", y));
    for (auto [x, y] : edgesB) g.addEdge(IsoSide::B, nid("b", x), nid("b", y));
    return g;
}
static void testIsoBasics() {
    // Empty and single.
    GraphIsomorphism e;
    auto er = e.solve();
    CHECK(er.feasible && er.mapping.empty());
    CHECK(e.countIsomorphisms(10).count == 1);
    // C6 vs two triangles: same counts/labels/degrees, WL cannot
    // separate; search must prove infeasible.
    std::vector<std::string> six(6, "");
    auto c6 = makeIso(six, {{0,1},{1,2},{2,3},{3,4},{4,5},{5,0}},
                      six, {{0,1},{1,2},{2,0},{3,4},{4,5},{5,3}});
    auto cr = c6.solve();
    CHECK(!cr.feasible);
    CHECK(cr.infeasibleReason.find("exhausted") != std::string::npos);
    CHECK(c6.countIsomorphisms(10).count == 0);
    CHECK(c6.verifyResult(cr));
    // Automorphism counts (same graph both sides).
    auto empty4 = makeIso({"","","",""}, {}, {"","","",""}, {});
    auto ec = empty4.countIsomorphisms(100);
    CHECK(ec.count == 24 && !ec.truncated);
    auto trunc = empty4.countIsomorphisms(5);
    CHECK(trunc.count == 5 && trunc.truncated);
    std::vector<std::pair<int,int>> k4;
    for (int i = 0; i < 4; ++i)
        for (int j = i + 1; j < 4; ++j) k4.emplace_back(i, j);
    CHECK(makeIso({"","","",""}, k4, {"","","",""}, k4)
              .countIsomorphisms(100).count == 24);
    CHECK(makeIso({"","","",""}, {{0,1},{1,2},{2,3}},
                  {"","","",""}, {{0,1},{1,2},{2,3}})
              .countIsomorphisms(100).count == 2);  // path P4
    CHECK(makeIso({"","","","",""}, {{0,1},{1,2},{2,3},{3,4},{4,0}},
                  {"","","","",""}, {{0,1},{1,2},{2,3},{3,4},{4,0}})
              .countIsomorphisms(100).count == 10);  // cycle C5
    // Labels restrict: path with labelled end is rigid.
    auto lab = makeIso({"head","",""}, {{0,1},{1,2}},
                       {"","","head"}, {{0,1},{1,2}});
    auto lr = lab.solve();
    CHECK(lr.feasible);
    CHECK((lr.mapping == std::vector<std::pair<std::string,std::string>>{
              {"a00","b02"},{"a01","b01"},{"a02","b00"}}));
    CHECK(lab.verifyMapping(lr.mapping));
    CHECK(lab.countIsomorphisms(10).count == 1);
    // Structural refusals name the mismatch.
    auto counts = makeIso({"",""}, {}, {""}, {});
    CHECK(!counts.solve().feasible);
    CHECK(counts.solve().infeasibleReason.find("counts differ") !=
          std::string::npos);
    auto labels = makeIso({"x",""}, {}, {"y",""}, {});
    CHECK(labels.solve().infeasibleReason.find("label") !=
          std::string::npos);
    // Pin honoured; pin with differing labels infeasible by name.
    auto sq = makeIso({"","","",""}, {{0,1},{1,2},{2,3},{3,0}},
                      {"","","",""}, {{0,1},{1,2},{2,3},{3,0}});
    sq.pin("a00", "b02");
    auto sr = sq.solve();
    CHECK(sr.feasible && sr.mapping[0].second == "b02");
    CHECK(sq.verifyMapping(sr.mapping));
    CHECK(sq.countIsomorphisms(100).count == 2);
    auto pinLab = makeIso({"x",""}, {}, {"","x"}, {});
    pinLab.pin("a00", "b00");
    auto plr = pinLab.solve();
    CHECK(!plr.feasible);
    CHECK(plr.infeasibleReason.find("pinned pair") != std::string::npos);
    // Blocked nodes excluded with incident edges, listed.
    auto bl = makeIso({"","",""}, {{0,1},{1,2}}, {"",""}, {{0,1}});
    bl.setBlocked(IsoSide::A, "a02", true);
    auto blr = bl.solve();
    CHECK(blr.feasible && blr.activeA == 2 && blr.activeEdgesA == 1);
    CHECK((blr.blockedA == std::vector<std::string>{"a02"}));
    // Rejections.
    CHECK_THROWS(bl.addNode(IsoSide::A, "a00"));
    CHECK_THROWS(bl.addEdge(IsoSide::A, "a00", "a00"));
    CHECK_THROWS(bl.addEdge(IsoSide::A, "a00", "a01"));  // duplicate
    CHECK_THROWS(bl.addEdge(IsoSide::A, "a00", "zz"));
    CHECK_THROWS(bl.removeNode(IsoSide::A, "a00"));  // has edge
    CHECK_THROWS(bl.pin("a02", "b00"));              // blocked
    bl.pin("a00", "b00");
    CHECK_THROWS(bl.pin("a01", "b00"));              // B taken
    CHECK_THROWS(bl.setBlocked(IsoSide::A, "a00", true));  // pinned
    CHECK_THROWS(bl.countIsomorphisms(0));
    CHECK(!bl.verifyMapping({{"a00", "b01"}, {"a01", "b00"}}));  // pin
    // JSON round-trip + tamper.
    auto back = GraphIsomorphism::fromJson(bl.toJson());
    CHECK(back.solve() == bl.solve());
    auto tampered = bl.toJson();
    auto& edgesA = field(field(tampered, "sideA"), "edges").arrayRef();
    field(edgesA[0], "a") = json::Value("a02");  // unnormalised a02>a01
    CHECK_THROWS(GraphIsomorphism::fromJson(tampered));
    tampered = bl.toJson();
    field(field(tampered, "stats"), "pinsSet") = json::Value(7);
    CHECK_THROWS(GraphIsomorphism::fromJson(tampered));
    CHECK(!bl.explain().empty());
}

static void testIsoRandom() {
    Lcg rng{0xBADC0DE};
    for (int trial = 0; trial < 300; ++trial) {
        int n = rng.range(0, 8);
        std::vector<std::string> labels(n);
        const char* pool[3] = {"", "wash", "spot"};
        for (auto& l : labels) l = pool[rng.below(3)];
        std::set<std::pair<int,int>> edgeSet;
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                if (rng.chance(35)) edgeSet.emplace(i, j);
        // B is a permuted copy half the time, else independent.
        bool copy = rng.chance(50);
        std::vector<int> perm(n);
        std::iota(perm.begin(), perm.end(), 0);
        rng.shuffle(perm);  // A i -> B perm[i]
        std::vector<std::string> labelsB(n);
        std::set<std::pair<int,int>> edgesB;
        if (copy) {
            for (int i = 0; i < n; ++i) labelsB[perm[i]] = labels[i];
            for (auto [x, y] : edgeSet) {
                int a = perm[x], b = perm[y];
                if (a > b) std::swap(a, b);
                edgesB.emplace(a, b);
            }
        } else {
            for (auto& l : labelsB) l = pool[rng.below(3)];
            for (int i = 0; i < n; ++i)
                for (int j = i + 1; j < n; ++j)
                    if (rng.chance(35)) edgesB.emplace(i, j);
        }
        GraphIsomorphism g;
        for (int i = 0; i < n; ++i) {
            g.addNode(IsoSide::A, nid("a", i), labels[i]);
            g.addNode(IsoSide::B, nid("b", i), labelsB[i]);
        }
        for (auto [x, y] : edgeSet) g.addEdge(IsoSide::A, nid("a", x), nid("a", y));
        for (auto [x, y] : edgesB) g.addEdge(IsoSide::B, nid("b", x), nid("b", y));
        // Occasional pin (the true image when copying).
        std::optional<std::pair<int,int>> pin;
        if (n > 0 && rng.chance(30)) {
            int a = static_cast<int>(rng.below(static_cast<std::uint32_t>(n)));
            int b = copy ? perm[a]
                         : static_cast<int>(rng.below(static_cast<std::uint32_t>(n)));
            g.pin(nid("a", a), nid("b", b));
            pin = {a, b};
        }
        auto r = g.solve();
        // Brute force over B permutations in lex order.
        std::vector<int> bp(n);
        std::iota(bp.begin(), bp.end(), 0);
        std::uint64_t bruteCount = 0;
        std::vector<std::pair<std::string,std::string>> bruteFirst;
        do {
            bool ok = true;
            for (int i = 0; i < n && ok; ++i) {
                if (labels[i] != labelsB[bp[i]]) ok = false;
                if (pin && pin->first == i && pin->second != bp[i]) ok = false;
                for (int j = 0; j < n && ok; ++j) {
                    bool ea = edgeSet.count({std::min(i,j), std::max(i,j)}) &&
                              i != j;
                    bool eb = edgesB.count({std::min(bp[i],bp[j]),
                                            std::max(bp[i],bp[j])}) &&
                              bp[i] != bp[j];
                    if (ea != eb) ok = false;
                }
            }
            if (ok) {
                ++bruteCount;
                if (bruteFirst.empty())
                    for (int i = 0; i < n; ++i)
                        bruteFirst.emplace_back(nid("a", i), nid("b", bp[i]));
            }
        } while (std::next_permutation(bp.begin(), bp.end()));
        CHECK(r.feasible == (bruteCount > 0));
        if (bruteCount > 0) {
            CHECK(r.mapping == bruteFirst);
            CHECK(g.verifyMapping(r.mapping));
        }
        auto cnt = g.countIsomorphisms(100000);
        CHECK(cnt.count == bruteCount && !cnt.truncated);
        CHECK(g.verifyResult(r));
        auto back = GraphIsomorphism::fromJson(g.toJson());
        CHECK(back.solve() == r);
    }
}

// ------------------------------------------------------------ search tree
static void testSearchTreeBasics() {
    OptimalSearchTree t;
    auto empty = t.solve();
    CHECK(!empty.root && empty.weightedCost == 0 && empty.height == 0);
    CHECK(empty.minPossibleHeight == 0);
    CHECK(t.verifyResult(empty));
    CHECK(t.gapPath(0).empty());
    // Single key: cost = weight + both gaps, each 1 comparison.
    t.addKey("mid", 10, 3);
    t.setTrailingGap(2);
    auto one = t.solve();
    CHECK(one.root && *one.root == "mid");
    CHECK(one.weightedCost == 15 && one.totalWeight == 15);
    CHECK(one.expectedComparisons == 1.0 && one.height == 1);
    CHECK(one.optimalRootCount == 1);
    CHECK((t.searchPath("mid") == std::vector<std::string>{"mid"}));
    CHECK((t.gapPath(0) == std::vector<std::string>{"mid"}));
    CHECK((t.gapPath(1) == std::vector<std::string>{"mid"}));
    CHECK_THROWS(t.gapPath(2));
    CHECK_THROWS(t.searchPath("nope"));
    // Heavy middle key becomes root; classic textbook shape.
    OptimalSearchTree c;
    c.addKey("a", 1);
    c.addKey("b", 100);
    c.addKey("c", 1);
    auto cr = c.solve();
    CHECK(cr.root && *cr.root == "b");
    CHECK(cr.weightedCost == 100 + 2 + 2);
    CHECK(cr.height == 2 && cr.minPossibleHeight == 2);
    CHECK(c.verifyTree(cr.nodes, cr.weightedCost));
    CHECK(!c.verifyTree(cr.nodes, cr.weightedCost + 1));
    // Pinned root pays a stated penalty.
    c.setPinnedRoot("a");
    auto pr = c.solve();
    CHECK(pr.root && *pr.root == "a");
    CHECK(pr.unpinnedCost == 104);
    CHECK(pr.weightedCost == 1 + 2 * 100 + 3 * 1);
    CHECK(pr.pinPenalty == pr.weightedCost - 104);
    CHECK(c.verifyTree(pr.nodes, pr.weightedCost));
    CHECK_THROWS(c.removeKey("a"));  // pinned root
    c.setPinnedRoot(std::nullopt);
    CHECK(c.solve().pinPenalty == 0);
    // All-zero weights: cost 0, expectation undefined -> 0, and
    // ties take the smallest root recursively (a chain right).
    OptimalSearchTree z;
    z.addKey("a", 0);
    z.addKey("b", 0);
    z.addKey("c", 0);
    auto zr = z.solve();
    CHECK(zr.weightedCost == 0 && zr.expectedComparisons == 0.0);
    CHECK(zr.root && *zr.root == "a");
    CHECK(zr.optimalRootCount == 3);
    CHECK(zr.height == 3);
    // Gap weight can pull the root: misses before "a" dominate.
    OptimalSearchTree g;
    g.addKey("a", 1, 1000);
    g.addKey("b", 1);
    g.addKey("c", 1);
    auto gr = g.solve();
    CHECK(gr.root && *gr.root == "a");
    CHECK(g.verifyTree(gr.nodes, gr.weightedCost));
    // Rejections.
    CHECK_THROWS(g.addKey("a"));
    CHECK_THROWS(g.addKey("d", -1));
    CHECK_THROWS(g.setWeight("a", -5));
    CHECK_THROWS(g.setTrailingGap(-1));
    CHECK_THROWS(g.removeKey("a"));  // non-zero gapBefore
    CHECK_THROWS(g.setPinnedRoot("nope"));
    g.setGapBefore("a", 0);
    g.removeKey("a");
    CHECK(g.keyCount() == 2);
    // JSON round-trip + tamper.
    c.setPinnedRoot("c");
    auto back = OptimalSearchTree::fromJson(c.toJson());
    CHECK(back.solve() == c.solve());
    auto tampered = c.toJson();
    auto& keys = field(tampered, "keys").arrayRef();
    std::swap(keys[0], keys[1]);
    CHECK_THROWS(OptimalSearchTree::fromJson(tampered));
    tampered = c.toJson();
    field(tampered, "pinnedRoot") = json::Value("ghost");
    CHECK_THROWS(OptimalSearchTree::fromJson(tampered));
    tampered = c.toJson();
    field(field(tampered, "stats"), "keysAdded") = json::Value(42);
    CHECK_THROWS(OptimalSearchTree::fromJson(tampered));
    CHECK(!c.explain().empty());
}

static void testSearchTreeRandom() {
    Lcg rng{0xFEED};
    for (int trial = 0; trial < 300; ++trial) {
        int n = rng.range(0, 8);
        OptimalSearchTree t;
        std::vector<std::int64_t> w(n), gap(n + 1);
        for (int i = 0; i < n; ++i) {
            w[i] = rng.range(0, 20);
            gap[i] = rng.range(0, 20);
            t.addKey(nid("k", i), w[i], gap[i]);
        }
        gap[n] = rng.range(0, 20);
        t.setTrailingGap(gap[n]);
        std::optional<int> pin;
        if (n > 0 && rng.chance(30)) {
            pin = rng.range(0, n - 1);
            t.setPinnedRoot(nid("k", *pin));
        }
        auto r = t.solve();
        // Brute force: enumerate every root choice recursively,
        // costing directly from depths.
        std::function<std::int64_t(int,int,int)> brute =
            [&](int i, int j, int depth) -> std::int64_t {
            // keys [i,j), gaps i..j; returns min cost contribution
            // with this subtree's root at `depth`.
            if (i >= j) return gap[i] * (depth);  // gap parent depth-1
            std::int64_t best = std::numeric_limits<std::int64_t>::max();
            for (int root = i; root < j; ++root) {
                if (depth == 0 && pin && root != *pin) continue;
                std::int64_t c = w[root] * (depth + 1) +
                                 brute(i, root, depth + 1) +
                                 brute(root + 1, j, depth + 1);
                best = std::min(best, c);
            }
            return best;
        };
        std::int64_t want = n ? brute(0, n, 0) : 0;
        CHECK(r.weightedCost == want);
        CHECK(r.pinPenalty == r.weightedCost - r.unpinnedCost);
        CHECK(r.unpinnedCost <= r.weightedCost);
        std::int64_t total = 0;
        for (auto x : w) total += x;
        for (auto x : gap) total += x;
        CHECK(r.totalWeight == total);
        if (total > 0)
            CHECK(std::abs(r.expectedComparisons -
                           static_cast<double>(want) /
                               static_cast<double>(total)) < 1e-12);
        CHECK(t.verifyTree(r.nodes, r.weightedCost));
        CHECK(t.verifyResult(r));
        if (n > 0) {
            auto path = t.searchPath(nid("k", n / 2));
            CHECK(!path.empty() && path.back() == nid("k", n / 2));
            CHECK(path.front() == *r.root);
            auto gp = t.gapPath(static_cast<std::size_t>(n));
            CHECK(!gp.empty() && gp.front() == *r.root);
        }
        auto back = OptimalSearchTree::fromJson(t.toJson());
        CHECK(back.solve() == r);
    }
}

// ------------------------------------------------------------------ perf
static void testPerf() {
    Lcg rng{12345};
    {
        KemenyRank k;
        const int n = 18;
        for (int i = 0; i < n; ++i) k.addCandidate(nid("c", i));
        for (int b = 0; b < 200; ++b) {
            std::vector<std::string> ranking;
            for (int i = 0; i < n; ++i) ranking.push_back(nid("c", i));
            rng.shuffle(ranking);
            k.addBallot(nid("v", b), ranking, rng.range(1, 9));
        }
        auto t0 = std::chrono::steady_clock::now();
        auto r = k.solve();
        double s = elapsed(t0);
        std::cout << "perf kemeny n=18 ballots=200: " << s << " s\n";
        CHECK(r.feasible && k.scoreOf(r.order) == r.score);
        CHECK(s < 10.0);
    }
    {
        const int n = 64;
        GraphIsomorphism g;
        for (int i = 0; i < n; ++i) {
            g.addNode(IsoSide::A, nid("a", i), i % 5 == 0 ? "wash" : "");
            g.addNode(IsoSide::B, nid("b", i), "");
        }
        std::vector<int> perm(n);
        std::iota(perm.begin(), perm.end(), 0);
        rng.shuffle(perm);
        for (int i = 0; i < n; ++i)
            if (i % 5 == 0) g.setLabel(IsoSide::B, nid("b", perm[i]), "wash");
        for (int i = 0; i < n; ++i)
            for (int j = i + 1; j < n; ++j)
                if (rng.chance(10)) {
                    g.addEdge(IsoSide::A, nid("a", i), nid("a", j));
                    g.addEdge(IsoSide::B, nid("b", perm[i]), nid("b", perm[j]));
                }
        auto t0 = std::chrono::steady_clock::now();
        auto r = g.solve();
        double s = elapsed(t0);
        std::cout << "perf graphiso n=64 permuted: " << s << " s (search "
                  << r.searchNodes << ")\n";
        CHECK(r.feasible && g.verifyMapping(r.mapping));
        CHECK(s < 10.0);
    }
    {
        OptimalSearchTree t;
        for (int i = 0; i < 512; ++i)
            t.addKey("k" + std::to_string(1000 + i), rng.range(0, 1000),
                     rng.range(0, 50));
        t.setTrailingGap(25);
        auto t0 = std::chrono::steady_clock::now();
        auto r = t.solve();
        double s = elapsed(t0);
        std::cout << "perf searchtree n=512: " << s << " s\n";
        CHECK(t.verifyTree(r.nodes, r.weightedCost));
        CHECK(s < 10.0);
    }
}

int main() {
    testKemenyBasics();
    testKemenyRandom();
    testIsoBasics();
    testIsoRandom();
    testSearchTreeBasics();
    testSearchTreeRandom();
    testPerf();
    std::cout << "core26: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
