// LUMEN core30 — exact orienteering (see header).
#include "lumen/core30/orienteering.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core30 {
namespace {
constexpr const char* kMod = "core30.orienteering";
constexpr std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;
}  // namespace

[[noreturn]] void Orienteering::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void Orienteering::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
void Orienteering::requireEndpoint(const std::string& id) const {
    if (id.empty() || (id != startId_ && !hasStop(id)))
        reject("unknown leg endpoint '" + id + "'");
}
OrienteeringStop& Orienteering::findStop(const std::string& id) {
    for (auto& s : stops_)
        if (s.id == id) return s;
    reject("unknown stop '" + id + "'");
}
const OrienteeringStop& Orienteering::findStop(
    const std::string& id) const {
    for (const auto& s : stops_)
        if (s.id == id) return s;
    reject("unknown stop '" + id + "'");
}
OrienteeringLeg& Orienteering::findLeg(const std::string& from,
                                       const std::string& to) {
    for (auto& l : legs_)
        if (l.from == from && l.to == to) return l;
    reject("unknown leg '" + from + "'->'" + to + "'");
}
const OrienteeringLeg& Orienteering::findLeg(
    const std::string& from, const std::string& to) const {
    for (const auto& l : legs_)
        if (l.from == from && l.to == to) return l;
    reject("unknown leg '" + from + "'->'" + to + "'");
}
bool Orienteering::hasStop(const std::string& id) const {
    return std::any_of(stops_.begin(), stops_.end(),
                       [&](const OrienteeringStop& s) {
                           return s.id == id;
                       });
}
bool Orienteering::hasLeg(const std::string& from,
                          const std::string& to) const {
    return std::any_of(legs_.begin(), legs_.end(),
                       [&](const OrienteeringLeg& l) {
                           return l.from == from && l.to == to;
                       });
}
void Orienteering::setStart(const std::string& id) {
    requireId(id);
    if (hasStop(id)) reject("start '" + id + "' is also a stop");
    if (!legs_.empty() && id != startId_)
        reject("cannot change start once legs exist");
    if (endId_ == startId_ && !startId_.empty()) endId_ = id;
    startId_ = id;
}
void Orienteering::setEnd(const std::string& id) {
    if (id.empty()) {
        endId_.clear();
        return;
    }
    requireId(id);
    if (startId_.empty()) reject("set start before end");
    if (id != startId_) {
        const OrienteeringStop& s = findStop(id);
        if (s.blocked) reject("end stop '" + id + "' is blocked");
    }
    endId_ = id;
}
void Orienteering::setBudget(std::int64_t budget) {
    if (budget < 0 || budget > kMaxBudget)
        reject("budget out of bounds");
    budget_ = budget;
}
void Orienteering::addStop(const std::string& id,
                           std::int64_t prize) {
    requireId(id);
    if (prize < 0 || prize > kMaxPrize) reject("prize out of bounds");
    if (id == startId_) reject("stop '" + id + "' is the start");
    if (hasStop(id)) reject("duplicate stop '" + id + "'");
    if (stops_.size() >= kMaxStops) reject("stop cap exceeded");
    OrienteeringStop s;
    s.id = id;
    s.prize = prize;
    stops_.insert(std::lower_bound(stops_.begin(), stops_.end(), id,
                                   [](const OrienteeringStop& x,
                                      const std::string& v) {
                                       return x.id < v;
                                   }),
                  std::move(s));
    ++stats_.stopsAdded;
}
void Orienteering::removeStop(const std::string& id) {
    (void)findStop(id);
    const std::size_t before = legs_.size();
    legs_.erase(std::remove_if(legs_.begin(), legs_.end(),
                               [&](const OrienteeringLeg& l) {
                                   return l.from == id || l.to == id;
                               }),
                legs_.end());
    stats_.legsRemoved += before - legs_.size();
    if (endId_ == id) endId_.clear();
    stops_.erase(std::remove_if(stops_.begin(), stops_.end(),
                                [&](const OrienteeringStop& s) {
                                    return s.id == id;
                                }),
                 stops_.end());
    ++stats_.stopsRemoved;
}
void Orienteering::setPrize(const std::string& id,
                            std::int64_t prize) {
    if (prize < 0 || prize > kMaxPrize) reject("prize out of bounds");
    findStop(id).prize = prize;
}
void Orienteering::setBlocked(const std::string& id, bool blocked) {
    OrienteeringStop& s = findStop(id);
    if (blocked && s.forced)
        reject("stop '" + id + "' is forced; unforce before blocking");
    if (blocked && endId_ == id)
        reject("stop '" + id + "' is the end; clear end first");
    s.blocked = blocked;
}
void Orienteering::setForced(const std::string& id, bool forced) {
    OrienteeringStop& s = findStop(id);
    if (forced && s.blocked)
        reject("stop '" + id + "' is blocked; cannot force");
    s.forced = forced;
}
void Orienteering::addLeg(const std::string& from,
                          const std::string& to, std::int64_t cost) {
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost out of bounds");
    if (from == to) reject("self leg on '" + from + "'");
    requireEndpoint(from);
    requireEndpoint(to);
    if (hasLeg(from, to))
        reject("duplicate leg '" + from + "'->'" + to + "'");
    if (legs_.size() >= kMaxLegs) reject("leg cap exceeded");
    OrienteeringLeg l;
    l.from = from;
    l.to = to;
    l.cost = cost;
    legs_.insert(std::lower_bound(legs_.begin(), legs_.end(), l,
                                  [](const OrienteeringLeg& x,
                                     const OrienteeringLeg& y) {
                                      return std::tie(x.from, x.to) <
                                             std::tie(y.from, y.to);
                                  }),
                 std::move(l));
    ++stats_.legsAdded;
}
void Orienteering::removeLeg(const std::string& from,
                             const std::string& to) {
    (void)findLeg(from, to);
    legs_.erase(std::remove_if(legs_.begin(), legs_.end(),
                               [&](const OrienteeringLeg& l) {
                                   return l.from == from && l.to == to;
                               }),
                legs_.end());
    ++stats_.legsRemoved;
}
void Orienteering::setLegCost(const std::string& from,
                              const std::string& to,
                              std::int64_t cost) {
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost out of bounds");
    findLeg(from, to).cost = cost;
}
void Orienteering::clear() {
    stats_.stopsRemoved += stops_.size();
    stats_.legsRemoved += legs_.size();
    stops_.clear();
    legs_.clear();
    startId_.clear();
    endId_.clear();
    budget_ = 0;
}

OrienteeringResult Orienteering::solve() const {
    ++stats_.queries;
    if (startId_.empty()) reject("start not set");
    OrienteeringResult r;
    r.budget = budget_;
    r.startId = startId_;
    r.endId = endId_;
    const bool endIsStop = !endId_.empty() && endId_ != startId_;
    // Optional stops: active, excluding a stop end (visited
    // last by definition). Id order = index order.
    std::vector<const OrienteeringStop*> opt;
    std::map<std::string, std::size_t> optIdx;
    std::int64_t endPrize = 0;
    for (const auto& s : stops_) {
        if (s.blocked) {
            r.blockedStops.push_back(s.id);
            continue;
        }
        ++r.stopCount;
        r.upperBound += s.prize;
        if (s.forced) r.forcedStops.push_back(s.id);
        if (endIsStop && s.id == endId_) {
            endPrize = s.prize;
        } else {
            optIdx[s.id] = opt.size();
            opt.push_back(&s);
        }
    }
    const std::size_t m = opt.size();
    if (m > kMaxExactStops)
        throw std::invalid_argument(
            std::string(kMod) +
            ": exact-stop cap exceeded; refusing to approximate");
    std::map<std::pair<std::string, std::string>, std::int64_t> legCost;
    for (const auto& l : legs_) legCost[{l.from, l.to}] = l.cost;
    auto leg = [&](const std::string& a,
                   const std::string& b) -> std::int64_t {
        auto it = legCost.find({a, b});
        return it == legCost.end() ? kInf : it->second;
    };
    // from[i]: start->i; between[i][j]; finish[i]: i->end rule.
    std::vector<std::int64_t> fromStart(m), finish(m);
    std::vector<std::vector<std::int64_t>> between(
        m, std::vector<std::int64_t>(m, kInf));
    for (std::size_t i = 0; i < m; ++i) {
        fromStart[i] = leg(startId_, opt[i]->id);
        if (endId_.empty())
            finish[i] = 0;
        else if (endIsStop)
            finish[i] = leg(opt[i]->id, endId_);
        else
            finish[i] = leg(opt[i]->id, startId_);
        for (std::size_t j = 0; j < m; ++j)
            if (i != j) between[i][j] = leg(opt[i]->id, opt[j]->id);
    }
    const std::int64_t startFinish =
        endIsStop ? leg(startId_, endId_) : 0;
    std::size_t forcedMask = 0;
    for (std::size_t i = 0; i < m; ++i)
        if (opt[i]->forced) forcedMask |= std::size_t{1} << i;
    const std::size_t states = std::size_t{1} << m;
    const std::size_t sentinel = m;  // "at start" position index
    std::vector<std::int64_t> prizeMask(states, 0);
    for (std::size_t mask = 1; mask < states; ++mask) {
        const std::size_t b =
            static_cast<std::size_t>(std::countr_zero(mask));
        prizeMask[mask] =
            prizeMask[mask & ~(std::size_t{1} << b)] + opt[b]->prize;
    }
    // H[mask][last]: min time to start at `last` (sentinel =
    // start), visit exactly `mask`, then satisfy the end rule.
    std::vector<std::int64_t> H(states * (m + 1), kInf);
    auto at = [&](std::size_t mask, std::size_t last) -> std::int64_t& {
        return H[mask * (m + 1) + last];
    };
    for (std::size_t last = 0; last < m; ++last) at(0, last) = finish[last];
    at(0, sentinel) = startFinish;
    for (std::size_t mask = 1; mask < states; ++mask) {
        for (std::size_t last = 0; last <= m; ++last) {
            if (last < m && (mask & (std::size_t{1} << last)))
                continue;
            std::int64_t best = kInf;
            for (std::size_t x = 0; x < m; ++x) {
                if (!(mask & (std::size_t{1} << x))) continue;
                const std::int64_t step =
                    last == sentinel ? fromStart[x] : between[last][x];
                const std::int64_t rest =
                    at(mask & ~(std::size_t{1} << x), x);
                if (step < kInf && rest < kInf)
                    best = std::min(best, step + rest);
            }
            at(mask, last) = best;
        }
    }
    std::int64_t bestPrize = -1, bestTime = 0;
    std::int64_t witness = kInf;
    for (std::size_t mask = 0; mask < states; ++mask) {
        if ((mask & forcedMask) != forcedMask) continue;
        const std::int64_t t = at(mask, sentinel);
        witness = std::min(witness, t);
        if (t > budget_) continue;
        const std::int64_t p = prizeMask[mask] + endPrize;
        if (p > bestPrize || (p == bestPrize && t < bestTime)) {
            bestPrize = p;
            bestTime = t;
        }
    }
    if (bestPrize < 0) {
        r.feasible = false;
        r.gap = r.upperBound;
        r.witnessStops = r.forcedStops;
        if (endIsStop &&
            std::find(r.witnessStops.begin(), r.witnessStops.end(),
                      endId_) == r.witnessStops.end()) {
            r.witnessStops.push_back(endId_);
            std::sort(r.witnessStops.begin(), r.witnessStops.end());
        }
        r.witnessTime = witness >= kInf ? -1 : witness;
        for (const auto& s : stops_)
            if (!s.blocked) r.unvisitedStops.push_back(s.id);
        return r;
    }
    r.feasible = true;
    r.prize = bestPrize;
    r.travelTime = bestTime;
    r.gap = r.upperBound - bestPrize;
    // Lex smallest optimal route, built stop by stop; finishing
    // now (a prefix route) is tried before extending.
    const std::size_t full = states - 1;
    std::size_t visited = 0, last = sentinel;
    std::int64_t timeSoFar = 0;
    while (true) {
        const std::int64_t finishLeg =
            last == sentinel ? startFinish : finish[last];
        if ((visited & forcedMask) == forcedMask &&
            prizeMask[visited] + endPrize == bestPrize &&
            finishLeg < kInf && timeSoFar + finishLeg == bestTime)
            break;
        bool placed = false;
        for (std::size_t x = 0; x < m && !placed; ++x) {
            if (visited & (std::size_t{1} << x)) continue;
            const std::int64_t step =
                last == sentinel ? fromStart[x] : between[last][x];
            if (step >= kInf) continue;
            const std::size_t rem =
                full & ~visited & ~(std::size_t{1} << x);
            for (std::size_t sub = rem;; sub = (sub - 1) & rem) {
                const std::size_t finalMask =
                    visited | (std::size_t{1} << x) | sub;
                if ((finalMask & forcedMask) == forcedMask &&
                    prizeMask[finalMask] + endPrize == bestPrize &&
                    at(sub, x) < kInf &&
                    timeSoFar + step + at(sub, x) == bestTime) {
                    r.route.push_back(opt[x]->id);
                    visited |= std::size_t{1} << x;
                    timeSoFar += step;
                    last = x;
                    placed = true;
                    break;
                }
                if (sub == 0) break;
            }
        }
        if (!placed)
            throw std::logic_error(std::string(kMod) +
                                   ": internal reconstruction failure");
    }
    if (endIsStop) r.route.push_back(endId_);
    std::set<std::string> inRoute(r.route.begin(), r.route.end());
    for (const auto& s : stops_)
        if (!s.blocked && !inRoute.count(s.id))
            r.unvisitedStops.push_back(s.id);
    return r;
}

bool Orienteering::verifyRoute(const std::vector<std::string>& route,
                               std::int64_t claimedPrize,
                               std::int64_t claimedTime) const {
    if (startId_.empty()) return false;
    const bool endIsStop = !endId_.empty() && endId_ != startId_;
    if (endIsStop && (route.empty() || route.back() != endId_))
        return false;
    std::map<std::pair<std::string, std::string>, std::int64_t> legCost;
    for (const auto& l : legs_) legCost[{l.from, l.to}] = l.cost;
    std::set<std::string> seen;
    std::int64_t prize = 0, time = 0;
    std::string prev = startId_;
    for (const auto& id : route) {
        if (!hasStop(id) || findStop(id).blocked) return false;
        if (!seen.insert(id).second) return false;
        auto it = legCost.find({prev, id});
        if (it == legCost.end()) return false;
        time += it->second;
        prize += findStop(id).prize;
        prev = id;
    }
    if (!endId_.empty() && !endIsStop && !route.empty()) {
        auto it = legCost.find({prev, startId_});
        if (it == legCost.end()) return false;
        time += it->second;
    }
    for (const auto& s : stops_)
        if (!s.blocked && s.forced && !seen.count(s.id)) return false;
    return time <= budget_ && prize == claimedPrize &&
           time == claimedTime;
}
bool Orienteering::verifyResult(const OrienteeringResult& r) const {
    return solve() == r;
}
std::string Orienteering::explain() const {
    return "Exact orienteering: within the travel-time budget, "
           "visit an ordered subset of active stops from the "
           "start (forced stops mandatory, blocked excluded, "
           "missing directed legs forbidden) collecting "
           "provably maximum prize; ties take minimum travel "
           "time, then the lexicographically smallest route. "
           "upperBound is the total active prize — a ceiling; "
           "gap is the uncollected prize. An uncoverable "
           "forced set returns its exact minimum covering time "
           "as witness (-1 if unreachable). Past the exact-stop "
           "cap solve() throws instead of approximating. "
           "Planning only: nothing is patched or transmitted.";
}

core::json::Value Orienteering::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core30-orienteering/1"));
    root.set("start", json::Value(startId_));
    root.set("end", json::Value(endId_));
    root.set("budget", detail::num(budget_));
    json::Value ss(json::Value::Array{});
    for (const auto& s : stops_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(s.id));
        o.set("prize", detail::num(s.prize));
        o.set("blocked", json::Value(s.blocked));
        o.set("forced", json::Value(s.forced));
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
Orienteering Orienteering::fromJson(const core::json::Value& v) {
    detail::strictKeys(
        kMod, v,
        {"format", "start", "end", "budget", "stops", "legs", "stats"},
        "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core30-orienteering/1")
        detail::fail(kMod, "bad format");
    Orienteering out;
    const std::string start =
        detail::stringField(kMod, v, "start", "root");
    const std::string end = detail::stringField(kMod, v, "end", "root");
    if (!start.empty()) out.setStart(start);
    const auto* ss = v.find("stops");
    if (!ss->isArray()) detail::fail(kMod, "stops not array");
    std::string prev;
    for (const auto& sv : ss->asArray()) {
        detail::strictKeys(kMod, sv,
                           {"id", "prize", "blocked", "forced"}, "stop");
        const std::string id =
            detail::stringField(kMod, sv, "id", "stop");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "stops not strictly sorted");
        prev = id;
        out.addStop(id, detail::intField(kMod, sv, "prize", "stop"));
        const bool blocked = detail::boolField(kMod, sv, "blocked", "stop");
        const bool forced = detail::boolField(kMod, sv, "forced", "stop");
        if (blocked && forced) detail::fail(kMod, "blocked and forced");
        if (blocked) out.setBlocked(id, true);
        if (forced) out.setForced(id, true);
    }
    if (!end.empty()) out.setEnd(end);
    out.setBudget(detail::intField(kMod, v, "budget", "root"));
    const auto* ls = v.find("legs");
    if (!ls->isArray()) detail::fail(kMod, "legs not array");
    std::pair<std::string, std::string> prevLeg;
    bool firstLeg = true;
    for (const auto& lv : ls->asArray()) {
        detail::strictKeys(kMod, lv, {"from", "to", "cost"}, "leg");
        const std::string from =
            detail::stringField(kMod, lv, "from", "leg");
        const std::string to = detail::stringField(kMod, lv, "to", "leg");
        if (!firstLeg && !(prevLeg < std::make_pair(from, to)))
            detail::fail(kMod, "legs not strictly sorted");
        firstLeg = false;
        prevLeg = {from, to};
        out.addLeg(from, to, detail::intField(kMod, lv, "cost", "leg"));
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"stopsAdded", "stopsRemoved", "legsAdded",
                        "legsRemoved", "queries", "rejected"},
                       "stats");
    OrienteeringStats s;
    s.stopsAdded = detail::countField(kMod, *st, "stopsAdded", "stats");
    s.stopsRemoved =
        detail::countField(kMod, *st, "stopsRemoved", "stats");
    s.legsAdded = detail::countField(kMod, *st, "legsAdded", "stats");
    s.legsRemoved = detail::countField(kMod, *st, "legsRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.stopsAdded - s.stopsRemoved != out.stops_.size() ||
        s.legsAdded - s.legsRemoved != out.legs_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core30
