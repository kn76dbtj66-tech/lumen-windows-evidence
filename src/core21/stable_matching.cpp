#include "lumen/core21/stable_matching.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <set>
#include <stdexcept>
#include <unordered_map>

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

[[noreturn]] void StableMatching::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument("stablematching: " + msg);
}
void StableMatching::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen)
        reject("id empty or over 128 bytes");
}

void StableMatching::addLeft(const std::string& id) {
    requireId(id);
    if (left_.count(id)) reject("duplicate left id '" + id + "'");
    if (left_.size() >= kMaxPerSide) reject("left side over cap");
    left_.emplace(id, std::vector<std::string>{});
    ++stats_.leftAdded;
}
void StableMatching::addRight(const std::string& id) {
    requireId(id);
    if (right_.count(id)) reject("duplicate right id '" + id + "'");
    if (right_.size() >= kMaxPerSide) reject("right side over cap");
    right_.emplace(id, std::vector<std::string>{});
    ++stats_.rightAdded;
}
void StableMatching::removeLeft(const std::string& id) {
    if (!left_.erase(id)) reject("unknown left id '" + id + "'");
    for (auto& [rid, prefs] : right_) {
        (void)rid;
        prefs.erase(std::remove(prefs.begin(), prefs.end(), id), prefs.end());
    }
    ++stats_.leftRemoved;
}
void StableMatching::removeRight(const std::string& id) {
    if (!right_.erase(id)) reject("unknown right id '" + id + "'");
    for (auto& [lid, prefs] : left_) {
        (void)lid;
        prefs.erase(std::remove(prefs.begin(), prefs.end(), id), prefs.end());
    }
    ++stats_.rightRemoved;
}
bool StableMatching::hasLeft(const std::string& id) const {
    return left_.count(id) != 0;
}
bool StableMatching::hasRight(const std::string& id) const {
    return right_.count(id) != 0;
}
std::vector<std::string> StableMatching::leftIds() const {
    std::vector<std::string> out;
    for (const auto& [id, prefs] : left_) { (void)prefs; out.push_back(id); }
    return out;
}
std::vector<std::string> StableMatching::rightIds() const {
    std::vector<std::string> out;
    for (const auto& [id, prefs] : right_) { (void)prefs; out.push_back(id); }
    return out;
}

namespace {
void setPrefs(
    std::map<std::string, std::vector<std::string>>& side,
    const std::map<std::string, std::vector<std::string>>& opposite,
    const std::string& id, const std::vector<std::string>& prefs,
    const StableMatching& self, const char* sideName) {
    (void)self;
    auto it = side.find(id);
    if (it == side.end())
        throw std::invalid_argument(std::string("stablematching: unknown ") +
                                    sideName + " id '" + id + "'");
    std::set<std::string> seen;
    for (const auto& p : prefs) {
        if (!opposite.count(p))
            throw std::invalid_argument(
                "stablematching: preference names unknown opposite id '" + p +
                "'");
        if (!seen.insert(p).second)
            throw std::invalid_argument(
                "stablematching: duplicate preference '" + p + "'");
    }
    it->second = prefs;
}
}  // namespace

void StableMatching::setLeftPreferences(
    const std::string& id, const std::vector<std::string>& prefs) {
    try {
        setPrefs(left_, right_, id, prefs, *this, "left");
    } catch (const std::invalid_argument&) {
        ++stats_.rejected;
        throw;
    }
    ++stats_.preferenceSets;
}
void StableMatching::setRightPreferences(
    const std::string& id, const std::vector<std::string>& prefs) {
    try {
        setPrefs(right_, left_, id, prefs, *this, "right");
    } catch (const std::invalid_argument&) {
        ++stats_.rejected;
        throw;
    }
    ++stats_.preferenceSets;
}
std::vector<std::string> StableMatching::leftPreferences(
    const std::string& id) const {
    auto it = left_.find(id);
    if (it == left_.end()) reject("unknown left id '" + id + "'");
    return it->second;
}
std::vector<std::string> StableMatching::rightPreferences(
    const std::string& id) const {
    auto it = right_.find(id);
    if (it == right_.end()) reject("unknown right id '" + id + "'");
    return it->second;
}

StableResult StableMatching::solve(ProposerSide side) const {
    ++stats_.queries;
    const auto& proposers = side == ProposerSide::Left ? left_ : right_;
    const auto& receivers = side == ProposerSide::Left ? right_ : left_;
    // receiver id -> (proposer id -> rank, 0 = most preferred)
    std::unordered_map<std::string, std::unordered_map<std::string, std::size_t>>
        rank;
    for (const auto& [rid, prefs] : receivers) {
        auto& r = rank[rid];
        for (std::size_t i = 0; i < prefs.size(); ++i) r[prefs[i]] = i;
    }
    std::unordered_map<std::string, std::string> partnerOfProposer,
        partnerOfReceiver;
    std::unordered_map<std::string, std::size_t> nextProposal;
    std::set<std::string> freeProposers;  // sorted: deterministic
    for (const auto& [pid, prefs] : proposers) {
        nextProposal[pid] = 0;
        if (!prefs.empty()) freeProposers.insert(pid);
    }
    std::uint64_t proposals = 0;
    while (!freeProposers.empty()) {
        const std::string pid = *freeProposers.begin();
        freeProposers.erase(freeProposers.begin());
        const auto& prefs = proposers.at(pid);
        // Propose down the list until held or exhausted.
        while (nextProposal[pid] < prefs.size() &&
               !partnerOfProposer.count(pid)) {
            const std::string& rid = prefs[nextProposal[pid]++];
            ++proposals;
            auto rankIt = rank[rid].find(pid);
            if (rankIt == rank[rid].end()) continue;  // unacceptable
            auto held = partnerOfReceiver.find(rid);
            if (held == partnerOfReceiver.end()) {
                partnerOfReceiver[rid] = pid;
                partnerOfProposer[pid] = rid;
            } else if (rankIt->second < rank[rid][held->second]) {
                const std::string dumped = held->second;
                partnerOfProposer.erase(dumped);
                partnerOfReceiver[rid] = pid;
                partnerOfProposer[pid] = rid;
                if (nextProposal[dumped] < proposers.at(dumped).size())
                    freeProposers.insert(dumped);
            }
            // else rejected outright; loop proposes to the next.
        }
    }
    StableResult result;
    result.proposerSide = side;
    result.proposals = proposals;
    std::set<std::string> matchedLeft, matchedRight;
    for (const auto& [pid, rid] : partnerOfProposer) {
        if (side == ProposerSide::Left) {
            result.pairs.emplace_back(pid, rid);
            matchedLeft.insert(pid);
            matchedRight.insert(rid);
        } else {
            result.pairs.emplace_back(rid, pid);
            matchedLeft.insert(rid);
            matchedRight.insert(pid);
        }
    }
    std::sort(result.pairs.begin(), result.pairs.end());
    for (const auto& [id, prefs] : left_) {
        (void)prefs;
        if (!matchedLeft.count(id)) result.unmatchedLeft.push_back(id);
    }
    for (const auto& [id, prefs] : right_) {
        (void)prefs;
        if (!matchedRight.count(id)) result.unmatchedRight.push_back(id);
    }
    return result;
}

namespace {
// Validates shape; returns partner maps. Throws on caller bugs
// (unknown ids, double pairing). Mutual acceptability is left
// to the caller: blockingPairs ignores unacceptable pairs as
// partners only in the sense that they never block, while
// verifyStable rejects them outright.
void partnerMaps(
    const std::map<std::string, std::vector<std::string>>& left,
    const std::map<std::string, std::vector<std::string>>& right,
    const std::vector<std::pair<std::string, std::string>>& pairs,
    std::unordered_map<std::string, std::string>& partnerLeft,
    std::unordered_map<std::string, std::string>& partnerRight) {
    for (const auto& [l, r] : pairs) {
        if (!left.count(l))
            throw std::invalid_argument("stablematching: unknown left id '" +
                                        l + "' in matching");
        if (!right.count(r))
            throw std::invalid_argument("stablematching: unknown right id '" +
                                        r + "' in matching");
        if (partnerLeft.count(l) || partnerRight.count(r))
            throw std::invalid_argument(
                "stablematching: agent paired twice in matching");
        partnerLeft[l] = r;
        partnerRight[r] = l;
    }
}
std::unordered_map<std::string, std::size_t> rankOf(
    const std::vector<std::string>& prefs) {
    std::unordered_map<std::string, std::size_t> out;
    for (std::size_t i = 0; i < prefs.size(); ++i) out[prefs[i]] = i;
    return out;
}
}  // namespace

std::vector<std::pair<std::string, std::string>> StableMatching::blockingPairs(
    const std::vector<std::pair<std::string, std::string>>& pairs) const {
    ++stats_.queries;
    std::unordered_map<std::string, std::string> partnerLeft, partnerRight;
    try {
        partnerMaps(left_, right_, pairs, partnerLeft, partnerRight);
    } catch (const std::invalid_argument&) {
        ++stats_.rejected;
        throw;
    }
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& [lid, lprefs] : left_) {
        const auto lrank = rankOf(lprefs);
        for (const auto& [rid, rprefs] : right_) {
            auto pl = partnerLeft.find(lid);
            if (pl != partnerLeft.end() && pl->second == rid) continue;
            auto lr = lrank.find(rid);
            if (lr == lrank.end()) continue;  // right unacceptable to left
            const auto rrank = rankOf(rprefs);
            auto rl = rrank.find(lid);
            if (rl == rrank.end()) continue;  // left unacceptable to right
            const bool leftWants =
                pl == partnerLeft.end() ||
                lrank.count(pl->second) == 0 ||  // partner unacceptable
                lr->second < lrank.at(pl->second);
            auto pr = partnerRight.find(rid);
            const bool rightWants =
                pr == partnerRight.end() ||
                rrank.count(pr->second) == 0 ||
                rl->second < rrank.at(pr->second);
            if (leftWants && rightWants) out.emplace_back(lid, rid);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

bool StableMatching::verifyStable(
    const std::vector<std::pair<std::string, std::string>>& pairs) const {
    ++stats_.queries;
    std::unordered_map<std::string, std::string> partnerLeft, partnerRight;
    try {
        partnerMaps(left_, right_, pairs, partnerLeft, partnerRight);
    } catch (const std::invalid_argument&) {
        ++stats_.rejected;
        throw;
    }
    for (const auto& [l, r] : pairs) {
        const auto& lp = left_.at(l);
        const auto& rp = right_.at(r);
        if (std::find(lp.begin(), lp.end(), r) == lp.end() ||
            std::find(rp.begin(), rp.end(), l) == rp.end())
            return false;  // mutually unacceptable pair
    }
    // blockingPairs bumps queries again; account honestly by
    // letting it count as its own query.
    return blockingPairs(pairs).empty();
}

void StableMatching::clear() {
    stats_.leftRemoved += left_.size();
    stats_.rightRemoved += right_.size();
    left_.clear();
    right_.clear();
}

std::string StableMatching::explain() const {
    return "Exact Gale-Shapley stable matching with incomplete "
           "preference lists: an unlisted partner is unacceptable, "
           "never a fallback, and agents may stay unmatched. "
           "solve(Left) is proposer-optimal for the left side, "
           "solve(Right) for the right; the two can differ and "
           "neither is 'the' fair answer. Stability means zero "
           "blocking pairs, re-checkable via verifyStable(). "
           "Planning proposal only — no physical output (demo).";
}

core::json::Value StableMatching::toJson() const {
    auto sideJson = [](const std::map<std::string, std::vector<std::string>>&
                           side) {
        json::Value::Array arr;
        for (const auto& [id, prefs] : side) {
            json::Value::Array ps;
            for (const auto& p : prefs) ps.emplace_back(p);
            json::Value::Object o;
            o.emplace_back("id", json::Value(id));
            o.emplace_back("preferences", json::Value(std::move(ps)));
            arr.emplace_back(json::Value(std::move(o)));
        }
        return json::Value(std::move(arr));
    };
    json::Value::Object st;
    st.emplace_back("leftAdded", num(stats_.leftAdded));
    st.emplace_back("leftRemoved", num(stats_.leftRemoved));
    st.emplace_back("rightAdded", num(stats_.rightAdded));
    st.emplace_back("rightRemoved", num(stats_.rightRemoved));
    st.emplace_back("preferenceSets", num(stats_.preferenceSets));
    st.emplace_back("queries", num(stats_.queries));
    st.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core21-stablematching/1"));
    root.emplace_back("left", sideJson(left_));
    root.emplace_back("right", sideJson(right_));
    root.emplace_back("stats", json::Value(std::move(st)));
    return json::Value(std::move(root));
}

StableMatching StableMatching::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "left", "right", "stats"}, "stablematching");
    if (stringField(v, "format", "stablematching") !=
        "lumen-core21-stablematching/1")
        throw std::invalid_argument("stablematching: bad format");
    auto parseSide = [](const json::Value& root, const char* key) {
        const auto* arr = root.find(key);
        if (!arr || !arr->isArray())
            throw std::invalid_argument(std::string("stablematching: bad ") +
                                        key);
        if (arr->asArray().size() > kMaxPerSide)
            throw std::invalid_argument("stablematching: side over cap");
        std::vector<std::pair<std::string, std::vector<std::string>>> out;
        std::string prev;
        for (const auto& e : arr->asArray()) {
            strictKeys(e, {"id", "preferences"}, "stablematching.agent");
            const std::string id = stringField(e, "id", "stablematching.agent");
            if (id.empty() || id.size() > kMaxIdLen)
                throw std::invalid_argument("stablematching: bad id");
            if (!out.empty() && !(prev < id))
                throw std::invalid_argument(
                    "stablematching: ids not strictly sorted");
            prev = id;
            const auto* ps = e.find("preferences");
            if (!ps || !ps->isArray())
                throw std::invalid_argument(
                    "stablematching: bad preferences");
            std::vector<std::string> prefs;
            std::set<std::string> seen;
            for (const auto& p : ps->asArray()) {
                if (!p.isString() || p.asString().empty() ||
                    p.asString().size() > kMaxIdLen)
                    throw std::invalid_argument(
                        "stablematching: bad preference entry");
                if (!seen.insert(p.asString()).second)
                    throw std::invalid_argument(
                        "stablematching: duplicate preference");
                prefs.push_back(p.asString());
            }
            out.emplace_back(id, std::move(prefs));
        }
        return out;
    };
    const auto left = parseSide(v, "left");
    const auto right = parseSide(v, "right");
    StableMatching m;
    for (const auto& [id, prefs] : left) { (void)prefs; m.addLeft(id); }
    for (const auto& [id, prefs] : right) { (void)prefs; m.addRight(id); }
    // set*Preferences validates that every entry is a known
    // opposite id; an unknown reference refuses the whole load.
    for (const auto& [id, prefs] : left) m.setLeftPreferences(id, prefs);
    for (const auto& [id, prefs] : right) m.setRightPreferences(id, prefs);
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("stablematching: missing stats");
    strictKeys(*st,
               {"leftAdded", "leftRemoved", "rightAdded", "rightRemoved",
                "preferenceSets", "queries", "rejected"},
               "stablematching.stats");
    StableStats s;
    s.leftAdded = countField(*st, "leftAdded", "stablematching.stats");
    s.leftRemoved = countField(*st, "leftRemoved", "stablematching.stats");
    s.rightAdded = countField(*st, "rightAdded", "stablematching.stats");
    s.rightRemoved = countField(*st, "rightRemoved", "stablematching.stats");
    s.preferenceSets =
        countField(*st, "preferenceSets", "stablematching.stats");
    s.queries = countField(*st, "queries", "stablematching.stats");
    s.rejected = countField(*st, "rejected", "stablematching.stats");
    if (s.leftAdded < s.leftRemoved ||
        s.leftAdded - s.leftRemoved != m.leftCount() ||
        s.rightAdded < s.rightRemoved ||
        s.rightAdded - s.rightRemoved != m.rightCount())
        throw std::invalid_argument(
            "stablematching: stats identities do not hold");
    m.stats_ = s;
    return m;
}

}  // namespace lumen::core21
