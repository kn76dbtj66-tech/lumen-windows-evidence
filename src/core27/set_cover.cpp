#include "lumen/core27/set_cover.hpp"

#include <algorithm>
#include <bit>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core27 {
namespace {
constexpr const char* kMod = "set_cover";
}  // namespace

void SetCover::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void SetCover::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id '" + id + "'");
}
void SetCover::requireCost(std::int64_t c) const {
    if (c < 0 || c > kMaxCost) reject("cost out of range");
}
CoverSet& SetCover::findSet(const std::string& id) {
    for (auto& s : sets_)
        if (s.id == id) return s;
    reject("unknown set '" + id + "'");
}
const CoverSet& SetCover::findSet(const std::string& id) const {
    for (const auto& s : sets_)
        if (s.id == id) return s;
    reject("unknown set '" + id + "'");
}
bool SetCover::hasElement(const std::string& id) const {
    return std::binary_search(elements_.begin(), elements_.end(), id);
}
bool SetCover::hasSet(const std::string& id) const {
    return std::any_of(sets_.begin(), sets_.end(),
                       [&](const CoverSet& s) { return s.id == id; });
}
void SetCover::addElement(const std::string& id) {
    requireId(id);
    if (hasElement(id)) reject("duplicate element '" + id + "'");
    if (elements_.size() >= kMaxElements) reject("element cap");
    elements_.insert(
        std::lower_bound(elements_.begin(), elements_.end(), id), id);
    ++stats_.elementsAdded;
}
void SetCover::removeElement(const std::string& id) {
    requireId(id);
    if (!hasElement(id)) reject("unknown element '" + id + "'");
    for (const auto& s : sets_)
        if (std::binary_search(s.elements.begin(), s.elements.end(), id))
            reject("element '" + id + "' still referenced by set '" +
                   s.id + "'");
    elements_.erase(
        std::lower_bound(elements_.begin(), elements_.end(), id));
    ++stats_.elementsRemoved;
}
void SetCover::addSet(const std::string& id, std::int64_t cost,
                      std::vector<std::string> elements) {
    requireId(id);
    requireCost(cost);
    if (hasSet(id)) reject("duplicate set '" + id + "'");
    if (sets_.size() >= kMaxSets) reject("set cap");
    if (elements.empty()) reject("empty set '" + id + "'");
    std::sort(elements.begin(), elements.end());
    for (std::size_t i = 0; i < elements.size(); ++i) {
        if (i && elements[i] == elements[i - 1])
            reject("duplicate element '" + elements[i] + "' in set '" +
                   id + "'");
        if (!hasElement(elements[i]))
            reject("unknown element '" + elements[i] + "' in set '" + id +
                   "'");
    }
    CoverSet s;
    s.id = id;
    s.cost = cost;
    s.elements = std::move(elements);
    sets_.insert(std::lower_bound(sets_.begin(), sets_.end(), id,
                                  [](const CoverSet& a,
                                     const std::string& v) {
                                      return a.id < v;
                                  }),
                 std::move(s));
    ++stats_.setsAdded;
}
void SetCover::removeSet(const std::string& id) {
    requireId(id);
    auto it = std::find_if(sets_.begin(), sets_.end(),
                           [&](const CoverSet& s) { return s.id == id; });
    if (it == sets_.end()) reject("unknown set '" + id + "'");
    sets_.erase(it);
    ++stats_.setsRemoved;
}
void SetCover::setCost(const std::string& id, std::int64_t cost) {
    requireId(id);
    requireCost(cost);
    findSet(id).cost = cost;
}
void SetCover::setBlocked(const std::string& id, bool blocked) {
    requireId(id);
    CoverSet& s = findSet(id);
    if (blocked && s.forced)
        reject("set '" + id + "' is forced; unforce before blocking");
    s.blocked = blocked;
}
void SetCover::setForced(const std::string& id, bool forced) {
    requireId(id);
    CoverSet& s = findSet(id);
    if (forced && s.blocked)
        reject("set '" + id + "' is blocked; unblock before forcing");
    s.forced = forced;
}
void SetCover::clear() {
    stats_.elementsRemoved += elements_.size();
    stats_.setsRemoved += sets_.size();
    elements_.clear();
    sets_.clear();
}

SetCoverResult SetCover::solve() const {
    ++stats_.queries;
    SetCoverResult r;
    r.elementCount = elements_.size();
    std::map<std::string, int> eidx;
    for (int i = 0; i < static_cast<int>(elements_.size()); ++i)
        eidx[elements_[i]] = i;
    struct Cand {
        const CoverSet* s;
        std::uint64_t mask;
    };
    std::vector<Cand> avail;
    std::uint64_t forcedMask = 0;
    for (const auto& s : sets_) {
        if (s.blocked) {
            r.blockedSets.push_back(s.id);
            continue;
        }
        std::uint64_t m = 0;
        for (const auto& e : s.elements) m |= 1ULL << eidx[e];
        if (s.forced) {
            r.forcedSets.push_back(s.id);
            r.forcedCost += s.cost;
            forcedMask |= m;
        } else {
            avail.push_back({&s, m});
        }
    }
    const std::uint64_t full =
        elements_.empty() ? 0 : (~0ULL >> (64 - elements_.size()));
    const std::uint64_t residual = full & ~forcedMask;
    // Essential sets + uncoverable check over available+forced.
    for (std::size_t i = 0; i < elements_.size(); ++i) {
        if (forcedMask & (1ULL << i)) continue;
        int coverers = 0;
        const CoverSet* only = nullptr;
        for (const auto& c : avail)
            if (c.mask & (1ULL << i)) {
                ++coverers;
                only = c.s;
            }
        if (coverers == 0 && r.uncoverableElement.empty())
            r.uncoverableElement = elements_[i];
        if (coverers == 1) r.essentialSets.push_back(only->id);
    }
    std::sort(r.essentialSets.begin(), r.essentialSets.end());
    r.essentialSets.erase(
        std::unique(r.essentialSets.begin(), r.essentialSets.end()),
        r.essentialSets.end());
    if (!r.uncoverableElement.empty()) {
        r.feasible = false;
        r.coveredCount = static_cast<std::size_t>(
            std::popcount(forcedMask));
        return r;
    }
    // Dual-fitting lower bound on the residual universe: assign
    // each residual element a weight w_e (id order) equal to the
    // smallest residual cost of any available set covering it,
    // charged against every set containing it. Then every set S
    // satisfies sum_{e in S} w_e <= cost(S), so the weights of
    // the still-uncovered elements floor any completion cost.
    const int n = static_cast<int>(elements_.size());
    std::vector<std::int64_t> dualW(n, 0);
    {
        std::vector<std::int64_t> residualCost;
        std::vector<std::uint64_t> masks;
        for (const auto& c : avail) {
            residualCost.push_back(c.s->cost);
            masks.push_back(c.mask & residual);
        }
        for (int e = 0; e < n; ++e) {
            if (!(residual & (1ULL << e))) continue;
            std::int64_t w = -1;
            for (std::size_t i = 0; i < masks.size(); ++i)
                if (masks[i] & (1ULL << e))
                    if (w < 0 || residualCost[i] < w) w = residualCost[i];
            dualW[e] = w;  // coverable: checked above
            for (std::size_t i = 0; i < masks.size(); ++i)
                if (masks[i] & (1ULL << e)) residualCost[i] -= w;
        }
    }
    auto dualBound = [&](std::uint64_t uncovered) {
        std::int64_t bound = 0;
        while (uncovered) {
            bound += dualW[std::countr_zero(uncovered)];
            uncovered &= uncovered - 1;
        }
        return bound;
    };
    r.lowerBound = r.forcedCost + dualBound(residual);

    // Branch and bound. Only sets covering some residual element
    // can appear in a (cost, fewest, lex)-optimal cover.
    std::vector<Cand> cand;
    for (const auto& c : avail)
        if (c.mask & residual) cand.push_back({c.s, c.mask & residual});
    std::vector<std::vector<int>> coverersOf(n);
    for (int i = 0; i < static_cast<int>(cand.size()); ++i)
        for (int e = 0; e < n; ++e)
            if (cand[i].mask & (1ULL << e)) coverersOf[e].push_back(i);

    std::size_t maxCover = 1;
    for (const auto& c : cand)
        maxCover = std::max(maxCover,
                            static_cast<std::size_t>(std::popcount(c.mask)));
    bool haveBest = false;
    std::int64_t bestCost = 0;
    std::vector<std::string> bestIds;  // residual picks, sorted
    std::vector<int> picked;
    std::uint64_t nodes = 0;
    std::function<void(std::uint64_t, std::int64_t)> dfs =
        [&](std::uint64_t uncovered, std::int64_t cost) {
            if (++nodes > kMaxSearchNodes)
                reject("search node cap exceeded; refusing to "
                       "approximate");
            if (uncovered == 0) {
                std::vector<std::string> ids;
                for (int p : picked) ids.push_back(cand[p].s->id);
                std::sort(ids.begin(), ids.end());
                if (!haveBest || cost < bestCost ||
                    (cost == bestCost &&
                     (ids.size() < bestIds.size() ||
                      (ids.size() == bestIds.size() && ids < bestIds)))) {
                    haveBest = true;
                    bestCost = cost;
                    bestIds = std::move(ids);
                }
                return;
            }
            if (haveBest) {
                const std::int64_t bound = cost + dualBound(uncovered);
                if (bound > bestCost) return;
                // Equal-cost completions need >=1 more set; if that
                // already loses the fewest-sets tie, prune.
                if (bound == bestCost) {
                    const std::size_t need =
                        (static_cast<std::size_t>(
                             std::popcount(uncovered)) +
                         maxCover - 1) /
                        maxCover;
                    if (picked.size() + need > bestIds.size()) return;
                }
            }
            // Branch on the uncovered element with fewest coverers.
            int branch = -1;
            std::size_t fewest = SIZE_MAX;
            for (int e = 0; e < n; ++e)
                if (uncovered & (1ULL << e)) {
                    if (coverersOf[e].size() < fewest) {
                        fewest = coverersOf[e].size();
                        branch = e;
                    }
                }
            for (int ci : coverersOf[branch]) {
                picked.push_back(ci);
                dfs(uncovered & ~cand[ci].mask, cost + cand[ci].s->cost);
                picked.pop_back();
            }
        };
    {  // Greedy incumbent so pruning starts from a real cover.
        std::uint64_t uncovered = residual;
        std::vector<std::string> ids;
        std::int64_t cost = 0;
        while (uncovered) {
            const Cand* best = nullptr;
            for (const auto& c : cand) {
                const std::uint64_t fresh = c.mask & uncovered;
                if (!fresh) continue;
                if (!best) { best = &c; continue; }
                const std::uint64_t bf = best->mask & uncovered;
                // Lower cost per newly covered element wins;
                // cross-multiplied to stay exact, id breaks ties.
                const std::int64_t lhs =
                    c.s->cost * std::popcount(bf);
                const std::int64_t rhs =
                    best->s->cost * std::popcount(fresh);
                if (lhs < rhs || (lhs == rhs && c.s->id < best->s->id))
                    best = &c;
            }
            ids.push_back(best->s->id);
            cost += best->s->cost;
            uncovered &= ~best->mask;
        }
        std::sort(ids.begin(), ids.end());
        haveBest = true;
        bestCost = cost;
        bestIds = std::move(ids);
    }
    dfs(residual, 0);
    r.searchNodes = nodes;
    r.feasible = haveBest;
    r.chosen = r.forcedSets;
    r.chosen.insert(r.chosen.end(), bestIds.begin(), bestIds.end());
    std::sort(r.chosen.begin(), r.chosen.end());
    r.totalCost = r.forcedCost + bestCost;
    r.gap = r.totalCost - r.lowerBound;
    r.coveredCount = elements_.size();
    std::map<std::string, std::size_t> cov;
    for (const auto& e : elements_) cov[e] = 0;
    for (const auto& id : r.chosen)
        for (const auto& e : findSet(id).elements) ++cov[e];
    for (const auto& [e, c] : cov) r.coverage.push_back({e, c});
    return r;
}

bool SetCover::verifyCover(const std::vector<std::string>& chosen,
                           std::int64_t claimedCost) const {
    ++stats_.queries;
    std::set<std::string> seen;
    std::set<std::string> covered;
    std::int64_t cost = 0;
    for (const auto& id : chosen) {
        if (!seen.insert(id).second || !hasSet(id)) return false;
        const CoverSet& s = findSet(id);
        if (s.blocked) return false;
        cost += s.cost;
        covered.insert(s.elements.begin(), s.elements.end());
    }
    for (const auto& s : sets_)
        if (s.forced && !seen.count(s.id)) return false;
    return cost == claimedCost && covered.size() == elements_.size();
}
bool SetCover::verifyResult(const SetCoverResult& r) const {
    if (!r.feasible) return !r.uncoverableElement.empty();
    return verifyCover(r.chosen, r.totalCost) && r.gap >= 0 &&
           r.lowerBound <= r.totalCost;
}
std::string SetCover::explain() const {
    return "Exact weighted set cover by branch-and-bound (overlap "
           "allowed, unlike exact cover). lowerBound is a dual-fitting "
           "floor, not the optimum; gap is the distance and gap=0 "
           "certifies optimality from the bound alone. Ties: "
           "minimum cost, fewest sets, lexicographically smallest "
           "ids. Forced sets are always in, blocked sets always "
           "out; an uncoverable element is named. Past the search-"
           "node cap solve() throws instead of approximating. "
           "Elements: " +
           std::to_string(elements_.size()) +
           ", sets: " + std::to_string(sets_.size()) + ".";
}

core::json::Value SetCover::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core27-setcover/1"));
    root.set("elements", detail::strArray(elements_));
    json::Value arr(json::Value::Array{});
    for (const auto& s : sets_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(s.id));
        o.set("cost", detail::num(s.cost));
        o.set("elements", detail::strArray(s.elements));
        o.set("blocked", json::Value(s.blocked));
        o.set("forced", json::Value(s.forced));
        arr.push(std::move(o));
    }
    root.set("sets", std::move(arr));
    json::Value st(json::Value::Object{});
    st.set("elementsAdded", detail::num(stats_.elementsAdded));
    st.set("elementsRemoved", detail::num(stats_.elementsRemoved));
    st.set("setsAdded", detail::num(stats_.setsAdded));
    st.set("setsRemoved", detail::num(stats_.setsRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
SetCover SetCover::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    detail::strictKeys(kMod, v, {"format", "elements", "sets", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core27-setcover/1")
        detail::fail(kMod, "bad format");
    SetCover out;
    const auto* els = v.find("elements");
    if (!els->isArray()) detail::fail(kMod, "elements not array");
    std::string prev;
    for (const auto& e : els->asArray()) {
        if (!e.isString()) detail::fail(kMod, "element not string");
        if (!prev.empty() && !(prev < e.asString()))
            detail::fail(kMod, "elements not strictly sorted");
        prev = e.asString();
        out.addElement(e.asString());
    }
    const auto* sets = v.find("sets");
    if (!sets->isArray()) detail::fail(kMod, "sets not array");
    prev.clear();
    for (const auto& sv : sets->asArray()) {
        detail::strictKeys(kMod, sv,
                           {"id", "cost", "elements", "blocked", "forced"},
                           "set");
        const std::string id = detail::stringField(kMod, sv, "id", "set");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "sets not strictly sorted");
        prev = id;
        const auto* se = sv.find("elements");
        if (!se->isArray()) detail::fail(kMod, "set elements not array");
        std::vector<std::string> members;
        std::string p2;
        for (const auto& e : se->asArray()) {
            if (!e.isString()) detail::fail(kMod, "member not string");
            if (!p2.empty() && !(p2 < e.asString()))
                detail::fail(kMod, "members not strictly sorted");
            p2 = e.asString();
            members.push_back(e.asString());
        }
        out.addSet(id, detail::intField(kMod, sv, "cost", "set"),
                   std::move(members));
        if (detail::boolField(kMod, sv, "blocked", "set"))
            out.setBlocked(id, true);
        if (detail::boolField(kMod, sv, "forced", "set"))
            out.setForced(id, true);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"elementsAdded", "elementsRemoved", "setsAdded",
                        "setsRemoved", "queries", "rejected"},
                       "stats");
    SetCoverStats s;
    s.elementsAdded = detail::countField(kMod, *st, "elementsAdded", "stats");
    s.elementsRemoved =
        detail::countField(kMod, *st, "elementsRemoved", "stats");
    s.setsAdded = detail::countField(kMod, *st, "setsAdded", "stats");
    s.setsRemoved = detail::countField(kMod, *st, "setsRemoved", "stats");
    s.queries = detail::countField(kMod, *st, "queries", "stats");
    s.rejected = detail::countField(kMod, *st, "rejected", "stats");
    if (s.elementsAdded - s.elementsRemoved != out.elements_.size() ||
        s.setsAdded - s.setsRemoved != out.sets_.size())
        detail::fail(kMod, "stats identities violated");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core27
