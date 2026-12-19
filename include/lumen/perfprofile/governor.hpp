// LUMEN perfprofile: frame-budget governor.
// Watches real frame times and walks a quality level up/down with EMA +
// streak + cooldown hysteresis, so quality changes are rare, explainable
// and never oscillate. Thermal/battery pressure can force or cap levels.
// Pure logic: caller feeds frame ms (any clock), applies the level to a
// QualityProfile via degraded()/stepUp(), and logs Decision::reason.
#pragma once
#include "lumen/perfprofile/profile.hpp"
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::perfprofile {

enum class GovernorReason {
    None, OverBudget, Recovered, Thermal, BatteryCap, PowerModeCap, Manual
};

struct GovernorDecision {
    int level = 0;             // 0 = full preset quality, higher = cheaper
    bool changed = false;
    GovernorReason reason = GovernorReason::None;
};

struct FrameStats {
    long long frames = 0;
    long long dropped = 0;     // frame > 2x budget
    double avgMs = 0;
    double emaMs = 0;
    double p95Ms = 0;
    double worstMs = 0;
    double jitterMs = 0;       // std-dev of frame times (ring window)
    double budgetMs = 0;
    double headroom01 = 0;     // 1 - ema/budget, clamped [-1,1]
};

struct BudgetSplit {           // per-subsystem ms slices of one frame
    double renderMs, aiMs, audioMs, uiMs, otherMs, totalMs;
};

class FrameBudgetGovernor {
public:
    explicit FrameBudgetGovernor(int targetFps = 60, int maxLevel = 5);

    void setTargetFps(int fps);
    void setPowerMode(PowerMode m);       // BatterySaver floors the level
    void setBattery(int percent, bool onBattery);
    void setMaxLevel(int maxLevel);
    void reset(int level = 0);
    GovernorDecision forceLevel(int level);  // manual override, logged

    // Feed one presented frame. thermal01 in [0,1] (0 = cool/unknown).
    GovernorDecision feed(double frameMs, double thermal01 = 0.0);

    int level() const { return level_; }
    int levelFloor() const;               // min level from battery/power caps
    FrameStats stats() const;
    BudgetSplit budgetSplit() const;
    // Ordered human-readable degradations active at a level (diagnostics).
    static std::vector<std::string> degradeActions(int level);

    // Tunables (public for tests/QA; defaults are show-safe).
    int downStreakFrames = 20;    // consecutive over-budget frames to step down
    int upStreakFrames = 240;     // consecutive comfortable frames to step up
    int cooldownFrames = 120;     // min frames between automatic changes
    double overRatio = 1.15;      // EMA > budget*this counts as over
    double underRatio = 0.60;     // EMA < budget*this counts as comfortable

private:
    int clampLevel(int l) const;
    GovernorDecision applyLevel(int l, GovernorReason r);

    int targetFps_;
    int maxLevel_;
    int level_ = 0;
    PowerMode power_ = PowerMode::Balanced;
    int batteryPercent_ = -1;
    bool onBattery_ = false;
    double ema_ = 0;
    bool emaInit_ = false;
    long long frames_ = 0, dropped_ = 0;
    double sumMs_ = 0, worstMs_ = 0;
    int overStreak_ = 0, underStreak_ = 0, sinceChange_ = 1 << 30;
    static constexpr std::size_t kRing = 240;
    double ring_[kRing] = {};
    std::size_t ringPos_ = 0, ringCount_ = 0;
};

const char* governorReasonName(GovernorReason r);

} // namespace lumen::perfprofile
