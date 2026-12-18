#include "lumen/core16/quantile_sketch.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <set>
#include <stdexcept>

namespace lumen::core16 {
namespace {
namespace json = core::json;
constexpr double kPi = 3.14159265358979323846;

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
double finiteField(const json::Value& v, const char* key, const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return f->asNumber();
}
json::Value num(std::uint64_t x) { return json::Value(static_cast<double>(x)); }
}  // namespace

QuantileSketch::QuantileSketch(int delta) : delta_(delta) {
    if (delta < kMinDelta || delta > kMaxDelta)
        throw std::invalid_argument("QuantileSketch: delta must be 20..1000");
}

[[noreturn]] void QuantileSketch::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument(msg);
}

double QuantileSketch::scaleK(double q) const {
    q = std::clamp(q, 0.0, 1.0);
    return static_cast<double>(delta_) / (2.0 * kPi) *
           std::asin(2.0 * q - 1.0);
}

void QuantileSketch::compress() const {
    if (!dirty_) return;
    dirty_ = false;
    if (centroids_.size() <= 1) return;
    std::sort(centroids_.begin(), centroids_.end(),
              [](const Centroid& a, const Centroid& b) {
                  return a.mean < b.mean;
              });
    // Only pay the merge pass once the buffer is meaningfully over
    // the steady-state centroid budget; below it, keeping every
    // point is both exact-er and cheaper.
    if (centroids_.size() <= static_cast<std::size_t>(2 * delta_)) return;
    ++stats_.compressions;
    std::vector<Centroid> merged;
    merged.reserve(centroids_.size());
    std::uint64_t cumBefore = 0;  // weight before current cluster
    Centroid cluster = centroids_.front();
    for (std::size_t i = 1; i < centroids_.size(); ++i) {
        const Centroid& next = centroids_[i];
        const double q0 = static_cast<double>(cumBefore) /
                          static_cast<double>(totalWeight_);
        const double q2 = static_cast<double>(cumBefore + cluster.weight +
                                              next.weight) /
                          static_cast<double>(totalWeight_);
        if (scaleK(q2) - scaleK(q0) <= 1.0) {
            const long double w = static_cast<long double>(cluster.weight) +
                                  static_cast<long double>(next.weight);
            cluster.mean = static_cast<double>(
                (static_cast<long double>(cluster.mean) * cluster.weight +
                 static_cast<long double>(next.mean) * next.weight) /
                w);
            cluster.weight += next.weight;
        } else {
            merged.push_back(cluster);
            cumBefore += cluster.weight;
            cluster = next;
        }
    }
    merged.push_back(cluster);
    centroids_ = std::move(merged);
}

std::size_t QuantileSketch::centroidCount() const {
    compress();
    return centroids_.size();
}
std::optional<double> QuantileSketch::min() const {
    if (empty()) return std::nullopt;
    return min_;
}
std::optional<double> QuantileSketch::max() const {
    if (empty()) return std::nullopt;
    return max_;
}
std::optional<double> QuantileSketch::mean() const {
    if (empty()) return std::nullopt;
    return static_cast<double>(sum_ / static_cast<long double>(totalWeight_));
}
std::vector<std::pair<double, std::uint64_t>> QuantileSketch::centroids()
    const {
    compress();
    std::vector<std::pair<double, std::uint64_t>> out;
    out.reserve(centroids_.size());
    for (const auto& c : centroids_) out.emplace_back(c.mean, c.weight);
    return out;
}

void QuantileSketch::add(double value) { addWeighted(value, 1); }

void QuantileSketch::addWeighted(double value, std::uint64_t weight) {
    if (!std::isfinite(value) || std::abs(value) > kMaxAbsValue)
        reject("QuantileSketch: value must be finite, |v| <= 1e15");
    if (weight == 0 || weight > kMaxWeightPerAdd)
        reject("QuantileSketch: weight must be 1..1000000");
    if (weight > kMaxTotalWeight - totalWeight_)
        reject("QuantileSketch: total weight cap reached");
    if (empty()) {
        min_ = max_ = value;
    } else {
        min_ = std::min(min_, value);
        max_ = std::max(max_, value);
    }
    centroids_.push_back({value, weight});
    dirty_ = true;
    totalWeight_ += weight;
    sum_ += static_cast<long double>(value) * static_cast<long double>(weight);
    ++stats_.adds;
    if (centroids_.size() > static_cast<std::size_t>(8 * delta_)) compress();
}

void QuantileSketch::merge(const QuantileSketch& other) {
    if (other.totalWeight_ > kMaxTotalWeight - totalWeight_)
        reject("QuantileSketch: merge exceeds total weight cap");
    ++stats_.merges;
    if (other.empty()) return;
    other.compress();
    // Copy first: self-merge must double the sketch, not corrupt it.
    const std::vector<Centroid> incoming = other.centroids_;
    const std::uint64_t incomingWeight = other.totalWeight_;
    const long double incomingSum = other.sum_;
    const double incomingMin = other.min_, incomingMax = other.max_;
    if (empty()) {
        min_ = incomingMin;
        max_ = incomingMax;
    } else {
        min_ = std::min(min_, incomingMin);
        max_ = std::max(max_, incomingMax);
    }
    centroids_.insert(centroids_.end(), incoming.begin(), incoming.end());
    dirty_ = true;
    totalWeight_ += incomingWeight;
    sum_ += incomingSum;
    compress();
}

void QuantileSketch::clear() {
    centroids_.clear();
    dirty_ = false;
    totalWeight_ = 0;
    sum_ = 0.0L;
    min_ = max_ = 0.0;
    ++stats_.cleared;
}

std::optional<double> QuantileSketch::quantile(double q) const {
    if (!std::isfinite(q) || q < 0.0 || q > 1.0)
        reject("QuantileSketch: q must be in [0,1]");
    if (empty()) return std::nullopt;
    if (q == 0.0) return min_;
    if (q == 1.0) return max_;
    compress();
    // Piecewise-linear through (0,min), each centroid at its
    // cumulative midpoint, and (totalWeight,max).
    const double target = q * static_cast<double>(totalWeight_);
    double prevX = 0.0, prevY = min_;
    std::uint64_t cum = 0;
    for (const auto& c : centroids_) {
        const double midX =
            static_cast<double>(cum) + static_cast<double>(c.weight) / 2.0;
        if (target <= midX) {
            if (midX == prevX) return c.mean;
            const double t = (target - prevX) / (midX - prevX);
            return prevY + t * (c.mean - prevY);
        }
        prevX = midX;
        prevY = c.mean;
        cum += c.weight;
    }
    const double total = static_cast<double>(totalWeight_);
    if (total == prevX) return max_;
    const double t = (target - prevX) / (total - prevX);
    return prevY + t * (max_ - prevY);
}

std::optional<double> QuantileSketch::cdf(double value) const {
    if (!std::isfinite(value) || std::abs(value) > kMaxAbsValue)
        reject("QuantileSketch: cdf value must be finite, |v| <= 1e15");
    if (empty()) return std::nullopt;
    if (value < min_) return 0.0;
    if (value >= max_) return 1.0;
    compress();
    const double total = static_cast<double>(totalWeight_);
    double prevY = min_, prevF = 0.0;
    std::uint64_t cum = 0;
    for (const auto& c : centroids_) {
        const double midF =
            (static_cast<double>(cum) + static_cast<double>(c.weight) / 2.0) /
            total;
        if (value <= c.mean) {
            if (c.mean == prevY) return midF;
            const double t = (value - prevY) / (c.mean - prevY);
            return prevF + t * (midF - prevF);
        }
        prevY = c.mean;
        prevF = midF;
        cum += c.weight;
    }
    if (max_ == prevY) return 1.0;
    const double t = (value - prevY) / (max_ - prevY);
    return prevF + t * (1.0 - prevF);
}

std::string QuantileSketch::explain() const {
    compress();
    return "Centroid quantile sketch (delta " + std::to_string(delta_) +
           ", " + std::to_string(centroids_.size()) + " centroids, weight " +
           std::to_string(totalWeight_) +
           "): quantile/cdf are estimates, denser in the tails; "
           "min/max/totalWeight are exact.";
}

core::json::Value QuantileSketch::toJson() const {
    compress();
    json::Value::Array cents;
    for (const auto& c : centroids_) {
        cents.push_back(json::Value(json::Value::Object{
            {"mean", json::Value(c.mean)},
            {"weight", num(c.weight)},
        }));
    }
    const double mn = empty() ? 0.0 : min_;
    const double mx = empty() ? 0.0 : max_;
    return json::Value(json::Value::Object{
        {"format", json::Value("lumen-core16-quantile/1")},
        {"delta", json::Value(delta_)},
        {"totalWeight", num(totalWeight_)},
        {"sum", json::Value(static_cast<double>(sum_))},
        {"min", json::Value(mn)},
        {"max", json::Value(mx)},
        {"centroids", json::Value(std::move(cents))},
        {"stats", json::Value(json::Value::Object{
                      {"adds", num(stats_.adds)},
                      {"merges", num(stats_.merges)},
                      {"compressions", num(stats_.compressions)},
                      {"cleared", num(stats_.cleared)},
                      {"rejected", num(stats_.rejected)},
                  })},
    });
}

QuantileSketch QuantileSketch::fromJson(const core::json::Value& v) {
    strictKeys(v,
               {"format", "delta", "totalWeight", "sum", "min", "max",
                "centroids", "stats"},
               "quantile");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() ||
        fmt->asString() != "lumen-core16-quantile/1")
        throw std::invalid_argument("quantile: bad format");
    const std::uint64_t delta = countField(v, "delta", "quantile");
    if (delta < static_cast<std::uint64_t>(kMinDelta) ||
        delta > static_cast<std::uint64_t>(kMaxDelta))
        throw std::invalid_argument("quantile: delta out of range");
    QuantileSketch sketch(static_cast<int>(delta));
    sketch.totalWeight_ = countField(v, "totalWeight", "quantile");
    if (sketch.totalWeight_ > kMaxTotalWeight)
        throw std::invalid_argument("quantile: totalWeight over cap");
    const double sum = finiteField(v, "sum", "quantile");
    const double mn = finiteField(v, "min", "quantile");
    const double mx = finiteField(v, "max", "quantile");
    const auto* cents = v.find("centroids");
    if (!cents || !cents->isArray())
        throw std::invalid_argument("quantile: bad centroids");
    std::uint64_t weightSum = 0;
    double prevMean = -std::numeric_limits<double>::infinity();
    long double centroidSum = 0.0L;
    for (const auto& cv : cents->asArray()) {
        strictKeys(cv, {"mean", "weight"}, "quantile.centroid");
        const double mean = finiteField(cv, "mean", "quantile.centroid");
        if (std::abs(mean) > kMaxAbsValue)
            throw std::invalid_argument("quantile: centroid mean absurd");
        if (mean < prevMean)
            throw std::invalid_argument("quantile: centroids not sorted");
        prevMean = mean;
        const std::uint64_t w = countField(cv, "weight", "quantile.centroid");
        if (w == 0) throw std::invalid_argument("quantile: zero centroid weight");
        weightSum += w;
        if (weightSum > kMaxTotalWeight)
            throw std::invalid_argument("quantile: centroid weights over cap");
        centroidSum += static_cast<long double>(mean) *
                       static_cast<long double>(w);
        sketch.centroids_.push_back({mean, w});
    }
    if (weightSum != sketch.totalWeight_)
        throw std::invalid_argument("quantile: weights != totalWeight");
    if (sketch.empty()) {
        if (!sketch.centroids_.empty() || sum != 0.0 || mn != 0.0 || mx != 0.0)
            throw std::invalid_argument("quantile: empty sketch not clean");
    } else {
        if (sketch.centroids_.empty() || mn > mx ||
            std::abs(mn) > kMaxAbsValue || std::abs(mx) > kMaxAbsValue ||
            mn > sketch.centroids_.front().mean ||
            mx < sketch.centroids_.back().mean)
            throw std::invalid_argument("quantile: min/max inconsistent");
        // Sum must agree with centroids up to double persistence.
        const long double tol =
            1e-6L + 1e-9L * std::abs(centroidSum);
        if (std::abs(static_cast<long double>(sum) - centroidSum) > tol)
            throw std::invalid_argument("quantile: sum inconsistent");
    }
    sketch.sum_ = static_cast<long double>(sum);
    sketch.min_ = mn;
    sketch.max_ = mx;
    sketch.dirty_ = false;
    const auto* stats = v.find("stats");
    if (!stats) throw std::invalid_argument("quantile: missing stats");
    strictKeys(*stats, {"adds", "merges", "compressions", "cleared", "rejected"},
               "quantile.stats");
    sketch.stats_.adds = countField(*stats, "adds", "quantile.stats");
    sketch.stats_.merges = countField(*stats, "merges", "quantile.stats");
    sketch.stats_.compressions =
        countField(*stats, "compressions", "quantile.stats");
    sketch.stats_.cleared = countField(*stats, "cleared", "quantile.stats");
    sketch.stats_.rejected = countField(*stats, "rejected", "quantile.stats");
    // Adds survive clear()/merge() accounting loosely (a merged-in
    // sketch's adds are not folded in), so only the empty-side
    // direction is an identity: no adds and no merges => empty.
    if (sketch.stats_.adds == 0 && sketch.stats_.merges == 0 &&
        !sketch.empty())
        throw std::invalid_argument("quantile: data without adds/merges");
    return sketch;
}

}  // namespace lumen::core16
