// LUMEN core31 tests: exact pickup-and-delivery, exact
// capacitated vehicle routing, exact facility location.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core31/*.cpp tests/core31/main.cpp -o build/tmp/core31_tests
//   build/tmp/core31_tests
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core31/facility_location.hpp"
#include "lumen/core31/pickup_delivery.hpp"
#include "lumen/core31/vehicle_routing.hpp"

using namespace lumen::core31;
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
constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;

// ---------------- pickup & delivery ----------------
static void testPickupRandom(Lcg& rng) {
    for (int trial = 0; trial < 250; ++trial) {
        const int m = rng.range(0, 5);
        PickupDelivery pd;
        pd.setStart("depot");
        const bool ret = rng.chance(50);
        if (ret) pd.setEnd("depot");
        const std::int64_t cap = rng.range(0, 5);
        pd.setCapacity(cap);
        struct Req {
            std::string id, pick, drop;
            std::int64_t load;
            bool blocked;
        };
        std::vector<Req> reqs;
        std::vector<std::string> sites = {"depot", "s0", "s1", "s2"};
        for (int i = 0; i < m; ++i) {
            Req r{nid("r", i), sites[rng.below(4)],
                  sites[rng.below(4)], rng.range(0, 3),
                  rng.chance(15)};
            pd.addRequest(r.id, r.pick, r.drop, r.load);
            if (r.blocked) pd.setBlocked(r.id, true);
            reqs.push_back(r);
        }
        std::map<std::pair<std::string, std::string>, std::int64_t>
            leg;
        for (const auto& a : sites)
            for (const auto& b : sites)
                if (a != b && rng.chance(55)) {
                    auto c = static_cast<std::int64_t>(rng.range(0, 9));
                    pd.addLeg(a, b, c);
                    leg[{a, b}] = c;
                }
        auto travel = [&](const std::string& a,
                          const std::string& b) -> std::int64_t {
            if (a == b) return 0;
            auto it = leg.find({a, b});
            return it == leg.end() ? kInf : it->second;
        };
        std::vector<Req> active;
        for (const auto& r : reqs)
            if (!r.blocked) active.push_back(r);
        // Brute force: enumerate every precedence-legal event
        // sequence by plain recursion (no memoisation).
        bool feas = false;
        std::int64_t bestCost = kInf;
        std::vector<PickupDeliveryEvent> bestSeq;
        const int n = static_cast<int>(active.size());
        std::vector<int> state(static_cast<std::size_t>(n), 0);
        std::vector<PickupDeliveryEvent> seq;
        std::function<void(std::string, std::int64_t, std::int64_t)>
            dfs = [&](std::string at, std::int64_t cost,
                      std::int64_t onboard) {
                if (static_cast<int>(seq.size()) == 2 * n) {
                    std::int64_t total = cost;
                    if (ret && n > 0) {
                        auto back = travel(at, "depot");
                        if (back == kInf) return;
                        total += back;
                    }
                    if (!feas || total < bestCost ||
                        (total == bestCost && seq < bestSeq)) {
                        feas = true;
                        bestCost = total;
                        bestSeq = seq;
                    }
                    return;
                }
                for (int i = 0; i < n; ++i) {
                    auto& st = state[static_cast<std::size_t>(i)];
                    const auto& r = active[static_cast<std::size_t>(i)];
                    if (st == 0 && onboard + r.load <= cap) {
                        auto c = travel(at, r.pick);
                        if (c == kInf) continue;
                        st = 1;
                        seq.push_back(
                            {r.id, PickupDeliveryKind::Pickup});
                        dfs(r.pick, cost + c, onboard + r.load);
                        seq.pop_back();
                        st = 0;
                    } else if (st == 1) {
                        auto c = travel(at, r.drop);
                        if (c == kInf) continue;
                        st = 2;
                        seq.push_back(
                            {r.id, PickupDeliveryKind::Delivery});
                        dfs(r.drop, cost + c, onboard - r.load);
                        seq.pop_back();
                        st = 1;
                    }
                }
            };
        dfs("depot", 0, 0);
        auto res = pd.solve();
        CHECK(res.feasible == feas);
        CHECK(res.requestCount == active.size());
        if (feas) {
            CHECK(res.cost == bestCost);
            CHECK(res.route == bestSeq);
            CHECK(res.lowerBound <= res.cost);
            CHECK(res.gap == res.cost - res.lowerBound);
            CHECK(pd.verifyRoute(res.route, res.cost));
            CHECK(!pd.verifyRoute(res.route, res.cost + 1));
            std::int64_t onboard = 0, peak = 0;
            std::map<std::string, std::int64_t> loadOf;
            for (const auto& r : active) loadOf[r.id] = r.load;
            for (const auto& ev : res.route) {
                onboard += ev.kind == PickupDeliveryKind::Pickup
                               ? loadOf[ev.requestId]
                               : -loadOf[ev.requestId];
                peak = std::max(peak, onboard);
            }
            CHECK(res.peakLoad == peak);
        } else {
            std::vector<std::string> over;
            for (const auto& r : active)
                if (r.load > cap) over.push_back(r.id);
            if (!over.empty()) {
                CHECK(res.witnessKind == "capacity");
                CHECK(res.witnessRequests == over);
            } else {
                CHECK(res.witnessKind == "unreachable");
                CHECK(res.witnessRequests.size() == active.size());
            }
        }
        CHECK(pd.verifyResult(res));
    }
}
static void testPickupFixed() {
    PickupDelivery pd;
    pd.setStart("base");
    pd.setEnd("base");
    pd.setCapacity(1);  // one at a time: no interleaving
    pd.addRequest("a", "x", "y", 1);
    pd.addRequest("b", "x", "y", 1);
    pd.addLeg("base", "x", 1);
    pd.addLeg("x", "y", 1);
    pd.addLeg("y", "x", 1);
    pd.addLeg("y", "base", 1);
    auto r = pd.solve();
    CHECK(r.feasible && r.cost == 5 && r.peakLoad == 1);
    CHECK(r.route.size() == 4);
    CHECK(r.route[0].requestId == "a" &&
          r.route[1].requestId == "a");
    pd.setCapacity(2);  // now collect both, then drop both
    r = pd.solve();
    CHECK(r.feasible && r.cost == 3 && r.peakLoad == 2);
    CHECK(r.route[0].requestId == "a" &&
          r.route[1].requestId == "b");
    checkJson(pd);
    // Same-site pickup/delivery needs no leg.
    PickupDelivery same;
    same.setStart("base");
    same.setCapacity(5);
    same.addRequest("z", "base", "base", 5);
    r = same.solve();
    CHECK(r.feasible && r.cost == 0 && r.gap == 0);
    // Empty and blocked-only.
    PickupDelivery empty;
    empty.setStart("base");
    empty.setEnd("base");
    r = empty.solve();
    CHECK(r.feasible && r.cost == 0 && r.route.empty());
    empty.addRequest("q", "x", "y", 1);
    empty.setBlocked("q", true);
    r = empty.solve();
    CHECK(r.feasible && r.blockedRequests.size() == 1);
    // Errors are atomic.
    PickupDelivery e;
    CHECK_THROWS(e.solve());  // no start
    e.setStart("base");
    CHECK_THROWS(e.setEnd("elsewhere"));
    e.addRequest("a", "x", "y", 1);
    CHECK_THROWS(e.addRequest("a", "x", "y", 1));
    CHECK_THROWS(e.addRequest("b", "x", "y", -1));
    CHECK_THROWS(e.addLeg("x", "x", 1));
    CHECK_THROWS(e.addLeg("x", "y", -1));
    e.addLeg("x", "y", 1);
    CHECK_THROWS(e.addLeg("x", "y", 2));
    CHECK_THROWS(e.setStart("other"));
    CHECK_THROWS(e.removeRequest("nope"));
    CHECK(e.stats().rejected >= 7);
    // Exact cap: 9 active throws, 8 active + 1 blocked solves.
    PickupDelivery big;
    big.setStart("base");
    big.setCapacity(100);
    for (int i = 0; i < 9; ++i)
        big.addRequest(nid("r", i), "base", "base", 1);
    CHECK_THROWS(big.solve());
    big.setBlocked("r8", true);
    CHECK(big.solve().feasible);
}

// ---------------- vehicle routing ----------------
static void testRoutingRandom(Lcg& rng) {
    for (int trial = 0; trial < 200; ++trial) {
        const int m = rng.range(0, 7);
        VehicleRouting vr;
        vr.setStart("depot");
        const std::int64_t cap = rng.range(0, 8);
        vr.setCapacity(cap);
        const int maxRoutes = rng.range(0, 3);
        vr.setMaxRoutes(static_cast<std::size_t>(maxRoutes));
        const bool ret = rng.chance(60);
        vr.setReturnToDepot(ret);
        struct Stop {
            std::string id;
            std::int64_t demand;
            bool blocked;
        };
        std::vector<Stop> stops;
        for (int i = 0; i < m; ++i) {
            Stop s{nid("s", i), rng.range(0, 4), rng.chance(12)};
            vr.addStop(s.id, s.demand);
            if (s.blocked) vr.setBlocked(s.id, true);
            stops.push_back(s);
        }
        std::vector<std::string> nodes = {"depot"};
        for (const auto& s : stops) nodes.push_back(s.id);
        std::map<std::pair<std::string, std::string>, std::int64_t>
            leg;
        for (const auto& a : nodes)
            for (const auto& b : nodes)
                if (a != b && rng.chance(60)) {
                    auto c = static_cast<std::int64_t>(rng.range(0, 9));
                    vr.addLeg(a, b, c);
                    leg[{a, b}] = c;
                }
        std::vector<Stop> active;
        for (const auto& s : stops)
            if (!s.blocked) active.push_back(s);
        // Brute force: partition into ordered routes by plain
        // recursion; the next route must contain the lowest
        // uncovered stop, so each partition is seen once.
        bool feas = false;
        std::int64_t bestCost = kInf;
        std::vector<std::vector<std::string>> bestRoutes;
        std::int64_t minRoutes = -1;
        const int n = static_cast<int>(active.size());
        std::vector<std::vector<std::string>> routes;
        std::function<void(int, std::int64_t)> dfs =
            [&](int remaining, std::int64_t cost) {
                if (remaining == 0) {
                    auto canon = routes;
                    std::sort(canon.begin(), canon.end());
                    if (minRoutes < 0 ||
                        static_cast<std::int64_t>(routes.size()) <
                            minRoutes)
                        minRoutes =
                            static_cast<std::int64_t>(routes.size());
                    if (maxRoutes > 0 &&
                        static_cast<int>(routes.size()) > maxRoutes)
                        return;
                    if (!feas || cost < bestCost ||
                        (cost == bestCost &&
                         (routes.size() < bestRoutes.size() ||
                          (routes.size() == bestRoutes.size() &&
                           canon < bestRoutes)))) {
                        feas = true;
                        bestCost = cost;
                        bestRoutes = canon;
                    }
                    return;
                }
                int low = 0;
                while (!(remaining & (1 << low))) ++low;
                // Build the route containing `low` stop by stop.
                std::vector<std::string> seq;
                std::function<void(int, std::string, std::int64_t,
                                   std::int64_t)>
                    build = [&](int seqMask, std::string at,
                                std::int64_t load,
                                std::int64_t routeCost) {
                        if (!seq.empty() && (seqMask & (1 << low))) {
                            std::int64_t total = routeCost;
                            bool ok = true;
                            if (ret) {
                                auto it = leg.find({at, "depot"});
                                if (it == leg.end())
                                    ok = false;
                                else
                                    total += it->second;
                            }
                            if (ok) {
                                routes.push_back(seq);
                                dfs(remaining ^ seqMask,
                                    cost + total);
                                routes.pop_back();
                            }
                        }
                        for (int i = 0; i < n; ++i) {
                            if (!(remaining & (1 << i))) continue;
                            if (seqMask & (1 << i)) continue;
                            const auto& s =
                                active[static_cast<std::size_t>(i)];
                            if (load + s.demand > cap) continue;
                            auto it = leg.find({at, s.id});
                            if (it == leg.end()) continue;
                            seq.push_back(s.id);
                            build(seqMask | (1 << i), s.id,
                                  load + s.demand,
                                  routeCost + it->second);
                            seq.pop_back();
                        }
                    };
                build(0, "depot", 0, 0);
            };
        dfs((1 << n) - 1, 0);
        auto res = vr.solve();
        CHECK(res.feasible == feas);
        CHECK(res.stopCount == active.size());
        if (feas) {
            CHECK(res.cost == bestCost);
            CHECK(res.routes == bestRoutes);
            CHECK(res.lowerBound <= res.cost);
            CHECK(res.gap == res.cost - res.lowerBound);
            CHECK(vr.verifyRoutes(res.routes, res.cost));
            CHECK(!vr.verifyRoutes(res.routes, res.cost + 1));
            CHECK(res.routeLoads.size() == res.routes.size());
            for (std::size_t i = 0; i < res.routes.size(); ++i) {
                std::int64_t load = 0;
                for (const auto& id : res.routes[i])
                    for (const auto& s : active)
                        if (s.id == id) load += s.demand;
                CHECK(res.routeLoads[i] == load);
                CHECK(load <= cap);
            }
        } else {
            std::vector<std::string> over;
            for (const auto& s : active)
                if (s.demand > cap) over.push_back(s.id);
            if (!over.empty()) {
                CHECK(res.witnessKind == "capacity");
                CHECK(res.witnessStops == over);
            } else if (minRoutes < 0) {
                CHECK(res.witnessKind == "unreachable");
                CHECK(res.witnessMinRoutes == -1);
            } else {
                CHECK(res.witnessKind == "routes");
                CHECK(res.witnessMinRoutes == minRoutes);
            }
        }
        CHECK(vr.verifyResult(res));
    }
}
static void testRoutingFixed() {
    VehicleRouting vr;
    vr.setStart("depot");
    vr.setCapacity(10);
    vr.addStop("a", 6);
    vr.addStop("b", 6);  // cannot share a route with a
    vr.addStop("c", 4);
    for (const char* x : {"a", "b", "c"}) {
        vr.addLeg("depot", x, 5);
        vr.addLeg(x, "depot", 5);
        for (const char* y : {"a", "b", "c"})
            if (std::string(x) != y) vr.addLeg(x, y, 1);
    }
    auto r = vr.solve();
    CHECK(r.feasible && r.routes.size() == 2 && r.cost == 21);
    vr.setMaxRoutes(1);
    r = vr.solve();
    CHECK(!r.feasible && r.witnessKind == "routes" &&
          r.witnessMinRoutes == 2);
    vr.setMaxRoutes(0);
    vr.setReturnToDepot(false);
    r = vr.solve();
    CHECK(r.feasible && r.cost == 11);
    checkJson(vr);
    // Removing a stop strips its legs (stats identity holds).
    const auto legsBefore = vr.legs().size();
    vr.removeStop("c");
    CHECK(vr.legs().size() < legsBefore);
    checkJson(vr);
    VehicleRouting e;
    CHECK_THROWS(e.solve());
    e.setStart("depot");
    CHECK_THROWS(e.addStop("depot", 1));
    e.addStop("a", 1);
    CHECK_THROWS(e.addStop("a", 1));
    CHECK_THROWS(e.addLeg("depot", "ghost", 1));
    CHECK_THROWS(e.addLeg("a", "a", 1));
    CHECK_THROWS(e.setCapacity(-1));
    CHECK_THROWS(e.setMaxRoutes(1000));
    VehicleRouting big;
    big.setStart("depot");
    big.setCapacity(100);
    for (int i = 0; i < 13; ++i) {
        big.addStop(nid("s", i), 1);
        big.addLeg("depot", nid("s", i), 1);
        big.addLeg(nid("s", i), "depot", 1);
    }
    CHECK_THROWS(big.solve());
    big.setBlocked("s12", true);
    // 12 single-stop routes only (no inter-stop legs).
    CHECK(big.solve().routes.size() == 12);
}

// ---------------- facility location ----------------
static void testFacilityRandom(Lcg& rng) {
    for (int trial = 0; trial < 300; ++trial) {
        const int nf = rng.range(0, 8);
        const int nc = rng.range(0, 8);
        FacilityLocation fl;
        struct Fac {
            std::string id;
            std::int64_t open;
            bool blocked = false, forced = false;
        };
        struct Cli {
            std::string id;
            std::int64_t demand;
            bool blocked = false;
            std::string pin;
        };
        std::vector<Fac> facs;
        std::vector<Cli> clis;
        for (int i = 0; i < nf; ++i) {
            Fac f{nid("f", i), rng.range(0, 10), false, false};
            fl.addFacility(f.id, f.open);
            facs.push_back(f);
        }
        for (int i = 0; i < nc; ++i) {
            Cli c{nid("c", i), rng.range(0, 3), false, ""};
            fl.addClient(c.id, c.demand);
            clis.push_back(c);
        }
        std::map<std::pair<std::string, std::string>, std::int64_t>
            link;
        for (const auto& f : facs)
            for (const auto& c : clis)
                if (rng.chance(60)) {
                    auto v = static_cast<std::int64_t>(rng.range(0, 9));
                    fl.addLink(f.id, c.id, v);
                    link[{f.id, c.id}] = v;
                }
        for (auto& f : facs) {
            if (rng.chance(12)) {
                fl.setFacilityBlocked(f.id, true);
                f.blocked = true;
            } else if (rng.chance(15)) {
                fl.setFacilityForced(f.id, true);
                f.forced = true;
            }
        }
        for (auto& c : clis) {
            std::vector<std::string> servers;
            for (const auto& f : facs)
                if (!f.blocked && link.count({f.id, c.id}))
                    servers.push_back(f.id);
            if (!servers.empty() && rng.chance(20)) {
                c.pin = servers[rng.below(
                    static_cast<std::uint32_t>(servers.size()))];
                fl.setPinned(c.id, c.pin);
            } else if (rng.chance(12)) {
                fl.setClientBlocked(c.id, true);
                c.blocked = true;
            }
        }
        std::vector<Fac> afac;
        std::vector<Cli> acli;
        for (const auto& f : facs)
            if (!f.blocked) afac.push_back(f);
        for (const auto& c : clis)
            if (!c.blocked) acli.push_back(c);
        // Brute force over all open subsets.
        bool feas = false;
        std::int64_t bestCost = kInf;
        std::vector<std::string> bestOpen;
        std::vector<std::pair<std::string, std::string>> bestAssign;
        const std::size_t subsets = std::size_t{1} << afac.size();
        for (std::size_t sub = 0; sub < subsets; ++sub) {
            std::set<std::string> open;
            std::int64_t cost = 0;
            bool ok = true;
            for (std::size_t i = 0; i < afac.size(); ++i) {
                if (sub & (std::size_t{1} << i)) {
                    open.insert(afac[i].id);
                    cost += afac[i].open;
                } else if (afac[i].forced) {
                    ok = false;
                }
            }
            if (!ok) continue;
            std::vector<std::pair<std::string, std::string>> assign;
            for (const auto& c : acli) {
                if (!c.pin.empty()) {
                    if (!open.count(c.pin)) {
                        ok = false;
                        break;
                    }
                    cost += c.demand * link.at({c.pin, c.id});
                    assign.push_back({c.id, c.pin});
                    continue;
                }
                bool served = false;
                std::int64_t best = 0;
                std::string server;
                for (const auto& f : afac) {
                    if (!open.count(f.id)) continue;
                    auto it = link.find({f.id, c.id});
                    if (it == link.end()) continue;
                    auto v = c.demand * it->second;
                    if (!served || v < best) {
                        served = true;
                        best = v;
                        server = f.id;
                    }
                }
                if (!served) {
                    ok = false;
                    break;
                }
                cost += best;
                assign.push_back({c.id, server});
            }
            if (!ok) continue;
            std::vector<std::string> openVec(open.begin(), open.end());
            if (!feas || cost < bestCost ||
                (cost == bestCost && openVec < bestOpen)) {
                feas = true;
                bestCost = cost;
                bestOpen = openVec;
                bestAssign = assign;
            }
        }
        auto res = fl.solve();
        CHECK(res.feasible == feas);
        if (feas) {
            CHECK(res.cost == bestCost);
            CHECK(res.openFacilities == bestOpen);
            CHECK(res.assignment == bestAssign);
            CHECK(res.openingCost + res.serviceCost == res.cost);
            CHECK(res.lowerBound <= res.cost);
            CHECK(res.gap == res.cost - res.lowerBound);
            CHECK(fl.verifyAssignment(res.openFacilities,
                                      res.assignment, res.cost));
            CHECK(!fl.verifyAssignment(res.openFacilities,
                                       res.assignment,
                                       res.cost + 1));
        } else {
            std::vector<std::string> witness;
            for (const auto& c : acli) {
                bool servable = false;
                for (const auto& f : afac)
                    servable |= link.count({f.id, c.id}) != 0;
                if (!servable) witness.push_back(c.id);
            }
            CHECK(res.witnessClients == witness);
            CHECK(!witness.empty());
        }
        CHECK(fl.verifyResult(res));
    }
}
static void testFacilityFixed() {
    FacilityLocation fl;
    fl.addFacility("near", 100);
    fl.addFacility("far", 0);
    fl.addClient("venue", 2);
    fl.addLink("near", "venue", 1);   // 100 + 2
    fl.addLink("far", "venue", 10);   // 0 + 20 -> wins
    auto r = fl.solve();
    CHECK(r.feasible && r.cost == 20 &&
          r.openFacilities == std::vector<std::string>{"far"});
    fl.setPinned("venue", "near");  // pin overrides the saving
    r = fl.solve();
    CHECK(r.feasible && r.cost == 102 &&
          r.assignment[0].second == "near");
    CHECK_THROWS(fl.setFacilityBlocked("near", true));
    CHECK_THROWS(fl.setClientBlocked("venue", true));
    CHECK_THROWS(fl.removeLink("near", "venue"));
    fl.setPinned("venue", "");
    fl.setFacilityForced("far", true);
    fl.setPinned("venue", "near");
    r = fl.solve();  // forced far opens too: 100 + 0 + 2
    CHECK(r.feasible && r.cost == 102 &&
          r.openFacilities.size() == 2);
    checkJson(fl);
    // Removing a facility strips links and pins.
    fl.removeFacility("near");
    CHECK(fl.clients()[0].pinnedFacility.empty());
    checkJson(fl);
    FacilityLocation e;
    e.addFacility("f", 1);
    CHECK_THROWS(e.addFacility("f", 1));
    CHECK_THROWS(e.addFacility("g", -1));
    e.addClient("c", 1);
    CHECK_THROWS(e.setPinned("c", "f"));  // no link yet
    e.setFacilityBlocked("f", true);
    CHECK_THROWS(e.setFacilityForced("f", true));
    auto er = e.solve();
    CHECK(!er.feasible && er.witnessClients.size() == 1);
    FacilityLocation big;
    for (int i = 0; i < 19; ++i) big.addFacility(nid("f", i), 1);
    CHECK_THROWS(big.solve());
    big.setFacilityBlocked("f18", true);
    CHECK(big.solve().feasible);
}

static void testPerf() {
    PickupDelivery pd;
    pd.setStart("depot");
    pd.setEnd("depot");
    pd.setCapacity(4);
    std::vector<std::string> sites = {"depot"};
    for (int i = 0; i < 8; ++i) {
        pd.addRequest(nid("r", i), nid("p", i), nid("d", i), 1);
        sites.push_back(nid("p", i));
        sites.push_back(nid("d", i));
    }
    Lcg rng{42};
    for (const auto& a : sites)
        for (const auto& b : sites)
            if (a != b) pd.addLeg(a, b, rng.range(1, 20));
    timed("pickup-delivery 8 requests", [&] {
        auto r = pd.solve();
        CHECK(r.feasible && pd.verifyRoute(r.route, r.cost));
    });
    VehicleRouting vr;
    vr.setStart("depot");
    vr.setCapacity(12);
    std::vector<std::string> nodes = {"depot"};
    for (int i = 0; i < 12; ++i) {
        vr.addStop(nid("s", i), rng.range(1, 4));
        nodes.push_back(nid("s", i));
    }
    for (const auto& a : nodes)
        for (const auto& b : nodes)
            if (a != b) vr.addLeg(a, b, rng.range(1, 20));
    timed("vehicle-routing 12 stops", [&] {
        auto r = vr.solve();
        CHECK(r.feasible && vr.verifyRoutes(r.routes, r.cost));
    });
    FacilityLocation fl;
    for (int i = 0; i < 18; ++i)
        fl.addFacility(nid("f", i), rng.range(0, 50));
    for (int i = 0; i < 40; ++i) fl.addClient(nid("c", i), 1);
    for (int i = 0; i < 18; ++i)
        for (int j = 0; j < 40; ++j)
            fl.addLink(nid("f", i), nid("c", j), rng.range(0, 30));
    timed("facility-location 18x40", [&] {
        auto r = fl.solve();
        CHECK(r.feasible &&
              fl.verifyAssignment(r.openFacilities, r.assignment,
                                  r.cost));
    });
}

int main() {
    Lcg rng{0xC031ULL};
    testPickupRandom(rng);
    testPickupFixed();
    testRoutingRandom(rng);
    testRoutingFixed();
    testFacilityRandom(rng);
    testFacilityFixed();
    testPerf();
    std::cout << "core31: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
