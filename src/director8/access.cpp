#include "lumen/director8/access.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director8 {
namespace {
bool finite(double v) { return std::isfinite(v); }
void downgradeStrobe(d2::Intent& in) {
    if (in.strobeHz <= 0 && in.movement == d2::Movement::StrobeBurst)
        in.movement = d2::Movement::BeatPulse;
}
} // namespace

std::optional<AccessNeeds> parseAccessNeeds(const std::string& text) {
    if (text.empty()) return std::nullopt;
    if (text == "standard") return AccessNeeds{};
    AccessNeeds out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t plus = text.find('+', pos);
        const std::string tok = text.substr(
            pos, plus == std::string::npos ? std::string::npos : plus - pos);
        bool* slot = nullptr;
        if (tok == "relaxed") slot = &out.relaxed;
        else if (tok == "photosensitive_strict")
            slot = &out.photosensitiveStrict;
        else if (tok == "low_vision") slot = &out.lowVision;
        else return std::nullopt;
        if (*slot) return std::nullopt;  // duplicate need
        *slot = true;
        if (plus == std::string::npos) break;
        pos = plus + 1;
        if (pos == text.size()) return std::nullopt;  // trailing '+'
    }
    return out;
}

std::string toString(const AccessNeeds& n) {
    if (!n.any()) return "standard";
    std::string out;
    auto add = [&](bool on, const char* id) {
        if (!on) return;
        if (!out.empty()) out += '+';
        out += id;
    };
    add(n.relaxed, "relaxed");
    add(n.photosensitiveStrict, "photosensitive_strict");
    add(n.lowVision, "low_vision");
    return out;
}

bool AccessConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(relaxedIntensityCap) || relaxedIntensityCap <= 0)
        return fail("access_relaxed_intensity_cap");
    if (!d2::finite01(relaxedMovementCap))
        return fail("access_relaxed_movement_cap");
    if (!d2::finite01(relaxedAudienceCap))
        return fail("access_relaxed_audience_cap");
    if (!finite(relaxedMinTransitionSec) || relaxedMinTransitionSec < 0 ||
        relaxedMinTransitionSec > 30)
        return fail("access_relaxed_transition");
    if (!d2::finite01(strictIntensityCap) || strictIntensityCap <= 0)
        return fail("access_strict_intensity_cap");
    if (!finite(strictStrobeCapHz) || strictStrobeCapHz < 0 ||
        strictStrobeCapHz > 30)
        return fail("access_strict_strobe_cap");
    if (!d2::finite01(strictContrastCap) || strictContrastCap <= 0)
        return fail("access_strict_contrast_cap");
    if (!finite(strictMinTransitionSec) || strictMinTransitionSec < 0 ||
        strictMinTransitionSec > 30)
        return fail("access_strict_transition");
    if (!d2::finite01(lowVisionIntensityFloor))
        return fail("access_low_vision_intensity_floor");
    if (!d2::finite01(lowVisionContrastFloor))
        return fail("access_low_vision_contrast_floor");
    return true;
}

AccessAssessment assessAccess(const AccessNeeds& needs,
                              const AccessConfig& cfgIn) {
    const AccessConfig cfg = cfgIn.valid() ? cfgIn : AccessConfig{};
    AccessAssessment a;
    if (needs.relaxed) {
        a.intensityCap = std::min(a.intensityCap, cfg.relaxedIntensityCap);
        a.movementCap = std::min(a.movementCap, cfg.relaxedMovementCap);
        a.audienceCap = std::min(a.audienceCap, cfg.relaxedAudienceCap);
        a.minTransitionSec =
            std::max(a.minTransitionSec, cfg.relaxedMinTransitionSec);
        a.codes.push_back("access:relaxed_caps");
    }
    if (needs.photosensitiveStrict) {
        a.intensityCap = std::min(a.intensityCap, cfg.strictIntensityCap);
        a.contrastCap = std::min(a.contrastCap, cfg.strictContrastCap);
        a.strobeCapHz = a.strobeCapHz < 0
            ? cfg.strictStrobeCapHz
            : std::min(a.strobeCapHz, cfg.strictStrobeCapHz);
        a.minTransitionSec =
            std::max(a.minTransitionSec, cfg.strictMinTransitionSec);
        a.codes.push_back("access:photosensitive_strict_caps");
    }
    if (needs.lowVision) a.codes.push_back("access:low_vision_recorded");
    // The honest conflict: relaxed caps the very intensity low-vision
    // asks to keep. Caps win (tighten-only); the shortfall is
    // reported per-look in applyAccess, and flagged here up front.
    a.conflict = needs.lowVision &&
                 (a.intensityCap < cfg.lowVisionIntensityFloor ||
                  a.contrastCap < cfg.lowVisionContrastFloor);
    if (a.conflict) a.codes.push_back("access:relaxed_low_vision_conflict");
    a.active = needs.relaxed || needs.photosensitiveStrict;
    if (!needs.any()) a.codes.push_back("access:standard_no_caps");
    return a;
}

GuardedAccess applyAccess(const d2::Intent& granted, d3::Situation19 kind,
                          const AccessNeeds& needs,
                          const AccessConfig& cfgIn) {
    const AccessConfig cfg = cfgIn.valid() ? cfgIn : AccessConfig{};
    GuardedAccess out;
    out.intent = granted;
    out.assessment = assessAccess(needs, cfg);
    for (auto& c : out.assessment.codes) out.codes.push_back(c);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("access:emergency_passthrough");
        return out;
    }
    const AccessAssessment& a = out.assessment;
    const bool house = d3::isHouse19(kind);
    const bool blackout = !(granted.intensity > 0);
    // Strobe cap binds everywhere except emergency (above).
    if (a.strobeCapHz >= 0 && out.intent.strobeHz > a.strobeCapHz) {
        out.intent.strobeHz = a.strobeCapHz;
        out.codes.push_back(a.strobeCapHz <= 0
                                ? "access:strobe_removed"
                                : "access:strobe_capped");
    }
    downgradeStrobe(out.intent);
    if (house) {
        if (a.active && a.intensityCap < out.intent.intensity)
            out.codes.push_back("access:house_never_dimmed");
        out.intent.normalize();
        return out;
    }
    if (out.intent.intensity > a.intensityCap) {
        out.intent.intensity = a.intensityCap;
        out.codes.push_back("access:intensity_capped");
    }
    if (out.intent.movementSpeed > a.movementCap ||
        out.intent.movementAmplitude > a.movementCap) {
        out.intent.movementSpeed =
            std::min(out.intent.movementSpeed, a.movementCap);
        out.intent.movementAmplitude =
            std::min(out.intent.movementAmplitude, a.movementCap);
        out.codes.push_back("access:movement_capped");
    }
    auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
    if (aud != out.intent.zoneWeights.end() && aud->second > a.audienceCap) {
        aud->second = a.audienceCap;
        out.codes.push_back("access:audience_capped");
    }
    if (out.intent.contrast > a.contrastCap) {
        out.intent.contrast = a.contrastCap;
        out.codes.push_back("access:contrast_capped");
    }
    // Slower fades are a tightening — but never delay a blackout.
    if (a.minTransitionSec > 0 && !blackout) {
        if (out.intent.transition == d2::Transition::Snap) {
            out.intent.transition = d2::Transition::Fade;
            out.codes.push_back("access:snap_to_fade");
        }
        if (out.intent.transitionSec < a.minTransitionSec) {
            out.intent.transitionSec = a.minTransitionSec;
            out.codes.push_back("access:transition_lengthened");
        }
    } else if (a.minTransitionSec > 0 && blackout) {
        out.codes.push_back("access:blackout_transition_held");
    }
    // Low-vision: record the shortfall, never raise to meet it.
    if (needs.lowVision && !blackout) {
        if (out.intent.intensity < cfg.lowVisionIntensityFloor)
            out.codes.push_back("access:unmet_low_vision_intensity");
        if (out.intent.contrast < cfg.lowVisionContrastFloor)
            out.codes.push_back("access:unmet_low_vision_contrast");
    }
    out.intent.normalize();
    // normalize() may repair transitionSec; re-assert the minimum
    // fade for a lit look so the need is not silently dropped.
    if (a.minTransitionSec > 0 && !blackout &&
        out.intent.transitionSec < a.minTransitionSec)
        out.intent.transitionSec = a.minTransitionSec;
    return out;
}

} // namespace lumen::director8
