// LUMEN core32 — exact bin packing (see header).
#include "lumen/core32/bin_packing.hpp"

#include <algorithm>
#include <functional>
#include <set>
#include <stdexcept>
#include <utility>

#include "json_util.hpp"

namespace lumen::core32 {
namespace {
constexpr const char* kMod = "core32.bin_packing";
}  // namespace

[[noreturn]] void BinPacking::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(std::string(kMod) + ": " + msg);
}
void BinPacking::requireId(const std::string& id) const {
    if (id.empty() || id.size() > kMaxIdLen) reject("bad id");
}
BinPackingItem& BinPacking::findItem(const std::string& id) {
    for (auto& i : items_)
        if (i.id == id) return i;
    reject("unknown item '" + id + "'");
}
const BinPackingItem& BinPacking::findItem(const std::string& id) const {
    for (const auto& i : items_)
        if (i.id == id) return i;
    reject("unknown item '" + id + "'");
}
bool BinPacking::hasItem(const std::string& id) const {
    return std::any_of(items_.begin(), items_.end(),
                       [&](const auto& i) { return i.id == id; });
}

BinPacking::BinPacking(std::int64_t capacity) { setCapacity(capacity); }
void BinPacking::setCapacity(std::int64_t capacity) {
    if (capacity <= 0 || capacity > kMaxCapacity)
        reject("capacity out of bounds");
    capacity_ = capacity;
}
void BinPacking::addItem(const std::string& id, std::int64_t size) {
    requireId(id);
    if (size < 0 || size > kMaxSize) reject("size out of bounds");
    if (hasItem(id)) reject("duplicate item '" + id + "'");
    if (items_.size() >= kMaxItems) reject("item cap exceeded");
    BinPackingItem it;
    it.id = id;
    it.size = size;
    items_.insert(std::lower_bound(items_.begin(), items_.end(), id,
                                   [](const auto& a,
                                      const std::string& v) {
                                       return a.id < v;
                                   }),
                  std::move(it));
    ++stats_.itemsAdded;
}
void BinPacking::removeItem(const std::string& id) {
    (void)findItem(id);
    const std::size_t before = pairs_.size();
    std::erase_if(pairs_, [&](const auto& p) {
        return p.first == id || p.second == id;
    });
    stats_.pairsRemoved += before - pairs_.size();
    std::erase_if(items_, [&](const auto& i) { return i.id == id; });
    ++stats_.itemsRemoved;
}
void BinPacking::setSize(const std::string& id, std::int64_t size) {
    if (size < 0 || size > kMaxSize) reject("size out of bounds");
    findItem(id).size = size;
}
void BinPacking::setItemBlocked(const std::string& id, bool blocked) {
    findItem(id).blocked = blocked;
}
namespace {
std::pair<std::string, std::string> canonPair(const std::string& a,
                                              const std::string& b) {
    return a < b ? std::make_pair(a, b) : std::make_pair(b, a);
}
}  // namespace
bool BinPacking::hasIncompatibility(const std::string& a,
                                    const std::string& b) const {
    if (a == b) return false;
    return std::binary_search(pairs_.begin(), pairs_.end(),
                              canonPair(a, b));
}
void BinPacking::addIncompatibility(const std::string& a,
                                    const std::string& b) {
    (void)findItem(a);
    (void)findItem(b);
    if (a == b) reject("item incompatible with itself");
    auto p = canonPair(a, b);
    if (std::binary_search(pairs_.begin(), pairs_.end(), p))
        reject("duplicate incompatibility");
    if (pairs_.size() >= kMaxPairs) reject("pair cap exceeded");
    pairs_.insert(std::lower_bound(pairs_.begin(), pairs_.end(), p),
                  std::move(p));
    ++stats_.pairsAdded;
}
void BinPacking::removeIncompatibility(const std::string& a,
                                       const std::string& b) {
    (void)findItem(a);
    (void)findItem(b);
    auto p = canonPair(a, b);
    auto it = std::lower_bound(pairs_.begin(), pairs_.end(), p);
    if (it == pairs_.end() || *it != p)
        reject("unknown incompatibility");
    pairs_.erase(it);
    ++stats_.pairsRemoved;
}

BinPackingResult BinPacking::solve() const {
    ++stats_.queries;
    BinPackingResult r;
    r.capacity = capacity_;
    std::vector<const BinPackingItem*> active;
    for (const auto& i : items_) {
        if (i.blocked)
            r.blockedItems.push_back(i.id);
        else {
            active.push_back(&i);
            r.totalSize += i.size;
            if (i.size > capacity_) r.witnessItems.push_back(i.id);
        }
    }
    r.itemCount = active.size();
    if (!r.witnessItems.empty()) return r;  // infeasible
    if (active.size() > kMaxExactItems)
        reject("exact item cap exceeded; refusing to approximate");
    const std::size_t n = active.size();
    // Lower bound: volume, big items, greedy incompatibility
    // clique (any clique needs one bin per member).
    std::size_t lb = 0;
    if (n > 0) {
        lb = static_cast<std::size_t>(
            (r.totalSize + capacity_ - 1) / capacity_);
        std::size_t big = 0;
        for (const auto* i : active)
            if (2 * i->size > capacity_) ++big;
        lb = std::max(lb, big);
        std::vector<std::size_t> clique;
        for (std::size_t i = 0; i < n; ++i) {
            bool ok = true;
            for (std::size_t j : clique)
                if (!hasIncompatibility(active[i]->id, active[j]->id))
                    ok = false;
            if (ok) clique.push_back(i);
        }
        lb = std::max(lb, clique.size());
        lb = std::max<std::size_t>(lb, 1);
    }
    r.lowerBound = lb;
    r.feasible = true;
    if (n == 0) return r;

    // Branch and bound over restricted-growth assignments in
    // id order: item k joins an existing bin or opens the
    // next one, so every partition is visited exactly once.
    std::vector<std::vector<std::size_t>> bins;  // item indices
    std::vector<std::int64_t> load;
    std::vector<std::int64_t> suffix(n + 1, 0);
    for (std::size_t i = n; i-- > 0;) suffix[i] = suffix[i + 1] + active[i]->size;
    std::size_t bestBins = n + 1;
    std::vector<std::vector<std::string>> best;
    auto canonical = [&]() {
        std::vector<std::vector<std::string>> out;
        for (const auto& b : bins) {
            std::vector<std::string> ids;
            for (std::size_t idx : b) ids.push_back(active[idx]->id);
            std::sort(ids.begin(), ids.end());
            out.push_back(std::move(ids));
        }
        std::sort(out.begin(), out.end());
        return out;
    };
    std::function<void(std::size_t)> dfs = [&](std::size_t k) {
        if (k == n) {
            auto cand = canonical();
            if (bins.size() < bestBins ||
                (bins.size() == bestBins && cand < best)) {
                bestBins = bins.size();
                best = std::move(cand);
            }
            return;
        }
        // Prune: even filling every free slot perfectly, the
        // remaining volume may force extra bins.
        std::int64_t freeSpace = 0;
        for (std::int64_t l : load) freeSpace += capacity_ - l;
        std::int64_t overflow = suffix[k] - freeSpace;
        std::size_t extra = overflow > 0
            ? static_cast<std::size_t>(
                  (overflow + capacity_ - 1) / capacity_)
            : 0;
        if (bins.size() + extra > bestBins) return;
        // Equal-bin completions still matter for the lex
        // tie-break, so only strictly-worse branches prune.
        for (std::size_t b = 0; b < bins.size(); ++b) {
            if (load[b] + active[k]->size > capacity_) continue;
            bool clash = false;
            for (std::size_t idx : bins[b])
                if (hasIncompatibility(active[k]->id, active[idx]->id))
                    clash = true;
            if (clash) continue;
            bins[b].push_back(k);
            load[b] += active[k]->size;
            dfs(k + 1);
            bins[b].pop_back();
            load[b] -= active[k]->size;
        }
        if (bins.size() + 1 <= bestBins) {
            bins.push_back({k});
            load.push_back(active[k]->size);
            dfs(k + 1);
            bins.pop_back();
            load.pop_back();
        }
    };
    dfs(0);
    r.bins = best;
    r.binCount = bestBins;
    r.gap = r.binCount - r.lowerBound;
    return r;
}

bool BinPacking::verifyPacking(
    const std::vector<std::vector<std::string>>& bins,
    std::size_t claimedBins) const {
    if (bins.size() != claimedBins) return false;
    std::set<std::string> seen;
    for (const auto& bin : bins) {
        if (bin.empty()) return false;
        std::int64_t load = 0;
        for (const auto& id : bin) {
            if (!hasItem(id)) return false;
            const auto& it = findItem(id);
            if (it.blocked) return false;
            if (!seen.insert(id).second) return false;
            load += it.size;
            if (load > capacity_) return false;
        }
        for (std::size_t i = 0; i < bin.size(); ++i)
            for (std::size_t j = i + 1; j < bin.size(); ++j)
                if (hasIncompatibility(bin[i], bin[j])) return false;
    }
    for (const auto& i : items_)
        if (!i.blocked && !seen.count(i.id)) return false;
    return true;
}
bool BinPacking::verifyResult(const BinPackingResult& r) const {
    return r == solve();
}
void BinPacking::clear() {
    stats_.itemsRemoved += items_.size();
    stats_.pairsRemoved += pairs_.size();
    items_.clear();
    pairs_.clear();
}
std::string BinPacking::explain() const {
    return "Exact bin packing: pack every active item into "
           "the provably fewest capacity bins, incompatible "
           "pairs never sharing a bin; ties take the "
           "lexicographically smallest canonical packing. "
           "lowerBound is max(volume, big-item count, "
           "incompatibility clique) — a floor; gap=0 certifies "
           "optimality from the bound alone. Items larger than "
           "capacity are infeasible witnesses, never split. "
           "Past the active-item cap solve() throws instead of "
           "approximating. Planning only: nothing is packed "
           "or transmitted.";
}

core::json::Value BinPacking::toJson() const {
    namespace json = core::json;
    json::Value root(json::Value::Object{});
    root.set("format", json::Value("lumen-core32-bin-packing/1"));
    root.set("capacity", detail::num(capacity_));
    json::Value is(json::Value::Array{});
    for (const auto& i : items_) {
        json::Value o(json::Value::Object{});
        o.set("id", json::Value(i.id));
        o.set("size", detail::num(i.size));
        o.set("blocked", json::Value(i.blocked));
        is.push(std::move(o));
    }
    root.set("items", std::move(is));
    json::Value ps(json::Value::Array{});
    for (const auto& p : pairs_) {
        json::Value arr(json::Value::Array{});
        arr.push(json::Value(p.first));
        arr.push(json::Value(p.second));
        ps.push(std::move(arr));
    }
    root.set("incompatibilities", std::move(ps));
    json::Value st(json::Value::Object{});
    st.set("itemsAdded", detail::num(stats_.itemsAdded));
    st.set("itemsRemoved", detail::num(stats_.itemsRemoved));
    st.set("pairsAdded", detail::num(stats_.pairsAdded));
    st.set("pairsRemoved", detail::num(stats_.pairsRemoved));
    st.set("queries", detail::num(stats_.queries));
    st.set("rejected", detail::num(stats_.rejected));
    root.set("stats", std::move(st));
    return root;
}
BinPacking BinPacking::fromJson(const core::json::Value& v) {
    detail::strictKeys(kMod, v,
                       {"format", "capacity", "items",
                        "incompatibilities", "stats"},
                       "root");
    if (detail::stringField(kMod, v, "format", "root") !=
        "lumen-core32-bin-packing/1")
        detail::fail(kMod, "bad format");
    BinPacking out;
    out.setCapacity(detail::intField(kMod, v, "capacity", "root"));
    const auto* is = v.find("items");
    if (!is->isArray()) detail::fail(kMod, "items not array");
    std::string prev;
    for (const auto& iv : is->asArray()) {
        detail::strictKeys(kMod, iv, {"id", "size", "blocked"}, "item");
        const std::string id = detail::stringField(kMod, iv, "id", "item");
        if (!prev.empty() && !(prev < id))
            detail::fail(kMod, "items not strictly sorted");
        prev = id;
        out.addItem(id, detail::intField(kMod, iv, "size", "item"));
        if (detail::boolField(kMod, iv, "blocked", "item"))
            out.setItemBlocked(id, true);
    }
    const auto* ps = v.find("incompatibilities");
    if (!ps->isArray()) detail::fail(kMod, "incompatibilities not array");
    std::pair<std::string, std::string> prevPair;
    bool firstPair = true;
    for (const auto& pv : ps->asArray()) {
        if (!pv.isArray() || pv.asArray().size() != 2 ||
            !pv.asArray()[0].isString() || !pv.asArray()[1].isString())
            detail::fail(kMod, "bad incompatibility pair");
        std::pair<std::string, std::string> p{
            pv.asArray()[0].asString(), pv.asArray()[1].asString()};
        if (!(p.first < p.second))
            detail::fail(kMod, "pair not in canonical order");
        if (!firstPair && !(prevPair < p))
            detail::fail(kMod, "pairs not strictly sorted");
        firstPair = false;
        prevPair = p;
        out.addIncompatibility(p.first, p.second);
    }
    const auto* st = v.find("stats");
    detail::strictKeys(kMod, *st,
                       {"itemsAdded", "itemsRemoved", "pairsAdded",
                        "pairsRemoved", "queries", "rejected"},
                       "stats");
    out.stats_.itemsAdded = detail::countField(kMod, *st, "itemsAdded", "stats");
    out.stats_.itemsRemoved = detail::countField(kMod, *st, "itemsRemoved", "stats");
    out.stats_.pairsAdded = detail::countField(kMod, *st, "pairsAdded", "stats");
    out.stats_.pairsRemoved = detail::countField(kMod, *st, "pairsRemoved", "stats");
    out.stats_.queries = detail::countField(kMod, *st, "queries", "stats");
    out.stats_.rejected = detail::countField(kMod, *st, "rejected", "stats");
    return out;
}

}  // namespace lumen::core32
