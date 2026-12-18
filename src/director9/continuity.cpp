#include "lumen/director9/continuity.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director9 {
namespace {
double fin(double v, double fallback = 0) {
    return std::isfinite(v) ? v : fallback;
}
double dominantHue(const d2::Intent& in) {
    for (double h : in.paletteHues)
        if (std::isfinite(h) && h >= 0 && h < 1) return h;
    return -1;
}
bool referenceable(const d2::Intent& in, d3::Situation19 kind) {
    return kind != d3::Situation19::Emergency && !d3::isHouse19(kind) &&
           fin(in.intensity) > 0;
}
} // namespace

bool ContinuityConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(maxIntensityRise)) return fail("continuity_intensity_rise");
    if (!d2::finite01(maxSaturationRise)) return fail("continuity_saturation_rise");
    if (!d2::finite01(maxMovementRise)) return fail("continuity_movement_rise");
    if (!d2::finite01(maxAudienceRise)) return fail("continuity_audience_rise");
    if (!std::isfinite(hueJumpThreshold) || hueJumpThreshold < 0 ||
        hueJumpThreshold > 0.5)
        return fail("continuity_hue_threshold");
    if (!d2::finite01(hueJumpSaturation)) return fail("continuity_hue_saturation");
    if (!d2::finite01(hueJumpSaturationFactor) ||
        hueJumpSaturationFactor <= 0)
        return fail("continuity_hue_factor");
    if (!std::isfinite(jumpMinTransitionSec) || jumpMinTransitionSec < 0 ||
        jumpMinTransitionSec > 30)
        return fail("continuity_transition");
    return true;
}

ContinuityGuard::Guarded ContinuityGuard::gate(
    const d2::Intent& granted, d3::Situation19 kind) const {
    Guarded out;
    out.intent = granted;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("continuity:emergency_passthrough");
        out.report.codes = out.codes;
        return out;
    }
    if (d3::isHouse19(kind)) {
        out.codes.push_back("continuity:house_never_dimmed");
        out.report.codes = out.codes;
        return out;
    }
    if (fin(granted.intensity) <= 0) {
        out.codes.push_back("continuity:blackout_held");
        out.report.codes = out.codes;
        return out;
    }
    if (!previous_) {
        out.codes.push_back("continuity:first_look");
        out.report.codes = out.codes;
        return out;
    }
    const d2::Intent& prev = *previous_;
    JumpReport& r = out.report;
    r.hasPrevious = true;
    r.intensityDelta = fin(granted.intensity) - fin(prev.intensity);
    r.saturationDelta = fin(granted.saturation) - fin(prev.saturation);
    r.movementDelta =
        std::max(fin(granted.movementSpeed) - fin(prev.movementSpeed),
                 fin(granted.movementAmplitude) -
                     fin(prev.movementAmplitude));
    r.audienceDelta = granted.zoneWeight(d2::kZoneAudience, 0) -
                      prev.zoneWeight(d2::kZoneAudience, 0);
    const double prevHue = dominantHue(prev), hue = dominantHue(granted);
    if (prevHue >= 0 && hue >= 0) r.hueDistance = d2::hueDistance(prevHue, hue);

    auto capRise = [&](double& field, double prevValue, double maxRise,
                       const char* code) {
        const double ceiling = fin(prevValue) + maxRise;
        if (std::isfinite(field) && field > ceiling) {
            field = std::max(0.0, ceiling);
            r.capped = true;
            out.codes.push_back(code);
        }
    };
    capRise(out.intent.intensity, prev.intensity, cfg_.maxIntensityRise,
            "continuity:intensity_rise_capped");
    capRise(out.intent.saturation, prev.saturation, cfg_.maxSaturationRise,
            "continuity:saturation_rise_capped");
    capRise(out.intent.movementSpeed, prev.movementSpeed,
            cfg_.maxMovementRise, "continuity:movement_rise_capped");
    capRise(out.intent.movementAmplitude, prev.movementAmplitude,
            cfg_.maxMovementRise, "continuity:movement_rise_capped");
    auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
    if (aud != out.intent.zoneWeights.end())
        capRise(aud->second, prev.zoneWeight(d2::kZoneAudience, 0),
                cfg_.maxAudienceRise, "continuity:audience_rise_capped");

    if (r.hueDistance > cfg_.hueJumpThreshold &&
        fin(out.intent.saturation) > cfg_.hueJumpSaturation) {
        out.intent.saturation *= cfg_.hueJumpSaturationFactor;
        r.capped = true;
        out.codes.push_back("continuity:hue_jump_desaturated");
    }
    // A capped rise lands over a real fade, never a snap.
    if (r.capped && out.intent.transitionSec < cfg_.jumpMinTransitionSec) {
        out.intent.transitionSec = cfg_.jumpMinTransitionSec;
        if (out.intent.transition == d2::Transition::Snap)
            out.intent.transition = d2::Transition::Fade;
        out.codes.push_back("continuity:jump_fade_floor");
    }
    if (r.intensityDelta < -cfg_.maxIntensityRise) {
        // Tighten-only: the drop stands, it is only labelled.
        r.unavoidableDrop = true;
        out.codes.push_back("continuity:unavoidable_drop_labelled");
    }
    if (out.codes.empty()) out.codes.push_back("continuity:smooth");
    if (r.capped) ++capped_;
    r.codes = out.codes;
    return out;
}

void ContinuityGuard::observe(const d2::Intent& shown,
                              d3::Situation19 kind) {
    if (!referenceable(shown, kind)) return;
    previous_ = shown;
    ++observed_;
}

std::string ContinuityGuard::serialize() const {
    char buf[512];
    if (!previous_) {
        std::snprintf(buf, sizeof buf, "lumen-continuity9 1 0 %d %d\n",
                      observed_, capped_);
        return buf;
    }
    const d2::Intent& p = *previous_;
    std::snprintf(buf, sizeof buf,
                  "lumen-continuity9 1 1 %d %d %.17g %.17g %.17g %.17g "
                  "%.17g %.17g\n",
                  observed_, capped_, fin(p.intensity), fin(p.saturation),
                  fin(p.movementSpeed), fin(p.movementAmplitude),
                  p.zoneWeight(d2::kZoneAudience, 0), dominantHue(p));
    return buf;
}

std::optional<ContinuityGuard> ContinuityGuard::parse(
    const std::string& text, ContinuityConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ContinuityGuard> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string tag;
    int version = 0, has = -1;
    ContinuityGuard g(cfg);
    if (!(is >> tag >> version >> has >> g.observed_ >> g.capped_) ||
        tag != "lumen-continuity9" || version != 1 ||
        (has != 0 && has != 1) || g.observed_ < 0 || g.capped_ < 0)
        return fail("continuity_parse_header");
    if (has == 1) {
        double inten, sat, speed, amp, aud, hue;
        if (!(is >> inten >> sat >> speed >> amp >> aud >> hue))
            return fail("continuity_parse_value");
        for (double v : {inten, sat, speed, amp, aud})
            if (!d2::finite01(v)) return fail("continuity_parse_value");
        if (!std::isfinite(hue) || hue < -1 || hue >= 1)
            return fail("continuity_parse_hue");
        d2::Intent p;
        p.intensity = inten; p.saturation = sat;
        p.movementSpeed = speed; p.movementAmplitude = amp;
        p.zoneWeights[d2::kZoneAudience] = aud;
        if (hue >= 0) p.paletteHues = {hue};
        g.previous_ = p;
    }
    std::string extra;
    if (is >> extra) return fail("continuity_parse_trailing");
    return g;
}

} // namespace lumen::director9
