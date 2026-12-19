#include "lumen/core9/lru_cache.hpp"

#include <iterator>
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace lumen::core9 {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument(msg); }
namespace json = core::json;
void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject()) fail(std::string(what) + ": not an object");
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known) fail(std::string(what) + ": unknown key '" + k + "'");
    }
}
double numField(const json::Value& v, const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        fail(std::string(what) + ": bad " + key);
    return f->asNumber();
}
std::uint64_t countField(const json::Value& v, const char* key, const char* what) {
    const double d = numField(v, key, what);
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        fail(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
std::int64_t intField(const json::Value& v, const char* key, const char* what) {
    const double d = numField(v, key, what);
    if (std::floor(d) != d || std::abs(d) > 9007199254740992.0)
        fail(std::string(what) + ": bad " + key);
    return static_cast<std::int64_t>(d);
}
}  // namespace

void LruCache::validateConfig(const LruCacheConfig& c) {
    if (c.maxEntries == 0) fail("LruCache: maxEntries must be > 0");
    if (c.maxWeight == 0) fail("LruCache: maxWeight must be > 0");
    if (c.defaultTtlUs && *c.defaultTtlUs <= 0)
        fail("LruCache: defaultTtlUs must be > 0");
}
void LruCache::validateKey(const std::string& key) {
    if (key.empty()) fail("LruCache: empty key");
}
LruCache::LruCache(LruCacheConfig config, std::int64_t startUs)
    : config_(config), lastUs_(startUs) {
    validateConfig(config_);
}
void LruCache::checkClock(std::int64_t nowUs) {
    if (nowUs < lastUs_)
        fail("LruCache: time went backwards (" + std::to_string(nowUs) + " < " +
             std::to_string(lastUs_) + ")");
    lastUs_ = nowUs;
}
void LruCache::removeIt(std::list<Entry>::iterator it) {
    totalWeight_ -= it->weight;
    index_.erase(it->key);
    order_.erase(it);
}
std::size_t LruCache::purgeExpired(std::int64_t nowUs) {
    checkClock(nowUs);
    std::size_t n = 0;
    for (auto it = order_.begin(); it != order_.end();) {
        if (expired(*it, nowUs)) {
            auto dead = it++;
            removeIt(dead);
            ++n;
            ++stats_.expirations;
        } else {
            ++it;
        }
    }
    return n;
}

PutResult LruCache::putImpl(const std::string& key, core::json::Value value,
                            std::int64_t nowUs, std::uint64_t weight,
                            std::optional<std::int64_t> expiresAtUs) {
    validateKey(key);
    if (weight == 0) fail("LruCache::put: weight must be > 0");
    purgeExpired(nowUs);
    if (weight > config_.maxWeight) {
        ++stats_.rejected;
        return PutResult::RejectedOversize;
    }
    const auto existing = index_.find(key);
    const bool replacing = existing != index_.end();
    const std::uint64_t oldWeight = replacing ? existing->second->weight : 0;
    const bool wasPinned = replacing && existing->second->pinned;
    // Plan evictions (LRU first, unpinned, not the replaced entry) before
    // mutating anything: a pinned rejection changes nothing but the purge.
    std::size_t sizeAfter = order_.size() - (replacing ? 1 : 0) + 1;
    std::uint64_t weightAfter = totalWeight_ - oldWeight + weight;
    std::vector<std::string> victims;
    if (sizeAfter > config_.maxEntries || weightAfter > config_.maxWeight) {
        for (auto it = order_.rbegin(); it != order_.rend() &&
             (sizeAfter > config_.maxEntries || weightAfter > config_.maxWeight);
             ++it) {
            if (it->pinned || it->key == key) continue;
            victims.push_back(it->key);
            --sizeAfter;
            weightAfter -= it->weight;
        }
    }
    if (sizeAfter > config_.maxEntries || weightAfter > config_.maxWeight) {
        ++stats_.rejected;
        return PutResult::RejectedPinned;
    }
    for (const auto& k : victims) {
        removeIt(index_.at(k));
        ++stats_.evictions;
    }
    if (replacing) removeIt(index_.at(key));
    Entry e;
    e.key = key;
    e.value = std::move(value);
    e.weight = weight;
    e.expiresAtUs = expiresAtUs;
    e.pinned = wasPinned;
    order_.push_front(std::move(e));
    index_[key] = order_.begin();
    totalWeight_ += weight;
    ++stats_.puts;
    return PutResult::Stored;
}
PutResult LruCache::put(const std::string& key, core::json::Value value,
                        std::int64_t nowUs, std::uint64_t weight,
                        std::optional<std::int64_t> ttlUs) {
    if (ttlUs && *ttlUs <= 0) fail("LruCache::put: ttlUs must be > 0");
    const auto ttl = ttlUs ? ttlUs : config_.defaultTtlUs;
    std::optional<std::int64_t> exp;
    if (ttl) {
        if (nowUs > std::numeric_limits<std::int64_t>::max() - *ttl)
            fail("LruCache::put: expiry overflows virtual clock");
        exp = nowUs + *ttl;
    }
    return putImpl(key, std::move(value), nowUs, weight, exp);
}
PutResult LruCache::putNoExpiry(const std::string& key, core::json::Value value,
                                std::int64_t nowUs, std::uint64_t weight) {
    return putImpl(key, std::move(value), nowUs, weight, std::nullopt);
}

std::optional<core::json::Value> LruCache::get(const std::string& key,
                                               std::int64_t nowUs) {
    validateKey(key);
    checkClock(nowUs);
    auto it = index_.find(key);
    if (it == index_.end()) {
        ++stats_.misses;
        return std::nullopt;
    }
    if (expired(*it->second, nowUs)) {
        removeIt(it->second);
        ++stats_.expirations;
        ++stats_.misses;
        return std::nullopt;
    }
    order_.splice(order_.begin(), order_, it->second);  // to MRU
    ++stats_.hits;
    return order_.front().value;
}
std::optional<core::json::Value> LruCache::peek(const std::string& key,
                                                std::int64_t nowUs) {
    validateKey(key);
    checkClock(nowUs);
    auto it = index_.find(key);
    if (it == index_.end()) return std::nullopt;
    if (expired(*it->second, nowUs)) {
        removeIt(it->second);
        ++stats_.expirations;
        return std::nullopt;
    }
    return it->second->value;
}
bool LruCache::contains(const std::string& key, std::int64_t nowUs) {
    return peek(key, nowUs).has_value();
}
bool LruCache::erase(const std::string& key, std::int64_t nowUs) {
    validateKey(key);
    checkClock(nowUs);
    auto it = index_.find(key);
    if (it == index_.end()) return false;
    const bool wasExpired = expired(*it->second, nowUs);
    removeIt(it->second);
    if (wasExpired) {
        ++stats_.expirations;
        return false;
    }
    ++stats_.erasures;
    return true;
}
void LruCache::clear(std::int64_t nowUs) {
    checkClock(nowUs);
    order_.clear();
    index_.clear();
    totalWeight_ = 0;
}
bool LruCache::pin(const std::string& key, std::int64_t nowUs) {
    validateKey(key);
    checkClock(nowUs);
    auto it = index_.find(key);
    if (it == index_.end()) return false;
    if (expired(*it->second, nowUs)) {
        removeIt(it->second);
        ++stats_.expirations;
        return false;
    }
    it->second->pinned = true;
    return true;
}
bool LruCache::unpin(const std::string& key, std::int64_t nowUs) {
    validateKey(key);
    checkClock(nowUs);
    auto it = index_.find(key);
    if (it == index_.end()) return false;
    if (expired(*it->second, nowUs)) {
        removeIt(it->second);
        ++stats_.expirations;
        return false;
    }
    it->second->pinned = false;
    return true;
}
bool LruCache::isPinned(const std::string& key) const {
    auto it = index_.find(key);
    return it != index_.end() && it->second->pinned;
}
bool LruCache::resize(std::size_t maxEntries, std::uint64_t maxWeight,
                      std::int64_t nowUs) {
    if (maxEntries == 0) fail("LruCache::resize: maxEntries must be > 0");
    if (maxWeight == 0) fail("LruCache::resize: maxWeight must be > 0");
    purgeExpired(nowUs);
    std::size_t sizeAfter = order_.size();
    std::uint64_t weightAfter = totalWeight_;
    std::vector<std::string> victims;
    for (auto it = order_.rbegin();
         it != order_.rend() && (sizeAfter > maxEntries || weightAfter > maxWeight);
         ++it) {
        if (it->pinned) continue;
        victims.push_back(it->key);
        --sizeAfter;
        weightAfter -= it->weight;
    }
    if (sizeAfter > maxEntries || weightAfter > maxWeight) return false;
    for (const auto& k : victims) {
        removeIt(index_.at(k));
        ++stats_.evictions;
    }
    config_.maxEntries = maxEntries;
    config_.maxWeight = maxWeight;
    return true;
}
std::optional<double> LruCache::hitRate() const {
    const std::uint64_t n = stats_.hits + stats_.misses;
    if (n == 0) return std::nullopt;
    return static_cast<double>(stats_.hits) / static_cast<double>(n);
}
std::vector<std::string> LruCache::keysMruFirst() const {
    std::vector<std::string> out;
    out.reserve(order_.size());
    for (const auto& e : order_) out.push_back(e.key);
    return out;
}
std::string LruCache::explain(std::int64_t nowUs) {
    purgeExpired(nowUs);
    std::string s = std::to_string(order_.size()) + "/" +
                    std::to_string(config_.maxEntries) + " entries, weight " +
                    std::to_string(totalWeight_) + "/" +
                    std::to_string(config_.maxWeight) + ", hits " +
                    std::to_string(stats_.hits) + ", misses " +
                    std::to_string(stats_.misses) + ", evictions " +
                    std::to_string(stats_.evictions) + ", expirations " +
                    std::to_string(stats_.expirations);
    if (auto hr = hitRate()) s += ", hit rate " + std::to_string(*hr).substr(0, 5);
    return s;
}
core::json::Value LruCache::toJson() const {
    json::Value v(json::Value::Object{});
    v.set("format", "lumen-core9-lru/1");
    v.set("maxEntries", static_cast<double>(config_.maxEntries));
    v.set("maxWeight", static_cast<double>(config_.maxWeight));
    if (config_.defaultTtlUs)
        v.set("defaultTtlUs", static_cast<double>(*config_.defaultTtlUs));
    else
        v.set("defaultTtlUs", json::Value(nullptr));
    v.set("lastUs", static_cast<double>(lastUs_));
    json::Value st(json::Value::Object{});
    st.set("hits", static_cast<double>(stats_.hits));
    st.set("misses", static_cast<double>(stats_.misses));
    st.set("puts", static_cast<double>(stats_.puts));
    st.set("rejected", static_cast<double>(stats_.rejected));
    st.set("evictions", static_cast<double>(stats_.evictions));
    st.set("expirations", static_cast<double>(stats_.expirations));
    st.set("erasures", static_cast<double>(stats_.erasures));
    v.set("stats", st);
    json::Value arr(json::Value::Array{});
    for (const auto& e : order_) {  // MRU first
        json::Value o(json::Value::Object{});
        o.set("key", e.key);
        o.set("value", e.value);
        o.set("weight", static_cast<double>(e.weight));
        if (e.expiresAtUs)
            o.set("expiresAtUs", static_cast<double>(*e.expiresAtUs));
        else
            o.set("expiresAtUs", json::Value(nullptr));
        o.set("pinned", e.pinned);
        arr.push(o);
    }
    v.set("entries", arr);
    return v;
}
LruCache LruCache::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "maxEntries", "maxWeight", "defaultTtlUs", "lastUs",
                   "stats", "entries"},
               "LruCache::fromJson");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core9-lru/1")
        fail("LruCache::fromJson: bad or missing format");
    LruCacheConfig cfg;
    cfg.maxEntries = static_cast<std::size_t>(countField(v, "maxEntries", "LruCache::fromJson"));
    cfg.maxWeight = countField(v, "maxWeight", "LruCache::fromJson");
    const auto* ttl = v.find("defaultTtlUs");
    if (!ttl) fail("LruCache::fromJson: missing defaultTtlUs");
    if (!ttl->isNull()) cfg.defaultTtlUs = intField(v, "defaultTtlUs", "LruCache::fromJson");
    LruCache c(cfg, intField(v, "lastUs", "LruCache::fromJson"));  // validates cfg
    const auto* st = v.find("stats");
    if (!st || !st->isObject()) fail("LruCache::fromJson: bad stats");
    strictKeys(*st, {"hits", "misses", "puts", "rejected", "evictions", "expirations",
                     "erasures"},
               "LruCache::fromJson stats");
    c.stats_.hits = countField(*st, "hits", "LruCache::fromJson");
    c.stats_.misses = countField(*st, "misses", "LruCache::fromJson");
    c.stats_.puts = countField(*st, "puts", "LruCache::fromJson");
    c.stats_.rejected = countField(*st, "rejected", "LruCache::fromJson");
    c.stats_.evictions = countField(*st, "evictions", "LruCache::fromJson");
    c.stats_.expirations = countField(*st, "expirations", "LruCache::fromJson");
    c.stats_.erasures = countField(*st, "erasures", "LruCache::fromJson");
    const auto* arr = v.find("entries");
    if (!arr || !arr->isArray()) fail("LruCache::fromJson: bad entries");
    if (arr->asArray().size() > cfg.maxEntries)
        fail("LruCache::fromJson: more entries than maxEntries");
    std::set<std::string> seen;
    for (const auto& o : arr->asArray()) {  // MRU first; append preserves order
        strictKeys(o, {"key", "value", "weight", "expiresAtUs", "pinned"},
                   "LruCache::fromJson entry");
        const auto* k = o.find("key");
        const auto* val = o.find("value");
        const auto* pinF = o.find("pinned");
        const auto* exp = o.find("expiresAtUs");
        if (!k || !k->isString() || k->asString().empty() || !val || !pinF ||
            !pinF->isBool() || !exp)
            fail("LruCache::fromJson: bad entry");
        if (!seen.insert(k->asString()).second)
            fail("LruCache::fromJson: duplicate key '" + k->asString() + "'");
        Entry e;
        e.key = k->asString();
        e.value = *val;
        e.weight = countField(o, "weight", "LruCache::fromJson");
        if (e.weight == 0) fail("LruCache::fromJson: zero weight");
        if (!exp->isNull()) e.expiresAtUs = intField(o, "expiresAtUs", "LruCache::fromJson");
        e.pinned = pinF->asBool();
        c.totalWeight_ += e.weight;
        if (c.totalWeight_ > cfg.maxWeight)
            fail("LruCache::fromJson: total weight exceeds maxWeight");
        c.order_.push_back(std::move(e));
        auto it = std::prev(c.order_.end());
        c.index_[it->key] = it;
    }
    return c;
}

}  // namespace lumen::core9
