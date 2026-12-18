#pragma once
// LUMEN core8 — deterministic token-bucket rate limiting on a caller-supplied
// virtual microsecond clock (core4 style: no wall clock, identical results
// on every platform). Substrate for DMX refresh shaping, netsync bandwidth,
// AI request budgets and surface feedback throttling. Pure logic, no I/O.
//
// Honesty rules: non-finite/non-positive costs and backwards time throw
// naming the cause; a cost above capacity can never be granted and says so
// (waitTimeUs == nullopt) instead of waiting forever; rejected acquires
// consume nothing; keyed acquire is atomic across the global + per-key
// buckets (both or neither).
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core8 {

struct TokenBucketConfig {
    double capacity = 1.0;          // max burst, in tokens
    double refillPerSecond = 1.0;   // sustained rate, tokens/second (>= 0)
};

struct TokenBucketStats {
    std::uint64_t granted = 0, rejected = 0, rejectedOversize = 0, refunds = 0;
    double grantedTokens = 0.0, refundedTokens = 0.0;
};

class TokenBucket {
public:
    // Throws on invalid config. Starts full unless initiallyFull == false.
    explicit TokenBucket(TokenBucketConfig config, std::int64_t startUs = 0,
                         bool initiallyFull = true);

    [[nodiscard]] const TokenBucketConfig& config() const { return config_; }
    [[nodiscard]] const TokenBucketStats& stats() const { return stats_; }
    [[nodiscard]] std::int64_t lastUs() const { return lastUs_; }

    // Tokens available at `nowUs` (pure: does not mutate). Backwards time
    // (nowUs < lastUs()) throws — virtual clocks never run in reverse.
    [[nodiscard]] double available(std::int64_t nowUs) const;

    // All-or-nothing acquire. False = not enough tokens (nothing consumed).
    bool tryAcquire(double cost, std::int64_t nowUs);
    // Partial acquire for bandwidth shaping: grants min(maxCost, available),
    // returns the amount actually granted (may be 0).
    double acquireUpTo(double maxCost, std::int64_t nowUs);
    // Microseconds until `cost` becomes grantable: 0 if grantable now,
    // nullopt if it never will be (cost > capacity, or refill == 0 and
    // not enough tokens banked).
    [[nodiscard]] std::optional<std::int64_t> waitTimeUs(double cost,
                                                         std::int64_t nowUs) const;
    // Return tokens (e.g. unused reservation); capped at capacity.
    // Returns the amount actually credited.
    double refund(double amount, std::int64_t nowUs);

    // Reconfigure at `nowUs`: refill under the old config first, then clamp
    // banked tokens to the new capacity. Invalid config throws, no change.
    void setConfig(TokenBucketConfig config, std::int64_t nowUs);

    [[nodiscard]] std::string explain(std::int64_t nowUs) const;

    // Strict JSON state ("lumen-core8-bucket/1"): config, banked tokens,
    // clock and stats survive save/load exactly. fromJson is atomic.
    [[nodiscard]] core::json::Value toJson() const;
    static TokenBucket fromJson(const core::json::Value& v);

private:
    TokenBucket() = default;
    static void validateConfig(TokenBucketConfig c);
    static void validateCost(double cost, const char* what);
    [[nodiscard]] long double tokensAt(std::int64_t nowUs) const;
    void refillTo(std::int64_t nowUs);  // mutating refill + clock advance

    TokenBucketConfig config_{};
    long double tokens_ = 0;
    std::int64_t lastUs_ = 0;
    TokenBucketStats stats_;
};

// Per-key buckets (per universe / client / AI feature) optionally gated by
// one global bucket. A keyed acquire succeeds only if both buckets grant,
// and consumes from both or neither.
class KeyedRateLimiter {
public:
    explicit KeyedRateLimiter(TokenBucketConfig perKey,
                              std::optional<TokenBucketConfig> global = std::nullopt,
                              std::int64_t startUs = 0);

    bool tryAcquire(const std::string& key, double cost, std::int64_t nowUs);
    // Pure dry run (creates nothing): would tryAcquire succeed?
    [[nodiscard]] bool canAcquire(const std::string& key, double cost,
                                  std::int64_t nowUs) const;
    // Max of the global and per-key waits; nullopt if either never grants.
    [[nodiscard]] std::optional<std::int64_t> waitTimeUs(const std::string& key,
                                                         double cost,
                                                         std::int64_t nowUs) const;
    // Override one key's config (created full if new, reconfigured if not).
    void setKeyConfig(const std::string& key, TokenBucketConfig config,
                      std::int64_t nowUs);
    bool removeKey(const std::string& key);  // false if it did not exist
    // Drop default-config buckets that are full again and idle for at least
    // idleUs (custom-config buckets are kept: their config is state).
    // Returns how many were pruned.
    std::size_t pruneIdle(std::int64_t nowUs, std::int64_t idleUs);

    [[nodiscard]] std::vector<std::string> keys() const;  // sorted
    [[nodiscard]] std::size_t keyCount() const { return buckets_.size(); }
    [[nodiscard]] bool hasGlobal() const { return global_.has_value(); }
    [[nodiscard]] std::optional<TokenBucketStats> keyStats(const std::string& key) const;
    [[nodiscard]] std::optional<TokenBucketStats> globalStats() const;
    [[nodiscard]] std::string explain(const std::string& key, std::int64_t nowUs) const;

private:
    struct Entry {
        TokenBucket bucket;
        bool customConfig = false;
        std::int64_t lastTouchedUs = 0;
    };
    static void validateKey(const std::string& key);
    TokenBucketConfig perKey_;
    std::optional<TokenBucket> global_;
    std::int64_t startUs_ = 0;
    std::map<std::string, Entry> buckets_;
};

}  // namespace lumen::core8
