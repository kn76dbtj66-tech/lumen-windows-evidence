// LUMEN core31 — exact capacitated vehicle routing (see header).
#include "lumen/core31/vehicle_routing.hpp"

#include <algorithm>
#include <bit>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core31 {
namespace {
constexpr const char* kMod = "core31.vehicle_routing";
constexpr std::int64_t kInf = std::int64_t{4'000'000'000'000'000'000LL};
}  // namespace

[[noreturn]] void VehicleRouting::reject(
    const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void VehicleRouting::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
void VehicleRouting::requireEndpoint(const std::string& id) const {
    requireId(id);
    if (id != startId_ && !hasStop(id))
        reject("unknown endpoint '" + id + "'");
}
VehicleRoutingStop& VehicleRouting::findStop(const std::string& id) {
    for (auto& s : stops_)
        if (s.id == id) return s;
    reject("unknown stop '" + id + "'");
}
const VehicleRoutingStop& VehicleRouting::findStop(
    const std::string& id) const {
    for (const auto& s : stops_)
        if (s.id == id) return s;
    reject("unknown stop '" + id + "'");
}
VehicleRoutingLeg& VehicleRouting::findLeg(const std::string& from,
                                           const std::string& to) {
    for (auto& l : legs_)
        if (l.from == from && l.to == to) return l;
    reject("unknown leg '" + from + "'->'" + to + "'");
}
const VehicleRoutingLeg& VehicleRouting::findLeg(
    const std::string& from, const std::string& to) const {
    for (const auto& l : legs_)
        if (l.from == from && l.to == to) return l;
    reject("unknown leg '" + from + "'->'" + to + "'");
}
bool VehicleRouting::hasStop(const std::string& id) const {
    return std::any_of(stops_.begin(), stops_.end(),
                       [&](const auto& s) { return s.id == id; });
}
bool VehicleRouting::hasLeg(const std::string& from,
                            const std::string& to) const {
    return std::any_of(legs_.begin(), legs_.end(), [&](const auto& l) {
        return l.from == from && l.to == to;
    });
}

void VehicleRouting::setStart(const std::string& id) {
    requireId(id);
    if (id == startId_) return;
    if (!legs_.empty())
        reject("cannot change depot once legs exist");
    if (hasStop(id)) reject("depot id collides with a stop");
    startId_ = id;
}
void VehicleRouting::setCapacity(std::int64_t capacity) {
    if (capacity < 0 || capacity > kMaxCapacity)
        reject("capacity out of bounds");
    capacity_ = capacity;
}
void VehicleRouting::setMaxRoutes(std::size_t maxRoutes) {
    if (maxRoutes > kMaxRouteLimit)
        reject("maxRoutes out of bounds");
    maxRoutes_ = maxRoutes;
}
void VehicleRouting::setReturnToDepot(bool on) {
    returnToDepot_ = on;
}
void VehicleRouting::addStop(const std::string& id,
                             std::int64_t demand) {
    requireId(id);
    if (id == startId_) reject("stop id equals depot");
    if (demand < 0 || demand > kMaxDemand)
        reject("demand out of bounds");
    if (hasStop(id)) reject("duplicate stop '" + id + "'");
    if (stops_.size() >= kMaxStops) reject("stop cap exceeded");
    VehicleRoutingStop s;
    s.id = id;
    s.demand = demand;
    stops_.insert(
        std::lower_bound(stops_.begin(), stops_.end(), id,
                         [](const auto& a, const std::string& v) {
                             return a.id < v;
                         }),
        std::move(s));
    ++stats_.stopsAdded;
}
void VehicleRouting::removeStop(const std::string& id) {
    (void)findStop(id);
    const std::size_t before = legs_.size();
    std::erase_if(legs_, [&](const auto& l) {
        return l.from == id || l.to == id;
    });
    stats_.legsRemoved += before - legs_.size();
    std::erase_if(stops_, [&](const auto& s) { return s.id == id; });
    ++stats_.stopsRemoved;
}
void VehicleRouting::setDemand(const std::string& id,
                               std::int64_t demand) {
    if (demand < 0 || demand > kMaxDemand)
        reject("demand out of bounds");
    findStop(id).demand = demand;
}
void VehicleRouting::setBlocked(const std::string& id, bool blocked) {
    findStop(id).blocked = blocked;
}
void VehicleRouting::addLeg(const std::string& from,
                            const std::string& to,
                            std::int64_t cost) {
    requireEndpoint(from);
    requireEndpoint(to);
    if (from == to) reject("self leg");
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost out of bounds");
    if (hasLeg(from, to)) reject("duplicate leg");
    if (legs_.size() >= kMaxLegs) reject("leg cap exceeded");
    VehicleRoutingLeg l;
    l.from = from;
    l.to = to;
    l.cost = cost;
    legs_.insert(
        std::lower_bound(legs_.begin(), legs_.end(),
                         std::make_pair(from, to),
                         [](const auto& a, const auto& v) {
                             return std::make_pair(a.from, a.to) < v;
                         }),
        std::move(l));
    ++stats_.legsAdded;
}
void VehicleRouting::removeLeg(const std::string& from,
                               const std::string& to) {
    (void)findLeg(from, to);
    std::erase_if(legs_, [&](const auto& l) {
        return l.from == from && l.to == to;
    });
    ++stats_.legsRemoved;
}
void VehicleRouting::setLegCost(const std::string& from,
                                const std::string& to,
                                std::int64_t cost) {
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost out of bounds");
    findLeg(from, to).cost = cost;
}
void VehicleRouting::clear() {
    stops_.clear();
    legs_.clear();
    startId_.clear();
    capacity_ = 0;
    maxRoutes_ = 0;
    returnToDepot_ = true;
}

VehicleRoutingResult VehicleRouting::solve() const {
    ++stats_.queries;
    if (startId_.empty()) reject("depot not set");
    std::vector<const VehicleRoutingStop*> active;
    VehicleRoutingResult res;
    res.capacity = capacity_;
    res.maxRoutes = maxRoutes_;
    res.returnToDepot = returnToDepot_;
    res.startId = startId_;
    for (const auto& s : stops_) {
        if (s.blocked)
            res.blockedStops.push_back(s.id);
        else
            active.push_back(&s);
    }
    res.stopCount = active.size();
    if (active.size() > kMaxExactStops)
        reject("active stops past exact cap");
    std::vector<std::string> overCap;
    for (const auto* s : active)
        if (s->demand > capacity_) overCap.push_back(s->id);
    if (!overCap.empty()) {
        res.witnessKind = "capacity";
        res.witnessStops = std::move(overCap);
        res.witnessMinRoutes = -1;
        return res;
    }
    const std::size_t m = active.size();
    std::map<std::pair<std::string, std::string>, std::int64_t>
        legCost;
    for (const auto& l : legs_) legCost[{l.from, l.to}] = l.cost;
    auto nodeId = [&](std::size_t i) {
        return i == m ? startId_ : active[i]->id;
    };
    auto travel = [&](std::size_t a, std::size_t b) -> std::int64_t {
        auto it = legCost.find({nodeId(a), nodeId(b)});
        return it == legCost.end() ? kInf : it->second;
    };
    const std::size_t masks = std::size_t{1} << m;
    const std::size_t full = masks - 1;
    std::vector<std::int64_t> demand(masks, 0);
    for (std::size_t mask = 1; mask < masks; ++mask) {
        const std::size_t i =
            static_cast<std::size_t>(std::countr_zero(mask));
        demand[mask] =
            demand[mask & (mask - 1)] + active[i]->demand;
    }
    // g[mask][last]: cheapest way to start at `last` (m =
    // depot), visit exactly `mask`, then return if required.
    std::vector<std::vector<std::int64_t>> g(
        masks, std::vector<std::int64_t>(m + 1, kInf));
    for (std::size_t last = 0; last <= m; ++last)
        g[0][last] = (!returnToDepot_ || last == m)
                         ? 0
                         : travel(last, m);
    std::vector<std::size_t> order(masks);
    for (std::size_t i = 0; i < masks; ++i) order[i] = i;
    std::sort(order.begin(), order.end(),
              [](std::size_t a, std::size_t b) {
                  return std::popcount(a) < std::popcount(b);
              });
    for (std::size_t mask : order) {
        if (mask == 0) continue;
        for (std::size_t last = 0; last <= m; ++last) {
            if (last < m && (mask & (std::size_t{1} << last)))
                continue;
            std::int64_t best = kInf;
            for (std::size_t i = 0; i < m; ++i) {
                if (!(mask & (std::size_t{1} << i))) continue;
                const std::int64_t leg = travel(last, i);
                const std::int64_t rest =
                    g[mask ^ (std::size_t{1} << i)][i];
                if (leg == kInf || rest == kInf) continue;
                best = std::min(best, leg + rest);
            }
            g[mask][last] = best;
        }
    }
    std::vector<std::int64_t> routeCost(masks, kInf);
    for (std::size_t mask = 1; mask < masks; ++mask)
        if (demand[mask] <= capacity_) routeCost[mask] = g[mask][m];
    auto lexRoute = [&](std::size_t mask) {
        std::vector<std::string> seq;
        std::size_t last = m, rest = mask;
        while (rest != 0) {
            for (std::size_t i = 0; i < m; ++i) {
                if (!(rest & (std::size_t{1} << i))) continue;
                const std::int64_t leg = travel(last, i);
                const std::int64_t tail =
                    g[rest ^ (std::size_t{1} << i)][i];
                if (leg == kInf || tail == kInf) continue;
                if (leg + tail != g[rest][last]) continue;
                seq.push_back(active[i]->id);
                rest ^= std::size_t{1} << i;
                last = i;
                break;
            }
        }
        return seq;
    };
    // p[mask][r]: cheapest cover of mask with exactly r routes.
    std::vector<std::vector<std::int64_t>> p(
        masks, std::vector<std::int64_t>(m + 1, kInf));
    p[0][0] = 0;
    for (std::size_t mask : order) {
        if (mask == 0) continue;
        const std::size_t low =
            std::size_t{1} << std::countr_zero(mask);
        for (std::size_t sub = mask; sub != 0;
             sub = (sub - 1) & mask) {
            if (!(sub & low) || routeCost[sub] == kInf) continue;
            const std::size_t rest = mask ^ sub;
            for (std::size_t r = 1; r <= m; ++r) {
                if (p[rest][r - 1] == kInf) continue;
                p[mask][r] =
                    std::min(p[mask][r],
                             routeCost[sub] + p[rest][r - 1]);
            }
        }
    }
    std::int64_t minRoutes = -1;
    for (std::size_t r = 0; r <= m; ++r)
        if (p[full][r] != kInf) {
            minRoutes = static_cast<std::int64_t>(r);
            break;
        }
    if (minRoutes < 0) {
        res.witnessKind = "unreachable";
        for (const auto* s : active) res.witnessStops.push_back(s->id);
        res.witnessMinRoutes = -1;
        return res;
    }
    if (maxRoutes_ > 0 &&
        minRoutes > static_cast<std::int64_t>(maxRoutes_)) {
        res.witnessKind = "routes";
        for (const auto* s : active) res.witnessStops.push_back(s->id);
        res.witnessMinRoutes = minRoutes;
        return res;
    }
    const std::size_t rLimit =
        maxRoutes_ == 0 ? m : std::min(maxRoutes_, m);
    std::int64_t bestCost = kInf;
    std::size_t bestRoutes = 0;
    for (std::size_t r = 0; r <= rLimit; ++r) {
        if (p[full][r] < bestCost) {
            bestCost = p[full][r];
            bestRoutes = r;
        }
    }
    // Canonical routes: repeatedly take the lexicographically
    // smallest route that can head an optimal cover of what
    // remains (any smaller later route would itself have been
    // an eligible head, so the result is sorted).
    std::size_t remaining = full, routesLeft = bestRoutes;
    std::int64_t budget = bestCost;
    std::vector<std::pair<std::vector<std::string>, std::int64_t>>
        chosen;
    while (remaining != 0) {
        bool found = false;
        std::vector<std::string> bestSeq;
        std::size_t bestSub = 0;
        for (std::size_t sub = remaining; sub != 0;
             sub = (sub - 1) & remaining) {
            if (routeCost[sub] == kInf) continue;
            if (routesLeft == 0) continue;
            if (p[remaining ^ sub][routesLeft - 1] == kInf)
                continue;
            if (routeCost[sub] +
                    p[remaining ^ sub][routesLeft - 1] !=
                budget)
                continue;
            std::vector<std::string> seq = lexRoute(sub);
            if (!found || seq < bestSeq) {
                found = true;
                bestSeq = std::move(seq);
                bestSub = sub;
            }
        }
        if (!found) reject("internal: partition construction failed");
        chosen.push_back({bestSeq, demand[bestSub]});
        budget -= routeCost[bestSub];
        remaining ^= bestSub;
        --routesLeft;
    }
    std::sort(chosen.begin(), chosen.end(),
              [](const auto& a, const auto& b) {
                  return a.first < b.first;
              });
    for (auto& [seq, load] : chosen) {
        res.routes.push_back(std::move(seq));
        res.routeLoads.push_back(load);
    }
    res.feasible = true;
    res.cost = bestCost;
    std::int64_t lb = 0;
    for (std::size_t i = 0; i < m; ++i) {
        std::int64_t best = travel(m, i);
        for (std::size_t o = 0; o < m; ++o)
            if (o != i) best = std::min(best, travel(o, i));
        lb += best;  // finite: some route enters i
    }
    res.lowerBound = lb;
    res.gap = res.cost - lb;
    return res;
}

bool VehicleRouting::verifyRoutes(
    const std::vector<std::vector<std::string>>& routes,
    std::int64_t claimedCost) const {
    if (startId_.empty() || claimedCost < 0) return false;
    if (maxRoutes_ > 0 && routes.size() > maxRoutes_) return false;
    std::map<std::string, const VehicleRoutingStop*> active;
    for (const auto& s : stops_)
        if (!s.blocked) active[s.id] = &s;
    std::map<std::pair<std::string, std::string>, std::int64_t>
        legCost;
    for (const auto& l : legs_) legCost[{l.from, l.to}] = l.cost;
    std::set<std::string> served;
    std::int64_t cost = 0;
    for (const auto& route : routes) {
        if (route.empty()) return false;
        std::int64_t load = 0;
        std::string at = startId_;
        for (const auto& id : route) {
            auto it = active.find(id);
            if (it == active.end()) return false;
            if (!served.insert(id).second) return false;
            load += it->second->demand;
            if (load > capacity_) return false;
            auto leg = legCost.find({at, id});
            if (leg == legCost.end()) return false;
            cost += leg->second;
            at = id;
        }
        if (returnToDepot_) {
            auto leg = legCost.find({at, startId_});
            if (leg == legCost.end()) return false;
            cost += leg->second;
        }
    }
    if (served.size() != active.size()) return false;
    return cost == claimedCost;
}
bool VehicleRouting::verifyResult(
    const VehicleRoutingResult& r) const {
    return solve() == r;
}
std::string VehicleRouting::explain() const {
    return "Exact capacitated vehicle routing: partition every "
           "active stop over capacity-limited routes from the "
           "depot at provably minimum total travel cost, then "
           "fewest routes, then the lexicographically smallest "
           "canonical route list (blocked stops excluded, "
           "missing legs forbidden). lowerBound sums each "
           "stop's cheapest incoming leg — a floor; gap=0 "
           "certifies optimality from the bound alone. Past "
           "the active-stop cap solve() throws instead of "
           "approximating. Planning only: nothing is "
           "dispatched or transmitted.";
}

core::json::Value VehicleRouting::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core31-vehicle-routing/1"));
    root.set("startId", json::Value(startId_));
    root.set("capacity", detail::num(capacity_));
    root.set("maxRoutes",
             detail::num(static_cast<std::uint64_t>(maxRoutes_)));
    root.set("returnToDepot", json::Value(returnToDepot_));
    json::Value ss(json::Value::Array{});
    for (const auto& s : stops_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(s.id));
        o.set("demand", detail::num(s.demand));
        o.set("blocked", json::Value(s.blocked));
        ss.push(std::move(o));
    }
    root.set("stops", std::move(ss));
    json::Value ls(json::Value::Array{});
    for (const auto& l : legs_) {
        json::Value o(json::Value::Object{});
        o.set("from", json::Value(l.from));
        o.set("to", json::Value(l.to));
        o.set("cost", detail::num(l.cost));
        ls.push(std::move(o));
    }
    root.set("legs", std::move(ls));
    json::Value st(json::Value::Object{});
    st.set("stopsAdded", detail::num(stats_.stopsAdded));
    st.set("stopsRemoved", detail::num(stats_.stopsRemoved));
    st.set("legsAdded", detail::num(stats_.legsAdded));
    st.set("legsRemoved", detail::num(stats_.legsRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
VehicleRouting VehicleRouting::fromJson(const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "startId", "capacity", "maxRoutes",
                        "returnToDepot", "stops", "legs", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core31-vehicle-routing/1")
        detail::fail(kMod, "bad format");
    VehicleRouting out;
    const std::string start =
        detail::stringField(kMod, v, "startId", "root");
    if (!start.empty()) out.setStart(start);
    out.setCapacity(detail::intField(kMod, v, "capacity", "root"));
    const std::uint64_t maxRoutes =
        detail::countField(kMod, v, "maxRoutes", "root");
    if (maxRoutes > kMaxRouteLimit)
        detail::fail(kMod, "maxRoutes out of bounds");
    out.setMaxRoutes(static_cast<std::size_t>(maxRoutes));
    out.setReturnToDepot(
        detail::boolField(kMod, v, "returnToDepot", "root"));
    const auto* ss = v.find("stops");
    if (!ss->isArray()) detail::fail(kMod, "stops not array");
    std::string prev;
    for (const auto& sv : ss->asArray()) {
        detail::strictKeys(kMod, sv, {"id", "demand", "blocked"},
                           "stop");
        const std::string id =
            detail::stringField(kMod, sv, "id", "stop");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "stops not strictly sorted");
        prev = id;
        out.addStop(id,
                    detail::intField(kMod, sv, "demand", "stop"));
        if (detail::boolField(kMod, sv, "blocked", "stop"))
            out.setBlocked(id, true);
    }
    const auto* ls = v.find("legs");
    if (!ls->isArray()) detail::fail(kMod, "legs not array");
    std::pair<std::string, std::string> prevLeg;
    bool firstLeg = true;
    for (const auto& lv : ls->asArray()) {
        detail::strictKeys(kMod, lv, {"from", "to", "cost"}, "leg");
        const std::string from =
            detail::stringField(kMod, lv, "from", "leg");
        const std::string to =
            detail::stringField(kMod, lv, "to", "leg");
        if (!firstLeg && !(prevLeg < std::make_pair(from, to)))
            detail::fail(kMod, "legs not strictly sorted");
        firstLeg = false;
        prevLeg = {from, to};
        out.addLeg(from, to,
                   detail::intField(kMod, lv, "cost", "leg"));
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"stopsAdded", "stopsRemoved", "legsAdded",
                        "legsRemoved", "queries", "rejected"},
                       "stats");
    VehicleRoutingStats s;
    s.stopsAdded = detail::countField(kMod, *st, "stopsAdded", "stats");
    s.stopsRemoved =
        detail::countField(kMod, *st, "stopsRemoved", "stats");
    s.legsAdded = detail::countField(kMod, *st, "legsAdded", "stats");
    s.legsRemoved =
        detail::countField(kMod, *st, "legsRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.stopsAdded - s.stopsRemoved != out.stops_.size() ||
        s.legsAdded - s.legsRemoved != out.legs_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core31
