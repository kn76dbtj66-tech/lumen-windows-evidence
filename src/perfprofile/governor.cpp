#include "lumen/perfprofile/governor.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::perfprofile {

FrameBudgetGovernor::FrameBudgetGovernor(int targetFps, int maxLevel)
    : targetFps_(std::clamp(targetFps, 10, 240)),
      maxLevel_(std::clamp(maxLevel, 0, 12)) {}

void FrameBudgetGovernor::setTargetFps(int fps) {
    targetFps_ = std::clamp(fps, 10, 240);
    overStreak_ = underStreak_ = 0;  // budget changed; re-earn any change
}
void FrameBudgetGovernor::setPowerMode(PowerMode m) { power_ = m; }
void FrameBudgetGovernor::setBattery(int percent, bool onBattery) {
    batteryPercent_ = percent;
    onBattery_ = onBattery;
}
void FrameBudgetGovernor::setMaxLevel(int maxLevel) {
    maxLevel_ = std::clamp(maxLevel, 0, 12);
    level_ = clampLevel(level_);
}
void FrameBudgetGovernor::reset(int level) {
    level_ = clampLevel(level);
    ema_ = 0; emaInit_ = false;
    frames_ = dropped_ = 0;
    sumMs_ = worstMs_ = 0;
    overStreak_ = underStreak_ = 0;
    sinceChange_ = 1 << 30;
    ringPos_ = ringCount_ = 0;
}

int FrameBudgetGovernor::levelFloor() const {
    int floor = 0;
    if (power_ == PowerMode::BatterySaver) floor = std::max(floor, 2);
    if (onBattery_ && batteryPercent_ >= 0) {
        if (batteryPercent_ < 20) floor = std::max(floor, 3);
        else if (batteryPercent_ < 50) floor = std::max(floor, 1);
    }
    return std::min(floor, maxLevel_);
}
int FrameBudgetGovernor::clampLevel(int l) const {
    return std::clamp(l, levelFloor(), maxLevel_);
}
GovernorDecision FrameBudgetGovernor::applyLevel(int l, GovernorReason r) {
    const int next = clampLevel(l);
    GovernorDecision d;
    d.level = next;
    d.changed = next != level_;
    d.reason = d.changed ? r : GovernorReason::None;
    if (d.changed) {
        level_ = next;
        sinceChange_ = 0;
        overStreak_ = underStreak_ = 0;
    }
    return d;
}
GovernorDecision FrameBudgetGovernor::forceLevel(int level) {
    // Manual override still respects the battery/power floor: an operator
    // cannot accidentally cook a dying laptop mid-show from this path.
    return applyLevel(level, GovernorReason::Manual);
}

GovernorDecision FrameBudgetGovernor::feed(double frameMs, double thermal01) {
    const double budget = 1000.0 / targetFps_;
    frameMs = std::clamp(frameMs, 0.0, 1000.0);
    ++frames_;
    ++sinceChange_;
    sumMs_ += frameMs;
    worstMs_ = std::max(worstMs_, frameMs);
    if (frameMs > 2.0 * budget) ++dropped_;
    ring_[ringPos_] = frameMs;
    ringPos_ = (ringPos_ + 1) % kRing;
    ringCount_ = std::min(ringCount_ + 1, kRing);
    if (!emaInit_) { ema_ = frameMs; emaInit_ = true; }
    else ema_ += 0.08 * (frameMs - ema_);  // ~12-frame time constant

    // Caps first: battery/power floor is non-negotiable.
    if (level_ < levelFloor())
        return applyLevel(levelFloor(),
                          power_ == PowerMode::BatterySaver
                              ? GovernorReason::PowerModeCap
                              : GovernorReason::BatteryCap);

    // Thermal emergency bypasses streaks but not a short cooldown, so a
    // hot machine sheds load fast without flapping every frame.
    if (thermal01 >= 0.9 && level_ < maxLevel_ && sinceChange_ >= 15)
        return applyLevel(level_ + 1, GovernorReason::Thermal);

    if (ema_ > budget * overRatio) { ++overStreak_; underStreak_ = 0; }
    else if (ema_ < budget * underRatio) { ++underStreak_; overStreak_ = 0; }
    else { overStreak_ = 0; underStreak_ = 0; }  // hysteresis dead-band

    if (overStreak_ >= downStreakFrames && sinceChange_ >= cooldownFrames &&
        level_ < maxLevel_)
        return applyLevel(level_ + 1, GovernorReason::OverBudget);
    if (underStreak_ >= upStreakFrames && sinceChange_ >= cooldownFrames &&
        level_ > levelFloor() && thermal01 < 0.75)
        return applyLevel(level_ - 1, GovernorReason::Recovered);
    return GovernorDecision{level_, false, GovernorReason::None};
}

FrameStats FrameBudgetGovernor::stats() const {
    FrameStats s;
    s.frames = frames_;
    s.dropped = dropped_;
    s.budgetMs = 1000.0 / targetFps_;
    s.avgMs = frames_ > 0 ? sumMs_ / static_cast<double>(frames_) : 0;
    s.emaMs = emaInit_ ? ema_ : 0;
    s.worstMs = worstMs_;
    s.headroom01 = emaInit_
        ? std::clamp(1.0 - ema_ / s.budgetMs, -1.0, 1.0) : 0;
    if (ringCount_ > 0) {
        std::vector<double> v(ring_, ring_ + ringCount_);
        std::sort(v.begin(), v.end());
        const std::size_t idx = std::min(
            v.size() - 1,
            static_cast<std::size_t>(std::ceil(0.95 * v.size())) - 1);
        s.p95Ms = v[idx];
        double mean = 0;
        for (double x : v) mean += x;
        mean /= static_cast<double>(v.size());
        double var = 0;
        for (double x : v) var += (x - mean) * (x - mean);
        s.jitterMs = std::sqrt(var / static_cast<double>(v.size()));
    }
    return s;
}

BudgetSplit FrameBudgetGovernor::budgetSplit() const {
    const double total = 1000.0 / targetFps_;
    // Audio (DMX tick + analysis) is protected: its slice never shrinks
    // below 1.5 ms even at 120 fps; render absorbs the squeeze.
    BudgetSplit b;
    b.audioMs = std::max(1.5, total * 0.12);
    b.aiMs = total * 0.15;
    b.uiMs = total * 0.10;
    b.otherMs = total * 0.08;
    b.renderMs = std::max(0.0, total - b.audioMs - b.aiMs - b.uiMs - b.otherMs);
    b.totalMs = b.renderMs + b.aiMs + b.audioMs + b.uiMs + b.otherMs;
    return b;
}

std::vector<std::string> FrameBudgetGovernor::degradeActions(int level) {
    static const char* steps[] = {
        "full preset quality",
        "background blur + reflections off",
        "soft shadows off, particles halved",
        "volumetric steps reduced, AA reduced",
        "render scale reduced, shadow resolution halved",
        "beam cap + visualizer rate reduced, AI cadence halved",
        "minimum quality floor (show-safe)",
    };
    std::vector<std::string> out;
    const int n = std::clamp(level, 0, 6);
    for (int i = 1; i <= n; ++i) out.emplace_back(steps[i]);
    if (out.empty()) out.emplace_back(steps[0]);
    return out;
}

const char* governorReasonName(GovernorReason r) {
    switch (r) {
        case GovernorReason::None: return "none";
        case GovernorReason::OverBudget: return "over-budget";
        case GovernorReason::Recovered: return "recovered";
        case GovernorReason::Thermal: return "thermal";
        case GovernorReason::BatteryCap: return "battery-cap";
        case GovernorReason::PowerModeCap: return "power-mode-cap";
        case GovernorReason::Manual: return "manual";
    }
    return "none";
}

} // namespace lumen::perfprofile
