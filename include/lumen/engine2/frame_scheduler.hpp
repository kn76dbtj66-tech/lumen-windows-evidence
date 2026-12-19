#pragma once
// LUMEN engine2 frame scheduler: deterministic pacing for the render loop.
//
// The existing engine ticks a fixed virtual 40 Hz clock. This scheduler is
// the depth-2 pacing layer a real-time loop needs around that tick:
//   * rational deadline arithmetic (rate in milli-Hz, exact 64-bit rational numerator) so
//     44 Hz / 60 Hz / 120 Hz schedules do not accumulate rounding drift;
//   * explicit catch-up policy after a stall (Skip / Burst / ClampPhase) —
//     a lighting desk must never replay a burst of stale frames unboundedly;
//   * pause/resume and rate changes that preserve phase (no burst on resume,
//     no deadline jump on rate change);
//   * lateness/jitter statistics (Welford mean/variance, max, late count);
//   * per-stage cost tracking with a frame budget and an overload quality
//     suggestion (drop visualizer work before dropping output frames).
//
// Pure logic, injectable time: every entry point takes `nowNs` from the
// caller's monotonic clock, so tests are fully deterministic and the same
// code drives a virtual clock in simulation. advance()/peek() allocate
// nothing. Demo mode only: this paces virtual frames, it transmits nothing.
#include <array>
#include <cstdint>
#include <span>

namespace lumen::engine2 {

using Ns = std::int64_t;
inline constexpr Ns kNsPerSecond = 1'000'000'000LL;

enum class CatchUpPolicy {
    Skip,       // issue only the newest due frame, count the rest skipped
    Burst,      // issue up to maxBurst oldest due frames, skip the rest
    ClampPhase, // issue one frame, rebase phase so next deadline = now+period
};

enum class Stage : std::size_t { Arbitrate = 0, Quantize, Publish, Visualize, Other, Count };

enum class QualityHint { Full, ReducedVisuals, Minimal };

struct SchedulerConfig {
    double rateHz = 40.0;                 // DMX-friendly default; 1..240
    CatchUpPolicy policy = CatchUpPolicy::Skip;
    int maxBurst = 3;                     // Burst policy cap (>=1)
    Ns phaseOffsetNs = 0;                 // first deadline = start + phase
    double budgetFraction = 0.8;          // frame cost budget = period * this
};

struct FrameTicket {
    std::uint64_t index = 0;   // monotonic frame number (skipped frames consume indices)
    Ns deadlineNs = 0;         // when this frame was due
    Ns latenessNs = 0;         // now - deadline at issue (>=0)
    double timeSeconds = 0.0;  // index / rate, the deterministic show time
    bool catchUp = false;      // issued as part of a multi-frame catch-up
};

struct PeekResult {
    bool due = false;
    std::uint64_t dueCount = 0;  // frames due but not yet issued/skipped
    Ns sleepNs = 0;              // 0 when due; else time until next deadline
    Ns nextDeadlineNs = 0;
};

struct StageStats {
    std::uint64_t count = 0;
    Ns totalNs = 0;
    Ns maxNs = 0;
    double ewmaNs = 0.0;
    // Log2 histogram of cost in microseconds: bucket b covers [2^b, 2^(b+1)) us.
    std::array<std::uint64_t, 24> histogramUs{};
    [[nodiscard]] Ns percentileNs(double p) const;  // histogram approximation
    [[nodiscard]] double meanNs() const {
        return count ? static_cast<double>(totalNs) / static_cast<double>(count) : 0.0;
    }
};

struct SchedulerStats {
    std::uint64_t issued = 0;
    std::uint64_t skipped = 0;
    std::uint64_t lateFrames = 0;      // lateness > period/2
    std::uint64_t phaseResets = 0;     // ClampPhase rebases + resumes
    std::uint64_t overBudgetFrames = 0;
    Ns maxLatenessNs = 0;
    double meanLatenessNs = 0.0;
    double jitterStdDevNs = 0.0;       // std-dev of lateness
    Ns budgetNs = 0;
    Ns periodNs = 0;
    QualityHint quality = QualityHint::Full;
};

class FrameScheduler {
public:
    FrameScheduler() = default;
    explicit FrameScheduler(SchedulerConfig config) { configure(config, 0); }

    // False (no state change) on invalid config: rate outside 1..240 Hz,
    // non-finite values, maxBurst < 1, budgetFraction outside (0,1].
    bool configure(SchedulerConfig config, Ns startNs);
    [[nodiscard]] const SchedulerConfig& config() const { return config_; }
    [[nodiscard]] bool configured() const { return configured_; }

    // Issue due frames into `out` (caller-owned, no allocation). Returns the
    // number issued, honouring the catch-up policy; frames the policy drops
    // are counted in stats().skipped and never issued later. When paused or
    // before the first deadline, issues nothing.
    std::size_t advance(Ns nowNs, std::span<FrameTicket> out);
    [[nodiscard]] PeekResult peek(Ns nowNs) const;

    void pause(Ns nowNs);
    void resume(Ns nowNs);  // shifts epoch by the paused span: no burst
    [[nodiscard]] bool paused() const { return paused_; }

    // Change rate keeping the fractional progress toward the next deadline:
    // halfway to the next 40 Hz frame => halfway to the next 60 Hz frame.
    bool setRate(double rateHz, Ns nowNs);
    [[nodiscard]] double rateHz() const {
        return static_cast<double>(rateMilliHz_) / 1000.0;
    }
    [[nodiscard]] Ns periodNs() const;
    [[nodiscard]] Ns deadlineOf(std::uint64_t frameIndex) const;
    [[nodiscard]] Ns nextDeadlineNs() const { return deadlineOf(nextIndex_); }
    [[nodiscard]] std::uint64_t nextIndex() const { return nextIndex_; }

    // Cost accounting. recordFrameCost feeds the budget/quality logic;
    // recordStageCost feeds per-stage stats (call both, or stage only).
    void recordFrameCost(Ns costNs);
    void recordStageCost(Stage stage, Ns costNs);
    [[nodiscard]] const StageStats& stageStats(Stage stage) const {
        return stages_[static_cast<std::size_t>(stage)];
    }
    [[nodiscard]] SchedulerStats stats() const;
    // AI/diagnostics surface: read-only explanation of pacing health.
    [[nodiscard]] QualityHint qualityHint() const;

private:
    [[nodiscard]] std::uint64_t dueTotal(Ns nowNs) const;  // frames due by now
    void issueOne(Ns nowNs, bool catchUp, FrameTicket& ticket);

    SchedulerConfig config_{};
    bool configured_ = false;
    std::int64_t rateMilliHz_ = 40000;
    Ns epochNs_ = 0;        // deadlineOf(i) = epoch + phase + i*1e12/rateMilliHz
    Ns phaseNs_ = 0;
    std::uint64_t nextIndex_ = 0;  // next frame not yet issued or skipped
    bool paused_ = false;
    Ns pausedAtNs_ = 0;

    std::uint64_t issued_ = 0, skipped_ = 0, late_ = 0, phaseResets_ = 0;
    std::uint64_t overBudget_ = 0;
    Ns maxLateness_ = 0;
    double lateMean_ = 0.0, lateM2_ = 0.0;  // Welford
    double costEwmaNs_ = 0.0;
    int consecutiveOverBudget_ = 0;
    std::array<StageStats, static_cast<std::size_t>(Stage::Count)> stages_{};
};

} // namespace lumen::engine2
