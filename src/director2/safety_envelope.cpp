#include "lumen/director2/safety_envelope.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director2 {

bool EnvelopeConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!std::isfinite(maxStrobeHz) || maxStrobeHz < 0 || maxStrobeHz > 30)
        return bad("maxStrobeHz out of [0,30]");
    if (maxFlashesPerMinute < 0) return bad("maxFlashesPerMinute negative");
    if (!finite01(maxIntensity) || !finite01(lowConfidenceCap) ||
        !finite01(audienceMaxIntensity) || !finite01(staleCap) ||
        !finite01(minConfidence) || !finite01(redDominance))
        return bad("normalized envelope field out of [0,1]");
    if (!std::isfinite(maxIntensityRisePerSec) || maxIntensityRisePerSec <= 0)
        return bad("maxIntensityRisePerSec must be > 0");
    if (!std::isfinite(minTransitionSec) || minTransitionSec < 0)
        return bad("minTransitionSec negative");
    if (staleAfterMs < 0) return bad("staleAfterMs negative");
    return true;
}
double EnvelopeConfig::effectiveMaxStrobeHz() const {
    return photosensitiveMode ? 0.0 : clampd(maxStrobeHz, 0, 30);
}
double EnvelopeConfig::effectiveMaxIntensity() const {
    return photosensitiveMode ? std::min(clamp01(maxIntensity), 0.7)
                               : clamp01(maxIntensity);
}
double EnvelopeConfig::effectiveRisePerSec() const {
    const double r = std::isfinite(maxIntensityRisePerSec) && maxIntensityRisePerSec > 0
                         ? maxIntensityRisePerSec : 2.0;
    return photosensitiveMode ? std::min(r, 0.5) : r;
}
bool OperatorState::valid(std::string* err) const {
    if (!finite01(grandMaster)) { if (err) *err = "grandMaster out of [0,1]"; return false; }
    if (manualOverride) return manualIntent.valid(err);
    return true;
}
bool GuardedIntent::blackedOut() const {
    return containsCode(violations, "blackout");
}

Intent failSafeIntent(bool emergency) {
    Intent in;
    in.situation = emergency ? SituationKind::Emergency : SituationKind::Unknown;
    in.paletteHues = {0.09};
    in.saturation = 0;
    in.intensity = emergency ? 1.0 : 0.25;
    in.contrast = 0;
    in.movement = Movement::Static;
    in.spatial = Spatial::FullStage;
    in.transition = Transition::Fade;
    in.transitionSec = emergency ? 0.2 : 2.0;
    in.strobeHz = 0;
    in.beamSpread = 1.0;
    for (const char* z : {kZoneFront, kZoneCenter, kZoneLeft, kZoneRight, kZoneBack,
                          kZoneOverhead, kZoneFloor, kZoneAudience, kZoneHouse})
        in.zoneWeights[z] = emergency ? 1.0 : (std::string(z) == kZoneHouse ? 0.6 : 0.4);
    in.confidence = 1.0;
    in.rationale = {emergency ? "emergency:house_full_effects_off"
                              : "failsafe:stale_or_invalid_input"};
    return in;
}

GuardedIntent SafetyEnvelope::apply(const Intent& requested, const OperatorState& op,
                                    std::int64_t nowMs,
                                    std::int64_t situationAtMs) const {
    GuardedIntent g;
    auto& v = g.violations;
    const bool emergency = requested.situation == SituationKind::Emergency;
    Intent in;
    if (emergency) {
        in = failSafeIntent(true);          // beats blackout: egress light
        v.push_back("emergency_override");
    } else if (op.blackout) {
        in = requested;
        in.intensity = 0; in.strobeHz = 0;
        for (auto& [id, w] : in.zoneWeights) w = 0;
        v.push_back("blackout");
    } else if (op.manualOverride) {
        in = op.manualIntent;
        v.push_back("manual_override");
    } else {
        in = requested;
    }
    // Repair malformed intents rather than rendering garbage.
    for (auto& fix : in.normalize()) v.push_back("normalized:" + fix);

    const bool stale = !emergency && situationAtMs >= 0 &&
                       nowMs - situationAtMs > cfg_.staleAfterMs;
    if (stale) {
        if (in.intensity > cfg_.staleCap) { in.intensity = cfg_.staleCap; }
        in.strobeHz = 0;
        in.movement = Movement::Static;
        in.movementAmplitude = in.movementSpeed = 0;
        v.push_back("stale_input_failsafe");
    }
    // Confidence floor: unsure looks are dim and never strobe.
    if (!emergency && in.confidence < cfg_.minConfidence) {
        if (in.intensity > cfg_.lowConfidenceCap) in.intensity = cfg_.lowConfidenceCap;
        if (in.strobeHz > 0) in.strobeHz = 0;
        v.push_back("low_confidence_cap");
    }
    // Grand master + ceiling (emergency house light ignores grand master:
    // egress lighting must not depend on a fader position).
    if (!emergency) {
        const double gm = clamp01(op.grandMaster);
        if (gm < 1.0) { in.intensity *= gm; v.push_back("grand_master"); }
        if (in.intensity > cfg_.effectiveMaxIntensity()) {
            in.intensity = cfg_.effectiveMaxIntensity();
            v.push_back("intensity_ceiling");
        }
    }
    // Slew limit on rises only; falls (dimming/blackout) are instant.
    if (!emergency && lastApplyMs_ >= 0 && nowMs > lastApplyMs_) {
        const double dt = (nowMs - lastApplyMs_) / 1000.0;
        const double maxRise = cfg_.effectiveRisePerSec() * dt;
        if (in.intensity > lastIntensity_ + maxRise) {
            in.intensity = lastIntensity_ + maxRise;
            v.push_back("slew_limit");
        }
    }
    // Strobe: rate cap, red rule, budget, photosensitive mode.
    if (in.strobeHz > 0) {
        if (cfg_.photosensitiveMode) {
            in.strobeHz = 0; v.push_back("photosensitive_no_strobe");
        } else {
            if (in.strobeHz > cfg_.effectiveMaxStrobeHz()) {
                in.strobeHz = cfg_.effectiveMaxStrobeHz();
                v.push_back("strobe_rate_cap");
            }
            bool redPalette = false;
            for (std::size_t i = 0; i < in.paletteHues.size(); ++i)
                if (redRatio(in.paletteColor(i, 1.0)) >= cfg_.redDominance ||
                    (hueDistance(in.paletteHues[i], 0.0) <= 0.03 &&
                     in.saturation >= 0.8))
                    redPalette = true;
            if (!cfg_.allowRedStrobe && redPalette) {
                in.strobeHz = 0; v.push_back("red_strobe_denied");
            }
            if (in.strobeHz > 0 && strobeBudgetExhausted(nowMs)) {
                in.strobeHz = 0; v.push_back("strobe_budget_exhausted");
            }
        }
        if (in.strobeHz == 0 && in.movement == Movement::StrobeBurst)
            in.movement = Movement::BeatPulse;
    }
    // Audience/house zone weights are capped even for audience washes
    // (emergency excepted: house full is the point).
    if (!emergency) {
        for (const char* z : {kZoneAudience, kZoneHouse}) {
            auto it = in.zoneWeights.find(z);
            if (it != in.zoneWeights.end() && it->second > cfg_.audienceMaxIntensity) {
                it->second = cfg_.audienceMaxIntensity;
                v.push_back(std::string("audience_cap:") + z);
            }
        }
    }
    if (in.transitionSec < cfg_.minTransitionSec) {
        in.transitionSec = cfg_.minTransitionSec;
        if (in.transition == Transition::Snap) in.transition = Transition::Fade;
        v.push_back("min_transition");
    }
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    lastIntensity_ = in.intensity;
    lastApplyMs_ = nowMs;
    g.intent = in;
    return g;
}

void SafetyEnvelope::noteFlashes(int count, std::int64_t nowMs) {
    for (int i = 0; i < count; ++i) flashTimesMs_.push_back(nowMs);
    while (!flashTimesMs_.empty() && nowMs - flashTimesMs_.front() > 60000)
        flashTimesMs_.pop_front();
}
int SafetyEnvelope::flashesInLastMinute(std::int64_t nowMs) const {
    int n = 0;
    for (auto t : flashTimesMs_) if (nowMs - t <= 60000 && t <= nowMs) ++n;
    return n;
}
bool SafetyEnvelope::strobeBudgetExhausted(std::int64_t nowMs) const {
    return cfg_.maxFlashesPerMinute >= 0 &&
           flashesInLastMinute(nowMs) >= cfg_.maxFlashesPerMinute;
}
void SafetyEnvelope::reset() {
    flashTimesMs_.clear();
    lastIntensity_ = 0;
    lastApplyMs_ = -1;
}
std::string explainGuarded(const GuardedIntent& g) {
    if (g.violations.empty()) return "Envelope: intent granted unchanged.";
    return "Envelope applied: " + join(g.violations, ", ") + ".";
}

} // namespace lumen::director2
