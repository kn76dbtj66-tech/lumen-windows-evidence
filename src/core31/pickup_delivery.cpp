// LUMEN core31 — exact pickup-and-delivery routing (see header).
#include "lumen/core31/pickup_delivery.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core31 {
namespace {
constexpr const char* kMod = "core31.pickup_delivery";
constexpr std::int64_t kInf = std::int64_t{4'000'000'000'000'000'000LL};
}  // namespace

[[noreturn]] void PickupDelivery::reject(
    const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void PickupDelivery::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
PickupDeliveryRequest& PickupDelivery::findRequest(
    const std::string& id) {
    for (auto& r : requests_)
        if (r.id == id) return r;
    reject("unknown request '" + id + "'");
}
const PickupDeliveryRequest& PickupDelivery::findRequest(
    const std::string& id) const {
    for (const auto& r : requests_)
        if (r.id == id) return r;
    reject("unknown request '" + id + "'");
}
PickupDeliveryLeg& PickupDelivery::findLeg(const std::string& from,
                                           const std::string& to) {
    for (auto& l : legs_)
        if (l.from == from && l.to == to) return l;
    reject("unknown leg '" + from + "'->'" + to + "'");
}
const PickupDeliveryLeg& PickupDelivery::findLeg(
    const std::string& from, const std::string& to) const {
    for (const auto& l : legs_)
        if (l.from == from && l.to == to) return l;
    reject("unknown leg '" + from + "'->'" + to + "'");
}
bool PickupDelivery::hasRequest(const std::string& id) const {
    return std::any_of(requests_.begin(), requests_.end(),
                       [&](const auto& r) { return r.id == id; });
}
bool PickupDelivery::hasLeg(const std::string& from,
                            const std::string& to) const {
    return std::any_of(legs_.begin(), legs_.end(), [&](const auto& l) {
        return l.from == from && l.to == to;
    });
}

void PickupDelivery::setStart(const std::string& id) {
    requireId(id);
    if (id == startId_) return;
    if (!legs_.empty())
        reject("cannot change start once legs exist");
    if (!endId_.empty())
        reject("cannot change start while end is set");
    startId_ = id;
}
void PickupDelivery::setEnd(const std::string& id) {
    if (!id.empty() && id != startId_)
        reject("end must be empty or the start id");
    endId_ = id;
}
void PickupDelivery::setCapacity(std::int64_t capacity) {
    if (capacity < 0 || capacity > kMaxCapacity)
        reject("capacity out of bounds");
    capacity_ = capacity;
}
void PickupDelivery::addRequest(const std::string& id,
                                const std::string& pickupSite,
                                const std::string& deliverySite,
                                std::int64_t load) {
    requireId(id);
    requireId(pickupSite);
    requireId(deliverySite);
    if (load < 0 || load > kMaxLoad) reject("load out of bounds");
    if (hasRequest(id)) reject("duplicate request '" + id + "'");
    if (requests_.size() >= kMaxRequests)
        reject("request cap exceeded");
    PickupDeliveryRequest r;
    r.id = id;
    r.pickupSite = pickupSite;
    r.deliverySite = deliverySite;
    r.load = load;
    requests_.insert(
        std::lower_bound(requests_.begin(), requests_.end(), id,
                         [](const auto& a, const std::string& v) {
                             return a.id < v;
                         }),
        std::move(r));
    ++stats_.requestsAdded;
}
void PickupDelivery::removeRequest(const std::string& id) {
    (void)findRequest(id);
    std::erase_if(requests_,
                  [&](const auto& r) { return r.id == id; });
    ++stats_.requestsRemoved;
}
void PickupDelivery::setLoad(const std::string& id,
                             std::int64_t load) {
    if (load < 0 || load > kMaxLoad) reject("load out of bounds");
    findRequest(id).load = load;
}
void PickupDelivery::setBlocked(const std::string& id, bool blocked) {
    findRequest(id).blocked = blocked;
}
void PickupDelivery::addLeg(const std::string& from,
                            const std::string& to,
                            std::int64_t cost) {
    requireId(from);
    requireId(to);
    if (from == to) reject("self leg");
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost out of bounds");
    if (hasLeg(from, to)) reject("duplicate leg");
    if (legs_.size() >= kMaxLegs) reject("leg cap exceeded");
    PickupDeliveryLeg l;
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
void PickupDelivery::removeLeg(const std::string& from,
                               const std::string& to) {
    (void)findLeg(from, to);
    std::erase_if(legs_, [&](const auto& l) {
        return l.from == from && l.to == to;
    });
    ++stats_.legsRemoved;
}
void PickupDelivery::setLegCost(const std::string& from,
                                const std::string& to,
                                std::int64_t cost) {
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost out of bounds");
    findLeg(from, to).cost = cost;
}
void PickupDelivery::clear() {
    requests_.clear();
    legs_.clear();
    startId_.clear();
    endId_.clear();
    capacity_ = 0;
}

PickupDeliveryResult PickupDelivery::solve() const {
    ++stats_.queries;
    if (startId_.empty()) reject("start not set");
    std::vector<const PickupDeliveryRequest*> active;
    PickupDeliveryResult res;
    res.capacity = capacity_;
    res.startId = startId_;
    res.endId = endId_;
    for (const auto& r : requests_) {
        if (r.blocked)
            res.blockedRequests.push_back(r.id);
        else
            active.push_back(&r);
    }
    res.requestCount = active.size();
    if (active.size() > kMaxExactRequests)
        reject("active requests past exact cap");
    std::vector<std::string> overCap;
    for (const auto* r : active)
        if (r->load > capacity_) overCap.push_back(r->id);
    if (!overCap.empty()) {
        res.witnessKind = "capacity";
        res.witnessRequests = std::move(overCap);
        return res;
    }
    const std::size_t m = active.size();
    const std::size_t n = 2 * m;  // events
    std::map<std::pair<std::string, std::string>, std::int64_t>
        legCost;
    for (const auto& l : legs_) legCost[{l.from, l.to}] = l.cost;
    auto travel = [&](const std::string& a,
                      const std::string& b) -> std::int64_t {
        if (a == b) return 0;
        auto it = legCost.find({a, b});
        return it == legCost.end() ? kInf : it->second;
    };
    std::vector<std::string> site(n);
    for (std::size_t i = 0; i < m; ++i) {
        site[2 * i] = active[i]->pickupSite;
        site[2 * i + 1] = active[i]->deliverySite;
    }
    // Onboard load after the events in mask (precedence-valid
    // masks only are ever queried).
    auto loadOf = [&](std::size_t mask) {
        std::int64_t load = 0;
        for (std::size_t i = 0; i < m; ++i) {
            bool picked = mask & (std::size_t{1} << (2 * i));
            bool delivered = mask & (std::size_t{1} << (2 * i + 1));
            if (picked && !delivered) load += active[i]->load;
        }
        return load;
    };
    const std::size_t masks = std::size_t{1} << n;
    const std::size_t full = masks - 1;
    // f[mask][last], last == n means "at start".
    std::vector<std::vector<std::int64_t>> f(
        masks, std::vector<std::int64_t>(n + 1, kInf));
    for (std::size_t last = 0; last <= n; ++last) {
        if (endId_.empty() || m == 0) {
            f[full][last] = 0;
        } else if (last == n) {
            f[full][last] = kInf;  // unreachable state
        } else {
            f[full][last] = travel(site[last], startId_);
        }
    }
    std::vector<std::size_t> order(masks);
    for (std::size_t i = 0; i < masks; ++i) order[i] = i;
    std::sort(order.begin(), order.end(),
              [](std::size_t a, std::size_t b) {
                  return std::popcount(a) > std::popcount(b);
              });
    for (std::size_t mask : order) {
        if (mask == full) continue;
        const std::int64_t onboard = loadOf(mask);
        for (std::size_t last = 0; last <= n; ++last) {
            if (last < n && !(mask & (std::size_t{1} << last)))
                continue;
            if (last == n && mask != 0) continue;
            const std::string& from =
                last == n ? startId_ : site[last];
            std::int64_t best = kInf;
            for (std::size_t e = 0; e < n; ++e) {
                if (mask & (std::size_t{1} << e)) continue;
                const std::size_t i = e / 2;
                const bool pickup = (e % 2 == 0);
                if (!pickup &&
                    !(mask & (std::size_t{1} << (2 * i))))
                    continue;  // delivery before pickup
                if (pickup && onboard + active[i]->load > capacity_)
                    continue;
                const std::int64_t leg = travel(from, site[e]);
                const std::int64_t rest =
                    f[mask | (std::size_t{1} << e)][e];
                if (leg == kInf || rest == kInf) continue;
                best = std::min(best, leg + rest);
            }
            f[mask][last] = best;
        }
    }
    if (f[0][n] == kInf) {
        res.witnessKind = "unreachable";
        for (const auto* r : active)
            res.witnessRequests.push_back(r->id);
        return res;
    }
    // Lexicographically smallest optimal sequence: events are
    // already in (requestId, pickup-before-delivery) order.
    std::size_t mask = 0, last = n;
    std::int64_t onboard = 0;
    while (mask != full) {
        const std::string& from = last == n ? startId_ : site[last];
        bool advanced = false;
        for (std::size_t e = 0; e < n && !advanced; ++e) {
            if (mask & (std::size_t{1} << e)) continue;
            const std::size_t i = e / 2;
            const bool pickup = (e % 2 == 0);
            if (!pickup && !(mask & (std::size_t{1} << (2 * i))))
                continue;
            if (pickup && onboard + active[i]->load > capacity_)
                continue;
            const std::int64_t leg = travel(from, site[e]);
            const std::int64_t rest =
                f[mask | (std::size_t{1} << e)][e];
            if (leg == kInf || rest == kInf) continue;
            if (leg + rest != f[mask][last]) continue;
            PickupDeliveryEvent ev;
            ev.requestId = active[i]->id;
            ev.kind = pickup ? PickupDeliveryKind::Pickup
                             : PickupDeliveryKind::Delivery;
            res.route.push_back(std::move(ev));
            onboard += pickup ? active[i]->load : -active[i]->load;
            res.peakLoad = std::max(res.peakLoad, onboard);
            mask |= std::size_t{1} << e;
            last = e;
            advanced = true;
        }
        if (!advanced) reject("internal: route construction failed");
    }
    res.feasible = true;
    res.cost = f[0][n];
    std::int64_t lb = 0;
    for (std::size_t e = 0; e < n; ++e) {
        std::int64_t best = travel(startId_, site[e]);
        for (std::size_t o = 0; o < n; ++o)
            if (o != e) best = std::min(best, travel(site[o], site[e]));
        lb += best;  // finite: the route itself reaches e
    }
    res.lowerBound = lb;
    res.gap = res.cost - lb;
    return res;
}

bool PickupDelivery::verifyRoute(
    const std::vector<PickupDeliveryEvent>& route,
    std::int64_t claimedCost) const {
    if (startId_.empty() || claimedCost < 0) return false;
    std::map<std::string, const PickupDeliveryRequest*> active;
    for (const auto& r : requests_)
        if (!r.blocked) active[r.id] = &r;
    if (route.size() != 2 * active.size()) return false;
    std::map<std::pair<std::string, std::string>, std::int64_t>
        legCost;
    for (const auto& l : legs_) legCost[{l.from, l.to}] = l.cost;
    std::set<std::string> picked, delivered;
    std::string at = startId_;
    std::int64_t cost = 0, onboard = 0;
    for (const auto& ev : route) {
        auto it = active.find(ev.requestId);
        if (it == active.end()) return false;
        const auto* r = it->second;
        const bool pickup = ev.kind == PickupDeliveryKind::Pickup;
        if (pickup) {
            if (!picked.insert(r->id).second) return false;
            onboard += r->load;
            if (onboard > capacity_) return false;
        } else {
            if (!picked.count(r->id)) return false;
            if (!delivered.insert(r->id).second) return false;
            onboard -= r->load;
        }
        const std::string& dest =
            pickup ? r->pickupSite : r->deliverySite;
        if (at != dest) {
            auto leg = legCost.find({at, dest});
            if (leg == legCost.end()) return false;
            cost += leg->second;
        }
        at = dest;
    }
    if (delivered.size() != active.size()) return false;
    if (!endId_.empty() && !route.empty() && at != startId_) {
        auto leg = legCost.find({at, startId_});
        if (leg == legCost.end()) return false;
        cost += leg->second;
    }
    return cost == claimedCost;
}
bool PickupDelivery::verifyResult(
    const PickupDeliveryResult& r) const {
    return solve() == r;
}
std::string PickupDelivery::explain() const {
    return "Exact pickup-and-delivery routing: order every "
           "active request's pickup before its delivery under "
           "the vehicle capacity at provably minimum travel "
           "cost (blocked requests excluded, missing legs "
           "forbidden, same-site hops free). Ties take the "
           "lexicographically smallest event sequence. "
           "lowerBound sums each event's cheapest possible "
           "incoming leg — a floor; gap=0 certifies optimality "
           "from the bound alone. Past the active-request cap "
           "solve() throws instead of approximating. Planning "
           "only: nothing is dispatched or transmitted.";
}

core::json::Value PickupDelivery::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format",
             json::Value("lumen-core31-pickup-delivery/1"));
    root.set("startId", json::Value(startId_));
    root.set("endId", json::Value(endId_));
    root.set("capacity", detail::num(capacity_));
    json::Value rs(json::Value::Array{});
    for (const auto& r : requests_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(r.id));
        o.set("pickupSite", json::Value(r.pickupSite));
        o.set("deliverySite", json::Value(r.deliverySite));
        o.set("load", detail::num(r.load));
        o.set("blocked", json::Value(r.blocked));
        rs.push(std::move(o));
    }
    root.set("requests", std::move(rs));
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
    st.set("requestsAdded", detail::num(stats_.requestsAdded));
    st.set("requestsRemoved", detail::num(stats_.requestsRemoved));
    st.set("legsAdded", detail::num(stats_.legsAdded));
    st.set("legsRemoved", detail::num(stats_.legsRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
PickupDelivery PickupDelivery::fromJson(const core::json::Value& v) {
    detail::strictKeys(
        kMod, v,
        {"format", "startId", "endId", "capacity", "requests",
         "legs", "stats"},
        "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core31-pickup-delivery/1")
        detail::fail(kMod, "bad format");
    PickupDelivery out;
    const std::string start =
        detail::stringField(kMod, v, "startId", "root");
    if (!start.empty()) out.setStart(start);
    out.setEnd(detail::stringField(kMod, v, "endId", "root"));
    out.setCapacity(detail::intField(kMod, v, "capacity", "root"));
    const auto* rs = v.find("requests");
    if (!rs->isArray()) detail::fail(kMod, "requests not array");
    std::string prev;
    for (const auto& rv : rs->asArray()) {
        detail::strictKeys(
            kMod, rv,
            {"id", "pickupSite", "deliverySite", "load", "blocked"},
            "request");
        const std::string id =
            detail::stringField(kMod, rv, "id", "request");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "requests not strictly sorted");
        prev = id;
        out.addRequest(
            id, detail::stringField(kMod, rv, "pickupSite", "request"),
            detail::stringField(kMod, rv, "deliverySite", "request"),
            detail::intField(kMod, rv, "load", "request"));
        if (detail::boolField(kMod, rv, "blocked", "request"))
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
                       {"requestsAdded", "requestsRemoved",
                        "legsAdded", "legsRemoved", "queries",
                        "rejected"},
                       "stats");
    PickupDeliveryStats s;
    s.requestsAdded =
        detail::countField(kMod, *st, "requestsAdded", "stats");
    s.requestsRemoved =
        detail::countField(kMod, *st, "requestsRemoved", "stats");
    s.legsAdded = detail::countField(kMod, *st, "legsAdded", "stats");
    s.legsRemoved =
        detail::countField(kMod, *st, "legsRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.requestsAdded - s.requestsRemoved != out.requests_.size() ||
        s.legsAdded - s.legsRemoved != out.legs_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core31
