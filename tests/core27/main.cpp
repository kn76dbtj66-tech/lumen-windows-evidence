// LUMEN core27 tests: exact weighted set cover, exact weighted
// feedback vertex set, Edmonds minimum arborescence. Build from
// project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core27/*.cpp tests/core27/main.cpp -o build/tmp/core27_tests
//   build/tmp/core27_tests
#include <algorithm>
#include <bit>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <queue>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core27/arborescence.hpp"
#include "lumen/core27/feedback_vertex.hpp"
#include "lumen/core27/set_cover.hpp"

using namespace lumen::core27;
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
        return lo + static_cast<int>(below(
                        static_cast<std::uint32_t>(hi - lo + 1)));
    }
    bool chance(int pct) { return static_cast<int>(below(100)) < pct; }
};
static std::string nid(const char* p, int i) {
    return std::string(p) + std::to_string(i);
}
template <typename F>
static double timed(const char* label, F&& f) {
    auto t0 = std::chrono::steady_clock::now();
    f();
    double s = std::chrono::duration<double>(
                   std::chrono::steady_clock::now() - t0)
                   .count();
    std::cout << "perf " << label << ": " << s << " s\n";
    return s;
}

// ---------------- set cover ----------------
static void testSetCoverRandom(Lcg& rng) {
    for (int trial = 0; trial < 300; ++trial) {
        const int ne = rng.range(1, 9), ns = rng.range(0, 13);
        SetCover sc;
        for (int i = 0; i < ne; ++i) sc.addElement(nid("e", i));
        struct S {
            std::string id;
            std::int64_t cost;
            std::set<int> els;
            bool blocked = false, forced = false;
        };
        std::vector<S> sets;
        for (int i = 0; i < ns; ++i) {
            S s;
            s.id = nid("s", i);
            s.cost = rng.range(0, 9);
            for (int e = 0; e < ne; ++e)
                if (rng.chance(35)) s.els.insert(e);
            if (s.els.empty()) s.els.insert(rng.range(0, ne - 1));
            std::vector<std::string> members;
            for (int e : s.els) members.push_back(nid("e", e));
            sc.addSet(s.id, s.cost, members);
            if (rng.chance(15)) {
                s.blocked = true;
                sc.setBlocked(s.id, true);
            } else if (rng.chance(15)) {
                s.forced = true;
                sc.setForced(s.id, true);
            }
            sets.push_back(s);
        }
        // Brute force over subsets of available sets.
        std::vector<S> avail;
        for (auto& s : sets)
            if (!s.blocked) avail.push_back(s);
        bool feas = false;
        std::int64_t bestCost = 0;
        std::vector<std::string> bestIds;
        const int m = static_cast<int>(avail.size());
        for (int mask = 0; mask < (1 << m); ++mask) {
            std::set<int> covered;
            std::int64_t cost = 0;
            std::vector<std::string> ids;
            bool ok = true;
            for (int i = 0; i < m; ++i) {
                if (avail[i].forced && !(mask & (1 << i))) ok = false;
                if (mask & (1 << i)) {
                    covered.insert(avail[i].els.begin(),
                                   avail[i].els.end());
                    cost += avail[i].cost;
                    ids.push_back(avail[i].id);
                }
            }
            if (!ok || static_cast<int>(covered.size()) != ne) continue;
            std::sort(ids.begin(), ids.end());
            if (!feas || cost < bestCost ||
                (cost == bestCost &&
                 (ids.size() < bestIds.size() ||
                  (ids.size() == bestIds.size() && ids < bestIds)))) {
                feas = true;
                bestCost = cost;
                bestIds = ids;
            }
        }
        SetCoverResult r = sc.solve();
        CHECK(r.feasible == feas);
        if (feas) {
            CHECK(r.totalCost == bestCost);
            CHECK(r.chosen == bestIds);
            CHECK(r.lowerBound <= r.totalCost);
            CHECK(r.gap == r.totalCost - r.lowerBound);
            CHECK(sc.verifyResult(r));
            CHECK(r.coveredCount == static_cast<std::size_t>(ne));
            for (auto& [e, c] : r.coverage) CHECK(c >= 1);
            for (auto& id : r.essentialSets)
                CHECK(std::find(r.chosen.begin(), r.chosen.end(), id) !=
                      r.chosen.end());
        } else {
            CHECK(!r.uncoverableElement.empty());
            // Named element truly uncoverable and lex smallest such.
            for (int e = 0; e < ne; ++e) {
                bool coverable = false;
                for (auto& s : avail) coverable |= s.els.count(e) > 0;
                if (!coverable) {
                    CHECK(r.uncoverableElement == nid("e", e));
                    break;
                }
            }
        }
    }
}
static void testSetCoverKnown() {
    SetCover sc;
    for (int i = 1; i <= 6; ++i) sc.addElement(nid("e", i));
    sc.addSet("left", 3, {"e1", "e2", "e3"});
    sc.addSet("right", 3, {"e4", "e5", "e6"});
    sc.addSet("whole", 7, {"e1", "e2", "e3", "e4", "e5", "e6"});
    auto r = sc.solve();
    CHECK(r.feasible && r.totalCost == 6);
    CHECK((r.chosen == std::vector<std::string>{"left", "right"}));
    CHECK(r.lowerBound <= 6 && sc.verifyResult(r));
    // Zero-cost padding must not win the fewest-sets tie.
    SetCover pad;
    pad.addElement("a");
    pad.addElement("b");
    pad.addSet("z", 2, {"a", "b"});
    pad.addSet("a0", 0, {"a"});
    auto rp = pad.solve();
    CHECK(rp.totalCost == 2);
    CHECK((rp.chosen == std::vector<std::string>{"z"}));
    // Essential set + forced what-if.
    SetCover es;
    es.addElement("x");
    es.addElement("y");
    es.addSet("only-x", 5, {"x"});
    es.addSet("both", 9, {"x", "y"});
    es.addSet("only-y", 5, {"y"});
    auto re = es.solve();
    CHECK(re.totalCost == 9);  // both beats 5+5
    es.setBlocked("both", true);
    re = es.solve();
    CHECK(re.totalCost == 10);
    CHECK(re.essentialSets.size() == 2);
    CHECK(re.gap == 0);  // dual bound tight here
    es.setBlocked("both", false);
    es.setForced("only-x", true);
    re = es.solve();
    CHECK(re.totalCost == 10 && re.forcedCost == 5);
    // Empty universe: empty cover, cost 0.
    SetCover empty;
    auto rn = empty.solve();
    CHECK(rn.feasible && rn.totalCost == 0 && rn.chosen.empty());
    // Throws.
    CHECK_THROWS(sc.addElement("e1"));
    CHECK_THROWS(sc.addSet("left", 1, {"e1"}));
    CHECK_THROWS(sc.addSet("new", 1, {}));
    CHECK_THROWS(sc.addSet("new", 1, {"nope"}));
    CHECK_THROWS(sc.addSet("new", 1, {"e1", "e1"}));
    CHECK_THROWS(sc.addSet("new", -1, {"e1"}));
    CHECK_THROWS(sc.removeElement("e1"));
    CHECK_THROWS(es.setBlocked("only-x", true));  // forced
    SetCover cap;
    for (int i = 0; i < 64; ++i) cap.addElement(nid("e", i));
    CHECK_THROWS(cap.addElement("e64"));
    CHECK(sc.stats().rejected > 0);
    // JSON round-trip + tamper.
    auto j = es.toJson();
    SetCover back = SetCover::fromJson(j);
    CHECK(back.toJson() == j);
    CHECK(back.solve().totalCost == es.solve().totalCost);
    json::Value bad = j;
    bad.set("format", json::Value("nope"));
    CHECK_THROWS(SetCover::fromJson(bad));
    bad = j;
    bad.set("extra", json::Value(1));
    CHECK_THROWS(SetCover::fromJson(bad));
    bad = j;
    json::Value st(json::Value::Object{});
    st.set("elementsAdded", json::Value(99));
    st.set("elementsRemoved", json::Value(0));
    st.set("setsAdded", json::Value(3));
    st.set("setsRemoved", json::Value(0));
    st.set("queries", json::Value(0));
    st.set("rejected", json::Value(0));
    bad.set("stats", st);
    CHECK_THROWS(SetCover::fromJson(bad));
}

// ---------------- feedback vertex set ----------------
static bool acyclicBrute(int n,
                         const std::vector<std::pair<int, int>>& edges,
                         const std::set<int>& removed) {
    std::vector<int> indeg(n, 0);
    std::map<int, std::vector<int>> adj;
    int alive = 0;
    for (int i = 0; i < n; ++i)
        if (!removed.count(i)) ++alive;
    for (auto& [f, t] : edges) {
        if (removed.count(f) || removed.count(t)) continue;
        adj[f].push_back(t);
        ++indeg[t];
    }
    std::queue<int> q;
    for (int i = 0; i < n; ++i)
        if (!removed.count(i) && indeg[i] == 0) q.push(i);
    int done = 0;
    while (!q.empty()) {
        int v = q.front();
        q.pop();
        ++done;
        for (int to : adj[v])
            if (--indeg[to] == 0) q.push(to);
    }
    return done == alive;
}
static void testFeedbackRandom(Lcg& rng) {
    for (int trial = 0; trial < 300; ++trial) {
        const int n = rng.range(1, 9);
        FeedbackVertexSet fv;
        std::vector<std::int64_t> w(n);
        std::vector<int> state(n, 0);  // 0 free 1 blocked 2 mustKeep
        for (int i = 0; i < n; ++i) {
            w[i] = rng.range(1, 5);
            fv.addNode(nid("v", i), w[i]);
            if (rng.chance(10)) {
                state[i] = 1;
                fv.setBlocked(nid("v", i), true);
            } else if (rng.chance(20)) {
                state[i] = 2;
                fv.setMustKeep(nid("v", i), true);
            }
        }
        std::vector<std::pair<int, int>> edges;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
                const bool self = i == j;
                if (rng.chance(self ? 10 : 30)) {
                    fv.addEdge(nid("v", i), nid("v", j));
                    edges.push_back({i, j});
                }
            }
        std::vector<int> freeNodes;
        std::set<int> blockedSet;
        for (int i = 0; i < n; ++i) {
            if (state[i] == 0) freeNodes.push_back(i);
            if (state[i] == 1) blockedSet.insert(i);
        }
        bool feas = false;
        std::int64_t bestW = 0;
        std::vector<std::string> bestIds;
        const int m = static_cast<int>(freeNodes.size());
        for (int mask = 0; mask < (1 << m); ++mask) {
            std::set<int> removed = blockedSet;
            std::int64_t weight = 0;
            std::vector<std::string> ids;
            for (int i = 0; i < m; ++i)
                if (mask & (1 << i)) {
                    removed.insert(freeNodes[i]);
                    weight += w[freeNodes[i]];
                    ids.push_back(nid("v", freeNodes[i]));
                }
            if (!acyclicBrute(n, edges, removed)) continue;
            std::sort(ids.begin(), ids.end());
            if (!feas || weight < bestW ||
                (weight == bestW && ids < bestIds)) {
                feas = true;
                bestW = weight;
                bestIds = ids;
            }
        }
        FeedbackResult r = fv.solve();
        CHECK(r.feasible == feas);
        if (feas) {
            CHECK(r.removalWeight == bestW);
            CHECK(r.removal == bestIds);
            CHECK(r.lowerBound <= r.removalWeight);
            CHECK(r.gap == r.removalWeight - r.lowerBound);
            CHECK(fv.verifyResult(r));
            CHECK(r.alreadyAcyclic == r.removal.empty());
        } else {
            CHECK(!r.witnessCycle.empty());
            std::set<std::pair<std::string, std::string>> eset;
            for (auto& [f, t] : edges)
                eset.insert({nid("v", f), nid("v", t)});
            const auto& cyc = r.witnessCycle;
            for (std::size_t i = 0; i < cyc.size(); ++i) {
                CHECK(eset.count({cyc[i], cyc[(i + 1) % cyc.size()]}));
                int idx = std::stoi(cyc[i].substr(1));
                CHECK(state[idx] == 2);
            }
        }
    }
}
static void testFeedbackKnown() {
    FeedbackVertexSet fv;
    const std::int64_t w[5] = {5, 1, 4, 2, 3};
    for (int i = 0; i < 5; ++i) fv.addNode(nid("v", i), w[i]);
    for (int i = 0; i < 5; ++i) fv.addEdge(nid("v", i), nid("v", (i + 1) % 5));
    auto r = fv.solve();
    CHECK(r.feasible && r.removalWeight == 1);
    CHECK((r.removal == std::vector<std::string>{"v1"}));
    CHECK(r.gap == 0);
    // DAG: nothing to remove.
    FeedbackVertexSet dag;
    dag.addNode("a");
    dag.addNode("b");
    dag.addEdge("a", "b");
    auto rd = dag.solve();
    CHECK(rd.feasible && rd.alreadyAcyclic && rd.removalWeight == 0);
    // Self-loop forces removal; pinned self-loop is infeasible.
    FeedbackVertexSet sl;
    sl.addNode("x", 3);
    sl.addNode("y", 1);
    sl.addEdge("x", "x");
    sl.addEdge("x", "y");
    auto rs = sl.solve();
    CHECK(rs.feasible &&
          (rs.removal == std::vector<std::string>{"x"}));
    sl.setMustKeep("x", true);
    rs = sl.solve();
    CHECK(!rs.feasible);
    CHECK((rs.witnessCycle == std::vector<std::string>{"x"}));
    // Throws.
    CHECK_THROWS(fv.addNode("v0"));
    CHECK_THROWS(fv.addNode("new", 0));
    CHECK_THROWS(fv.addEdge("v0", "v1"));
    CHECK_THROWS(fv.addEdge("v0", "nope"));
    CHECK_THROWS(fv.removeNode("v0"));
    CHECK_THROWS(sl.setBlocked("x", true));  // must-keep
    FeedbackVertexSet big;
    for (int i = 0; i < 23; ++i) big.addNode(nid("v", i));
    CHECK_THROWS(big.solve());  // past exact DP cap
    big.setBlocked("v22", true);
    CHECK(big.solve().feasible);
    // JSON.
    auto j = fv.toJson();
    FeedbackVertexSet back = FeedbackVertexSet::fromJson(j);
    CHECK(back.toJson() == j);
    CHECK(back.solve().removal == fv.solve().removal);
    json::Value bad = j;
    bad.set("format", json::Value("nope"));
    CHECK_THROWS(FeedbackVertexSet::fromJson(bad));
    bad = j;
    bad.set("extra", json::Value(1));
    CHECK_THROWS(FeedbackVertexSet::fromJson(bad));
}

// ---------------- arborescence ----------------
static void testArbRandom(Lcg& rng) {
    for (int trial = 0; trial < 300; ++trial) {
        const int n = rng.range(2, 7);
        Arborescence ar;
        for (int i = 0; i < n; ++i) ar.addNode(nid("v", i));
        ar.setRoot("v0");
        struct E {
            int f, t;
            std::int64_t cost;
            bool blocked = false, forced = false;
        };
        std::vector<E> edges;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                if (i != j && rng.chance(30)) {
                    E e{i, j, rng.range(0, 9), false, false};
                    ar.addEdge(nid("v", i), nid("v", j), e.cost);
                    if (rng.chance(10)) {
                        e.blocked = true;
                        ar.setEdgeBlocked(nid("v", i), nid("v", j), true);
                    }
                    edges.push_back(e);
                }
        for (auto& e : edges)
            if (!e.blocked && rng.chance(12)) {
                try {
                    ar.setEdgeForced(nid("v", e.f), nid("v", e.t), true);
                    e.forced = true;
                } catch (const std::invalid_argument&) {
                }
            }
        auto brute = [&](bool honourForced, bool& feas,
                         std::int64_t& best) {
            std::vector<E> avail;
            for (auto& e : edges)
                if (!e.blocked) avail.push_back(e);
            feas = false;
            best = 0;
            const int m = static_cast<int>(avail.size());
            for (int mask = 0; mask < (1 << m); ++mask) {
                if (std::popcount(static_cast<unsigned>(mask)) !=
                    n - 1)
                    continue;
                std::vector<int> indeg(n, 0);
                std::map<int, std::vector<int>> adj;
                std::int64_t cost = 0;
                bool ok = true;
                for (int i = 0; i < m; ++i) {
                    if (honourForced && avail[i].forced &&
                        !(mask & (1 << i)))
                        ok = false;
                    if (mask & (1 << i)) {
                        if (++indeg[avail[i].t] > 1) ok = false;
                        adj[avail[i].f].push_back(avail[i].t);
                        cost += avail[i].cost;
                    }
                }
                if (!ok || indeg[0] != 0) continue;
                std::set<int> reached{0};
                std::queue<int> q;
                q.push(0);
                while (!q.empty()) {
                    int v = q.front();
                    q.pop();
                    for (int to : adj[v])
                        if (reached.insert(to).second) q.push(to);
                }
                if (static_cast<int>(reached.size()) != n) continue;
                if (!feas || cost < best) {
                    feas = true;
                    best = cost;
                }
            }
        };
        bool feasF, feasU;
        std::int64_t bestF, bestU;
        brute(true, feasF, bestF);
        brute(false, feasU, bestU);
        ArborescenceResult r = ar.solve();
        CHECK(r.feasible == feasF);
        CHECK(r.unforcedCost.has_value() == feasU);
        if (feasU) CHECK(*r.unforcedCost == bestU);
        if (feasF) {
            CHECK(r.totalCost == bestF);
            CHECK(r.forcedPenalty == bestF - bestU);
            CHECK(ar.verifyResult(r));
            CHECK(static_cast<int>(r.chosen.size()) == n - 1);
            std::map<std::string, int> depth;
            for (auto& tn : r.nodes) depth[tn.id] = tn.depth;
            CHECK(depth["v0"] == 0);
            for (auto& tn : r.nodes)
                if (tn.parent)
                    CHECK(depth[tn.id] == depth[*tn.parent] + 1);
        } else {
            CHECK(!r.infeasibleReason.empty());
            if (!feasU) CHECK(!r.unreachable.empty());
        }
    }
}
static void testArbKnown() {
    // Cheapest-incoming cycle: Edmonds must contract.
    Arborescence ar;
    ar.addNode("r");
    ar.addNode("a");
    ar.addNode("b");
    ar.setRoot("r");
    ar.addEdge("r", "a", 10);
    ar.addEdge("r", "b", 10);
    ar.addEdge("a", "b", 1);
    ar.addEdge("b", "a", 1);
    auto r = ar.solve();
    CHECK(r.feasible && r.totalCost == 11);
    CHECK(ar.verifyResult(r));
    // Forced penalty.
    Arborescence fp;
    fp.addNode("r");
    fp.addNode("a");
    fp.addNode("b");
    fp.setRoot("r");
    fp.addEdge("r", "a", 1);
    fp.addEdge("r", "b", 1);
    fp.addEdge("a", "b", 5);
    fp.setEdgeForced("a", "b", true);
    auto rf = fp.solve();
    CHECK(rf.feasible && rf.totalCost == 6);
    CHECK(rf.unforcedCost && *rf.unforcedCost == 2);
    CHECK(rf.forcedPenalty == 4);
    // Forced edge that cannot be extended.
    Arborescence fx;
    fx.addNode("r");
    fx.addNode("x");
    fx.addNode("y");
    fx.setRoot("r");
    fx.addEdge("r", "y", 1);
    fx.addEdge("y", "x", 1);
    fx.addEdge("x", "y", 1);
    fx.setEdgeForced("x", "y", true);
    auto rx = fx.solve();
    CHECK(!rx.feasible);
    CHECK(rx.infeasibleReason == "forced edges cannot be extended");
    CHECK(rx.unforcedCost && *rx.unforcedCost == 2);
    // Unreachable named; no root; single node.
    Arborescence un;
    un.addNode("r");
    un.addNode("lost");
    auto ru = un.solve();
    CHECK(!ru.feasible && ru.infeasibleReason == "no root set");
    un.setRoot("r");
    ru = un.solve();
    CHECK(!ru.feasible);
    CHECK((ru.unreachable == std::vector<std::string>{"lost"}));
    un.setBlocked("lost", true);
    ru = un.solve();
    CHECK(ru.feasible && ru.totalCost == 0 && ru.chosen.empty());
    // Throws.
    CHECK_THROWS(ar.addEdge("a", "a", 1));
    CHECK_THROWS(ar.addEdge("r", "a", 1));       // parallel
    CHECK_THROWS(ar.addEdge("r", "nope", 1));
    CHECK_THROWS(ar.addEdge("a", "r", -1));
    CHECK_THROWS(ar.setBlocked("r", true));      // root
    CHECK_THROWS(ar.setEdgeForced("a", "r", true));  // unknown edge
    ar.addEdge("a", "r", 1);
    CHECK_THROWS(ar.setEdgeForced("a", "r", true));  // into root
    CHECK_THROWS(ar.removeNode("a"));
    Arborescence cyc;
    cyc.addNode("r");
    cyc.addNode("a");
    cyc.addNode("b");
    cyc.setRoot("r");
    cyc.addEdge("a", "b", 1);
    cyc.addEdge("b", "a", 1);
    cyc.setEdgeForced("a", "b", true);
    CHECK_THROWS(cyc.setEdgeForced("b", "a", true));  // forced cycle
    cyc.addEdge("r", "b", 1);
    CHECK_THROWS(cyc.setEdgeForced("r", "b", true));  // forced indegree
    // JSON (incl. null root round-trip).
    auto j = fp.toJson();
    Arborescence back = Arborescence::fromJson(j);
    CHECK(back.toJson() == j);
    CHECK(back.solve().totalCost == 6);
    Arborescence noroot;
    noroot.addNode("solo");
    auto j2 = noroot.toJson();
    CHECK(Arborescence::fromJson(j2).toJson() == j2);
    json::Value bad = j;
    bad.set("format", json::Value("nope"));
    CHECK_THROWS(Arborescence::fromJson(bad));
    bad = j;
    bad.set("extra", json::Value(1));
    CHECK_THROWS(Arborescence::fromJson(bad));
}

// ---------------- perf smoke ----------------
static void testPerf() {
    timed("setcover 60el/105sets", [] {
        SetCover sc;
        for (int i = 0; i < 60; ++i) sc.addElement(nid("e", i));
        for (int i = 0; i < 60; ++i)
            sc.addSet(nid("single", i), 5, {nid("e", i)});
        for (int i = 0; i < 30; ++i)
            sc.addSet(nid("pair", i), 9,
                      {nid("e", 2 * i), nid("e", 2 * i + 1)});
        for (int i = 0; i < 15; ++i)
            sc.addSet(nid("quad", i), 17,
                      {nid("e", 4 * i), nid("e", 4 * i + 1),
                       nid("e", 4 * i + 2), nid("e", 4 * i + 3)});
        auto r = sc.solve();
        CHECK(r.feasible && r.totalCost == 255 && r.gap == 0);
    });
    timed("feedback 22 nodes dense", [] {
        FeedbackVertexSet fv;
        Lcg rng{42};
        for (int i = 0; i < 22; ++i) fv.addNode(nid("v", i), rng.range(1, 9));
        for (int i = 0; i < 22; ++i)
            for (int j = 0; j < 22; ++j)
                if (i != j && rng.chance(25))
                    fv.addEdge(nid("v", i), nid("v", j));
        auto r = fv.solve();
        CHECK(r.feasible && fv.verifyResult(r));
    });
    timed("arborescence 256 nodes/~6000 edges", [] {
        Arborescence ar;
        Lcg rng{7};
        for (int i = 0; i < 256; ++i) ar.addNode(nid("v", i));
        ar.setRoot("v0");
        for (int i = 1; i < 256; ++i)  // guarantee reachability
            ar.addEdge(nid("v", i - 1), nid("v", i), rng.range(1, 50));
        for (int k = 0; k < 6000; ++k) {
            int f = rng.range(0, 255), t = rng.range(0, 255);
            if (f == t || ar.hasEdge(nid("v", f), nid("v", t))) continue;
            ar.addEdge(nid("v", f), nid("v", t), rng.range(0, 100));
        }
        auto r = ar.solve();
        CHECK(r.feasible && ar.verifyResult(r));
        CHECK(r.chosen.size() == 255);
    });
}

int main() {
    Lcg rng{0xC027};
    testSetCoverRandom(rng);
    testSetCoverKnown();
    testFeedbackRandom(rng);
    testFeedbackKnown();
    testArbRandom(rng);
    testArbKnown();
    testPerf();
    std::cout << "core27: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures ? 1 : 0;
}
