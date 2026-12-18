#include "lumen/core9/stats_window.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace lumen::core9 {
namespace {
[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument(msg); }
void finite(double x, const char* what) {
    if (!std::isfinite(x)) fail(std::string(what) + ": non-finite sample");
}
std::string num(double v) {
    std::string s = std::to_string(v);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}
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
void checkFormat(const json::Value& v, const char* fmt, const char* what) {
    const auto* f = v.find("format");
    if (!f || !f->isString() || f->asString() != fmt)
        fail(std::string(what) + ": bad or missing format");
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
}  // namespace

// ------------------------------------------------------------ RunningStats
RunningStats::RunningStats(double ewmaAlpha) : alpha_(ewmaAlpha) {
    if (!std::isfinite(ewmaAlpha) || ewmaAlpha <= 0 || ewmaAlpha > 1)
        fail("RunningStats: ewmaAlpha must be in (0,1]");
}
void RunningStats::add(double x) {
    finite(x, "RunningStats::add");
    ++count_;
    const double delta = x - mean_;
    mean_ += delta / static_cast<double>(count_);
    m2_ += delta * (x - mean_);
    sum_ += x;
    if (count_ == 1) {
        min_ = max_ = ewma_ = x;
    } else {
        min_ = std::min(min_, x);
        max_ = std::max(max_, x);
        ewma_ += alpha_ * (x - ewma_);
    }
    last_ = x;
}
void RunningStats::addAll(const std::vector<double>& xs) {
    for (double x : xs) finite(x, "RunningStats::addAll");  // atomic
    for (double x : xs) add(x);
}
void RunningStats::reset() {
    count_ = 0;
    mean_ = m2_ = sum_ = min_ = max_ = last_ = ewma_ = 0;
}
void RunningStats::merge(const RunningStats& o) {
    if (o.alpha_ != alpha_) fail("RunningStats::merge: ewmaAlpha mismatch");
    if (o.empty()) return;
    if (empty()) {
        *this = o;
        return;
    }
    const double na = static_cast<double>(count_), nb = static_cast<double>(o.count_);
    const double delta = o.mean_ - mean_;
    mean_ += delta * nb / (na + nb);
    m2_ += o.m2_ + delta * delta * na * nb / (na + nb);
    count_ += o.count_;
    sum_ += o.sum_;
    min_ = std::min(min_, o.min_);
    max_ = std::max(max_, o.max_);
    last_ = o.last_;
    ewma_ = o.ewma_;  // documented: EWMA has no exact merge
}
std::optional<double> RunningStats::mean() const {
    return empty() ? std::nullopt : std::optional<double>(mean_);
}
std::optional<double> RunningStats::variance() const {
    if (empty()) return std::nullopt;
    return std::max(0.0, m2_) / static_cast<double>(count_);
}
std::optional<double> RunningStats::sampleVariance() const {
    if (count_ < 2) return std::nullopt;
    return std::max(0.0, m2_) / static_cast<double>(count_ - 1);
}
std::optional<double> RunningStats::stddev() const {
    auto v = variance();
    return v ? std::optional<double>(std::sqrt(*v)) : std::nullopt;
}
std::optional<double> RunningStats::min() const {
    return empty() ? std::nullopt : std::optional<double>(min_);
}
std::optional<double> RunningStats::max() const {
    return empty() ? std::nullopt : std::optional<double>(max_);
}
std::optional<double> RunningStats::last() const {
    return empty() ? std::nullopt : std::optional<double>(last_);
}
std::optional<double> RunningStats::ewma() const {
    return empty() ? std::nullopt : std::optional<double>(ewma_);
}
std::optional<double> RunningStats::range() const {
    return empty() ? std::nullopt : std::optional<double>(max_ - min_);
}
std::optional<double> RunningStats::zScore(double x) const {
    finite(x, "RunningStats::zScore");
    auto sd = stddev();
    if (!sd || *sd == 0) return std::nullopt;
    return (x - mean_) / *sd;
}
std::string RunningStats::explain() const {
    if (empty()) return "no samples";
    return std::to_string(count_) + " samples, mean " + num(mean_) + ", stddev " +
           num(*stddev()) + ", min " + num(min_) + ", max " + num(max_) + ", ewma " +
           num(ewma_) + ", last " + num(last_);
}
core::json::Value RunningStats::toJson() const {
    json::Value v(json::Value::Object{});
    v.set("format", "lumen-core9-running/1");
    v.set("alpha", alpha_);
    v.set("count", static_cast<double>(count_));
    v.set("mean", mean_);
    v.set("m2", m2_);
    v.set("sum", sum_);
    v.set("min", min_);
    v.set("max", max_);
    v.set("last", last_);
    v.set("ewma", ewma_);
    return v;
}
RunningStats RunningStats::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "alpha", "count", "mean", "m2", "sum", "min", "max",
                   "last", "ewma"},
               "RunningStats::fromJson");
    checkFormat(v, "lumen-core9-running/1", "RunningStats::fromJson");
    RunningStats r(numField(v, "alpha", "RunningStats::fromJson"));  // validates alpha
    r.count_ = countField(v, "count", "RunningStats::fromJson");
    r.mean_ = numField(v, "mean", "RunningStats::fromJson");
    r.m2_ = numField(v, "m2", "RunningStats::fromJson");
    r.sum_ = numField(v, "sum", "RunningStats::fromJson");
    r.min_ = numField(v, "min", "RunningStats::fromJson");
    r.max_ = numField(v, "max", "RunningStats::fromJson");
    r.last_ = numField(v, "last", "RunningStats::fromJson");
    r.ewma_ = numField(v, "ewma", "RunningStats::fromJson");
    if (r.m2_ < 0) fail("RunningStats::fromJson: negative m2");
    if (r.count_ > 0 && r.min_ > r.max_) fail("RunningStats::fromJson: min > max");
    if (r.count_ == 0 && (r.mean_ != 0 || r.m2_ != 0 || r.sum_ != 0))
        fail("RunningStats::fromJson: empty stats with non-zero moments");
    return r;
}

// ------------------------------------------------------- SlidingWindowStats
SlidingWindowStats::SlidingWindowStats(std::size_t capacity) : capacity_(capacity) {
    if (capacity == 0 || capacity > kMaxCapacity)
        fail("SlidingWindowStats: capacity must be in [1, 1000000]");
}
std::optional<double> SlidingWindowStats::add(double x) {
    finite(x, "SlidingWindowStats::add");
    std::optional<double> evicted;
    if (full()) {
        evicted = values_.front();
        values_.pop_front();
        ++evicted_;
    }
    values_.push_back(x);
    ++total_;
    return evicted;
}
std::vector<double> SlidingWindowStats::values() const {
    return {values_.begin(), values_.end()};
}
void SlidingWindowStats::clear() {
    values_.clear();
    total_ = evicted_ = 0;
}
std::optional<double> SlidingWindowStats::mean() const {
    if (values_.empty()) return std::nullopt;
    return std::accumulate(values_.begin(), values_.end(), 0.0) /
           static_cast<double>(values_.size());
}
std::optional<double> SlidingWindowStats::variance() const {
    auto m = mean();
    if (!m) return std::nullopt;
    double acc = 0;
    for (double x : values_) acc += (x - *m) * (x - *m);
    return acc / static_cast<double>(values_.size());
}
std::optional<double> SlidingWindowStats::stddev() const {
    auto v = variance();
    return v ? std::optional<double>(std::sqrt(*v)) : std::nullopt;
}
std::optional<double> SlidingWindowStats::min() const {
    if (values_.empty()) return std::nullopt;
    return *std::min_element(values_.begin(), values_.end());
}
std::optional<double> SlidingWindowStats::max() const {
    if (values_.empty()) return std::nullopt;
    return *std::max_element(values_.begin(), values_.end());
}
std::optional<double> SlidingWindowStats::percentile(double p) const {
    if (!std::isfinite(p) || p < 0 || p > 100)
        fail("SlidingWindowStats::percentile: p must be in [0,100]");
    if (values_.empty()) return std::nullopt;
    std::vector<double> s(values_.begin(), values_.end());
    std::sort(s.begin(), s.end());
    const double rank = (p / 100.0) * static_cast<double>(s.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(rank));
    const auto hi = static_cast<std::size_t>(std::ceil(rank));
    if (lo == hi) return s[lo];
    return s[lo] + (rank - static_cast<double>(lo)) * (s[hi] - s[lo]);
}
std::optional<double> SlidingWindowStats::trimmedMean(double fraction) const {
    if (!std::isfinite(fraction) || fraction < 0 || fraction >= 0.5)
        fail("SlidingWindowStats::trimmedMean: fraction must be in [0,0.5)");
    if (values_.empty()) return std::nullopt;
    std::vector<double> s(values_.begin(), values_.end());
    std::sort(s.begin(), s.end());
    const auto drop = static_cast<std::size_t>(fraction * static_cast<double>(s.size()));
    double acc = 0;
    for (std::size_t i = drop; i + drop < s.size(); ++i) acc += s[i];
    return acc / static_cast<double>(s.size() - 2 * drop);
}
std::size_t SlidingWindowStats::countAbove(double t) const {
    finite(t, "SlidingWindowStats::countAbove");
    return static_cast<std::size_t>(
        std::count_if(values_.begin(), values_.end(), [&](double x) { return x > t; }));
}
std::size_t SlidingWindowStats::countBelow(double t) const {
    finite(t, "SlidingWindowStats::countBelow");
    return static_cast<std::size_t>(
        std::count_if(values_.begin(), values_.end(), [&](double x) { return x < t; }));
}
std::optional<double> SlidingWindowStats::fractionAbove(double t) const {
    if (values_.empty()) {
        finite(t, "SlidingWindowStats::fractionAbove");
        return std::nullopt;
    }
    return static_cast<double>(countAbove(t)) / static_cast<double>(values_.size());
}
std::string SlidingWindowStats::explain() const {
    if (values_.empty()) return "empty window (capacity " + std::to_string(capacity_) + ")";
    return std::to_string(values_.size()) + "/" + std::to_string(capacity_) +
           " samples, mean " + num(*mean()) + ", p50 " + num(*median()) + ", p95 " +
           num(*percentile(95)) + ", min " + num(*min()) + ", max " + num(*max()) +
           ", evicted " + std::to_string(evicted_);
}
core::json::Value SlidingWindowStats::toJson() const {
    json::Value v(json::Value::Object{});
    v.set("format", "lumen-core9-window/1");
    v.set("capacity", static_cast<double>(capacity_));
    v.set("totalAdded", static_cast<double>(total_));
    v.set("totalEvicted", static_cast<double>(evicted_));
    json::Value arr(json::Value::Array{});
    for (double x : values_) arr.push(x);
    v.set("values", arr);
    return v;
}
SlidingWindowStats SlidingWindowStats::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "capacity", "totalAdded", "totalEvicted", "values"},
               "SlidingWindowStats::fromJson");
    checkFormat(v, "lumen-core9-window/1", "SlidingWindowStats::fromJson");
    const std::uint64_t cap = countField(v, "capacity", "SlidingWindowStats::fromJson");
    if (cap == 0 || cap > kMaxCapacity)
        fail("SlidingWindowStats::fromJson: bad capacity");
    SlidingWindowStats w(static_cast<std::size_t>(cap));
    w.total_ = countField(v, "totalAdded", "SlidingWindowStats::fromJson");
    w.evicted_ = countField(v, "totalEvicted", "SlidingWindowStats::fromJson");
    const auto* arr = v.find("values");
    if (!arr || !arr->isArray()) fail("SlidingWindowStats::fromJson: bad values");
    if (arr->asArray().size() > cap)
        fail("SlidingWindowStats::fromJson: more values than capacity");
    for (const auto& e : arr->asArray()) {
        if (!e.isNumber() || !std::isfinite(e.asNumber()))
            fail("SlidingWindowStats::fromJson: non-finite value");
        w.values_.push_back(e.asNumber());
    }
    if (w.total_ != w.evicted_ + w.values_.size())
        fail("SlidingWindowStats::fromJson: totalAdded != evicted + size");
    return w;
}

// ---------------------------------------------------------------- Histogram
Histogram::Histogram(std::vector<double> edges) : edges_(std::move(edges)) {
    if (edges_.size() < 2) fail("Histogram: need at least 2 edges");
    for (std::size_t i = 0; i < edges_.size(); ++i) {
        finite(edges_[i], "Histogram");
        if (i > 0 && !(edges_[i] > edges_[i - 1]))
            fail("Histogram: edges must be strictly increasing");
    }
    counts_.assign(edges_.size() - 1, 0);
}
int Histogram::bucketIndex(double x) const {
    finite(x, "Histogram::bucketIndex");
    if (x < edges_.front()) return -1;
    if (x >= edges_.back()) return static_cast<int>(counts_.size());
    const auto it = std::upper_bound(edges_.begin(), edges_.end(), x);
    return static_cast<int>(it - edges_.begin()) - 1;
}
void Histogram::add(double x) {
    const int i = bucketIndex(x);
    if (i < 0) ++under_;
    else if (i >= static_cast<int>(counts_.size())) ++over_;
    else ++counts_[static_cast<std::size_t>(i)];
}
void Histogram::clear() {
    std::fill(counts_.begin(), counts_.end(), 0);
    under_ = over_ = 0;
}
void Histogram::merge(const Histogram& o) {
    if (o.edges_ != edges_) fail("Histogram::merge: edges differ");
    for (std::size_t i = 0; i < counts_.size(); ++i) counts_[i] += o.counts_[i];
    under_ += o.under_;
    over_ += o.over_;
}
std::uint64_t Histogram::total() const {
    return under_ + over_ +
           std::accumulate(counts_.begin(), counts_.end(), std::uint64_t{0});
}
std::optional<double> Histogram::bucketFraction(std::size_t i) const {
    if (i >= counts_.size()) fail("Histogram::bucketFraction: index out of range");
    if (total() == 0) return std::nullopt;
    return static_cast<double>(counts_[i]) / static_cast<double>(total());
}
std::optional<double> Histogram::quantileEstimate(double p) const {
    if (!std::isfinite(p) || p < 0 || p > 100)
        fail("Histogram::quantileEstimate: p must be in [0,100]");
    const std::uint64_t tot = total();
    if (tot == 0) return std::nullopt;
    const double target = (p / 100.0) * static_cast<double>(tot);
    if (target <= static_cast<double>(under_)) return edges_.front();
    double seen = static_cast<double>(under_);
    for (std::size_t i = 0; i < counts_.size(); ++i) {
        const double c = static_cast<double>(counts_[i]);
        if (c > 0 && target <= seen + c) {
            const double frac = (target - seen) / c;
            return edges_[i] + frac * (edges_[i + 1] - edges_[i]);
        }
        seen += c;
    }
    return edges_.back();  // mass in overflow
}
std::string Histogram::explain() const {
    std::string s = std::to_string(total()) + " samples in " +
                    std::to_string(counts_.size()) + " buckets [" + num(edges_.front()) +
                    "," + num(edges_.back()) + "), under " + std::to_string(under_) +
                    ", over " + std::to_string(over_);
    if (auto q = quantileEstimate(95)) s += ", p95~" + num(*q) + " (estimate)";
    return s;
}
core::json::Value Histogram::toJson() const {
    json::Value v(json::Value::Object{});
    v.set("format", "lumen-core9-histogram/1");
    json::Value e(json::Value::Array{}), c(json::Value::Array{});
    for (double x : edges_) e.push(x);
    for (auto n : counts_) c.push(static_cast<double>(n));
    v.set("edges", e);
    v.set("counts", c);
    v.set("underflow", static_cast<double>(under_));
    v.set("overflow", static_cast<double>(over_));
    return v;
}
Histogram Histogram::fromJson(const core::json::Value& v) {
    strictKeys(v, {"format", "edges", "counts", "underflow", "overflow"},
               "Histogram::fromJson");
    checkFormat(v, "lumen-core9-histogram/1", "Histogram::fromJson");
    const auto* e = v.find("edges");
    const auto* c = v.find("counts");
    if (!e || !e->isArray() || !c || !c->isArray())
        fail("Histogram::fromJson: bad edges/counts");
    std::vector<double> edges;
    for (const auto& x : e->asArray()) {
        if (!x.isNumber() || !std::isfinite(x.asNumber()))
            fail("Histogram::fromJson: non-finite edge");
        edges.push_back(x.asNumber());
    }
    Histogram h(edges);  // validates ordering
    if (c->asArray().size() != h.counts_.size())
        fail("Histogram::fromJson: counts size != buckets");
    for (std::size_t i = 0; i < c->asArray().size(); ++i) {
        const auto& x = c->asArray()[i];
        if (!x.isNumber() || x.asNumber() < 0 || std::floor(x.asNumber()) != x.asNumber() ||
            x.asNumber() > 9007199254740992.0)
            fail("Histogram::fromJson: bad count");
        h.counts_[i] = static_cast<std::uint64_t>(x.asNumber());
    }
    h.under_ = countField(v, "underflow", "Histogram::fromJson");
    h.over_ = countField(v, "overflow", "Histogram::fromJson");
    return h;
}

}  // namespace lumen::core9
