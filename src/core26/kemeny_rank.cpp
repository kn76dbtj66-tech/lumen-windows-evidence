#include "lumen/core26/kemeny_rank.hpp"

#include <algorithm>
#include <bit>
#include <limits>
#include <map>
#include <set>

#include "json_util.hpp"

namespace lumen::core26 {
namespace {
using namespace detail;
constexpr const char* kMod = "kemeny";

// Active-candidate pairwise matrix plus bookkeeping shared by
// solve()/scoreOf()/pairWeight().
struct Active {
    std::vector<KemenyCandidate> cand;  // active, sorted by id
    // w[i][j] = active-ballot weight ranking i strictly before j.
    std::vector<std::vector<std::int64_t>> w;
    std::int64_t totalPairWeight = 0;
};
}  // namespace

[[noreturn]] void KemenyRank::reject(const std::string& m) const {
    ++stats_.rejected;
    fail(kMod, m);
}
void KemenyRank::requireId(const std::string& id, const char* what) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject(std::string(what) + " id empty or over 128 bytes");
}
bool KemenyRank::hasCandidate(const std::string& id) const {
    return std::any_of(candidates_.begin(), candidates_.end(),
                       [&](const KemenyCandidate& c) { return c.id == id; });
}
bool KemenyRank::hasBallot(const std::string& id) const {
    return std::any_of(ballots_.begin(), ballots_.end(),
                       [&](const KemenyBallot& b) { return b.id == id; });
}
KemenyCandidate& KemenyRank::findCandidate(const std::string& id) {
    for (auto& c : candidates_)
        if (c.id == id) return c;
    reject("unknown candidate '" + id + "'");
}
const KemenyCandidate& KemenyRank::findCandidate(
    const std::string& id) const {
    for (const auto& c : candidates_)
        if (c.id == id) return c;
    reject("unknown candidate '" + id + "'");
}
KemenyBallot& KemenyRank::findBallot(const std::string& id) {
    for (auto& b : ballots_)
        if (b.id == id) return b;
    reject("unknown ballot '" + id + "'");
}
const KemenyBallot& KemenyRank::findBallot(const std::string& id) const {
    for (const auto& b : ballots_)
        if (b.id == id) return b;
    reject("unknown ballot '" + id + "'");
}
std::vector<KemenyCandidate> KemenyRank::candidates() const {
    return candidates_;
}
std::vector<KemenyBallot> KemenyRank::ballots() const { return ballots_; }

void KemenyRank::addCandidate(const std::string& id, bool blocked) {
    requireId(id, "candidate");
    if (hasCandidate(id)) reject("duplicate candidate '" + id + "'");
    if (candidates_.size() >= kMaxCandidates)
        reject("candidate cap exceeded");
    KemenyCandidate c{id, blocked, -1};
    auto pos = std::lower_bound(
        candidates_.begin(), candidates_.end(), id,
        [](const KemenyCandidate& x, const std::string& v) {
            return x.id < v;
        });
    candidates_.insert(pos, std::move(c));
    ++stats_.candidatesAdded;
}
void KemenyRank::removeCandidate(const std::string& id) {
    auto it = std::find_if(candidates_.begin(), candidates_.end(),
                           [&](const KemenyCandidate& c) {
                               return c.id == id;
                           });
    if (it == candidates_.end()) reject("unknown candidate '" + id + "'");
    for (const auto& b : ballots_)
        if (std::find(b.ranking.begin(), b.ranking.end(), id) !=
            b.ranking.end())
            reject("candidate '" + id + "' still ranked by ballot '" +
                   b.id + "'");
    candidates_.erase(it);
    ++stats_.candidatesRemoved;
}
void KemenyRank::setCandidateBlocked(const std::string& id, bool on) {
    KemenyCandidate& c = findCandidate(id);
    if (on && c.pinnedPosition >= 0)
        reject("candidate '" + id + "' is pinned; unpin before blocking");
    c.blocked = on;
}
void KemenyRank::setPinnedPosition(const std::string& id,
                                   std::optional<int> position) {
    KemenyCandidate& c = findCandidate(id);
    if (!position) {
        c.pinnedPosition = -1;
        return;
    }
    if (*position < 0 ||
        *position >= static_cast<int>(kMaxCandidates))
        reject("pinned position outside 0..63");
    if (c.blocked)
        reject("candidate '" + id + "' is blocked; unblock before pinning");
    for (const auto& o : candidates_)
        if (o.id != id && o.pinnedPosition == *position)
            reject("position " + std::to_string(*position) +
                   " already pinned to '" + o.id + "'");
    c.pinnedPosition = *position;
}
void KemenyRank::addBallot(const std::string& id,
                           std::vector<std::string> ranking,
                           std::int64_t weight, bool blocked) {
    requireId(id, "ballot");
    if (hasBallot(id)) reject("duplicate ballot '" + id + "'");
    if (ballots_.size() >= kMaxBallots) reject("ballot cap exceeded");
    if (weight < 1 || weight > kMaxBallotWeight)
        reject("ballot weight outside 1..1000000");
    if (ranking.empty()) reject("ballot '" + id + "' ranks nobody");
    std::set<std::string> seen;
    for (const auto& cid : ranking) {
        if (!hasCandidate(cid))
            reject("ballot '" + id + "' ranks unknown candidate '" + cid +
                   "'");
        if (!seen.insert(cid).second)
            reject("ballot '" + id + "' ranks '" + cid + "' twice");
    }
    KemenyBallot b{id, weight, blocked, std::move(ranking)};
    auto pos = std::lower_bound(
        ballots_.begin(), ballots_.end(), id,
        [](const KemenyBallot& x, const std::string& v) { return x.id < v; });
    ballots_.insert(pos, std::move(b));
    ++stats_.ballotsAdded;
}
void KemenyRank::removeBallot(const std::string& id) {
    auto it = std::find_if(ballots_.begin(), ballots_.end(),
                           [&](const KemenyBallot& b) { return b.id == id; });
    if (it == ballots_.end()) reject("unknown ballot '" + id + "'");
    ballots_.erase(it);
    ++stats_.ballotsRemoved;
}
void KemenyRank::setBallotBlocked(const std::string& id, bool on) {
    findBallot(id).blocked = on;
}
void KemenyRank::setBallotWeight(const std::string& id,
                                 std::int64_t weight) {
    KemenyBallot& b = findBallot(id);
    if (weight < 1 || weight > kMaxBallotWeight)
        reject("ballot weight outside 1..1000000");
    b.weight = weight;
}

namespace {
Active buildActive(const std::vector<KemenyCandidate>& candidates,
                   const std::vector<KemenyBallot>& ballots) {
    Active a;
    std::map<std::string, std::size_t> idx;
    for (const auto& c : candidates)
        if (!c.blocked) {
            idx[c.id] = a.cand.size();
            a.cand.push_back(c);
        }
    const std::size_t n = a.cand.size();
    a.w.assign(n, std::vector<std::int64_t>(n, 0));
    for (const auto& b : ballots) {
        if (b.blocked) continue;
        std::vector<std::size_t> ranked;
        for (const auto& id : b.ranking) {
            auto it = idx.find(id);
            if (it != idx.end()) ranked.push_back(it->second);
        }
        for (std::size_t i = 0; i < ranked.size(); ++i)
            for (std::size_t j = i + 1; j < ranked.size(); ++j) {
                a.w[ranked[i]][ranked[j]] += b.weight;
                a.totalPairWeight += b.weight;
            }
    }
    return a;
}
}  // namespace

std::int64_t KemenyRank::pairWeight(const std::string& a,
                                    const std::string& b) const {
    ++stats_.queries;
    const KemenyCandidate& ca = findCandidate(a);
    const KemenyCandidate& cb = findCandidate(b);
    if (a == b) reject("pairWeight needs two distinct candidates");
    if (ca.blocked || cb.blocked) return 0;
    Active act = buildActive(candidates_, ballots_);
    std::size_t ia = 0, ib = 0;
    for (std::size_t i = 0; i < act.cand.size(); ++i) {
        if (act.cand[i].id == a) ia = i;
        if (act.cand[i].id == b) ib = i;
    }
    return act.w[ia][ib];
}

KemenyResult KemenyRank::solve() const {
    ++stats_.queries;
    KemenyResult r;
    for (const auto& c : candidates_)
        if (c.blocked) r.blockedCandidates.push_back(c.id);
    for (const auto& b : ballots_)
        if (b.blocked) r.blockedBallots.push_back(b.id);
    Active act = buildActive(candidates_, ballots_);
    const std::size_t n = act.cand.size();
    r.totalPairWeight = act.totalPairWeight;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 1; j < n; ++j)
            r.lowerBound += std::min(act.w[i][j], act.w[j][i]);
    for (std::size_t i = 0; i < n; ++i) {
        bool beatsAll = n > 1;
        for (std::size_t j = 0; j < n; ++j)
            if (j != i && !(act.w[i][j] > act.w[j][i])) beatsAll = false;
        if (beatsAll) r.condorcetWinner = act.cand[i].id;
    }
    // Pin feasibility: every pin must land inside the active order.
    std::vector<int> pinnedAt(n, -1);  // position -> candidate index
    for (std::size_t i = 0; i < n; ++i) {
        int p = act.cand[i].pinnedPosition;
        if (p < 0) continue;
        if (p >= static_cast<int>(n)) {
            r.feasible = false;
            r.infeasibleReason = "candidate '" + act.cand[i].id +
                                 "' pinned to position " +
                                 std::to_string(p) + " but only " +
                                 std::to_string(n) +
                                 " candidates are active";
            return r;
        }
        pinnedAt[static_cast<std::size_t>(p)] = static_cast<int>(i);
    }
    if (n > kMaxActiveForSolve)
        reject("more than 20 active candidates; exact DP cap, "
               "block or remove candidates instead of approximating");
    if (n == 0) return r;
    // f[mask] = min extra disagreement to order the candidates not
    // in mask after those in mask. Placing c next disagrees with
    // every ballot that ranked c before someone already placed.
    const std::size_t masks = std::size_t{1} << n;
    const std::int64_t kInf = std::numeric_limits<std::int64_t>::max() / 4;
    std::vector<std::int64_t> f(masks, kInf);
    f[masks - 1] = 0;
    auto placeCost = [&](std::size_t mask, std::size_t c) {
        std::int64_t cost = 0;
        for (std::size_t a = 0; a < n; ++a)
            if (mask & (std::size_t{1} << a)) cost += act.w[c][a];
        return cost;
    };
    auto allowed = [&](std::size_t mask, std::size_t c) {
        const std::size_t pos = static_cast<std::size_t>(
            std::popcount(static_cast<unsigned>(mask)));
        int pin = act.cand[c].pinnedPosition;
        if (pin >= 0 && pin != static_cast<int>(pos)) return false;
        int occupant = pinnedAt[pos];
        return occupant < 0 || occupant == static_cast<int>(c);
    };
    for (std::size_t mi = masks - 1; mi-- > 0;) {
        const std::size_t mask = mi;
        for (std::size_t c = 0; c < n; ++c) {
            if (mask & (std::size_t{1} << c)) continue;
            if (!allowed(mask, c)) continue;
            std::int64_t rest = f[mask | (std::size_t{1} << c)];
            if (rest == kInf) continue;
            f[mask] = std::min(f[mask], placeCost(mask, c) + rest);
        }
    }
    // Lexicographically smallest optimal order: candidates are
    // id-sorted, so trying them in index order and taking the
    // first that can still reach the optimum gives it directly.
    std::size_t mask = 0;
    while (mask != masks - 1) {
        bool advanced = false;
        for (std::size_t c = 0; c < n && !advanced; ++c) {
            if (mask & (std::size_t{1} << c)) continue;
            if (!allowed(mask, c)) continue;
            if (placeCost(mask, c) + f[mask | (std::size_t{1} << c)] ==
                f[mask]) {
                r.order.push_back(act.cand[c].id);
                mask |= std::size_t{1} << c;
                advanced = true;
            }
        }
        if (!advanced) reject("internal: no optimal continuation");
    }
    r.score = f[0];
    r.agreement = r.totalPairWeight - r.score;
    r.gap = r.score - r.lowerBound;
    return r;
}

bool KemenyRank::verifyOrder(const std::vector<std::string>& order) const {
    Active act = buildActive(candidates_, ballots_);
    if (order.size() != act.cand.size()) return false;
    std::map<std::string, const KemenyCandidate*> byId;
    for (const auto& c : act.cand) byId[c.id] = &c;
    std::set<std::string> seen;
    for (std::size_t i = 0; i < order.size(); ++i) {
        auto it = byId.find(order[i]);
        if (it == byId.end() || !seen.insert(order[i]).second)
            return false;
        int pin = it->second->pinnedPosition;
        if (pin >= 0 && pin != static_cast<int>(i)) return false;
    }
    return true;
}
std::int64_t KemenyRank::scoreOf(
    const std::vector<std::string>& order) const {
    ++stats_.queries;
    if (!verifyOrder(order))
        reject("order is not exactly the active candidates "
               "respecting pins");
    Active act = buildActive(candidates_, ballots_);
    std::map<std::string, std::size_t> idx;
    for (std::size_t i = 0; i < act.cand.size(); ++i)
        idx[act.cand[i].id] = i;
    std::int64_t score = 0;
    for (std::size_t i = 0; i < order.size(); ++i)
        for (std::size_t j = i + 1; j < order.size(); ++j)
            score += act.w[idx[order[j]]][idx[order[i]]];
    return score;
}
bool KemenyRank::verifyResult(const KemenyResult& r) const {
    return r == solve();
}
void KemenyRank::clear() {
    stats_.candidatesRemoved += candidates_.size();
    stats_.ballotsRemoved += ballots_.size();
    candidates_.clear();
    ballots_.clear();
}
std::string KemenyRank::explain() const {
    return "Exact Kemeny consensus by DP over candidate subsets: "
           "score is the provable minimum weighted pairwise "
           "disagreement with the active ballots, ties to the "
           "lexicographically smallest order. Partial ballots "
           "express no preference on pairs they do not both rank "
           "(not a tie, not ranked-last). lowerBound relaxes "
           "transitivity pair by pair, so a Condorcet cycle shows "
           "up as a positive gap and no condorcetWinner. Blocked "
           "candidates/ballots are excluded and listed; pins fix "
           "exact positions and a pin past the active end is "
           "infeasible, never moved. Consensus is a proposal for "
           "the normal undoable paths; no physical output.";
}
core::json::Value KemenyRank::toJson() const {
    namespace json = core::json;
    json::Value carr(json::Value::Array{});
    for (const auto& c : candidates_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(c.id));
        o.set("blocked", json::Value(c.blocked));
        o.set("pinnedPosition",
              num(static_cast<std::int64_t>(c.pinnedPosition)));
        carr.push(std::move(o));
    }
    json::Value barr(json::Value::Array{});
    for (const auto& b : ballots_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(b.id));
        o.set("weight", num(b.weight));
        o.set("blocked", json::Value(b.blocked));
        o.set("ranking", strArray(b.ranking));
        barr.push(std::move(o));
    }
    json::Value st(json::Value::Object{});
    st.set("candidatesAdded", num(stats_.candidatesAdded));
    st.set("candidatesRemoved", num(stats_.candidatesRemoved));
    st.set("ballotsAdded", num(stats_.ballotsAdded));
    st.set("ballotsRemoved", num(stats_.ballotsRemoved));
    st.set("queries", num(stats_.queries));
    st.set("rejected", num(stats_.rejected));
    json::Value root(json::Value::Object{});
    root.set("schema", json::Value("lumen-core26-kemeny/1"));
    root.set("candidates", std::move(carr));
    root.set("ballots", std::move(barr));
    root.set("stats", std::move(st));
    return root;
}
KemenyRank KemenyRank::fromJson(const core::json::Value& v) {
    namespace json = core::json;
    strictKeys(kMod, v, {"schema", "candidates", "ballots", "stats"},
               "kemeny");
    if (stringField(kMod, v, "schema", "kemeny") !=
        "lumen-core26-kemeny/1")
        fail(kMod, "unknown schema");
    const auto* cands = v.find("candidates");
    const auto* bals = v.find("ballots");
    const auto* st = v.find("stats");
    if (!cands->isArray() || !bals->isArray())
        fail(kMod, "candidates/ballots not arrays");
    strictKeys(kMod, *st,
               {"candidatesAdded", "candidatesRemoved", "ballotsAdded",
                "ballotsRemoved", "queries", "rejected"},
               "kemeny.stats");
    KemenyRank out;
    std::string prev;
    bool first = true;
    for (const auto& e : cands->asArray()) {
        strictKeys(kMod, e, {"id", "blocked", "pinnedPosition"},
                   "kemeny.candidate");
        std::string id = stringField(kMod, e, "id", "candidate");
        if (!first && !(prev < id))
            fail(kMod, "candidates not strictly sorted");
        first = false;
        prev = id;
        bool blocked = boolField(kMod, e, "blocked", "candidate");
        std::int64_t pin = intField(kMod, e, "pinnedPosition", "candidate");
        out.addCandidate(id, blocked);
        if (pin != -1) {
            if (pin < 0 || pin >= static_cast<std::int64_t>(kMaxCandidates))
                fail(kMod, "pinnedPosition out of range");
            out.setPinnedPosition(id, static_cast<int>(pin));
        }
    }
    prev.clear();
    first = true;
    for (const auto& e : bals->asArray()) {
        strictKeys(kMod, e, {"id", "weight", "blocked", "ranking"},
                   "kemeny.ballot");
        std::string id = stringField(kMod, e, "id", "ballot");
        if (!first && !(prev < id)) fail(kMod, "ballots not strictly sorted");
        first = false;
        prev = id;
        const auto* ranking = e.find("ranking");
        if (!ranking->isArray()) fail(kMod, "ranking not an array");
        std::vector<std::string> ids;
        for (const auto& x : ranking->asArray()) {
            if (!x.isString()) fail(kMod, "ranking entry not a string");
            ids.push_back(x.asString());
        }
        out.addBallot(id, std::move(ids),
                      intField(kMod, e, "weight", "ballot"),
                      boolField(kMod, e, "blocked", "ballot"));
    }
    KemenyStats s;
    s.candidatesAdded = countField(kMod, *st, "candidatesAdded", "stats");
    s.candidatesRemoved =
        countField(kMod, *st, "candidatesRemoved", "stats");
    s.ballotsAdded = countField(kMod, *st, "ballotsAdded", "stats");
    s.ballotsRemoved = countField(kMod, *st, "ballotsRemoved", "stats");
    s.queries = countField(kMod, *st, "queries", "stats");
    s.rejected = countField(kMod, *st, "rejected", "stats");
    if (s.candidatesAdded < s.candidatesRemoved ||
        s.candidatesAdded - s.candidatesRemoved != out.candidates_.size() ||
        s.ballotsAdded < s.ballotsRemoved ||
        s.ballotsAdded - s.ballotsRemoved != out.ballots_.size())
        fail(kMod, "stats identities do not hold");
    out.stats_ = s;
    return out;
}

}  // namespace lumen::core26
