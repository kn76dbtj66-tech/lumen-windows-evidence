#pragma once
// LUMEN core9 — bounded weighted LRU cache with virtual-clock TTL and
// pinning, for fixture thumbnails, compiled expressions and AI results.
// Values are core JSON. Pure logic, no I/O, no wall clock (caller supplies
// virtual microseconds, core4 style), no physical output (demo mode).
//
// Honesty rules: an entry heavier than the whole cache is rejected by
// name, never stored by evicting everything; if pinned entries leave no
// room the put is rejected atomically (a replaced entry keeps its old
// value); expiry is counted and reported, never silent; backwards time
// throws. peek() never disturbs recency — only get()/put() do.
#include <cstddef>
#include <cstdint>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core9 {

struct LruCacheConfig {
    std::size_t maxEntries = 128;   // > 0
    std::uint64_t maxWeight = 1024; // > 0, sum of entry weights
    std::optional<std::int64_t> defaultTtlUs;  // > 0 when set
};

enum class PutResult { Stored, RejectedOversize, RejectedPinned };

struct LruCacheStats {
    std::uint64_t hits = 0, misses = 0, puts = 0, rejected = 0;
    std::uint64_t evictions = 0, expirations = 0, erasures = 0;
};

class LruCache {
public:
    explicit LruCache(LruCacheConfig config, std::int64_t startUs = 0);

    // Insert/replace. weight > 0. ttlUs: nullopt = config default,
    // explicit value must be > 0; use putNoExpiry for a permanent entry
    // when a default TTL is configured. Replacing keeps the pin state.
    PutResult put(const std::string& key, core::json::Value value,
                  std::int64_t nowUs, std::uint64_t weight = 1,
                  std::optional<std::int64_t> ttlUs = std::nullopt);
    PutResult putNoExpiry(const std::string& key, core::json::Value value,
                          std::int64_t nowUs, std::uint64_t weight = 1);

    // get touches recency and records hit/miss; peek does neither (but an
    // expired entry is still purged+counted by both).
    std::optional<core::json::Value> get(const std::string& key, std::int64_t nowUs);
    std::optional<core::json::Value> peek(const std::string& key, std::int64_t nowUs);
    bool contains(const std::string& key, std::int64_t nowUs);
    bool erase(const std::string& key, std::int64_t nowUs);  // false if absent/expired
    void clear(std::int64_t nowUs);
    // Purge all expired entries; returns how many. Called implicitly by
    // put() before eviction is considered (expired space is free space).
    std::size_t purgeExpired(std::int64_t nowUs);

    // Pinned entries are never evicted (they can still expire / be erased).
    bool pin(const std::string& key, std::int64_t nowUs);
    bool unpin(const std::string& key, std::int64_t nowUs);
    [[nodiscard]] bool isPinned(const std::string& key) const;  // no clock, no purge

    // Shrink/grow limits at nowUs, evicting LRU unpinned entries as needed.
    // Refused (false, nothing changed) when pinned entries alone exceed
    // the new limits.
    bool resize(std::size_t maxEntries, std::uint64_t maxWeight, std::int64_t nowUs);

    [[nodiscard]] const LruCacheConfig& config() const { return config_; }
    [[nodiscard]] const LruCacheStats& stats() const { return stats_; }
    [[nodiscard]] std::size_t size() const { return order_.size(); }
    [[nodiscard]] std::uint64_t totalWeight() const { return totalWeight_; }
    [[nodiscard]] std::int64_t lastUs() const { return lastUs_; }
    [[nodiscard]] std::optional<double> hitRate() const;  // nullopt: no lookups
    [[nodiscard]] std::vector<std::string> keysMruFirst() const;
    [[nodiscard]] std::string explain(std::int64_t nowUs);  // purges expired first

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core9-lru/1
    static LruCache fromJson(const core::json::Value& v);  // strict, atomic

private:
    struct Entry {
        std::string key;
        core::json::Value value;
        std::uint64_t weight = 1;
        std::optional<std::int64_t> expiresAtUs;
        bool pinned = false;
    };
    LruCache() = default;
    void checkClock(std::int64_t nowUs);
    static void validateConfig(const LruCacheConfig& c);
    static void validateKey(const std::string& key);
    bool expired(const Entry& e, std::int64_t nowUs) const {
        return e.expiresAtUs && nowUs >= *e.expiresAtUs;
    }
    void removeIt(std::list<Entry>::iterator it);
    PutResult putImpl(const std::string& key, core::json::Value value,
                      std::int64_t nowUs, std::uint64_t weight,
                      std::optional<std::int64_t> expiresAtUs);

    LruCacheConfig config_{};
    std::list<Entry> order_;  // front = MRU, back = LRU
    std::unordered_map<std::string, std::list<Entry>::iterator> index_;
    std::uint64_t totalWeight_ = 0;
    std::int64_t lastUs_ = 0;
    LruCacheStats stats_;
};

}  // namespace lumen::core9
