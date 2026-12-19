#include "lumen/engine2/frame_scheduler.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::engine2 {

Ns StageStats::percentileNs(double p) const {
    if (count == 0) return 0;
    const double target = std::clamp(p, 0.0, 1.0) * static_cast<double>(count);
    std::uint64_t seen = 0;
    for (std::size_t b = 0; b < histogramUs.size(); ++b) {
        seen += histogramUs[b];
        if (static_cast<double>(seen) >= target)
            return static_cast<Ns>(std::uint64_t{1} << b) * 1000;  // bucket low edge
    }
    return maxNs;
}

static bool validRate(double hz) { return std::isfinite(hz) && hz >= 1.0 && hz <= 240.0; }

// Exact floor(index * 1e12 / rateMilliHz) in portable 64-bit arithmetic
// (MSVC has no __int128). rateMilliHz is 1000..240000, so the remainder
// term stays below 2.4e17 and the quotient term never exceeds the result.
static Ns indexToNs(std::uint64_t index, std::int64_t rateMilliHz) {
    const std::uint64_t rate = static_cast<std::uint64_t>(rateMilliHz);
    const std::uint64_t whole = (index / rate) * 1'000'000'000'000ULL;
    const std::uint64_t frac = ((index % rate) * 1'000'000'000'000ULL) / rate;
    return static_cast<Ns>(whole + frac);
}

// Exact floor(relNs * rateMilliHz / 1e12), relNs >= 0, portable 64-bit.
static std::uint64_t nsToIndex(Ns relNs, std::int64_t rateMilliHz) {
    const std::uint64_t rel = static_cast<std::uint64_t>(relNs);
    const std::uint64_t rate = static_cast<std::uint64_t>(rateMilliHz);
    const std::uint64_t scaled = (rel / 1'000'000ULL) * rate;  // <= ~2.2e18
    const std::uint64_t rest =
        ((scaled % 1'000'000ULL) * 1'000'000ULL + (rel % 1'000'000ULL) * rate) /
        1'000'000'000'000ULL;
    return scaled / 1'000'000ULL + rest;
}

bool FrameScheduler::configure(SchedulerConfig config, Ns startNs) {
    if (!validRate(config.rateHz) || config.maxBurst < 1 ||
        !std::isfinite(config.budgetFraction) || config.budgetFraction <= 0.0 ||
        config.budgetFraction > 1.0)
        return false;
    config_ = config;
    rateMilliHz_ = static_cast<std::int64_t>(std::llround(config.rateHz * 1000.0));
    epochNs_ = startNs;
    phaseNs_ = config.phaseOffsetNs;
    nextIndex_ = 0;
    paused_ = false;
    issued_ = skipped_ = late_ = phaseResets_ = overBudget_ = 0;
    maxLateness_ = 0;
    lateMean_ = lateM2_ = costEwmaNs_ = 0.0;
    consecutiveOverBudget_ = 0;
    stages_ = {};
    configured_ = true;
    return true;
}

Ns FrameScheduler::periodNs() const {
    // 1e12 ns*milliHz per second / rateMilliHz, rounded.
    return static_cast<Ns>((1'000'000'000'000LL + rateMilliHz_ / 2) / rateMilliHz_);
}

Ns FrameScheduler::deadlineOf(std::uint64_t frameIndex) const {
    // epoch + phase + index * 1e12 / rateMilliHz, exact rational arithmetic.
    return epochNs_ + phaseNs_ + indexToNs(frameIndex, rateMilliHz_);
}

std::uint64_t FrameScheduler::dueTotal(Ns nowNs) const {
    const Ns rel = nowNs - epochNs_ - phaseNs_;
    if (rel < 0) return 0;
    // Frames 0..k are due when deadline(k) <= now: k = floor(rel*rate/1e12).
    return nsToIndex(rel, rateMilliHz_) + 1;
}

PeekResult FrameScheduler::peek(Ns nowNs) const {
    PeekResult r;
    r.nextDeadlineNs = nextDeadlineNs();
    if (!configured_ || paused_) {
        r.sleepNs = paused_ ? 0 : std::max<Ns>(0, r.nextDeadlineNs - nowNs);
        return r;
    }
    const std::uint64_t due = dueTotal(nowNs);
    if (due > nextIndex_) {
        r.due = true;
        r.dueCount = due - nextIndex_;
        r.sleepNs = 0;
    } else {
        r.sleepNs = std::max<Ns>(0, r.nextDeadlineNs - nowNs);
    }
    return r;
}

void FrameScheduler::issueOne(Ns nowNs, bool catchUp, FrameTicket& ticket) {
    ticket.index = nextIndex_;
    ticket.deadlineNs = deadlineOf(nextIndex_);
    ticket.latenessNs = std::max<Ns>(0, nowNs - ticket.deadlineNs);
    ticket.timeSeconds =
        static_cast<double>(nextIndex_) * 1000.0 / static_cast<double>(rateMilliHz_);
    ticket.catchUp = catchUp;
    ++nextIndex_;
    ++issued_;
    maxLateness_ = std::max(maxLateness_, ticket.latenessNs);
    if (ticket.latenessNs > periodNs() / 2) ++late_;
    const double x = static_cast<double>(ticket.latenessNs);
    const double delta = x - lateMean_;
    lateMean_ += delta / static_cast<double>(issued_);
    lateM2_ += delta * (x - lateMean_);
}

std::size_t FrameScheduler::advance(Ns nowNs, std::span<FrameTicket> out) {
    if (!configured_ || paused_ || out.empty()) return 0;
    const std::uint64_t due = dueTotal(nowNs);
    if (due <= nextIndex_) return 0;
    const std::uint64_t pending = due - nextIndex_;
    std::size_t issuedNow = 0;

    switch (config_.policy) {
    case CatchUpPolicy::Skip: {
        if (pending > 1) {
            skipped_ += pending - 1;
            nextIndex_ += pending - 1;  // jump to newest due frame
        }
        issueOne(nowNs, pending > 1, out[issuedNow++]);
        break;
    }
    case CatchUpPolicy::Burst: {
        const std::uint64_t desired =
            std::min<std::uint64_t>(pending, static_cast<std::uint64_t>(config_.maxBurst));
        const std::uint64_t burst =
            std::min<std::uint64_t>(desired, static_cast<std::uint64_t>(out.size()));
        for (std::uint64_t i = 0; i < burst; ++i)
            issueOne(nowNs, pending > 1, out[issuedNow++]);
        // Only skip when the policy cap (not the caller's buffer) limited us;
        // a small out span leaves the rest due for the next call.
        if (burst == desired && pending > burst) {
            skipped_ += pending - burst;
            nextIndex_ += pending - burst;
        }
        break;
    }
    case CatchUpPolicy::ClampPhase: {
        // Issue the newest due frame, then rebase so the next deadline is
        // exactly one period after now (phase follows the recovery point).
        skipped_ += pending - 1;
        nextIndex_ += pending - 1;
        issueOne(nowNs, pending > 1, out[issuedNow++]);
        if (pending > 1) {
            epochNs_ = nowNs + periodNs() - phaseNs_ -
                       indexToNs(nextIndex_, rateMilliHz_);
            ++phaseResets_;
        }
        break;
    }
    }
    return issuedNow;
}

void FrameScheduler::pause(Ns nowNs) {
    if (!paused_) { paused_ = true; pausedAtNs_ = nowNs; }
}

void FrameScheduler::resume(Ns nowNs) {
    if (!paused_) return;
    paused_ = false;
    epochNs_ += nowNs - pausedAtNs_;  // deadlines shift by the paused span
    ++phaseResets_;
}

bool FrameScheduler::setRate(double rateHz, Ns nowNs) {
    if (!configured_ || !validRate(rateHz)) return false;
    const std::int64_t newRate = static_cast<std::int64_t>(std::llround(rateHz * 1000.0));
    // Preserve fractional progress toward the next deadline.
    const Ns nextDeadline = nextDeadlineNs();
    const Ns oldPeriod = periodNs();
    double fraction = 0.0;  // 0 = just issued, 1 = next deadline reached
    if (oldPeriod > 0)
        fraction = std::clamp(1.0 - static_cast<double>(nextDeadline - nowNs) /
                                        static_cast<double>(oldPeriod),
                              0.0, 1.0);
    rateMilliHz_ = newRate;
    config_.rateHz = rateHz;
    const Ns newNext = nowNs + static_cast<Ns>((1.0 - fraction) *
                                               static_cast<double>(periodNs()));
    epochNs_ = newNext - phaseNs_ - indexToNs(nextIndex_, rateMilliHz_);
    return true;
}

void FrameScheduler::recordFrameCost(Ns costNs) {
    if (costNs < 0) costNs = 0;
    const double c = static_cast<double>(costNs);
    costEwmaNs_ = costEwmaNs_ == 0.0 ? c : costEwmaNs_ + 0.1 * (c - costEwmaNs_);
    const Ns budget = static_cast<Ns>(static_cast<double>(periodNs()) *
                                      config_.budgetFraction);
    if (costNs > budget) {
        ++overBudget_;
        ++consecutiveOverBudget_;
    } else {
        consecutiveOverBudget_ = 0;
    }
}

void FrameScheduler::recordStageCost(Stage stage, Ns costNs) {
    if (costNs < 0) costNs = 0;
    StageStats& s = stages_[static_cast<std::size_t>(stage)];
    ++s.count;
    s.totalNs += costNs;
    s.maxNs = std::max(s.maxNs, costNs);
    const double c = static_cast<double>(costNs);
    s.ewmaNs = s.count == 1 ? c : s.ewmaNs + 0.1 * (c - s.ewmaNs);
    const std::uint64_t us = static_cast<std::uint64_t>(costNs / 1000);
    std::size_t bucket = 0;
    while (bucket + 1 < s.histogramUs.size() && (std::uint64_t{1} << (bucket + 1)) <= us)
        ++bucket;
    ++s.histogramUs[bucket];
}

QualityHint FrameScheduler::qualityHint() const {
    const double budget = static_cast<double>(periodNs()) * config_.budgetFraction;
    if (consecutiveOverBudget_ >= 8 || costEwmaNs_ > 1.5 * budget)
        return QualityHint::Minimal;
    if (consecutiveOverBudget_ >= 3 || costEwmaNs_ > budget)
        return QualityHint::ReducedVisuals;
    return QualityHint::Full;
}

SchedulerStats FrameScheduler::stats() const {
    SchedulerStats s;
    s.issued = issued_;
    s.skipped = skipped_;
    s.lateFrames = late_;
    s.phaseResets = phaseResets_;
    s.overBudgetFrames = overBudget_;
    s.maxLatenessNs = maxLateness_;
    s.meanLatenessNs = lateMean_;
    s.jitterStdDevNs = issued_ > 1 ? std::sqrt(lateM2_ / static_cast<double>(issued_ - 1))
                                   : 0.0;
    s.periodNs = periodNs();
    s.budgetNs = static_cast<Ns>(static_cast<double>(s.periodNs) * config_.budgetFraction);
    s.quality = qualityHint();
    return s;
}

} // namespace lumen::engine2
