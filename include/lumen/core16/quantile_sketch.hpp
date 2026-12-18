#pragma once
// LUMEN core16 — mergeable centroid quantile sketch (t-digest style).
// The substrate under latency/frame-time percentiles ("p99 render
// time tonight", "p50/p95 DMX frame jitter") when the stream is too
// long to keep: values fold into a bounded set of weighted
// centroids, denser in the tails where percentiles matter, and
// sketches from several desks/nights merge into one. Pure logic,
// no Qt, no I/O, no physical output (demo mode only).
//
// Honesty rules:
//  * quantile()/cdf() are ESTIMATES from centroid interpolation,
//    never exact order statistics; explain() states that, plus
//    the centroid count actually retained. min()/max() and
//    totalWeight() ARE exact; mean() is exact up to double
//    summation (long-double accumulator, persisted as double).
//  * An empty sketch has no quantile: quantile() returns nullopt,
//    it does not invent 0. q outside [0,1] throws, never clamps.
//  * Non-finite or absurd (|v| > 1e15) values and weights outside
//    [1, 1e6] throw atomically; the total-weight cap refuses
//    instead of wrapping. Nothing is silently dropped: every
//    accepted add is inside some centroid's weight, and centroid
//    weights always sum to totalWeight() exactly.
//  * Merging is associative in effect but not bit-exact in
//    centroid layout: merge order can move an estimate slightly.
//    That is inherent to the sketch and documented, not hidden.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core16 {

struct QuantileStats {
    std::uint64_t adds = 0, merges = 0, compressions = 0, cleared = 0;
    std::uint64_t rejected = 0;
};

class QuantileSketch {
public:
    // Compression delta: higher = more centroids = tighter tails.
    static constexpr int kMinDelta = 20;
    static constexpr int kMaxDelta = 1000;
    static constexpr double kMaxAbsValue = 1e15;
    static constexpr std::uint64_t kMaxWeightPerAdd = 1000000;
    // Total cap keeps JSON counters exact in double (2^53).
    static constexpr std::uint64_t kMaxTotalWeight = 9007199254740992ULL;

    explicit QuantileSketch(int delta = 100);  // throws outside range

    [[nodiscard]] int delta() const { return delta_; }
    [[nodiscard]] bool empty() const { return totalWeight_ == 0; }
    [[nodiscard]] std::uint64_t totalWeight() const { return totalWeight_; }
    [[nodiscard]] std::uint64_t adds() const { return stats_.adds; }
    [[nodiscard]] std::size_t centroidCount() const;  // after compression
    // Exact extremes / mean; nullopt when empty.
    [[nodiscard]] std::optional<double> min() const;
    [[nodiscard]] std::optional<double> max() const;
    [[nodiscard]] std::optional<double> mean() const;
    // Sorted (mean, weight) centroids, for diagnostics/AI preview.
    [[nodiscard]] std::vector<std::pair<double, std::uint64_t>>
    centroids() const;

    void add(double value);  // weight 1
    void addWeighted(double value, std::uint64_t weight);
    // Fold another sketch in (any delta; result keeps this delta).
    // Atomic; merging an empty sketch is a no-op but still counted.
    void merge(const QuantileSketch& other);
    void clear();

    // Estimated q-quantile, q in [0,1]; nullopt iff empty.
    // quantile(0)==min() and quantile(1)==max() exactly.
    [[nodiscard]] std::optional<double> quantile(double q) const;
    // Estimated fraction of weight <= value, in [0,1];
    // nullopt iff empty. cdf(min-eps)==0, cdf(max)==1 exactly.
    [[nodiscard]] std::optional<double> cdf(double value) const;

    [[nodiscard]] const QuantileStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core16-quantile/1. Strict: unknown/duplicate keys,
    // unsorted centroids, weights not summing to totalWeight,
    // min/max inconsistent with centroids, and adds==0 iff empty
    // are all enforced atomically.
    [[nodiscard]] core::json::Value toJson() const;
    static QuantileSketch fromJson(const core::json::Value& v);

private:
    struct Centroid {
        double mean;
        std::uint64_t weight;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void compress() const;  // sort + merge centroids (mutable state)
    double scaleK(double q) const;  // t-digest k1 scale function

    int delta_;
    mutable std::vector<Centroid> centroids_;
    mutable bool dirty_ = false;
    std::uint64_t totalWeight_ = 0;
    long double sum_ = 0.0L;
    double min_ = 0.0, max_ = 0.0;
    mutable QuantileStats stats_;
};

}  // namespace lumen::core16
