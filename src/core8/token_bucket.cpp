#include "lumen/core8/token_bucket.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lumen::core8 {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument(msg); }
bool finitePositive(double v) { return std::isfinite(v) && v > 0; }
std::string num(double v) {
    // Compact human form: trim to 3 decimals without trailing zeros.
    std::string s = std::to_string(v);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}
}  // namespace

void TokenBucket::validateConfig(TokenBucketConfig c) {
    if (!finitePositive(c.capacity))
        fail("TokenBucket: capacity must be finite and > 0");
    if (!std::isfinite(c.refillPerSecond) || c.refillPerSecond < 0)
        fail("TokenBucket: refillPerSecond must be finite and >= 0");
}
void TokenBucket::validateCost(double cost, const char* what) {
    if (!finitePositive(cost))
        fail(std::string("TokenBucket::") + what + ": cost must be finite and > 0");
}

TokenBucket::TokenBucket(TokenBucketConfig config, std::int64_t startUs,
                         bool initiallyFull)
    : config_(config), lastUs_(startUs) {
    validateConfig(config);
    tokens_ = initiallyFull ? static_cast<long double>(config.capacity) : 0.0L;
}

long double TokenBucket::tokensAt(std::int64_t nowUs) const {
    if (nowUs < lastUs_)
        fail("TokenBucket: time went backwards (" + std::to_string(nowUs) + " < " +
             std::to_string(lastUs_) + ")");
    const long double elapsedSec =
        static_cast<long double>(nowUs - lastUs_) / 1'000'000.0L;
    const long double t =
        tokens_ + elapsedSec * static_cast<long double>(config_.refillPerSecond);
    return std::min(t, static_cast<long double>(config_.capacity));
}
void TokenBucket::refillTo(std::int64_t nowUs) {
    tokens_ = tokensAt(nowUs);
    lastUs_ = nowUs;
}
double TokenBucket::available(std::int64_t nowUs) const {
    return static_cast<double>(tokensAt(nowUs));
}

bool TokenBucket::tryAcquire(double cost, std::int64_t nowUs) {
    validateCost(cost, "tryAcquire");
    refillTo(nowUs);
    if (cost > config_.capacity) {
        ++stats_.rejected;
        ++stats_.rejectedOversize;
        return false;
    }
    if (tokens_ < static_cast<long double>(cost)) {
        ++stats_.rejected;
        return false;
    }
    tokens_ -= static_cast<long double>(cost);
    ++stats_.granted;
    stats_.grantedTokens += cost;
    return true;
}
double TokenBucket::acquireUpTo(double maxCost, std::int64_t nowUs) {
    validateCost(maxCost, "acquireUpTo");
    refillTo(nowUs);
    const long double grant = std::min(tokens_, static_cast<long double>(maxCost));
    tokens_ -= grant;
    if (grant > 0) {
        ++stats_.granted;
        stats_.grantedTokens += static_cast<double>(grant);
    }
    return static_cast<double>(grant);
}
std::optional<std::int64_t> TokenBucket::waitTimeUs(double cost,
                                                    std::int64_t nowUs) const {
    validateCost(cost, "waitTimeUs");
    const long double have = tokensAt(nowUs);
    if (have >= static_cast<long double>(cost)) return 0;
    if (cost > config_.capacity || config_.refillPerSecond == 0) return std::nullopt;
    const long double deficit = static_cast<long double>(cost) - have;
    const long double waitSec = deficit / static_cast<long double>(config_.refillPerSecond);
    return static_cast<std::int64_t>(std::ceil(waitSec * 1'000'000.0L));
}
double TokenBucket::refund(double amount, std::int64_t nowUs) {
    validateCost(amount, "refund");
    refillTo(nowUs);
    const long double credited =
        std::min(static_cast<long double>(amount),
                 static_cast<long double>(config_.capacity) - tokens_);
    tokens_ += credited;
    ++stats_.refunds;
    stats_.refundedTokens += static_cast<double>(credited);
    return static_cast<double>(credited);
}
void TokenBucket::setConfig(TokenBucketConfig config, std::int64_t nowUs) {
    validateConfig(config);
    refillTo(nowUs);  // settle under the old config first
    config_ = config;
    tokens_ = std::min(tokens_, static_cast<long double>(config.capacity));
}
std::string TokenBucket::explain(std::int64_t nowUs) const {
    std::string s = num(available(nowUs)) + "/" + num(config_.capacity) +
                    " tokens, refill " + num(config_.refillPerSecond) + "/s, granted " +
                    std::to_string(stats_.granted) + ", rejected " +
                    std::to_string(stats_.rejected);
    if (stats_.rejectedOversize > 0)
        s += " (" + std::to_string(stats_.rejectedOversize) + " oversize)";
    return s;
}

core::json::Value TokenBucket::toJson() const {
    using core::json::Value;
    Value v(Value::Object{});
    v.set("format", Value("lumen-core8-bucket/1"));
    v.set("capacity", Value(config_.capacity));
    v.set("refillPerSecond", Value(config_.refillPerSecond));
    v.set("tokens", Value(static_cast<double>(tokens_)));
    v.set("lastUs", Value(static_cast<double>(lastUs_)));
    v.set("granted", Value(static_cast<double>(stats_.granted)));
    v.set("rejected", Value(static_cast<double>(stats_.rejected)));
    v.set("rejectedOversize", Value(static_cast<double>(stats_.rejectedOversize)));
    v.set("refunds", Value(static_cast<double>(stats_.refunds)));
    v.set("grantedTokens", Value(stats_.grantedTokens));
    v.set("refundedTokens", Value(stats_.refundedTokens));
    return v;
}
TokenBucket TokenBucket::fromJson(const core::json::Value& v) {
    if (!v.isObject()) fail("TokenBucket::fromJson: not an object");
    static const char* kKeys[] = {"format",  "capacity", "refillPerSecond", "tokens",
                                  "lastUs",  "granted",  "rejected",        "rejectedOversize",
                                  "refunds", "grantedTokens", "refundedTokens"};
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        bool known = false;
        for (const char* kk : kKeys) known |= (k == kk);
        if (!known) fail("TokenBucket::fromJson: unknown key '" + k + "'");
    }
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core8-bucket/1")
        fail("TokenBucket::fromJson: bad or missing format");
    auto numField = [&](const char* key) -> double {
        const auto* f = v.find(key);
        if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
            fail(std::string("TokenBucket::fromJson: bad ") + key);
        return f->asNumber();
    };
    auto countField = [&](const char* key) -> std::uint64_t {
        const double d = numField(key);
        if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
            fail(std::string("TokenBucket::fromJson: bad ") + key);
        return static_cast<std::uint64_t>(d);
    };
    TokenBucket b;
    b.config_ = TokenBucketConfig{numField("capacity"), numField("refillPerSecond")};
    validateConfig(b.config_);
    const double tokens = numField("tokens");
    if (tokens < 0 || tokens > b.config_.capacity)
        fail("TokenBucket::fromJson: tokens outside [0, capacity]");
    const double lastUs = numField("lastUs");
    if (std::floor(lastUs) != lastUs || std::abs(lastUs) > 9007199254740992.0)
        fail("TokenBucket::fromJson: bad lastUs");
    b.tokens_ = tokens;
    b.lastUs_ = static_cast<std::int64_t>(lastUs);
    b.stats_.granted = countField("granted");
    b.stats_.rejected = countField("rejected");
    b.stats_.rejectedOversize = countField("rejectedOversize");
    b.stats_.refunds = countField("refunds");
    b.stats_.grantedTokens = numField("grantedTokens");
    b.stats_.refundedTokens = numField("refundedTokens");
    if (b.stats_.grantedTokens < 0 || b.stats_.refundedTokens < 0)
        fail("TokenBucket::fromJson: negative token totals");
    return b;
}

// ------------------------------------------------------------ KeyedRateLimiter
KeyedRateLimiter::KeyedRateLimiter(TokenBucketConfig perKey,
                                   std::optional<TokenBucketConfig> global,
                                   std::int64_t startUs)
    : perKey_(perKey), startUs_(startUs) {
    TokenBucket probe(perKey, startUs);  // validates
    (void)probe;
    if (global) global_.emplace(*global, startUs);
}
void KeyedRateLimiter::validateKey(const std::string& key) {
    if (key.empty()) fail("KeyedRateLimiter: empty key");
}

bool KeyedRateLimiter::canAcquire(const std::string& key, double cost,
                                  std::int64_t nowUs) const {
    validateKey(key);
    if (!finitePositive(cost)) fail("KeyedRateLimiter::canAcquire: bad cost");
    if (global_ && global_->available(nowUs) < cost) return false;
    const auto it = buckets_.find(key);
    if (it == buckets_.end()) {
        if (nowUs < startUs_) fail("KeyedRateLimiter: time went backwards");
        // A fresh bucket starts full, so capacity is the only limit.
        return cost <= perKey_.capacity;
    }
    return it->second.bucket.available(nowUs) >= cost;
}
bool KeyedRateLimiter::tryAcquire(const std::string& key, double cost,
                                  std::int64_t nowUs) {
    validateKey(key);
    if (!finitePositive(cost)) fail("KeyedRateLimiter::tryAcquire: bad cost");
    // Check both first (pure), then consume both: atomic across buckets.
    // Note: a rejected attempt still records stats on the bucket that
    // refused via the consume calls below only when it can grant... to keep
    // stats honest we route through tryAcquire on the refusing side too.
    auto it = buckets_.find(key);
    if (it == buckets_.end()) {
        Entry e{TokenBucket(perKey_, startUs_), false, nowUs};
        it = buckets_.emplace(key, std::move(e)).first;
    }
    it->second.lastTouchedUs = nowUs;
    const bool keyOk = it->second.bucket.available(nowUs) >= cost &&
                       cost <= it->second.bucket.config().capacity;
    const bool globalOk = !global_ || (global_->available(nowUs) >= cost &&
                                       cost <= global_->config().capacity);
    if (!keyOk || !globalOk) {
        // Record the rejection on the refusing bucket(s) without consuming
        // from the other: tryAcquire on a bucket that cannot grant only
        // bumps its rejected counters.
        if (!keyOk) (void)it->second.bucket.tryAcquire(cost, nowUs);
        if (!globalOk) (void)global_->tryAcquire(cost, nowUs);
        return false;
    }
    const bool a = it->second.bucket.tryAcquire(cost, nowUs);
    const bool b = !global_ || global_->tryAcquire(cost, nowUs);
    return a && b;  // both pre-checked: cannot partially fail
}
std::optional<std::int64_t> KeyedRateLimiter::waitTimeUs(const std::string& key,
                                                         double cost,
                                                         std::int64_t nowUs) const {
    validateKey(key);
    if (!finitePositive(cost)) fail("KeyedRateLimiter::waitTimeUs: bad cost");
    std::optional<std::int64_t> wait = 0;
    const auto it = buckets_.find(key);
    if (it != buckets_.end()) {
        wait = it->second.bucket.waitTimeUs(cost, nowUs);
    } else if (nowUs < startUs_) {
        fail("KeyedRateLimiter: time went backwards");
    } else if (cost > perKey_.capacity) {
        wait = std::nullopt;
    }
    if (!wait) return std::nullopt;
    if (global_) {
        const auto g = global_->waitTimeUs(cost, nowUs);
        if (!g) return std::nullopt;
        wait = std::max(*wait, *g);
    }
    return wait;
}
void KeyedRateLimiter::setKeyConfig(const std::string& key, TokenBucketConfig config,
                                    std::int64_t nowUs) {
    validateKey(key);
    auto it = buckets_.find(key);
    if (it == buckets_.end()) {
        Entry e{TokenBucket(config, nowUs), true, nowUs};
        buckets_.emplace(key, std::move(e));
    } else {
        it->second.bucket.setConfig(config, nowUs);
        it->second.customConfig = true;
        it->second.lastTouchedUs = nowUs;
    }
}
bool KeyedRateLimiter::removeKey(const std::string& key) {
    validateKey(key);
    return buckets_.erase(key) > 0;
}
std::size_t KeyedRateLimiter::pruneIdle(std::int64_t nowUs, std::int64_t idleUs) {
    if (idleUs < 0) fail("KeyedRateLimiter::pruneIdle: idleUs < 0");
    std::size_t pruned = 0;
    for (auto it = buckets_.begin(); it != buckets_.end();) {
        const Entry& e = it->second;
        const bool idle = nowUs - e.lastTouchedUs >= idleUs;
        const bool full = e.bucket.available(nowUs) >= e.bucket.config().capacity;
        if (!e.customConfig && idle && full) {
            it = buckets_.erase(it);
            ++pruned;
        } else {
            ++it;
        }
    }
    return pruned;
}
std::vector<std::string> KeyedRateLimiter::keys() const {
    std::vector<std::string> out;
    out.reserve(buckets_.size());
    for (const auto& [k, e] : buckets_) {
        (void)e;
        out.push_back(k);
    }
    return out;
}
std::optional<TokenBucketStats> KeyedRateLimiter::keyStats(const std::string& key) const {
    validateKey(key);
    const auto it = buckets_.find(key);
    if (it == buckets_.end()) return std::nullopt;
    return it->second.bucket.stats();
}
std::optional<TokenBucketStats> KeyedRateLimiter::globalStats() const {
    if (!global_) return std::nullopt;
    return global_->stats();
}
std::string KeyedRateLimiter::explain(const std::string& key, std::int64_t nowUs) const {
    validateKey(key);
    const auto it = buckets_.find(key);
    std::string s = key + ": ";
    s += (it == buckets_.end())
             ? "fresh bucket " + num(perKey_.capacity) + "/" + num(perKey_.capacity) +
                   " tokens"
             : it->second.bucket.explain(nowUs);
    if (global_) s += "; global " + global_->explain(nowUs);
    return s;
}

}  // namespace lumen::core8
