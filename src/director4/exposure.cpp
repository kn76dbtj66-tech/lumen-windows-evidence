#include "lumen/director4/exposure.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director4 {
namespace {
bool isBlackout(const d2::Intent& in) {
    if (in.intensity != 0 || in.strobeHz != 0) return false;
    for (const auto& [zone, w] : in.zoneWeights) if (w != 0) return false;
    return true;
}
void addInto(ExposureTotals& t, const ExposureTotals& d) {
    t.strobeSec += d.strobeSec;
    t.highIntensitySec += d.highIntensitySec;
    t.audienceWeightedSec += d.audienceWeightedSec;
    t.dose += d.dose;
    t.heldSec += d.heldSec;
}
} // namespace

bool ExposureConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (windowMs < 60000 || windowMs > 3600000)
        return bad("windowMs must be [60000,3600000]");
    for (double v : {strobeBudgetSec, highIntensityBudgetSec,
                     audienceBudgetSec, doseBudget})
        if (!std::isfinite(v) || v <= 0) return bad("exposure budgets must be > 0");
    if (!d2::finite01(nearBudgetFraction) || nearBudgetFraction < 0.5)
        return bad("nearBudgetFraction must be [0.5,1]");
    return true;
}

void ExposureLedger::noteGranted(const d2::Intent& granted,
                                 d3::Situation19 kind, double durationSec,
                                 std::int64_t nowMs) {
    if (kind == d3::Situation19::Emergency) return;  // egress is not dose
    if (!std::isfinite(durationSec) || durationSec <= 0) return;
    const double dt = std::min(durationSec, 3600.0);
    const double intensity = d2::clamp01(granted.intensity);
    const double strobe = d2::clampd(granted.strobeHz, 0, 3.0);
    ExposureTotals d;
    d.heldSec = dt;
    if (strobe > 0) d.strobeSec = dt;
    if (intensity > 0.8) d.highIntensitySec = dt;
    d.audienceWeightedSec =
        dt * intensity * d2::clamp01(granted.zoneWeight(d2::kZoneAudience, 0));
    d.dose = dt * intensity * intensity * (1.0 + strobe / 3.0);
    samples_.push_back({nowMs, d});
    addInto(show_, d);
    // Prune samples far outside any plausible window query.
    while (!samples_.empty() &&
           nowMs - samples_.front().atMs > cfg_.windowMs * 2)
        samples_.pop_front();
}

ExposureTotals ExposureLedger::windowTotals(std::int64_t nowMs) const {
    ExposureTotals t;
    for (const auto& s : samples_)
        if (nowMs - s.atMs <= cfg_.windowMs && s.atMs <= nowMs)
            addInto(t, s.delta);
    return t;
}

double ExposureLedger::headroom(std::int64_t nowMs) const {
    const ExposureTotals t = windowTotals(nowMs);
    const double h = std::min({
        1.0 - t.strobeSec / cfg_.strobeBudgetSec,
        1.0 - t.highIntensitySec / cfg_.highIntensityBudgetSec,
        1.0 - t.audienceWeightedSec / cfg_.audienceBudgetSec,
        1.0 - t.dose / cfg_.doseBudget});
    return d2::clamp01(h);
}
bool ExposureLedger::restRecommended(std::int64_t nowMs) const {
    return headroom(nowMs) < 0.2;
}
double ExposureLedger::suggestedRestSec(std::int64_t nowMs) const {
    const double h = headroom(nowMs);
    if (h >= 0.2) return 0;
    // Rest until the oldest in-window sample ages out, capped at 5 min:
    // a suggestion for the operator/Director, not an enforced blackout.
    std::int64_t oldest = nowMs;
    for (const auto& s : samples_)
        if (nowMs - s.atMs <= cfg_.windowMs) { oldest = s.atMs; break; }
    const double untilAged = (cfg_.windowMs - (nowMs - oldest)) / 1000.0;
    return d2::clampd(untilAged * (0.2 - h) / 0.2, 5.0, 300.0);
}

GuardedExposure ExposureLedger::applyExposure(const d2::Intent& granted,
                                              d3::Situation19 kind,
                                              std::int64_t nowMs) const {
    GuardedExposure out;
    out.intent = granted;
    out.headroom = headroom(nowMs);
    if (kind == d3::Situation19::Emergency || isBlackout(granted))
        return out;
    const ExposureTotals t = windowTotals(nowMs);
    const double near = cfg_.nearBudgetFraction;
    // Strobe: scale down as its budget runs out, cut at exhaustion.
    if (out.intent.strobeHz > 0) {
        const double used = t.strobeSec / cfg_.strobeBudgetSec;
        if (used >= 1.0) {
            out.intent.strobeHz = 0;
            out.codes.push_back("exposure:strobe_budget_exhausted");
        } else if (used >= near) {
            const double scale = (1.0 - used) / (1.0 - near);
            out.intent.strobeHz *= d2::clamp01(scale);
            out.codes.push_back("exposure:strobe_budget_near");
        }
        if (out.intent.strobeHz == 0 &&
            out.intent.movement == d2::Movement::StrobeBurst) {
            out.intent.movement = d2::Movement::BeatPulse;
            out.codes.push_back("exposure:strobe_burst_downgraded");
        }
    }
    // High-intensity / dose: cap intensity, never raise it.
    const double hiUsed = t.highIntensitySec / cfg_.highIntensityBudgetSec;
    const double doseUsed = t.dose / cfg_.doseBudget;
    if ((hiUsed >= 1.0 || doseUsed >= 1.0) && out.intent.intensity > 0.7) {
        out.intent.intensity = 0.7;
        out.codes.push_back(hiUsed >= 1.0
                                ? "exposure:high_intensity_budget_exhausted"
                                : "exposure:dose_budget_exhausted");
    } else if ((hiUsed >= near || doseUsed >= near) &&
               out.intent.intensity > 0.85) {
        out.intent.intensity = 0.85;
        out.codes.push_back("exposure:intensity_budget_near");
    }
    // Audience budget: cap the audience zone only.
    const double audUsed = t.audienceWeightedSec / cfg_.audienceBudgetSec;
    auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
    if (aud != out.intent.zoneWeights.end()) {
        if (audUsed >= 1.0 && aud->second > 0.1) {
            aud->second = 0.1;
            out.codes.push_back("exposure:audience_budget_exhausted");
        } else if (audUsed >= near && aud->second > 0.3) {
            aud->second = 0.3;
            out.codes.push_back("exposure:audience_budget_near");
        }
    }
    std::sort(out.codes.begin(), out.codes.end());
    out.codes.erase(std::unique(out.codes.begin(), out.codes.end()),
                    out.codes.end());
    return out;
}
void ExposureLedger::reset() {
    samples_.clear();
    show_ = ExposureTotals{};
}

// --- Degradation ladder -------------------------------------------------
const char* toString(Degradation d) {
    switch (d) {
        case Degradation::Full: return "full";
        case Degradation::Degraded: return "degraded";
        case Degradation::Conservative: return "conservative";
        case Degradation::HouseHold: return "house_hold";
        case Degradation::Emergency: return "emergency";
    }
    return "full";
}

Degradation degradationFor(std::int64_t stalenessMs, double confidence,
                           bool emergency, bool silence) {
    if (emergency) return Degradation::Emergency;
    const double conf = d2::clamp01(confidence);
    const std::int64_t stale = std::max<std::int64_t>(0, stalenessMs);
    if (stale > 10000 || conf < 0.15) return Degradation::HouseHold;
    if (stale > 3000 || conf < 0.35) return Degradation::Conservative;
    if (stale > 1000 || conf < 0.55 || silence) return Degradation::Degraded;
    return Degradation::Full;
}
double degradationCeilingFactor(Degradation d) {
    switch (d) {
        case Degradation::Full: return 1.0;
        case Degradation::Degraded: return 0.85;
        case Degradation::Conservative: return 0.6;
        case Degradation::HouseHold: return 0.35;
        case Degradation::Emergency: return 1.0;  // egress, not stage
    }
    return 1.0;
}

GuardedDegradation applyDegradation(const d2::Intent& granted,
                                    Degradation level, bool blackout) {
    GuardedDegradation out;
    out.intent = granted;
    out.level = level;
    if (level == Degradation::Emergency || level == Degradation::Full)
        return out;
    if (blackout || isBlackout(granted)) return out;  // blackout held
    const double factor = degradationCeilingFactor(level);
    if (out.intent.intensity > 0) {
        out.intent.intensity = d2::clamp01(out.intent.intensity * factor);
        out.codes.push_back(std::string("degradation:ceiling:") + toString(level));
    }
    if (level == Degradation::Conservative || level == Degradation::HouseHold) {
        if (out.intent.strobeHz > 0) {
            out.intent.strobeHz = 0;
            out.codes.push_back("degradation:no_strobe");
        }
        if (out.intent.movement == d2::Movement::StrobeBurst ||
            out.intent.movement == d2::Movement::FastChase) {
            out.intent.movement = d2::Movement::SlowSweep;
            out.codes.push_back("degradation:movement_calmed");
        }
        out.intent.movementSpeed = std::min(out.intent.movementSpeed, 0.3);
    }
    if (level == Degradation::HouseHold) {
        // The one allowed raise: house comfort/egress floor while the
        // Director is blind. Stage intensity above only ever fell.
        double& house = out.intent.zoneWeights[d2::kZoneHouse];
        if (house < 0.4) {
            house = 0.4;
            out.codes.push_back("degradation:house_floor");
        }
        double& aud = out.intent.zoneWeights[d2::kZoneAudience];
        if (aud > 0.2) {
            aud = 0.2;
            out.codes.push_back("degradation:audience_capped");
        }
    }
    std::sort(out.codes.begin(), out.codes.end());
    out.codes.erase(std::unique(out.codes.begin(), out.codes.end()),
                    out.codes.end());
    return out;
}

void RecoveryRamp::noteLoss(std::int64_t /*nowMs*/) {
    lost_ = true;
    signalBackMs_ = -1;
}
void RecoveryRamp::noteSignal(std::int64_t nowMs) {
    if (lost_ && signalBackMs_ < 0) signalBackMs_ = nowMs;
    lost_ = false;
}
double RecoveryRamp::factor(std::int64_t nowMs) const {
    if (lost_) return 0.35;
    if (signalBackMs_ < 0) return 1.0;
    const double ramp = std::isfinite(rampSec_) && rampSec_ > 0 ? rampSec_ : 4.0;
    const double t = std::max<std::int64_t>(0, nowMs - signalBackMs_) / 1000.0;
    if (t >= ramp) return 1.0;
    return 0.35 + 0.65 * (t / ramp);
}
bool RecoveryRamp::recovering(std::int64_t nowMs) const {
    return !lost_ && signalBackMs_ >= 0 && factor(nowMs) < 1.0;
}
void RecoveryRamp::reset() {
    lost_ = false;
    signalBackMs_ = -1;
}

} // namespace lumen::director4
