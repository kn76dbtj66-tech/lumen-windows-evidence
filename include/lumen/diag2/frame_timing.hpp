#pragma once
// LUMEN diag2: frame timing statistics for the (virtual) output loop.
// Pure C++20 model; caller supplies monotonic timestamps in seconds, so
// tests are deterministic and no clock is read here. DMX512 at full
// 512-slot packets tops out near 44 Hz; the default target is 40 Hz
// (25 ms), the usual console refresh, and every threshold is relative
// to the configured target so 30/44/60 Hz loops grade the same way.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

namespace lumen::diag2 {

struct TimingOptions {
    double targetPeriodSeconds = 0.025;  // 40 Hz
    // A frame interval above budget counts as "late". 0 = 1.5 x target.
    double budgetSeconds = 0.0;
    double stallFactor = 3.0;    // interval > stallFactor x target = stall
    std::size_t capacity = 8192; // retained intervals (ring, oldest dropped)
};

struct TimingStats {
    std::size_t frames = 0;      // timestamps accepted (intervals + 1)
    std::size_t intervals = 0;
    double durationSeconds = 0.0;  // last - first retained timestamp
    double mean = 0.0;
    double median = 0.0;
    double p90 = 0.0, p95 = 0.0, p99 = 0.0;
    double min = 0.0, max = 0.0;
    double stddev = 0.0;                 // population, of intervals
    double coefficientOfVariation = 0.0;  // stddev / mean
    // Mean |interval[i] - interval[i-1]|: how much the period wobbles
    // frame-to-frame, independent of a constant offset from target.
    double jitter = 0.0;
    double fpsMean = 0.0;    // 1 / mean interval
    double fpsMedian = 0.0;  // 1 / median interval
    double targetPeriodSeconds = 0.0;
    // Estimated frames that should have been emitted inside long gaps:
    // sum of round(interval/target)-1 over intervals > 1.5 x target.
    std::uint64_t droppedEstimate = 0;
    std::size_t lateCount = 0;    // interval > budget
    std::size_t earlyCount = 0;   // interval < 0.5 x target (burst catch-up)
    std::size_t stallCount = 0;   // interval > stallFactor x target
    double longestStallSeconds = 0.0;  // max interval if it was a stall, else 0
    // Interval histogram relative to target:
    // [<0.5, 0.5-0.9, 0.9-1.1, 1.1-1.5, 1.5-2, 2-3, >=3) x target.
    std::vector<std::size_t> histogram;
    // 0..100 deterministic score; see frame_timing.cpp for the formula.
    int healthScore = 100;
    [[nodiscard]] const char* grade() const;  // "A".."F" from healthScore
    [[nodiscard]] double lateFraction() const {
        return intervals ? double(lateCount) / double(intervals) : 0.0;
    }
};

// Percentile with linear interpolation between closest ranks (the
// "linear" method); p in [0,100]. Input need not be sorted. Empty -> 0.
[[nodiscard]] double percentile(std::vector<double> values, double p);

class FrameTiming {
public:
    explicit FrameTiming(TimingOptions opts = {});

    // Feed one frame timestamp (seconds, monotonic). Returns false and
    // counts a rejection when the timestamp goes backwards; equal
    // timestamps are accepted (a zero interval, visible in earlyCount).
    bool observe(double timestampSeconds);
    // Feed an interval directly (synthetic/replayed data). Negative or
    // non-finite intervals are rejected. Timestamps are synthesized by
    // accumulation so windowed stats keep working.
    bool observeInterval(double intervalSeconds);
    void reset();

    [[nodiscard]] std::size_t rejected() const { return rejected_; }
    [[nodiscard]] std::size_t retainedIntervals() const { return intervals_.size(); }
    [[nodiscard]] std::optional<double> lastTimestamp() const { return last_; }
    [[nodiscard]] const TimingOptions& options() const { return opts_; }
    [[nodiscard]] double budgetSeconds() const;

    // Stats over all retained intervals.
    [[nodiscard]] TimingStats stats() const;
    // Stats over intervals ending within the last `windowSeconds`
    // (relative to the last timestamp). Window <= 0 means all.
    [[nodiscard]] TimingStats statsForWindow(double windowSeconds) const;
    // The most recent `n` intervals, oldest first (for sparkline UIs).
    [[nodiscard]] std::vector<double> recentIntervals(std::size_t n) const;

private:
    struct Sample { double endTime; double interval; };
    [[nodiscard]] TimingStats summarize(const std::vector<Sample>& samples,
                                        std::size_t frames) const;
    TimingOptions opts_;
    std::deque<Sample> intervals_;
    std::optional<double> first_;  // first retained timestamp
    std::optional<double> last_;
    std::size_t rejected_ = 0;
    std::uint64_t totalFrames_ = 0;  // accepted, including evicted history
};

}  // namespace lumen::diag2
