// LUMEN core30 tests: exact weighted matching (general graph),
// exact orienteering, exact quadratic assignment. Build from
// project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core30/*.cpp tests/core30/main.cpp -o build/tmp/core30_tests
//   build/tmp/core30_tests
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core30/orienteering.hpp"
#include "lumen/core30/quadratic_assignment.hpp"
#include "lumen/core30/weighted_matching.hpp"

using namespace lumen::core30;
namespace json = lumen::core::json;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                    \
    do {                                                               \
        ++g_checks;                                                    \
        if (!(cond)) {                                                 \
            ++g_failures;                                              \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";       \
        }                                                              \
    } while (0)
#define CHECK_THROWS(expr)                                             \
    do {                                                               \
        ++g_checks;                                                    \
        bool threw_ = false;                                           \
        try {                                                          \
            (void)(expr);                                              \
        } catch (const std::invalid_argument&) {                       \
            threw_ = true;                                             \
        }                                                              \
        if (!threw_) {                                                 \
            ++g_failures;                                              \
            std::cerr << "FAIL " << __LINE__                           \
                      << ": expected throw: " #expr "\n";              \
        }                                                              \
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
template <typename T>
static void checkJson(const T& obj) {
    json::Value v = obj.toJson();
    T back = T::fromJson(v);
    CHECK(back.toJson() == v);
    json::Value bad = v;
    bad.set("format", json::Value("nope/9"));
    CHECK_THROWS(T::fromJson(bad));
    json::Value bad2 = v;
    bad2.set("surprise", json::Value(1));
    CHECK_THROWS(T::fromJson(bad2));
    json::Value bad3 = v;
    json::Value st = *bad3.find("stats");
    st.set("queries", json::Value(-1.0));
    bad3.set("stats", st);
    CHECK_THROWS(T::fromJson(bad3));
}

// ---------------- weighted matching ----------------
static void testMatchingRandom(Lcg& rng) {
    for (int trial = 0; trial < 300; ++trial) {
        const int n = rng.range(0, 10);
        WeightedMatching wm;
        for (int i = 0; i < n; ++i) wm.addNode(nid("n", i));
        struct E { int u, v; std::int64_t w; bool forced = false; };
        std::vector<E> edges;
        std::map<std::pair<int, int>, std::int64_t> wmap;
        for (int u = 0; u < n; ++u)
            for (int v = u + 1; v < n; ++v)
                if (rng.chance(45)) {
                    auto w = static_cast<std::int64_t>(rng.range(-5, 6));
                    wm.addEdge(nid("n", u), nid("n", v), w);
                    edges.push_back({u, v, w, false});
                    wmap[{u, v}] = w;
                }
        std::vector<char> blocked(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i)
            if (rng.chance(15)) {
                wm.setBlocked(nid("n", i), true);
                blocked[static_cast<std::size_t>(i)] = 1;
            }
        std::vector<char> inForced(static_cast<std::size_t>(n), 0);
        for (auto& e : edges) {
            if (blocked[static_cast<std::size_t>(e.u)] ||
                blocked[static_cast<std::size_t>(e.v)] ||
                inForced[static_cast<std::size_t>(e.u)] ||
                inForced[static_cast<std::size_t>(e.v)])
                continue;
            if (rng.chance(15)) {
                wm.setForcedPair(nid("n", e.u), nid("n", e.v), true);
                e.forced = true;
                inForced[static_cast<std::size_t>(e.u)] = 1;
                inForced[static_cast<std::size_t>(e.v)] = 1;
            }
        }
        std::vector<int> active;
        for (int i = 0; i < n; ++i)
            if (!blocked[static_cast<std::size_t>(i)]) active.push_back(i);
        const int m = static_cast<int>(active.size());
        std::map<int, int> pos;
        for (int i = 0; i < m; ++i) pos[active[static_cast<std::size_t>(i)]] = i;
        // Brute force: enumerate matchings extending forced pairs.
        std::vector<std::string> partner(static_cast<std::size_t>(m));
        std::vector<char> used(static_cast<std::size_t>(m), 0);
        std::int64_t forcedW = 0;
        for (const auto& e : edges)
            if (e.forced) {
                partner[static_cast<std::size_t>(pos[e.u])] = nid("n", e.v);
                partner[static_cast<std::size_t>(pos[e.v])] = nid("n", e.u);
                used[static_cast<std::size_t>(pos[e.u])] = 1;
                used[static_cast<std::size_t>(pos[e.v])] = 1;
                forcedW += e.w;
            }
        std::int64_t bestW = std::numeric_limits<std::int64_t>::min();
        std::vector<std::string> bestPartner;
        std::function<void(int, std::int64_t)> dfs =
            [&](int i, std::int64_t w) {
                if (i == m) {
                    if (w > bestW ||
                        (w == bestW && partner < bestPartner)) {
                        bestW = w;
                        bestPartner = partner;
                    }
                    return;
                }
                if (used[static_cast<std::size_t>(i)]) {
                    dfs(i + 1, w);
                    return;
                }
                used[static_cast<std::size_t>(i)] = 1;
                partner[static_cast<std::size_t>(i)] = "";
                dfs(i + 1, w);
                for (int j = i + 1; j < m; ++j) {
                    if (used[static_cast<std::size_t>(j)]) continue;
                    auto it = wmap.find(
                        {active[static_cast<std::size_t>(i)],
                         active[static_cast<std::size_t>(j)]});
                    if (it == wmap.end()) continue;
                    used[static_cast<std::size_t>(j)] = 1;
                    partner[static_cast<std::size_t>(i)] =
                        nid("n", active[static_cast<std::size_t>(j)]);
                    partner[static_cast<std::size_t>(j)] =
                        nid("n", active[static_cast<std::size_t>(i)]);
                    dfs(i + 1, w + it->second);
                    partner[static_cast<std::size_t>(j)] = "";
                    used[static_cast<std::size_t>(j)] = 0;
                }
                partner[static_cast<std::size_t>(i)] = "";
                used[static_cast<std::size_t>(i)] = 0;
            };
        dfs(0, forcedW);
        // Independent upper bound.
        std::int64_t incident = 0;
        for (int i = 0; i < m; ++i) {
            if (inForced[static_cast<std::size_t>(
                    active[static_cast<std::size_t>(i)])])
                continue;
            std::int64_t best = 0;
            for (const auto& e : edges) {
                if (e.forced) continue;
                if (blocked[static_cast<std::size_t>(e.u)] ||
                    blocked[static_cast<std::size_t>(e.v)])
                    continue;
                if (inForced[static_cast<std::size_t>(e.u)] ||
                    inForced[static_cast<std::size_t>(e.v)])
                    continue;
                if (e.u == active[static_cast<std::size_t>(i)] ||
                    e.v == active[static_cast<std::size_t>(i)])
                    best = std::max(best, e.w);
            }
            incident += best;
        }
        const std::int64_t ub = forcedW + incident / 2;
        WeightedMatchingResult r = wm.solve();
        CHECK(r.feasible);
        CHECK(r.totalWeight == bestW);
        CHECK(r.upperBound == ub);
        CHECK(r.gap == ub - bestW);
        CHECK(r.gap >= 0);
        std::vector<std::pair<std::string, std::string>> pairs;
        std::set<std::string> matched;
        std::int64_t pairSum = 0;
        for (const auto& p : r.pairs) {
            pairs.push_back({p.a, p.b});
            matched.insert(p.a);
            matched.insert(p.b);
            pairSum += p.weight;
            CHECK(p.a < p.b);
        }
        CHECK(pairSum == r.totalWeight);
        CHECK(wm.verifyMatching(pairs, r.totalWeight));
        CHECK(!wm.verifyMatching(pairs, r.totalWeight + 1));
        for (int i = 0; i < m; ++i) {
            const std::string id =
                nid("n", active[static_cast<std::size_t>(i)]);
            if (bestPartner[static_cast<std::size_t>(i)].empty()) {
                CHECK(!matched.count(id));
                CHECK(std::find(r.unmatched.begin(), r.unmatched.end(),
                                id) != r.unmatched.end());
            } else {
                CHECK(matched.count(id) == 1);
                bool found = false;
                for (const auto& p : r.pairs)
                    if ((p.a == id &&
                         p.b == bestPartner[static_cast<std::size_t>(i)]) ||
                        (p.b == id &&
                         p.a == bestPartner[static_cast<std::size_t>(i)]))
                        found = true;
                CHECK(found);
            }
        }
        CHECK(wm.verifyResult(r));
        if (trial == 0) checkJson(wm);
    }
}
static void testMatchingDeterministic() {
    WeightedMatching wm;
    CHECK(wm.solve().totalWeight == 0);
    wm.addNode("a");
    wm.addNode("b");
    wm.addNode("c");
    wm.addEdge("a", "b", 5);
    wm.addEdge("b", "c", 5);
    wm.addEdge("a", "c", 5);
    auto r = wm.solve();
    // Lex smallest partner vector: "" < "b", so a stays unmatched.
    CHECK(r.totalWeight == 5);
    CHECK(r.pairs.size() == 1 && r.pairs[0].a == "b" &&
          r.pairs[0].b == "c");
    CHECK((r.unmatched == std::vector<std::string>{"a"}));
    CHECK(r.upperBound == 7);  // floor((5+5+5)/2)
    CHECK(r.gap == 2);
    wm.setWeight("a", "b", -3);
    wm.setWeight("b", "c", -1);
    wm.setWeight("a", "c", -2);
    r = wm.solve();
    CHECK(r.totalWeight == 0 && r.pairs.empty() && r.gap == 0);
    wm.setForcedPair("a", "c", true);
    r = wm.solve();
    CHECK(r.totalWeight == -2);
    CHECK(r.pairs.size() == 1 && r.pairs[0].forced);
    CHECK((r.forcedNodes == std::vector<std::string>{"a", "c"}));
    CHECK_THROWS(wm.addNode("a"));
    CHECK_THROWS(wm.addEdge("a", "a", 1));
    CHECK_THROWS(wm.addEdge("a", "b", 1));
    CHECK_THROWS(wm.addEdge("a", "zz", 1));
    CHECK_THROWS(wm.addEdge("b", "c", 1000001));
    CHECK_THROWS(wm.removeNode("a"));
    CHECK_THROWS(wm.setBlocked("a", true));       // forced pair
    CHECK_THROWS(wm.setForcedPair("a", "b", true));  // a already forced
    CHECK(wm.stats().rejected >= 7);
    wm.setForcedPair("a", "c", false);
    wm.setBlocked("a", true);
    CHECK_THROWS(wm.setForcedPair("a", "b", true));  // blocked endpoint
    r = wm.solve();
    CHECK((r.blockedNodes == std::vector<std::string>{"a"}));
    checkJson(wm);
    WeightedMatching big;
    for (int i = 0; i < 23; ++i) big.addNode(nid("x", i));
    CHECK_THROWS(big.solve());  // free-node cap, no approximation
}

// ---------------- orienteering ----------------
static void testOrienteeringRandom(Lcg& rng) {
    const std::int64_t kInf =
        std::numeric_limits<std::int64_t>::max() / 4;
    for (int trial = 0; trial < 300; ++trial) {
        const int n = rng.range(0, 8);
        Orienteering op;
        op.setStart("depot");
        std::vector<std::int64_t> prize(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i) {
            prize[static_cast<std::size_t>(i)] = rng.range(0, 9);
            op.addStop(nid("s", i), prize[static_cast<std::size_t>(i)]);
        }
        std::vector<char> blocked(static_cast<std::size_t>(n), 0),
            forced(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i) {
            if (rng.chance(15)) {
                op.setBlocked(nid("s", i), true);
                blocked[static_cast<std::size_t>(i)] = 1;
            } else if (rng.chance(20)) {
                op.setForced(nid("s", i), true);
                forced[static_cast<std::size_t>(i)] = 1;
            }
        }
        std::vector<int> active;
        for (int i = 0; i < n; ++i)
            if (!blocked[static_cast<std::size_t>(i)]) active.push_back(i);
        int endMode = rng.range(0, 2);  // 0 anywhere, 1 return, 2 stop
        int endStop = -1;
        if (endMode == 2 && !active.empty()) {
            endStop = active[static_cast<std::size_t>(
                rng.range(0, static_cast<int>(active.size()) - 1))];
            op.setEnd(nid("s", endStop));
        } else if (endMode == 1) {
            op.setEnd("depot");
        } else {
            endMode = 0;
        }
        const std::int64_t budget = rng.range(0, 25);
        op.setBudget(budget);
        // Legs among depot (-1) and stops.
        std::map<std::pair<int, int>, std::int64_t> leg;
        std::vector<int> endpoints = {-1};
        for (int i = 0; i < n; ++i) endpoints.push_back(i);
        auto ename = [](int i) {
            return i < 0 ? std::string("depot") : nid("s", i);
        };
        for (int a : endpoints)
            for (int b : endpoints) {
                if (a == b || !rng.chance(70)) continue;
                auto c = static_cast<std::int64_t>(rng.range(0, 9));
                op.addLeg(ename(a), ename(b), c);
                leg[{a, b}] = c;
            }
        // Brute force over all routes.
        std::int64_t bestPrize = -1, bestTime = 0;
        std::vector<std::string> bestRoute;
        std::int64_t witness = kInf;
        std::vector<int> route;
        std::vector<char> inRoute(static_cast<std::size_t>(n), 0);
        std::function<void(std::int64_t, std::int64_t)> dfs =
            [&](std::int64_t time, std::int64_t collected) {
                bool covers = true;
                for (int i = 0; i < n; ++i)
                    if (forced[static_cast<std::size_t>(i)] &&
                        !inRoute[static_cast<std::size_t>(i)])
                        covers = false;
                if (covers) {
                    std::int64_t total = time;
                    bool finishOk = true;
                    if (endMode == 2) {
                        finishOk = !route.empty() &&
                                   route.back() == endStop;
                    } else if (endMode == 1 && !route.empty()) {
                        auto it = leg.find({route.back(), -1});
                        if (it == leg.end())
                            finishOk = false;
                        else
                            total += it->second;
                    }
                    if (finishOk) {
                        witness = std::min(witness, total);
                        if (total <= budget) {
                            std::vector<std::string> names;
                            for (int i : route) names.push_back(nid("s", i));
                            if (collected > bestPrize ||
                                (collected == bestPrize &&
                                 (total < bestTime ||
                                  (total == bestTime &&
                                   names < bestRoute)))) {
                                bestPrize = collected;
                                bestTime = total;
                                bestRoute = names;
                            }
                        }
                    }
                }
                if (!route.empty() && route.back() == endStop) return;
                const int prev = route.empty() ? -1 : route.back();
                for (int i : active) {
                    if (inRoute[static_cast<std::size_t>(i)]) continue;
                    auto it = leg.find({prev, i});
                    if (it == leg.end()) continue;
                    inRoute[static_cast<std::size_t>(i)] = 1;
                    route.push_back(i);
                    dfs(time + it->second,
                        collected + prize[static_cast<std::size_t>(i)]);
                    route.pop_back();
                    inRoute[static_cast<std::size_t>(i)] = 0;
                }
            };
        dfs(0, 0);
        std::int64_t ub = 0;
        for (int i : active) ub += prize[static_cast<std::size_t>(i)];
        OrienteeringResult r = op.solve();
        CHECK(r.upperBound == ub);
        if (bestPrize < 0) {
            CHECK(!r.feasible);
            CHECK(r.witnessTime == (witness >= kInf ? -1 : witness));
            CHECK(r.gap == ub);
        } else {
            CHECK(r.feasible);
            CHECK(r.prize == bestPrize);
            CHECK(r.travelTime == bestTime);
            CHECK(r.route == bestRoute);
            CHECK(r.gap == ub - bestPrize);
            CHECK(op.verifyRoute(r.route, r.prize, r.travelTime));
            CHECK(!op.verifyRoute(r.route, r.prize + 1, r.travelTime));
        }
        CHECK(op.verifyResult(r));
        if (trial == 0) checkJson(op);
    }
}
static void testOrienteeringDeterministic() {
    Orienteering op;
    CHECK_THROWS(op.solve());  // start not set
    op.setStart("depot");
    op.addStop("a", 10);
    op.addStop("b", 9);
    op.addStop("c", 9);
    op.addLeg("depot", "a", 5);
    op.addLeg("depot", "b", 2);
    op.addLeg("b", "c", 2);
    op.addLeg("depot", "c", 2);
    op.addLeg("c", "b", 2);
    op.setBudget(4);
    auto r = op.solve();
    CHECK(r.feasible && r.prize == 18 && r.travelTime == 4);
    CHECK((r.route == std::vector<std::string>{"b", "c"}));
    CHECK(r.gap == 10);
    op.setForced("a", true);
    r = op.solve();
    CHECK(!r.feasible);
    CHECK(r.witnessTime == 5);
    CHECK((r.witnessStops == std::vector<std::string>{"a"}));
    op.removeLeg("depot", "a");
    r = op.solve();
    CHECK(!r.feasible && r.witnessTime == -1);  // unreachable
    op.setForced("a", false);
    op.setEnd("c");
    op.setBudget(4);
    r = op.solve();
    CHECK(r.feasible && r.prize == 18);
    CHECK((r.route == std::vector<std::string>{"b", "c"}));
    CHECK_THROWS(op.addStop("depot", 1));
    CHECK_THROWS(op.addStop("a", 1));
    CHECK_THROWS(op.addStop("d", -1));
    CHECK_THROWS(op.addLeg("b", "b", 1));
    CHECK_THROWS(op.addLeg("b", "zz", 1));
    CHECK_THROWS(op.setBudget(-1));
    CHECK_THROWS(op.setBlocked("c", true));  // c is the end
    op.setForced("b", true);
    CHECK_THROWS(op.setBlocked("b", true));  // forced
    CHECK_THROWS(op.setStart("elsewhere"));  // legs exist
    checkJson(op);
    Orienteering big;
    big.setStart("depot");
    for (int i = 0; i < 17; ++i) big.addStop(nid("s", i), 1);
    CHECK_THROWS(big.solve());  // exact-stop cap
}

// ---------------- quadratic assignment ----------------
static void testQapRandom(Lcg& rng) {
    for (int trial = 0; trial < 250; ++trial) {
        const int n = rng.range(0, 8);
        QuadraticAssignment qa;
        for (int i = 0; i < n; ++i) qa.addFacility(nid("f", i));
        for (int i = 0; i < n; ++i) qa.addLocation(nid("l", i));
        std::vector<std::vector<std::int64_t>> flow(
            static_cast<std::size_t>(n),
            std::vector<std::int64_t>(static_cast<std::size_t>(n), 0));
        std::vector<std::vector<std::int64_t>> dist = flow;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
                if (i == j) continue;
                if (rng.chance(80)) {
                    flow[static_cast<std::size_t>(i)]
                        [static_cast<std::size_t>(j)] = rng.range(0, 5);
                    qa.setFlow(nid("f", i), nid("f", j),
                               flow[static_cast<std::size_t>(i)]
                                   [static_cast<std::size_t>(j)]);
                }
                if (rng.chance(80)) {
                    dist[static_cast<std::size_t>(i)]
                        [static_cast<std::size_t>(j)] = rng.range(0, 5);
                    qa.setDistance(nid("l", i), nid("l", j),
                                   dist[static_cast<std::size_t>(i)]
                                       [static_cast<std::size_t>(j)]);
                }
            }
        std::vector<char> facBlocked(static_cast<std::size_t>(n), 0),
            locBlocked(static_cast<std::size_t>(n), 0);
        for (int i = 0; i < n; ++i)
            if (rng.chance(12)) {
                qa.setFacilityBlocked(nid("f", i), true);
                facBlocked[static_cast<std::size_t>(i)] = 1;
                if (rng.chance(80)) {
                    qa.setLocationBlocked(nid("l", i), true);
                    locBlocked[static_cast<std::size_t>(i)] = 1;
                }
            }
        std::vector<int> facs, locs;
        for (int i = 0; i < n; ++i) {
            if (!facBlocked[static_cast<std::size_t>(i)]) facs.push_back(i);
            if (!locBlocked[static_cast<std::size_t>(i)]) locs.push_back(i);
        }
        std::map<int, int> pin;  // facility -> location
        if (facs.size() == locs.size()) {
            std::set<int> usedLocs;
            for (int f : facs)
                if (rng.chance(20)) {
                    int l = locs[static_cast<std::size_t>(rng.range(
                        0, static_cast<int>(locs.size()) - 1))];
                    if (usedLocs.insert(l).second) {
                        qa.setPinned(nid("f", f), nid("l", l));
                        pin[f] = l;
                    }
                }
        }
        QuadraticAssignmentResult r = qa.solve();
        if (facs.size() != locs.size()) {
            CHECK(!r.feasible);
            CHECK(r.facilityCount == facs.size());
            CHECK(r.locationCount == locs.size());
            continue;
        }
        // Brute force over permutations.
        std::vector<int> perm = locs;
        std::int64_t best = std::numeric_limits<std::int64_t>::max();
        std::vector<std::string> bestVec;
        do {
            bool ok = true;
            for (std::size_t i = 0; i < facs.size(); ++i) {
                auto it = pin.find(facs[i]);
                if (it != pin.end() && perm[i] != it->second) ok = false;
            }
            if (!ok) continue;
            std::int64_t cost = 0;
            for (std::size_t i = 0; i < facs.size(); ++i)
                for (std::size_t j = 0; j < facs.size(); ++j)
                    if (i != j)
                        cost += flow[static_cast<std::size_t>(facs[i])]
                                    [static_cast<std::size_t>(facs[j])] *
                                dist[static_cast<std::size_t>(perm[i])]
                                    [static_cast<std::size_t>(perm[j])];
            std::vector<std::string> vec;
            for (int l : perm) vec.push_back(nid("l", l));
            if (cost < best || (cost == best && vec < bestVec)) {
                best = cost;
                bestVec = vec;
            }
        } while (std::next_permutation(perm.begin(), perm.end()));
        CHECK(r.feasible);
        CHECK(r.totalCost == best);
        CHECK(r.lowerBound <= best);
        CHECK(r.gap == best - r.lowerBound);
        CHECK(r.assignment.size() == facs.size());
        for (std::size_t i = 0; i < facs.size(); ++i) {
            CHECK(r.assignment[i].first == nid("f", facs[i]));
            CHECK(r.assignment[i].second == bestVec[i]);
        }
        CHECK(qa.verifyAssignment(r.assignment, r.totalCost));
        CHECK(!qa.verifyAssignment(r.assignment, r.totalCost + 1));
        CHECK(qa.verifyResult(r));
        if (trial == 0) checkJson(qa);
    }
}
static void testQapDeterministic() {
    QuadraticAssignment qa;
    CHECK(qa.solve().feasible);
    qa.addFacility("a");
    qa.addFacility("b");
    qa.addLocation("x");
    auto r = qa.solve();
    CHECK(!r.feasible && r.facilityCount == 2 && r.locationCount == 1);
    qa.addLocation("y");
    r = qa.solve();
    // All zero: lex smallest assignment, bound certifies gap 0.
    CHECK(r.feasible && r.totalCost == 0 && r.gap == 0);
    CHECK((r.assignment ==
           std::vector<std::pair<std::string, std::string>>{
               {"a", "x"}, {"b", "y"}}));
    qa.setFlow("a", "b", 10);
    qa.setDistance("x", "y", 3);
    qa.setDistance("y", "x", 1);
    r = qa.solve();
    CHECK(r.totalCost == 10);  // a->y, b->x: 10 * dist(y,x)=1
    CHECK(r.assignment[0].second == "y");
    qa.setPinned("a", "x");
    r = qa.solve();
    CHECK(r.totalCost == 30 && r.assignment[0].second == "x");
    CHECK_THROWS(qa.addFacility("a"));
    CHECK_THROWS(qa.setFlow("a", "a", 1));
    CHECK_THROWS(qa.setFlow("a", "b", -1));
    CHECK_THROWS(qa.setDistance("x", "y", 1000001));
    CHECK_THROWS(qa.setPinned("b", "x"));            // x already pinned
    CHECK_THROWS(qa.setFacilityBlocked("a", true));  // pinned
    CHECK_THROWS(qa.setLocationBlocked("x", true));  // pinned
    CHECK_THROWS(qa.removeFlow("b", "a"));           // unset
    qa.removeLocation("x");  // strips pin + distances, stated
    CHECK(qa.facilities()[0].pinnedLocation.empty());
    CHECK(qa.distance("y", "y") == 0);
    checkJson(qa);
    QuadraticAssignment big;
    for (int i = 0; i < 13; ++i) {
        big.addFacility(nid("f", i));
        big.addLocation(nid("l", i));
    }
    CHECK_THROWS(big.solve());  // exact-size cap
}

static void testPerf(Lcg& rng) {
    {
        WeightedMatching wm;
        const int n = 22;
        for (int i = 0; i < n; ++i) wm.addNode(nid("n", i));
        for (int u = 0; u < n; ++u)
            for (int v = u + 1; v < n; ++v)
                wm.addEdge(nid("n", u), nid("n", v), rng.range(0, 100));
        WeightedMatchingResult r;
        timed("matching complete n=22", [&] { r = wm.solve(); });
        std::vector<std::pair<std::string, std::string>> pairs;
        for (const auto& p : r.pairs) pairs.push_back({p.a, p.b});
        CHECK(wm.verifyMatching(pairs, r.totalWeight));
        CHECK(r.gap >= 0);
    }
    {
        Orienteering op;
        op.setStart("depot");
        const int n = 16;
        for (int i = 0; i < n; ++i) op.addStop(nid("s", i), rng.range(1, 20));
        auto ename = [](int i) {
            return i < 0 ? std::string("depot") : nid("s", i);
        };
        for (int a = -1; a < n; ++a)
            for (int b = -1; b < n; ++b)
                if (a != b)
                    op.addLeg(ename(a), ename(b), rng.range(1, 20));
        op.setEnd("depot");
        op.setBudget(120);
        OrienteeringResult r;
        timed("orienteering n=16", [&] { r = op.solve(); });
        CHECK(r.feasible);
        CHECK(op.verifyRoute(r.route, r.prize, r.travelTime));
    }
    {
        QuadraticAssignment qa;
        const int n = 10;
        for (int i = 0; i < n; ++i) qa.addFacility(nid("f", i));
        for (int i = 0; i < n; ++i) qa.addLocation(nid("l", i));
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
                if (i == j) continue;
                qa.setFlow(nid("f", i), nid("f", j), rng.range(0, 9));
                qa.setDistance(nid("l", i), nid("l", j),
                               rng.range(0, 9));
            }
        QuadraticAssignmentResult r;
        timed("qap n=10", [&] { r = qa.solve(); });
        CHECK(r.feasible);
        CHECK(qa.verifyAssignment(r.assignment, r.totalCost));
        std::cout << "qap n=10 cost " << r.totalCost << " lowerBound "
                  << r.lowerBound << " searchNodes " << r.searchNodes
                  << "\n";
    }
}

int main() {
    Lcg rng{0xC0FFEE123456789ULL};
    testMatchingRandom(rng);
    testMatchingDeterministic();
    testOrienteeringRandom(rng);
    testOrienteeringDeterministic();
    testQapRandom(rng);
    testQapDeterministic();
    testPerf(rng);
    std::cout << "core30: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
