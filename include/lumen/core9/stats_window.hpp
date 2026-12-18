#pragma once
// LUMEN core9 — streaming statistics for perf budgets, frame timing and
// audio levels: mergeable running moments (Welford/Chan), an exact bounded
// sliding window (percentiles are computed, never approximated silently),
// and a fixed-edge histogram whose quantile is labelled an estimate.
// Pure logic, no I/O, no wall clock, no physical output (demo mode).
//
// Honesty rules: non-finite samples throw (NaN never enters an aggregate);
// empty aggregates return nullopt instead of a plausible 0; sample variance
// needs >= 2 samples; histogram under/overflow are counted, never dropped.
#include <cstddef>
#include <deque>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core9 {

class RunningStats {
public:
    // ewmaAlpha in (0,1]: weight of each new sample in the EWMA.
    explicit RunningStats(double ewmaAlpha = 0.1);

    void add(double x);                 // throws on non-finite
    void addAll(const std::vector<double>& xs);  // atomic: validates first
    void reset();
    // Chan parallel merge: result equals adding both sample sets (moments,
    // min/max, sum). EWMA/last come from `other` if it is non-empty (an
    // EWMA has no exact merge; this is documented, not hidden). Alpha must
    // match. Merging an empty stats is a no-op.
    void merge(const RunningStats& other);

    [[nodiscard]] std::uint64_t count() const { return count_; }
    [[nodiscard]] bool empty() const { return count_ == 0; }
    [[nodiscard]] double ewmaAlpha() const { return alpha_; }
    [[nodiscard]] std::optional<double> mean() const;
    [[nodiscard]] std::optional<double> variance() const;        // population
    [[nodiscard]] std::optional<double> sampleVariance() const;  // n-1
    [[nodiscard]] std::optional<double> stddev() const;
    [[nodiscard]] std::optional<double> min() const;
    [[nodiscard]] std::optional<double> max() const;
    [[nodiscard]] std::optional<double> last() const;
    [[nodiscard]] std::optional<double> ewma() const;
    [[nodiscard]] double sum() const { return sum_; }  // 0 when empty
    [[nodiscard]] std::optional<double> range() const;
    // (x - mean) / stddev; nullopt when empty or stddev == 0.
    [[nodiscard]] std::optional<double> zScore(double x) const;
    [[nodiscard]] std::string explain() const;  // AI explain hook

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core9-running/1
    static RunningStats fromJson(const core::json::Value& v);  // strict, atomic

private:
    double alpha_ = 0.1;
    std::uint64_t count_ = 0;
    double mean_ = 0, m2_ = 0, sum_ = 0;
    double min_ = 0, max_ = 0, last_ = 0, ewma_ = 0;
};

// Exact statistics over the most recent `capacity` samples. Queries are
// O(n) / O(n log n) over the bounded window — exactness over cleverness;
// capacity is the caller's perf budget. Percentile uses linear
// interpolation between closest ranks (the common "type 7" definition).
class SlidingWindowStats {
public:
    static constexpr std::size_t kMaxCapacity = 1'000'000;
    explicit SlidingWindowStats(std::size_t capacity);

    // Returns the evicted sample when the window was full.
    std::optional<double> add(double x);
    void clear();
    [[nodiscard]] std::size_t capacity() const { return capacity_; }
    [[nodiscard]] std::size_t size() const { return values_.size(); }
    [[nodiscard]] bool full() const { return values_.size() == capacity_; }
    [[nodiscard]] std::uint64_t totalAdded() const { return total_; }
    [[nodiscard]] std::uint64_t totalEvicted() const { return evicted_; }
    [[nodiscard]] std::vector<double> values() const;  // oldest first

    [[nodiscard]] std::optional<double> mean() const;
    [[nodiscard]] std::optional<double> variance() const;  // population, two-pass exact
    [[nodiscard]] std::optional<double> stddev() const;
    [[nodiscard]] std::optional<double> min() const;
    [[nodiscard]] std::optional<double> max() const;
    [[nodiscard]] std::optional<double> percentile(double p) const;  // p in [0,100]
    [[nodiscard]] std::optional<double> median() const { return percentile(50); }
    // Mean after dropping `fraction` (in [0,0.5)) from each tail.
    [[nodiscard]] std::optional<double> trimmedMean(double fraction) const;
    [[nodiscard]] std::size_t countAbove(double threshold) const;   // strictly >
    [[nodiscard]] std::size_t countBelow(double threshold) const;   // strictly <
    [[nodiscard]] std::optional<double> fractionAbove(double threshold) const;
    [[nodiscard]] std::string explain() const;

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core9-window/1
    static SlidingWindowStats fromJson(const core::json::Value& v);

private:
    SlidingWindowStats() = default;
    std::size_t capacity_ = 1;
    std::deque<double> values_;  // ring: add/evict O(1)
    std::uint64_t total_ = 0, evicted_ = 0;
};

// Fixed-edge histogram: bucket i is [edges[i], edges[i+1]); samples below
// the first edge / at-or-above the last are underflow/overflow, counted.
class Histogram {
public:
    explicit Histogram(std::vector<double> edges);  // >= 2, strictly increasing, finite

    void add(double x);
    void clear();
    void merge(const Histogram& other);  // edges must be identical
    [[nodiscard]] const std::vector<double>& edges() const { return edges_; }
    [[nodiscard]] std::size_t bucketCount() const { return counts_.size(); }
    [[nodiscard]] const std::vector<std::uint64_t>& counts() const { return counts_; }
    [[nodiscard]] std::uint64_t underflow() const { return under_; }
    [[nodiscard]] std::uint64_t overflow() const { return over_; }
    [[nodiscard]] std::uint64_t total() const;
    // -1 underflow, bucketCount() overflow, else bucket index.
    [[nodiscard]] int bucketIndex(double x) const;
    [[nodiscard]] std::optional<double> bucketFraction(std::size_t i) const;
    // ESTIMATE: linear interpolation inside the containing bucket
    // (under/overflow mass sits at the nearest edge). For exact
    // percentiles use SlidingWindowStats. p in [0,100].
    [[nodiscard]] std::optional<double> quantileEstimate(double p) const;
    [[nodiscard]] std::string explain() const;

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core9-histogram/1
    static Histogram fromJson(const core::json::Value& v);

private:
    Histogram() = default;
    std::vector<double> edges_;
    std::vector<std::uint64_t> counts_;
    std::uint64_t under_ = 0, over_ = 0;
};

}  // namespace lumen::core9
