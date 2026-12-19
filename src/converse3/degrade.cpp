// converse3: low-power degrade policy, hysteresis governor, throughput.
#include "lumen/converse3/converse3.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::converse3 {
namespace {
int levelRank(DegradeLevel l) { return static_cast<int>(l); }
AiTier stepDownTier(AiTier t, int steps) {
    int v = static_cast<int>(t) - steps;
    return static_cast<AiTier>(
        std::max(v, static_cast<int>(AiTier::RulesOnly)));
}
}  // namespace

const char* toString(DegradeLevel l) {
    switch (l) {
        case DegradeLevel::Full: return "full";
        case DegradeLevel::Reduced: return "reduced";
        case DegradeLevel::Minimal: return "minimal";
        case DegradeLevel::RulesOnly: return "rules-only";
        case DegradeLevel::Emergency: return "emergency";
    }
    return "full";
}

DegradeDecision evaluateDegrade(const TierPlan& base,
                                const PowerState& power) {
    DegradeDecision d;
    DegradeLevel level = DegradeLevel::Full;
    auto raise = [&](DegradeLevel l, const std::string& why) {
        if (levelRank(l) > levelRank(level)) level = l;
        d.reasons.push_back(why);
    };
    if (power.mode == PowerMode::BatterySaver)
        raise(DegradeLevel::Minimal, "battery-saver power mode");
    if (power.onBattery && power.batteryPercent >= 0) {
        const int b = power.batteryPercent;
        if (b < 10) raise(DegradeLevel::Emergency, "battery below 10%");
        else if (b < 20) raise(DegradeLevel::RulesOnly, "battery below 20%");
        else if (b < 35) raise(DegradeLevel::Minimal, "battery below 35%");
        else if (b < 50) raise(DegradeLevel::Reduced, "battery below 50%");
    }
    if (power.thermal01 >= 0.97)
        raise(DegradeLevel::Emergency, "thermal pressure critical");
    else if (power.thermal01 >= 0.95)
        raise(DegradeLevel::RulesOnly, "thermal pressure high");
    else if (power.thermal01 >= 0.85)
        raise(DegradeLevel::Minimal, "thermal pressure elevated");
    else if (power.thermal01 >= 0.75)
        raise(DegradeLevel::Reduced, "warming up");
    if (power.cpuLoad01 >= 0.95)
        raise(DegradeLevel::RulesOnly, "CPU saturated by show/OS");
    else if (power.cpuLoad01 >= 0.85)
        raise(DegradeLevel::Minimal, "CPU load high");
    else if (power.cpuLoad01 >= 0.70)
        raise(DegradeLevel::Reduced, "CPU load elevated");
    if (power.freeRamMb > 0) {
        if (power.freeRamMb < 256)
            raise(DegradeLevel::Emergency, "free RAM below 256 MB");
        else if (power.freeRamMb < base.ramBudgetMb)
            raise(DegradeLevel::Minimal, "free RAM below model budget");
    }
    if (power.liveShow) {
        // Audience present: protect frame latency. Cap threads always;
        // on battery, also shed one degrade level of LM work.
        d.reasons.push_back("live show: LM threads capped");
        if (power.onBattery)
            raise(DegradeLevel::Reduced, "live show on battery");
    }
    d.level = level;

    TierPlan plan = base;
    const int cores = std::max(1, power.logicalCores);
    switch (level) {
        case DegradeLevel::Full:
            break;
        case DegradeLevel::Reduced:
            plan = planForTier(stepDownTier(base.tier, 1), cores);
            plan.ragChunks = std::max<std::size_t>(3, base.ragChunks - 1);
            break;
        case DegradeLevel::Minimal:
            plan = planForTier(
                std::min(base.tier, AiTier::Tiny), cores);
            plan.ragChunks = 3;
            plan.maxReplyTokens = std::min<std::size_t>(
                plan.maxReplyTokens ? plan.maxReplyTokens : 128, 128);
            plan.contextTokens = std::min<std::size_t>(
                plan.contextTokens ? plan.contextTokens : 2048, 2048);
            plan.evidenceTokens = std::min<std::size_t>(
                plan.evidenceTokens ? plan.evidenceTokens : 800, 800);
            plan.timeoutMs = std::min(plan.timeoutMs ? plan.timeoutMs : 5000,
                                      5000.0);
            plan.streamingAllowed = false;
            break;
        case DegradeLevel::RulesOnly:
        case DegradeLevel::Emergency:
            plan = planForTier(AiTier::RulesOnly, cores);
            plan.ragChunks = level == DegradeLevel::Emergency ? 3 : 5;
            break;
    }
    // Never upgrade beyond the base plan via the degrade path.
    if (static_cast<int>(plan.tier) > static_cast<int>(base.tier))
        plan = base;
    if (power.liveShow && plan.lmAllowed)
        plan.threads = std::max(1, std::min(plan.threads, cores / 4));
    plan.threads = std::max(1, std::min(plan.threads, cores));
    d.plan = plan;
    if (d.reasons.empty()) d.reasons.push_back("no power pressure");
    return d;
}

DegradeGovernor::DegradeGovernor(TierPlan base, Config cfg)
    : base_(base), cfg_(cfg) {
    current_.plan = base;
}
void DegradeGovernor::setBasePlan(TierPlan base) {
    base_ = base;
    started_ = false;  // re-evaluate from scratch on next sample
    betterStreak_ = 0;
}
DegradeDecision DegradeGovernor::update(const PowerState& power,
                                        double nowSeconds) {
    DegradeDecision want = evaluateDegrade(base_, power);
    if (!started_) {
        started_ = true;
        level_ = want.level;
        current_ = want;
        lastChangeAt_ = nowSeconds;
        return current_;
    }
    if (levelRank(want.level) > levelRank(level_)) {
        // Worse pressure: shed load immediately, no cooldown.
        level_ = want.level;
        current_ = want;
        lastChangeAt_ = nowSeconds;
        betterStreak_ = 0;
        ++downgrades_;
        return current_;
    }
    if (levelRank(want.level) < levelRank(level_)) {
        ++betterStreak_;
        const bool cooled =
            nowSeconds - lastChangeAt_ >= cfg_.cooldownSeconds;
        if (betterStreak_ >= cfg_.upgradeSamples && cooled) {
            // Recover one level at a time toward the evaluated level.
            level_ = static_cast<DegradeLevel>(levelRank(level_) - 1);
            lastChangeAt_ = nowSeconds;
            betterStreak_ = 0;
            ++upgrades_;
            // Re-derive the plan for the recovered level by evaluating
            // with pressure clamped: reuse `want` when fully recovered,
            // else synthesize the intermediate level's plan.
            if (level_ == want.level) {
                current_ = want;
            } else {
                PowerState clamped = power;
                // Force the intermediate level via thermal pressure.
                clamped.thermal01 = level_ == DegradeLevel::Reduced   ? 0.8
                                    : level_ == DegradeLevel::Minimal ? 0.9
                                    : level_ == DegradeLevel::RulesOnly
                                        ? 0.96
                                        : 0.0;
                clamped.onBattery = false;
                clamped.cpuLoad01 = 0;
                clamped.freeRamMb = 0;
                clamped.mode = PowerMode::Balanced;
                clamped.liveShow = power.liveShow;
                current_ = evaluateDegrade(base_, clamped);
                current_.reasons.push_back("recovering (hysteresis)");
            }
            return current_;
        }
        DegradeDecision held = current_;
        held.reasons.push_back(
            "headroom seen; holding level until sustained + cooldown");
        return held;
    }
    betterStreak_ = 0;
    current_ = want;
    return current_;
}

void ThroughputMonitor::record(const GenerationResult& r) {
    recordTurn(r.latencyMs, r.generatedTokens,
               r.finish == FinishReason::Timeout);
}
void ThroughputMonitor::recordTurn(double latencyMs,
                                   std::size_t generatedTokens,
                                   bool timedOut) {
    if (timedOut) {
        ++timeoutStreak_;
        ++slowStreak_;
        return;
    }
    timeoutStreak_ = 0;
    if (latencyMs <= 0 || generatedTokens == 0) return;
    const double tps = generatedTokens / (latencyMs / 1000.0);
    emaTps_ = samples_ == 0 ? tps : 0.6 * emaTps_ + 0.4 * tps;
    ++samples_;
    // Slow is judged against the plan in shouldDegrade(); here we only
    // track absolute slowness (<3 tok/s is unusable interactively).
    if (tps < 3.0) ++slowStreak_; else slowStreak_ = 0;
}
bool ThroughputMonitor::shouldDegrade(const TierPlan& plan) const {
    if (!plan.lmAllowed) return false;
    if (timeoutStreak_ >= 2) return true;
    if (slowStreak_ >= 3) return true;
    return samples_ >= 3 && plan.minTokensPerSec > 0 &&
           emaTps_ < plan.minTokensPerSec;
}
TierPlan ThroughputMonitor::degradedPlan(const TierPlan& plan) {
    TierPlan next = planForTier(stepDownTier(plan.tier, 1),
                                std::max(2, plan.threads * 2));
    reset();
    return next;
}
void ThroughputMonitor::reset() {
    emaTps_ = 0;
    samples_ = 0;
    timeoutStreak_ = 0;
    slowStreak_ = 0;
}

double estimateEnergyMwh(const TierPlan& plan,
                         std::size_t generatedTokens) {
    if (!plan.lmAllowed || generatedTokens == 0) return 0;
    // Planning figure: ~0.02 mWh/token at Tiny scaling with params.
    const double perToken = 0.02 * std::max(0.5, plan.paramsB) / 0.5;
    return perToken * static_cast<double>(generatedTokens);
}

}  // namespace lumen::converse3
