#include "lumen/director3/safety19.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director3 {

bool Safety19Config::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!std::isfinite(globalStrobeCapHz) || globalStrobeCapHz < 0 ||
        globalStrobeCapHz > 3.0)
        return bad("globalStrobeCapHz must be [0,3] (general-flash guidance)");
    if (!d2::finite01(redDominance)) return bad("redDominance out of [0,1]");
    if (!std::isfinite(minTransitionSec) || minTransitionSec < 0)
        return bad("minTransitionSec negative");
    return true;
}

EffectiveCaps effectiveCaps(Situation19 k, const Safety19Config& cfg) {
    const Profile19& p = profileFor(k);
    EffectiveCaps c;
    c.intensityCap = p.intensityCap;
    c.strobeCapHz = cfg.photosensitiveMode
                        ? 0.0
                        : std::min({p.strobeCapHz, cfg.globalStrobeCapHz, 3.0});
    if (!std::isfinite(c.strobeCapHz) || c.strobeCapHz < 0) c.strobeCapHz = 0;
    c.audienceCap = cfg.audiencePresent ? p.audienceCap
                                        : std::min(p.audienceCap, 0.15);
    // House may sit at its profile level (egress/welcome), never above
    // the brighter of profile target and a modest ceiling — except
    // Emergency, where house-full is the entire point.
    c.houseCap = k == Situation19::Emergency
                     ? 1.0
                     : std::max(p.houseLevel, 0.35);
    // Calm situations also cap movement speed, not just strobe: a fast
    // chase during speech is a safety/comfort failure even at low Hz.
    c.movementSpeedCap = isCalm19(k) ? 0.3
                         : k == Situation19::Emergency ? 0.0
                         : 1.0;
    if (cfg.photosensitiveMode)
        c.intensityCap = std::min(c.intensityCap, 0.7);
    if (k == Situation19::Emergency) c.intensityCap = 1.0;
    return c;
}

Guarded19 guardIntent19(const d2::Intent& requested, Situation19 kind,
                        const Safety19Config& cfg, bool blackout) {
    Guarded19 g;
    auto& v = g.violations;
    const std::string id = toString(kind);

    if (kind == Situation19::Emergency) {
        // Egress light beats blackout, grand master and every cap.
        g.intent = d2::failSafeIntent(true);
        g.intent.provenance = requested.provenance;
        v.push_back("safety19:emergency_house_full");
        return g;
    }
    d2::Intent in = requested;
    for (auto& fix : in.normalize()) v.push_back("safety19:normalized:" + fix);

    if (blackout) {
        // Stay black: never resurrect house/face levels over an
        // operator blackout (only Emergency, handled above, may).
        if (in.intensity != 0 || in.strobeHz != 0)
            v.push_back("safety19:blackout_held");
        in.intensity = 0; in.strobeHz = 0;
        for (auto& [zone, w] : in.zoneWeights) w = 0;
        g.intent = in;
        std::sort(v.begin(), v.end());
        v.erase(std::unique(v.begin(), v.end()), v.end());
        return g;
    }

    const EffectiveCaps caps = effectiveCaps(kind, cfg);
    if (in.intensity > caps.intensityCap) {
        in.intensity = caps.intensityCap;
        v.push_back("safety19:intensity_cap:" + id);
    }
    if (in.strobeHz > caps.strobeCapHz) {
        in.strobeHz = caps.strobeCapHz;
        v.push_back(cfg.photosensitiveMode
                        ? "safety19:photosensitive_no_strobe"
                        : "safety19:strobe_cap:" + id);
    }
    if (in.strobeHz > 0 && !cfg.allowRedStrobe) {
        bool red = false;
        for (std::size_t i = 0; i < in.paletteHues.size(); ++i)
            if (d2::redRatio(in.paletteColor(i, 1.0)) >= cfg.redDominance ||
                (d2::hueDistance(in.paletteHues[i], 0.0) <= 0.03 &&
                 in.saturation >= 0.8))
                red = true;
        if (red) { in.strobeHz = 0; v.push_back("safety19:red_strobe_denied"); }
    }
    if (in.strobeHz == 0 && in.movement == d2::Movement::StrobeBurst) {
        in.movement = d2::Movement::BeatPulse;
        v.push_back("safety19:strobe_burst_downgraded");
    }
    if (in.movementSpeed > caps.movementSpeedCap) {
        in.movementSpeed = caps.movementSpeedCap;
        v.push_back("safety19:movement_speed_cap:" + id);
    }
    auto capZone = [&](const char* zone, double cap, const char* code) {
        auto it = in.zoneWeights.find(zone);
        if (it != in.zoneWeights.end() && it->second > cap) {
            it->second = cap;
            v.push_back(std::string("safety19:") + code + ":" + zone);
        }
    };
    capZone(d2::kZoneAudience, caps.audienceCap, "audience_cap");
    capZone(d2::kZoneHouse, caps.houseCap, "house_cap");
    // No strobe character on faces/audience is enforced at the adapter
    // (director2 zones); here the front zone additionally cannot exceed
    // the situation's face level by much during calm situations.
    if (isCalm19(kind))
        capZone(d2::kZoneFront, std::max(profileFor(kind).faceLevel, 0.7),
                "face_cap");
    if (in.transitionSec < cfg.minTransitionSec) {
        in.transitionSec = cfg.minTransitionSec;
        if (in.transition == d2::Transition::Snap)
            in.transition = d2::Transition::Fade;
        v.push_back("safety19:min_transition");
    }
    if (in.confidence < 0.35 && in.strobeHz > 0) {
        in.strobeHz = 0;
        v.push_back("safety19:low_confidence_no_strobe");
    }
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    g.intent = in;
    return g;
}

std::string explainGuarded19(const Guarded19& g) {
    if (g.violations.empty())
        return "Safety19: intent within per-situation caps, granted unchanged.";
    return "Safety19 applied: " + d2::join(g.violations, ", ") + ".";
}

} // namespace lumen::director3
