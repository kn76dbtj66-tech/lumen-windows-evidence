// LUMEN core32 — exact minimum latency (see header).
#include "lumen/core32/minimum_latency.hpp"
#include <bit>

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core32 {
namespace {
constexpr const char* kMod = "core32.minimum_latency";
constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;
}  // namespace

[[noreturn]] void MinimumLatency::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void MinimumLatency::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
void MinimumLatency::requireNode(const std::string& id) const {
    if (id != depotId_ && !hasStop(id))
        reject("unknown node '" + id + "'");
}
MinimumLatencyStop& MinimumLatency::findStop(const std::string& id) {
    for (auto& s : stops_)
        if (s.id == id) return s;
    reject("unknown stop '" + id + "'");
}
const MinimumLatencyStop& MinimumLatency::findStop(
    const std::string& id) const {
    for (const auto& s : stops_)
        if (s.id == id) return s;
    reject("unknown stop '" + id + "'");
}
MinimumLatencyLeg& MinimumLatency::findLeg(const std::string& fromId,
                                           const std::string& toId) {
    for (auto& l : legs_)
        if (l.fromId == fromId && l.toId == toId) return l;
    reject("unknown leg '" + fromId + "'->'" + toId + "'");
}
const MinimumLatencyLeg& MinimumLatency::findLeg(
    const std::string& fromId, const std::string& toId) const {
    for (const auto& l : legs_)
        if (l.fromId == fromId && l.toId == toId) return l;
    reject("unknown leg '" + fromId + "'->'" + toId + "'");
}
bool MinimumLatency::hasStop(const std::string& id) const {
    return std::any_of(stops_.begin(), stops_.end(),
                       [&](const auto& s) { return s.id == id; });
}
bool MinimumLatency::hasLeg(const std::string& fromId,
                            const std::string& toId) const {
    return std::any_of(legs_.begin(), legs_.end(), [&](const auto& l) {
        return l.fromId == fromId && l.toId == toId;
    });
}

MinimumLatency::MinimumLatency(std::string depotId) {
    setDepot(depotId);
}
void MinimumLatency::setDepot(const std::string& id) {
    requireId(id);
    if (hasStop(id)) reject("depot id collides with stop '" + id + "'");
    for (auto& l : legs_) {
        if (l.fromId == depotId_) l.fromId = id;
        if (l.toId == depotId_) l.toId = id;
    }
    depotId_ = id;
    std::sort(legs_.begin(), legs_.end(),
              [](const auto& a, const auto& b) {
                  return std::tie(a.fromId, a.toId) <
                         std::tie(b.fromId, b.toId);
              });
}
void MinimumLatency::addStop(const std::string& id,
                             std::int64_t weight) {
    requireId(id);
    if (weight < 0 || weight > kMaxWeight)
        reject("weight out of bounds");
    if (id == depotId_) reject("stop id collides with depot");
    if (hasStop(id)) reject("duplicate stop '" + id + "'");
    if (stops_.size() >= kMaxStops) reject("stop cap exceeded");
    MinimumLatencyStop s;
    s.id = id;
    s.weight = weight;
    stops_.insert(std::lower_bound(stops_.begin(), stops_.end(), id,
                                   [](const auto& a,
                                      const std::string& v) {
                                       return a.id < v;
                                   }),
                  std::move(s));
    ++stats_.stopsAdded;
}
void MinimumLatency::removeStop(const std::string& id) {
    (void)findStop(id);
    const std::size_t before = legs_.size();
    std::erase_if(legs_, [&](const auto& l) {
        return l.fromId == id || l.toId == id;
    });
    stats_.legsRemoved += before - legs_.size();
    std::erase_if(stops_, [&](const auto& s) { return s.id == id; });
    ++stats_.stopsRemoved;
}
void MinimumLatency::setWeight(const std::string& id,
                               std::int64_t weight) {
    if (weight < 0 || weight > kMaxWeight)
        reject("weight out of bounds");
    findStop(id).weight = weight;
}
void MinimumLatency::setStopBlocked(const std::string& id, bool blocked) {
    auto& s = findStop(id);
    if (blocked && s.pinnedPosition >= 0)
        reject("cannot block a pinned stop");
    s.blocked = blocked;
}
void MinimumLatency::setPinnedPosition(const std::string& id,
                                       std::int64_t position) {
    auto& s = findStop(id);
    if (position < -1 ||
        position >= static_cast<std::int64_t>(kMaxStops))
        reject("pinned position out of bounds");
    if (position >= 0) {
        if (s.blocked) reject("cannot pin a blocked stop");
        for (const auto& o : stops_)
            if (o.id != id && o.pinnedPosition == position)
                reject("position already pinned by '" + o.id + "'");
    }
    s.pinnedPosition = position;
}
void MinimumLatency::addLeg(const std::string& fromId,
                            const std::string& toId,
                            std::int64_t cost) {
    requireNode(fromId);
    requireNode(toId);
    if (fromId == toId) reject("self leg");
    if (cost < 0 || cost > kMaxCost) reject("cost out of bounds");
    if (hasLeg(fromId, toId)) reject("duplicate leg");
    if (legs_.size() >= kMaxLegs) reject("leg cap exceeded");
    MinimumLatencyLeg l;
    l.fromId = fromId;
    l.toId = toId;
    l.cost = cost;
    legs_.insert(
        std::lower_bound(legs_.begin(), legs_.end(), l,
                         [](const auto& a, const auto& b) {
                             return std::tie(a.fromId, a.toId) <
                                    std::tie(b.fromId, b.toId);
                         }),
        std::move(l));
    ++stats_.legsAdded;
}
void MinimumLatency::removeLeg(const std::string& fromId,
                               const std::string& toId) {
    (void)findLeg(fromId, toId);
    std::erase_if(legs_, [&](const auto& l) {
        return l.fromId == fromId && l.toId == toId;
    });
    ++stats_.legsRemoved;
}
void MinimumLatency::setLegCost(const std::string& fromId,
                                const std::string& toId,
                                std::int64_t cost) {
    if (cost < 0 || cost > kMaxCost) reject("cost out of bounds");
    findLeg(fromId, toId).cost = cost;
}

MinimumLatencyResult MinimumLatency::solve() const {
    ++stats_.queries;
    MinimumLatencyResult r;
    r.depotId = depotId_;
    std::vector<const MinimumLatencyStop*> active;
    for (const auto& s : stops_) {
        if (s.blocked)
            r.blockedStops.push_back(s.id);
        else
            active.push_back(&s);
    }
    const std::size_t n = active.size();
    r.stopCount = n;
    if (n > kMaxExactStops)
        reject("exact stop cap exceeded; refusing to approximate");
    // dist[i][j]: i==n is the depot, else active[i] -> active[j].
    std::vector<std::vector<std::int64_t>> dist(
        n + 1, std::vector<std::int64_t>(n, kInf));
    for (std::size_t j = 0; j < n; ++j) {
        if (hasLeg(depotId_, active[j]->id))
            dist[n][j] = findLeg(depotId_, active[j]->id).cost;
        for (std::size_t i = 0; i < n; ++i)
            if (i != j && hasLeg(active[i]->id, active[j]->id))
                dist[i][j] =
                    findLeg(active[i]->id, active[j]->id).cost;
    }
    // Lower bound + witness: cheapest conceivable incoming leg.
    for (std::size_t j = 0; j < n; ++j) {
        std::int64_t best = kInf;
        for (std::size_t i = 0; i <= n; ++i)
            best = std::min(best, dist[i][j]);
        if (best == kInf)
            r.witnessStops.push_back(active[j]->id);
        else
            r.lowerBound += active[j]->weight * best;
    }
    if (n == 0) {
        r.feasible = true;
        return r;
    }
    // A pin past the last active position can never be met.
    for (const auto* s : active)
        if (s->pinnedPosition >= static_cast<std::int64_t>(n))
            return r;  // infeasible, no witness leg problem
    if (!r.witnessStops.empty()) return r;

    // F[mask][last]: minimum sum of weight*(arrival-now) over
    // unvisited stops, standing at `last` (last==n: depot,
    // mask==0) having visited mask. Moving to j over leg d
    // makes every unvisited stop wait d longer.
    const std::size_t masks = std::size_t{1} << n;
    std::vector<std::int64_t> weightSum(masks, 0);
    for (std::size_t mask = 1; mask < masks; ++mask) {
        const std::size_t b = std::countr_zero(mask);
        weightSum[mask] =
            weightSum[mask & (mask - 1)] + active[b]->weight;
    }
    const std::int64_t totalWeight = weightSum[masks - 1];
    auto allowed = [&](std::size_t mask, std::size_t j) {
        const std::int64_t pos =
            static_cast<std::int64_t>(std::popcount(mask));
        if (active[j]->pinnedPosition >= 0 &&
            active[j]->pinnedPosition != pos)
            return false;
        for (std::size_t k = 0; k < n; ++k)
            if (k != j && !(mask & (std::size_t{1} << k)) &&
                active[k]->pinnedPosition == pos)
                return false;
        return true;
    };
    // dp[mask*(n+1)+last], filled by decreasing popcount.
    std::vector<std::int64_t> dp(masks * (n + 1), kInf);
    auto at = [&](std::size_t mask, std::size_t last) -> std::int64_t& {
        return dp[mask * (n + 1) + last];
    };
    for (std::size_t last = 0; last < n; ++last)
        at(masks - 1, last) = 0;
    for (std::size_t pc = n; pc-- > 0;) {
        for (std::size_t mask = 0; mask < masks; ++mask) {
            if (static_cast<std::size_t>(std::popcount(mask)) != pc)
                continue;
            const std::int64_t waiting =
                totalWeight - weightSum[mask];  // incl. next stop
            for (std::size_t last = 0; last <= n; ++last) {
                if (last < n && !(mask & (std::size_t{1} << last)))
                    continue;
                if (last == n && mask != 0) continue;
                std::int64_t best = kInf;
                for (std::size_t j = 0; j < n; ++j) {
                    if (mask & (std::size_t{1} << j)) continue;
                    if (dist[last][j] == kInf || !allowed(mask, j))
                        continue;
                    const std::int64_t rest =
                        at(mask | (std::size_t{1} << j), j);
                    if (rest == kInf) continue;
                    best = std::min(best,
                                    dist[last][j] * waiting + rest);
                }
                at(mask, last) = best;
            }
        }
    }
    if (at(0, n) == kInf) return r;  // infeasible
    r.feasible = true;
    r.totalLatency = at(0, n);
    r.gap = r.totalLatency - r.lowerBound;
    // Greedy lexicographic reconstruction: active stops are
    // id-sorted, so the first candidate that can still reach
    // the optimum gives the lex smallest optimal order.
    std::size_t mask = 0, last = n;
    std::int64_t now = 0;
    while (mask != masks - 1) {
        const std::int64_t waiting = totalWeight - weightSum[mask];
        for (std::size_t j = 0; j < n; ++j) {
            if (mask & (std::size_t{1} << j)) continue;
            if (dist[last][j] == kInf || !allowed(mask, j)) continue;
            const std::int64_t rest = at(mask | (std::size_t{1} << j), j);
            if (rest != kInf &&
                dist[last][j] * waiting + rest == at(mask, last)) {
                now += dist[last][j];
                r.order.push_back(active[j]->id);
                r.arrivals.emplace_back(active[j]->id, now);
                mask |= std::size_t{1} << j;
                last = j;
                break;
            }
        }
    }
    r.travelTime = now;
    return r;
}

bool MinimumLatency::verifyOrder(
    const std::vector<std::string>& order,
    std::int64_t claimedLatency) const {
    std::set<std::string> seen;
    std::string prev = depotId_;
    std::int64_t now = 0, latency = 0;
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (!hasStop(order[i])) return false;
        const auto& s = findStop(order[i]);
        if (s.blocked) return false;
        if (!seen.insert(order[i]).second) return false;
        if (s.pinnedPosition >= 0 &&
            s.pinnedPosition != static_cast<std::int64_t>(i))
            return false;
        if (!hasLeg(prev, order[i])) return false;
        now += findLeg(prev, order[i]).cost;
        latency += s.weight * now;
        prev = order[i];
    }
    for (const auto& s : stops_)
        if (!s.blocked && !seen.count(s.id)) return false;
    return latency == claimedLatency;
}
bool MinimumLatency::verifyResult(const MinimumLatencyResult& r) const {
    return r == solve();
}
void MinimumLatency::clear() {
    stats_.stopsRemoved += stops_.size();
    stats_.legsRemoved += legs_.size();
    stops_.clear();
    legs_.clear();
}
std::string MinimumLatency::explain() const {
    return "Exact minimum-latency routing: order every "
           "active stop from the depot to minimise the "
           "weighted sum of arrival times (urgent stops "
           "early), not total route length; ties take the "
           "lexicographically smallest order and pinned "
           "positions are honoured exactly. Missing legs are "
           "forbidden. lowerBound is each stop's cheapest "
           "conceivable incoming leg, weighted — a floor; "
           "gap=0 certifies optimality from the bound alone. "
           "Past the active-stop cap solve() throws instead "
           "of approximating. Planning only: nothing travels.";
}

core::json::Value MinimumLatency::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core32-minimum-latency/1"));
    root.set("depotId", json::Value(depotId_));
    json::Value ss(json::Value::Array{});
    for (const auto& s : stops_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(s.id));
        o.set("weight", detail::num(s.weight));
        o.set("blocked", json::Value(s.blocked));
        o.set("pinnedPosition", detail::num(s.pinnedPosition));
        ss.push(std::move(o));
    }
    root.set("stops", std::move(ss));
    json::Value ls(json::Value::Array{});
    for (const auto& l : legs_) {
        json::Value o(json::Value::Object{});
        o.set("fromId", json::Value(l.fromId));
        o.set("toId", json::Value(l.toId));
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
MinimumLatency MinimumLatency::fromJson(const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "depotId", "stops", "legs", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core32-minimum-latency/1")
        detail::fail(kMod, "bad format");
    MinimumLatency out;
    out.setDepot(detail::stringField(kMod, v, "depotId", "root"));
    const auto* ss = v.find("stops");
    if (!ss->isArray()) detail::fail(kMod, "stops not array");
    std::string prev;
    for (const auto& sv : ss->asArray()) {
        detail::strictKeys(kMod, sv,
                           {"id", "weight", "blocked", "pinnedPosition"},
                           "stop");
        const std::string id = detail::stringField(kMod, sv, "id", "stop");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "stops not strictly sorted");
        prev = id;
        out.addStop(id, detail::intField(kMod, sv, "weight", "stop"));
        const std::int64_t pin =
            detail::intField(kMod, sv, "pinnedPosition", "stop");
        if (pin >= 0) out.setPinnedPosition(id, pin);
        if (detail::boolField(kMod, sv, "blocked", "stop"))
            out.setStopBlocked(id, true);
    }
    const auto* ls = v.find("legs");
    if (!ls->isArray()) detail::fail(kMod, "legs not array");
    std::pair<std::string, std::string> prevLeg;
    bool firstLeg = true;
    for (const auto& lv : ls->asArray()) {
        detail::strictKeys(kMod, lv, {"fromId", "toId", "cost"}, "leg");
        std::pair<std::string, std::string> key{
            detail::stringField(kMod, lv, "fromId", "leg"),
            detail::stringField(kMod, lv, "toId", "leg")};
        if (!firstLeg && !(prevLeg < key))
            detail::fail(kMod, "legs not strictly sorted");
        firstLeg = false;
        prevLeg = key;
        out.addLeg(key.first, key.second,
                   detail::intField(kMod, lv, "cost", "leg"));
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"stopsAdded", "stopsRemoved", "legsAdded",
                        "legsRemoved", "queries", "rejected"},
                       "stats");
    out.stats_.stopsAdded = detail::countField(kMod, *st, "stopsAdded", "stats");
    out.stats_.stopsRemoved = detail::countField(kMod, *st, "stopsRemoved", "stats");
    out.stats_.legsAdded = detail::countField(kMod, *st, "legsAdded", "stats");
    out.stats_.legsRemoved = detail::countField(kMod, *st, "legsRemoved", "stats");
    out.stats_.queries = detail::countField(kMod, *st, "queries", "stats");
    out.stats_.rejected = detail::countField(kMod, *st, "rejected", "stats");
    return out;
}

}  // namespace lumen::core32
