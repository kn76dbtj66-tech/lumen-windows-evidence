// LUMEN diag2: frame timing statistics implementation. See header.
#include "lumen/diag2/frame_timing.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::diag2 {

const char* TimingStats::grade() const {
    if (healthScore >= 90) return "A";
    if (healthScore >= 75) return "B";
    if (healthScore >= 60) return "C";
    if (healthScore >= 40) return "D";
    return "F";
}

double percentile(std::vector<double> values, double p) {
    if (values.empty()) return 0.0;
    p = std::clamp(p, 0.0, 100.0);
    std::sort(values.begin(), values.end());
    if (values.size() == 1) return values[0];
    const double rank = (p / 100.0) * double(values.size() - 1);
    const std::size_t lo = std::size_t(std::floor(rank));
    const std::size_t hi = std::size_t(std::ceil(rank));
    if (lo == hi) return values[lo];
    return values[lo] + (values[hi] - values[lo]) * (rank - double(lo));
}

FrameTiming::FrameTiming(TimingOptions opts) : opts_(opts) {
    if (!(opts_.targetPeriodSeconds > 0.0) ||
        !std::isfinite(opts_.targetPeriodSeconds))
        opts_.targetPeriodSeconds = 0.025;
    if (opts_.capacity == 0) opts_.capacity = 1;
    if (!(opts_.stallFactor > 1.0)) opts_.stallFactor = 3.0;
}

double FrameTiming::budgetSeconds() const {
    return opts_.budgetSeconds > 0.0 ? opts_.budgetSeconds
                                     : 1.5 * opts_.targetPeriodSeconds;
}

bool FrameTiming::observe(double timestampSeconds) {
    if (!std::isfinite(timestampSeconds)) { ++rejected_; return false; }
    if (last_ && timestampSeconds < *last_) { ++rejected_; return false; }
    if (last_) {
        intervals_.push_back({timestampSeconds, timestampSeconds - *last_});
        while (intervals_.size() > opts_.capacity) intervals_.pop_front();
    } else {
        first_ = timestampSeconds;
    }
    last_ = timestampSeconds;
    ++totalFrames_;
    // first_ tracks the start of the retained window.
    if (!intervals_.empty())
        first_ = intervals_.front().endTime - intervals_.front().interval;
    return true;
}

bool FrameTiming::observeInterval(double intervalSeconds) {
    if (!std::isfinite(intervalSeconds) || intervalSeconds < 0.0) {
        ++rejected_;
        return false;
    }
    if (!last_) return observe(0.0) && observeInterval(intervalSeconds);
    return observe(*last_ + intervalSeconds);
}

void FrameTiming::reset() {
    intervals_.clear();
    first_.reset();
    last_.reset();
    rejected_ = 0;
    totalFrames_ = 0;
}

TimingStats FrameTiming::summarize(const std::vector<Sample>& samples,
                                   std::size_t frames) const {
    TimingStats st;
    st.frames = frames;
    st.intervals = samples.size();
    st.targetPeriodSeconds = opts_.targetPeriodSeconds;
    st.histogram.assign(7, 0);
    if (samples.empty()) return st;  // health stays 100: no evidence
    st.durationSeconds = samples.back().endTime -
                         (samples.front().endTime - samples.front().interval);
    std::vector<double> vals;
    vals.reserve(samples.size());
    double sum = 0.0;
    const double target = opts_.targetPeriodSeconds;
    const double budget = budgetSeconds();
    for (const Sample& s : samples) {
        vals.push_back(s.interval);
        sum += s.interval;
        if (s.interval > budget) ++st.lateCount;
        if (s.interval < 0.5 * target) ++st.earlyCount;
        if (s.interval > opts_.stallFactor * target) {
            ++st.stallCount;
            st.longestStallSeconds = std::max(st.longestStallSeconds, s.interval);
        }
        if (s.interval > 1.5 * target) {
            const auto slots = std::llround(s.interval / target);
            if (slots > 1) st.droppedEstimate += std::uint64_t(slots - 1);
        }
        const double ratio = s.interval / target;
        std::size_t bin = 6;
        if (ratio < 0.5) bin = 0;
        else if (ratio < 0.9) bin = 1;
        else if (ratio < 1.1) bin = 2;
        else if (ratio < 1.5) bin = 3;
        else if (ratio < 2.0) bin = 4;
        else if (ratio < 3.0) bin = 5;
        ++st.histogram[bin];
    }
    st.mean = sum / double(vals.size());
    st.median = percentile(vals, 50.0);
    st.p90 = percentile(vals, 90.0);
    st.p95 = percentile(vals, 95.0);
    st.p99 = percentile(vals, 99.0);
    st.min = *std::min_element(vals.begin(), vals.end());
    st.max = *std::max_element(vals.begin(), vals.end());
    double sq = 0.0;
    for (double v : vals) sq += (v - st.mean) * (v - st.mean);
    st.stddev = std::sqrt(sq / double(vals.size()));
    st.coefficientOfVariation = st.mean > 0.0 ? st.stddev / st.mean : 0.0;
    if (vals.size() > 1) {
        double j = 0.0;
        for (std::size_t i = 1; i < vals.size(); ++i)
            j += std::abs(vals[i] - vals[i - 1]);
        st.jitter = j / double(vals.size() - 1);
    }
    st.fpsMean = st.mean > 0.0 ? 1.0 / st.mean : 0.0;
    st.fpsMedian = st.median > 0.0 ? 1.0 / st.median : 0.0;
    // Health: start at 100, deduct for lateness, stalls, period error and
    // wobble. Each term is capped so one pathology cannot mask the rest,
    // and a clean 40 Hz loop scores 100.
    double score = 100.0;
    score -= std::min(40.0, st.lateFraction() * 100.0);            // late frames
    score -= std::min(25.0, double(st.stallCount) * 5.0);          // stalls
    const double periodError =
        std::abs(st.median - target) / target;                      // wrong rate
    score -= std::min(20.0, periodError * 40.0);
    score -= std::min(15.0, st.coefficientOfVariation * 30.0);     // wobble
    st.healthScore = int(std::lround(std::clamp(score, 0.0, 100.0)));
    return st;
}

TimingStats FrameTiming::stats() const {
    std::vector<Sample> samples(intervals_.begin(), intervals_.end());
    const std::size_t frames = samples.empty()
                                   ? std::size_t(totalFrames_ > 0 ? 1 : 0)
                                   : samples.size() + 1;
    return summarize(samples, frames);
}

TimingStats FrameTiming::statsForWindow(double windowSeconds) const {
    if (windowSeconds <= 0.0 || !last_) return stats();
    std::vector<Sample> samples;
    const double cutoff = *last_ - windowSeconds;
    for (const Sample& s : intervals_)
        if (s.endTime > cutoff) samples.push_back(s);
    return summarize(samples, samples.empty() ? 0 : samples.size() + 1);
}

std::vector<double> FrameTiming::recentIntervals(std::size_t n) const {
    std::vector<double> out;
    const std::size_t take = std::min(n, intervals_.size());
    out.reserve(take);
    for (std::size_t i = intervals_.size() - take; i < intervals_.size(); ++i)
        out.push_back(intervals_[i].interval);
    return out;
}

}  // namespace lumen::diag2
