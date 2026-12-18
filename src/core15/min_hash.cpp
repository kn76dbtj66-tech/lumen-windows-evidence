#include "lumen/core15/min_hash.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>

namespace lumen::core15 {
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
json::Value num(std::uint64_t x) {
    return json::Value(static_cast<double>(x));
}
std::uint64_t splitmix64(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ULL;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
    return x ^ (x >> 31);
}
constexpr std::uint64_t kSentinel =
    std::numeric_limits<std::uint64_t>::max();
}  // namespace

MinHash::MinHash(int hashes, std::uint64_t seed)
    : hashes_(hashes), seed_(seed) {
    if (hashes < kMinHashes || hashes > kMaxHashes)
        throw std::invalid_argument("MinHash: hashes must be 8..4096");
    signature_.assign(static_cast<std::size_t>(hashes), kSentinel);
}

MinHash MinHash::forError(double eps, std::uint64_t seed) {
    if (!std::isfinite(eps) || eps <= 0.0 || eps >= 0.5)
        throw std::invalid_argument(
            "MinHash::forError: eps must be in (0,0.5)");
    // 1/(2 sqrt(k)) <= eps  <=>  k >= 1/(4 eps^2).
    const double need = 1.0 / (4.0 * eps * eps);
    if (need > static_cast<double>(kMaxHashes))
        throw std::invalid_argument(
            "MinHash::forError: requested error below k=4096 floor "
            "(~0.0078)");
    int k = static_cast<int>(std::ceil(need));
    if (k < kMinHashes) k = kMinHashes;
    return MinHash(k, seed);
}

[[noreturn]] void MinHash::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}

double MinHash::standardErrorBound() const {
    return 0.5 / std::sqrt(static_cast<double>(hashes_));
}
double MinHash::standardErrorAt(double j) const {
    if (!std::isfinite(j) || j < 0.0 || j > 1.0)
        reject("MinHash::standardErrorAt: j must be in [0,1]");
    return std::sqrt(j * (1.0 - j) / static_cast<double>(hashes_));
}

void MinHash::addHashed(std::uint64_t base) {
    if (adds_ >= kMaxAdds)
        reject("MinHash: adds would exceed exact cap");
    for (int i = 0; i < hashes_; ++i) {
        const std::uint64_t h =
            splitmix64(base ^ splitmix64(seed_ + static_cast<std::uint64_t>(i)));
        std::uint64_t& slot = signature_[static_cast<std::size_t>(i)];
        if (h < slot) slot = h;
    }
    ++adds_;
    ++stats_.adds;
}

void MinHash::add(const std::string& key) {
    if (key.empty() || key.size() > kMaxKeyBytes)
        reject("MinHash::add: key must be 1..1024 bytes");
    std::uint64_t h = 1469598103934665603ULL ^ splitmix64(seed_);
    for (unsigned char ch : key) {
        h ^= ch;
        h *= 1099511628211ULL;
    }
    addHashed(splitmix64(h));
}
void MinHash::addHash(std::uint64_t hash) {
    addHashed(splitmix64(hash ^ splitmix64(seed_)));
}

void MinHash::checkCompatible(const MinHash& other,
                              const char* what) const {
    if (other.hashes_ != hashes_ || other.seed_ != seed_)
        reject(std::string(what) +
               ": hashes/seed mismatch (signatures are not comparable)");
}

std::size_t MinHash::matchingComponents(const MinHash& other) const {
    checkCompatible(other, "MinHash::matchingComponents");
    std::size_t match = 0;
    for (std::size_t i = 0; i < signature_.size(); ++i)
        if (signature_[i] == other.signature_[i]) ++match;
    return match;
}

std::optional<double> MinHash::estimateJaccard(
    const MinHash& other) const {
    checkCompatible(other, "MinHash::estimateJaccard");
    ++stats_.estimates;
    if (empty() && other.empty()) return std::nullopt;
    if (empty() != other.empty()) return 0.0;  // exact, not estimated
    return static_cast<double>(matchingComponents(other)) /
           static_cast<double>(hashes_);
}

MinHash MinHash::unionWith(const MinHash& other) const {
    checkCompatible(other, "MinHash::unionWith");
    if (other.adds_ > kMaxAdds - adds_)
        reject("MinHash::unionWith: adds would exceed exact cap");
    MinHash out = *this;
    for (std::size_t i = 0; i < signature_.size(); ++i)
        out.signature_[i] =
            std::min(signature_[i], other.signature_[i]);
    out.adds_ = adds_ + other.adds_;
    out.stats_.adds = stats_.adds + other.stats_.adds;
    out.stats_.estimates = stats_.estimates + other.stats_.estimates;
    out.stats_.merges = stats_.merges + other.stats_.merges + 1;
    out.stats_.cleared = stats_.cleared + other.stats_.cleared;
    out.stats_.rejected = stats_.rejected + other.stats_.rejected;
    return out;
}

void MinHash::merge(const MinHash& other) {
    // unionWith validates and stages; assignment commits atomically
    // (self-merge doubles adds, like re-adding the same stream).
    *this = unionWith(other);
}

void MinHash::clear() {
    std::fill(signature_.begin(), signature_.end(), kSentinel);
    adds_ = 0;
    ++stats_.cleared;
}

std::string MinHash::explain() const {
    return "MinHash k=" + std::to_string(hashes_) + ": adds=" +
           std::to_string(adds_) +
           (empty() ? " (empty: Jaccard vs another empty set is "
                      "undefined, vs non-empty exactly 0)"
                    : "") +
           ", Jaccard estimate standard error <= " +
           std::to_string(static_cast<int>(
               std::llround(standardErrorBound() * 10000.0))) +
           "/10000 (estimate, not exact similarity); members cannot "
           "be enumerated or removed.";
}

core::json::Value MinHash::toJson() const {
    json::Value::Array hi, lo;
    for (auto c : signature_) {
        hi.push_back(num(c >> 32));
        lo.push_back(num(c & 0xFFFFFFFFULL));
    }
    return json::Value(json::Value::Object{
        {"format", json::Value("lumen-core15-minhash/1")},
        {"hashes", num(static_cast<std::uint64_t>(hashes_))},
        {"seedHi", num(seed_ >> 32)},
        {"seedLo", num(seed_ & 0xFFFFFFFFULL)},
        {"adds", num(adds_)},
        {"sigHi", json::Value(std::move(hi))},
        {"sigLo", json::Value(std::move(lo))},
        {"stats", json::Value(json::Value::Object{
                      {"adds", num(stats_.adds)},
                      {"estimates", num(stats_.estimates)},
                      {"merges", num(stats_.merges)},
                      {"cleared", num(stats_.cleared)},
                      {"rejected", num(stats_.rejected)},
                  })},
    });
}

MinHash MinHash::fromJson(const core::json::Value& v) {
    constexpr const char* kWhat = "MinHash::fromJson";
    strictKeys(v,
               {"format", "hashes", "seedHi", "seedLo", "adds", "sigHi",
                "sigLo", "stats"},
               kWhat);
    const auto* format = v.find("format");
    if (!format || format->asString() != "lumen-core15-minhash/1")
        throw std::invalid_argument(std::string(kWhat) + ": bad format");
    const std::uint64_t seedHi = countField(v, "seedHi", kWhat);
    const std::uint64_t seedLo = countField(v, "seedLo", kWhat);
    if (seedHi > 0xFFFFFFFFULL || seedLo > 0xFFFFFFFFULL)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": seed half > 32bit");
    const std::uint64_t k = countField(v, "hashes", kWhat);
    if (k > 100000)
        throw std::invalid_argument(std::string(kWhat) + ": bad hashes");
    MinHash out(static_cast<int>(k), (seedHi << 32) | seedLo);
    const std::uint64_t adds = countField(v, "adds", kWhat);
    if (adds > kMaxAdds)
        throw std::invalid_argument(std::string(kWhat) + ": adds over cap");
    const auto* hi = v.find("sigHi");
    const auto* lo = v.find("sigLo");
    if (!hi || !hi->isArray() || hi->asArray().size() != out.signature_.size() ||
        !lo || !lo->isArray() || lo->asArray().size() != out.signature_.size())
        throw std::invalid_argument(std::string(kWhat) +
                                    ": signature size mismatch");
    auto half = [&](const json::Value& x) -> std::uint64_t {
        if (!x.isNumber() || !std::isfinite(x.asNumber()) ||
            std::floor(x.asNumber()) != x.asNumber() || x.asNumber() < 0 ||
            x.asNumber() > 4294967295.0)
            throw std::invalid_argument(std::string(kWhat) +
                                        ": signature half out of range");
        return static_cast<std::uint64_t>(x.asNumber());
    };
    bool allSentinel = true;
    for (std::size_t i = 0; i < out.signature_.size(); ++i) {
        out.signature_[i] = (half(hi->asArray()[i]) << 32) |
                            half(lo->asArray()[i]);
        allSentinel &= out.signature_[i] == kSentinel;
    }
    // Reachable-state invariant: adds==0 iff untouched signature.
    if ((adds == 0) != allSentinel)
        throw std::invalid_argument(
            std::string(kWhat) + ": adds/signature inconsistent");
    out.adds_ = adds;
    const auto* stats = v.find("stats");
    if (!stats) throw std::invalid_argument(std::string(kWhat) + ": no stats");
    strictKeys(*stats, {"adds", "estimates", "merges", "cleared", "rejected"},
               kWhat);
    out.stats_.adds = countField(*stats, "adds", kWhat);
    out.stats_.estimates = countField(*stats, "estimates", kWhat);
    out.stats_.merges = countField(*stats, "merges", kWhat);
    out.stats_.cleared = countField(*stats, "cleared", kWhat);
    out.stats_.rejected = countField(*stats, "rejected", kWhat);
    if (out.stats_.adds < adds)
        throw std::invalid_argument(std::string(kWhat) +
                                    ": stats.adds < adds");
    return out;
}

}  // namespace lumen::core15
