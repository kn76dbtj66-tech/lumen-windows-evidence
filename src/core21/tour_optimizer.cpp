#include "lumen/core21/tour_optimizer.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>

namespace lumen::core21 {
namespace {
namespace json = core::json;

void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject())
        throw std::invalid_argument(std::string(what) + ": not an object");
    std::set<std::string> seen;
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (!seen.insert(k).second)
            throw std::invalid_argument(std::string(what) +
                                        ": duplicate key '" + k + "'");
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known)
            throw std::invalid_argument(std::string(what) +
                                        ": unknown key '" + k + "'");
    }
}
std::uint64_t countField(const json::Value& v, const char* key,
                         const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
std::string stringField(const json::Value& v, const char* key,
                        const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isString())
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return f->asString();
}
json::Value num(std::uint64_t x) { return json::Value(static_cast<double>(x)); }
}  // namespace

[[noreturn]] void TourOptimizer::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument("tour: " + msg);
}
void TourOptimizer::requireStop(const std::string& id) const {
    if (!stops_.count(id)) reject("unknown stop '" + id + "'");
}

void TourOptimizer::addStop(const std::string& id) {
    if (id.empty() || id.size() > kMaxIdLen)
        reject("stop id empty or over 128 bytes");
    if (stops_.count(id)) reject("duplicate stop '" + id + "'");
    if (stops_.size() >= kMaxStops) reject("stop count over cap");
    stops_.emplace(id, true);
    ++stats_.stopsAdded;
}
void TourOptimizer::removeStop(const std::string& id) {
    if (!stops_.erase(id)) reject("unknown stop '" + id + "'");
    for (auto it = legs_.begin(); it != legs_.end();) {
        if (it->first.first == id || it->first.second == id) {
            it = legs_.erase(it);
            ++stats_.legsRemoved;
        } else {
            ++it;
        }
    }
    ++stats_.stopsRemoved;
}
bool TourOptimizer::hasStop(const std::string& id) const {
    return stops_.count(id) != 0;
}
std::vector<std::string> TourOptimizer::stopIds() const {
    std::vector<std::string> out;
    for (const auto& [id, present] : stops_) {
        (void)present;
        out.push_back(id);
    }
    return out;
}

void TourOptimizer::setCost(const std::string& from, const std::string& to,
                            std::int64_t cost) {
    requireStop(from);
    requireStop(to);
    if (from == to) reject("self-leg is not a tour leg");
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost outside [0, 1e12]");
    legs_[{from, to}] = cost;
    ++stats_.legsSet;
}
void TourOptimizer::setSymmetricCost(const std::string& a,
                                     const std::string& b,
                                     std::int64_t cost) {
    // Validate everything before mutating either direction.
    requireStop(a);
    requireStop(b);
    if (a == b) reject("self-leg is not a tour leg");
    if (cost < 0 || cost > kMaxLegCost)
        reject("leg cost outside [0, 1e12]");
    legs_[{a, b}] = cost;
    legs_[{b, a}] = cost;
    stats_.legsSet += 2;
}
void TourOptimizer::removeCost(const std::string& from,
                               const std::string& to) {
    requireStop(from);
    requireStop(to);
    if (!legs_.erase({from, to}))
        reject("no leg " + from + " -> " + to + " to remove");
    ++stats_.legsRemoved;
}
std::optional<std::int64_t> TourOptimizer::cost(const std::string& from,
                                                const std::string& to) const {
    requireStop(from);
    requireStop(to);
    auto it = legs_.find({from, to});
    if (it == legs_.end()) return std::nullopt;
    return it->second;
}
std::vector<std::pair<std::pair<std::string, std::string>, std::int64_t>>
TourOptimizer::legs() const {
    return {legs_.begin(), legs_.end()};
}

std::optional<TourResult> TourOptimizer::solve(const std::string& start,
                                               bool returnToStart) const {
    requireStop(start);
    const std::vector<std::string> ids = stopIds();  // sorted
    const std::size_t n = ids.size();
    if (n > kMaxExactStops)
        reject("exact Held-Karp tour capped at 18 stops (" +
               std::to_string(n) +
               " given); refusing rather than approximating");
    ++stats_.queries;
    std::size_t s = 0;
    for (std::size_t i = 0; i < n; ++i)
        if (ids[i] == start) s = i;
    if (n == 1) {
        TourResult r;
        r.order = {start};
        r.totalCost = 0;
        r.returnToStart = returnToStart;
        r.statesExplored = 1;
        return r;
    }
    // Cost matrix, -1 = forbidden leg.
    std::vector<std::vector<std::int64_t>> c(n, std::vector<std::int64_t>(n, -1));
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j) {
            auto it = legs_.find({ids[i], ids[j]});
            if (it != legs_.end()) c[i][j] = it->second;
        }
    // f[mask][last] = cheapest cost to start at `last`, visit every
    // stop NOT in mask exactly once, and finish (closing leg to s
    // when returnToStart). mask = visited set, includes s and last.
    // Adding a bit raises the mask value, so descending numeric
    // order computes every superset before its subsets.
    const std::size_t masks = std::size_t{1} << n;
    const std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;
    std::vector<std::int64_t> f(masks * n, kInf);
    const std::size_t full = masks - 1;
    std::uint64_t states = 0;
    for (std::size_t mask = full;; --mask) {
        if (mask & (std::size_t{1} << s)) {
            for (std::size_t last = 0; last < n; ++last) {
                if (!(mask & (std::size_t{1} << last))) continue;
                std::int64_t best = kInf;
                if (mask == full) {
                    best = returnToStart
                               ? (c[last][s] >= 0 ? c[last][s] : kInf)
                               : 0;
                } else {
                    for (std::size_t nxt = 0; nxt < n; ++nxt) {
                        if (mask & (std::size_t{1} << nxt)) continue;
                        if (c[last][nxt] < 0) continue;
                        const std::int64_t rest =
                            f[(mask | (std::size_t{1} << nxt)) * n + nxt];
                        if (rest == kInf) continue;
                        best = std::min(best, c[last][nxt] + rest);
                    }
                }
                f[mask * n + last] = best;
                if (best != kInf) ++states;
            }
        }
        if (mask == 0) break;
    }
    const std::size_t startMask = std::size_t{1} << s;
    if (f[startMask * n + s] == kInf) return std::nullopt;
    // Reconstruct the lexicographically smallest optimal order:
    // ids are sorted, so scanning candidates in index order and
    // taking the first that still achieves the optimum yields it.
    TourResult r;
    r.returnToStart = returnToStart;
    r.totalCost = f[startMask * n + s];
    r.statesExplored = states;
    r.order.push_back(start);
    std::size_t mask = startMask, last = s;
    while (mask != full) {
        bool advanced = false;
        for (std::size_t nxt = 0; nxt < n; ++nxt) {
            if (mask & (std::size_t{1} << nxt)) continue;
            if (c[last][nxt] < 0) continue;
            const std::size_t nmask = mask | (std::size_t{1} << nxt);
            if (c[last][nxt] + f[nmask * n + nxt] == f[mask * n + last]) {
                r.order.push_back(ids[nxt]);
                mask = nmask;
                last = nxt;
                advanced = true;
                break;
            }
        }
        if (!advanced) return std::nullopt;  // unreachable if f finite
    }
    return r;
}

bool TourOptimizer::verifyTour(const std::string& start,
                               const std::vector<std::string>& order,
                               bool returnToStart,
                               std::int64_t claimedCost) const {
    requireStop(start);
    ++stats_.queries;
    if (order.size() != stops_.size() || order.empty() || order[0] != start)
        return false;
    std::set<std::string> seen;
    for (const auto& id : order) {
        if (!stops_.count(id) || !seen.insert(id).second) return false;
    }
    std::int64_t total = 0;  // <= 1000 legs * 1e12, exact int64
    for (std::size_t i = 0; i + 1 < order.size(); ++i) {
        auto it = legs_.find({order[i], order[i + 1]});
        if (it == legs_.end()) return false;
        total += it->second;
    }
    if (returnToStart && order.size() > 1) {
        auto it = legs_.find({order.back(), start});
        if (it == legs_.end()) return false;
        total += it->second;
    }
    return total == claimedCost;
}

bool TourOptimizer::verifyResult(const std::string& start,
                                 const TourResult& result) const {
    if (!verifyTour(start, result.order, result.returnToStart,
                    result.totalCost))
        return false;
    const auto optimal = solve(start, result.returnToStart);
    return optimal.has_value() && optimal->totalCost == result.totalCost &&
           optimal->order == result.order;
}

void TourOptimizer::clear() {
    stats_.stopsRemoved += stops_.size();
    stats_.legsRemoved += legs_.size();
    stops_.clear();
    legs_.clear();
}

std::string TourOptimizer::explain() const {
    return "Exact Held-Karp travelling-salesman tour over directed "
           "legs: cheapest order visiting every stop once (plus the "
           "closing leg when requested), ties broken to the "
           "lexicographically smallest order. Missing legs are "
           "forbidden — no tour is nullopt, never padded. Past 18 "
           "stops solve() throws rather than approximating with a "
           "heuristic. Planning proposal only, costs are caller "
           "units — no physical output (demo mode).";
}

core::json::Value TourOptimizer::toJson() const {
    json::Value::Array stops;
    for (const auto& id : stopIds()) stops.emplace_back(id);
    json::Value::Array legs;
    for (const auto& [ft, cost] : legs_) {
        json::Value o(json::Value::Object{});
        o.set("from", json::Value(ft.first));
        o.set("to", json::Value(ft.second));
        o.set("cost", json::Value(static_cast<double>(cost)));
        legs.push_back(std::move(o));
    }
    json::Value::Object st;
    st.emplace_back("stopsAdded", num(stats_.stopsAdded));
    st.emplace_back("stopsRemoved", num(stats_.stopsRemoved));
    st.emplace_back("legsSet", num(stats_.legsSet));
    st.emplace_back("legsRemoved", num(stats_.legsRemoved));
    st.emplace_back("queries", num(stats_.queries));
    st.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core21-tour/1"));
    root.emplace_back("stops", json::Value(std::move(stops)));
    root.emplace_back("legs", json::Value(std::move(legs)));
    root.emplace_back("stats", json::Value(std::move(st)));
    return json::Value(std::move(root));
}

TourOptimizer TourOptimizer::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "stops", "legs", "stats"}, "tour");
    if (stringField(v, "format", "tour") != "lumen-core21-tour/1")
        throw std::invalid_argument("tour: bad format");
    const auto* stops = v.find("stops");
    if (!stops || !stops->isArray())
        throw std::invalid_argument("tour: bad stops");
    if (stops->asArray().size() > kMaxStops)
        throw std::invalid_argument("tour: stops over cap");
    TourOptimizer t;
    std::string prev;
    for (const auto& e : stops->asArray()) {
        if (!e.isString())
            throw std::invalid_argument("tour: bad stop entry");
        if (!prev.empty() && !(prev < e.asString()))
            throw std::invalid_argument("tour: stops not strictly sorted");
        prev = e.asString();
        t.addStop(e.asString());  // validates id shape
    }
    const auto* legs = v.find("legs");
    if (!legs || !legs->isArray())
        throw std::invalid_argument("tour: bad legs");
    std::pair<std::string, std::string> prevLeg;
    bool firstLeg = true;
    for (const auto& e : legs->asArray()) {
        strictKeys(e, {"from", "to", "cost"}, "tour.leg");
        const std::string from = stringField(e, "from", "tour.leg");
        const std::string to = stringField(e, "to", "tour.leg");
        const auto* cv = e.find("cost");
        if (!cv || !cv->isNumber() || !std::isfinite(cv->asNumber()) ||
            std::floor(cv->asNumber()) != cv->asNumber() ||
            cv->asNumber() < 0 ||
            cv->asNumber() > static_cast<double>(kMaxLegCost))
            throw std::invalid_argument("tour: leg cost out of bound");
        const std::pair<std::string, std::string> key{from, to};
        if (!firstLeg && !(prevLeg < key))
            throw std::invalid_argument("tour: legs not strictly sorted");
        firstLeg = false;
        prevLeg = key;
        t.setCost(from, to, static_cast<std::int64_t>(cv->asNumber()));
    }
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("tour: missing stats");
    strictKeys(*st,
               {"stopsAdded", "stopsRemoved", "legsSet", "legsRemoved",
                "queries", "rejected"},
               "tour.stats");
    TourStats s;
    s.stopsAdded = countField(*st, "stopsAdded", "tour.stats");
    s.stopsRemoved = countField(*st, "stopsRemoved", "tour.stats");
    s.legsSet = countField(*st, "legsSet", "tour.stats");
    s.legsRemoved = countField(*st, "legsRemoved", "tour.stats");
    s.queries = countField(*st, "queries", "tour.stats");
    s.rejected = countField(*st, "rejected", "tour.stats");
    if (s.stopsAdded < s.stopsRemoved ||
        s.stopsAdded - s.stopsRemoved != t.stopCount())
        throw std::invalid_argument("tour: stats identities do not hold");
    // legsSet counts re-sets too, so only a lower bound is an
    // identity: current legs were each set at least once and
    // never removed.
    if (s.legsSet < t.legCount())
        throw std::invalid_argument("tour: stats identities do not hold");
    t.stats_ = s;
    return t;
}

}  // namespace lumen::core21
