#include "lumen/director2/intent.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::director2 {

const char* toString(Movement m) {
    switch (m) {
        case Movement::Static: return "static";
        case Movement::SlowSweep: return "slow_sweep";
        case Movement::BeatPulse: return "beat_pulse";
        case Movement::FastChase: return "fast_chase";
        case Movement::StrobeBurst: return "strobe_burst";
    } return "static";
}
const char* toString(Spatial s) {
    switch (s) {
        case Spatial::FullStage: return "full_stage";
        case Spatial::CenterFocus: return "center_focus";
        case Spatial::Symmetric: return "symmetric";
        case Spatial::Alternating: return "alternating";
        case Spatial::Zones: return "zones";
        case Spatial::AudienceWash: return "audience_wash";
    } return "full_stage";
}
const char* toString(Transition t) {
    switch (t) {
        case Transition::Fade: return "fade";
        case Transition::Snap: return "snap";
        case Transition::BeatSync: return "beat_sync";
    } return "fade";
}

bool Intent::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (paletteHues.empty()) return bad("paletteHues empty");
    for (double h : paletteHues)
        if (!std::isfinite(h) || h < 0 || h >= 1) return bad("hue out of [0,1)");
    if (!finite01(saturation) || !finite01(intensity) || !finite01(contrast) ||
        !finite01(movementAmplitude) || !finite01(movementSpeed) ||
        !finite01(beamSpread) || !finite01(confidence))
        return bad("normalized field out of [0,1]");
    if (!std::isfinite(strobeHz) || strobeHz < 0 || strobeHz > 30)
        return bad("strobeHz out of [0,30]");
    if (!std::isfinite(transitionSec) || transitionSec < 0 || transitionSec > 60)
        return bad("transitionSec out of [0,60]");
    for (auto& [id, w] : zoneWeights) {
        if (id.empty()) return bad("empty zone id");
        if (!finite01(w)) return bad("zone weight out of [0,1]");
    }
    return true;
}
std::vector<std::string> Intent::normalize() {
    std::vector<std::string> fixes;
    std::vector<double> hues;
    for (double h : paletteHues) {
        if (!std::isfinite(h)) { fixes.push_back("hue_dropped_nonfinite"); continue; }
        double w = std::fmod(h, 1.0); if (w < 0) w += 1;
        if (w != h) fixes.push_back("hue_wrapped");
        hues.push_back(w);
    }
    if (hues.empty()) { hues.push_back(0.66); fixes.push_back("hue_defaulted"); }
    paletteHues = hues;
    auto fix01 = [&](double& v, const char* code) {
        double c = clamp01(v); if (c != v) fixes.push_back(code); v = c;
    };
    fix01(saturation, "saturation_clamped"); fix01(intensity, "intensity_clamped");
    fix01(contrast, "contrast_clamped"); fix01(movementAmplitude, "amplitude_clamped");
    fix01(movementSpeed, "speed_clamped"); fix01(beamSpread, "beam_spread_clamped");
    fix01(confidence, "confidence_clamped");
    double st = clampd(strobeHz, 0, 30);
    if (st != strobeHz) fixes.push_back("strobe_clamped");
    strobeHz = st;
    double tr = clampd(transitionSec, 0, 60);
    if (tr != transitionSec) fixes.push_back("transition_clamped");
    transitionSec = tr;
    for (auto it = zoneWeights.begin(); it != zoneWeights.end();) {
        if (it->first.empty() || !std::isfinite(it->second)) {
            fixes.push_back("zone_weight_dropped"); it = zoneWeights.erase(it);
        } else { it->second = clamp01(it->second); ++it; }
    }
    std::sort(fixes.begin(), fixes.end());
    fixes.erase(std::unique(fixes.begin(), fixes.end()), fixes.end());
    return fixes;
}
double Intent::zoneWeight(const std::string& zoneId, double fallback) const {
    auto it = zoneWeights.find(zoneId);
    return it == zoneWeights.end() ? clamp01(fallback) : clamp01(it->second);
}
Rgb Intent::paletteColor(std::size_t i, double value) const {
    if (paletteHues.empty()) return hsvToRgb(0.66, saturation, clamp01(value));
    return hsvToRgb(paletteHues[i % paletteHues.size()], saturation, clamp01(value));
}

bool TasteProfile::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (name.empty()) return bad("taste name empty");
    for (double h : paletteOverride)
        if (!std::isfinite(h) || h < 0 || h >= 1) return bad("paletteOverride hue out of [0,1)");
    if (!std::isfinite(intensityScale) || !std::isfinite(movementEnergy) ||
        !std::isfinite(saturationScale)) return bad("taste scale non-finite");
    return true;
}

// Base look per situation before conditioning: {intensity, contrast,
// movement, amplitude, speed, spatial, transition, transSec, strobeHz,
// spread, baseHue}. Hues are original choices, shifted by tension below.
struct BaseLook {
    double intensity, contrast, amplitude, speed, transSec, strobe, spread, hue;
    Movement movement; Spatial spatial; Transition transition;
};
static BaseLook baseLook(SituationKind k) {
    using M = Movement; using S = Spatial; using T = Transition;
    switch (k) {
        case SituationKind::PreShow: case SituationKind::PostShow:
            return {0.35,0.2,0,0,3.0,0,0.9,0.08,M::Static,S::FullStage,T::Fade};
        case SituationKind::WalkIn: case SituationKind::Intermission:
            return {0.45,0.3,0.15,0.1,2.5,0,0.85,0.75,M::SlowSweep,S::FullStage,T::Fade};
        case SituationKind::Speech:
            return {0.6,0.25,0,0,1.5,0,0.9,0.09,M::Static,S::CenterFocus,T::Fade};
        case SituationKind::Silence:
            return {0.3,0.3,0.1,0.05,3.0,0,0.8,0.66,M::SlowSweep,S::CenterFocus,T::Fade};
        case SituationKind::Intro:
            return {0.5,0.55,0.3,0.2,2.0,0,0.5,0.72,M::SlowSweep,S::CenterFocus,T::Fade};
        case SituationKind::Verse:
            return {0.65,0.5,0.4,0.3,1.2,0,0.6,0.58,M::SlowSweep,S::Symmetric,T::Fade};
        case SituationKind::Build:
            return {0.75,0.65,0.65,0.6,0.6,2.0,0.4,0.83,M::BeatPulse,S::Alternating,T::BeatSync};
        case SituationKind::Chorus:
            return {0.9,0.7,0.75,0.65,0.4,0,0.55,0.02,M::BeatPulse,S::FullStage,T::BeatSync};
        case SituationKind::Drop:
            return {1.0,0.85,0.95,0.9,0.1,6.0,0.3,0.92,M::FastChase,S::Alternating,T::Snap};
        case SituationKind::Breakdown:
            return {0.45,0.6,0.25,0.15,2.0,0,0.45,0.55,M::SlowSweep,S::CenterFocus,T::Fade};
        case SituationKind::Bridge:
            return {0.6,0.5,0.4,0.3,1.6,0,0.65,0.45,M::SlowSweep,S::Symmetric,T::Fade};
        case SituationKind::Outro:
            return {0.55,0.4,0.2,0.12,3.0,0,0.8,0.1,M::SlowSweep,S::FullStage,T::Fade};
        case SituationKind::Encore:
            return {0.95,0.75,0.8,0.7,0.5,3.0,0.6,0.13,M::BeatPulse,S::AudienceWash,T::BeatSync};
        case SituationKind::Emergency:
            return {1.0,0.0,0,0,0.2,0,1.0,0.09,M::Static,S::FullStage,T::Fade};
        case SituationKind::Unknown:
            return {0.5,0.45,0.3,0.25,1.5,0,0.65,0.62,M::SlowSweep,S::FullStage,T::Fade};
    }
    return {0.5,0.45,0.3,0.25,1.5,0,0.65,0.62,Movement::SlowSweep,Spatial::FullStage,Transition::Fade};
}

Intent decideIntent(const Situation& s, SituationKind kind, const TasteProfile& taste) {
    const Conditioning cond = conditioningFor(s, kind);
    const BaseLook b = baseLook(kind);
    Intent in;
    in.situation = kind;
    in.rationale = cond.rationale;
    // Energy nudges intensity/movement within the situation's character;
    // tension rotates the palette toward warmer hues.
    const double energyNudge = isHouseSituation(kind) || kind == SituationKind::Speech ||
                                       kind == SituationKind::Emergency
                                   ? 1.0 : 0.8 + 0.4 * clamp01(s.energy);
    in.intensity = clamp01(b.intensity * cond.intensityScale * energyNudge *
                           clampd(taste.intensityScale, 0.2, 1.5));
    in.contrast = clamp01(b.contrast * cond.contrastScale);
    in.movement = b.movement;
    in.movementAmplitude = clamp01(b.amplitude * cond.movementScale *
                                   clampd(taste.movementEnergy, 0, 2));
    in.movementSpeed = clamp01(b.speed * cond.movementScale *
                               clampd(taste.movementEnergy, 0, 2));
    if (in.movementAmplitude < 0.03 && in.movement != Movement::StrobeBurst)
        in.movement = Movement::Static;
    in.spatial = b.spatial;
    in.transition = b.transition;
    in.transitionSec = clampd(b.transSec * cond.transitionScale, 0.05, 12.0);
    in.strobeHz = (taste.strobeAllowed ? b.strobe : 0.0) * cond.strobeScale;
    if (!taste.strobeAllowed && b.strobe > 0) in.rationale.push_back("taste:no_strobe");
    if (in.strobeHz > 0 && in.movement == Movement::FastChase && s.energy > 0.85)
        in.movement = Movement::StrobeBurst;
    in.beamSpread = clamp01(b.spread + (s.hazeAvailable ? -0.1 : 0.15));
    in.saturation = clamp01(0.85 * cond.saturationScale *
                            clampd(taste.saturationScale, 0, 1.5));
    const double hueShift = (clamp01(s.tension) - 0.5) * 0.12;
    if (!taste.paletteOverride.empty()) {
        in.paletteHues = taste.paletteOverride;
        in.rationale.push_back("taste:palette_override");
    } else {
        double h = b.hue + hueShift;
        h -= std::floor(h);
        in.paletteHues = {h, std::fmod(h + 0.5, 1.0)};  // complementary pair
    }
    // Zone weights: spatial pattern sets the shape, conditioning sets
    // house/face targets explicitly so the adapter need not guess.
    auto zw = [&](const char* id, double w) { in.zoneWeights[id] = clamp01(w); };
    switch (in.spatial) {
        case Spatial::FullStage:
            zw(kZoneFront,0.8); zw(kZoneCenter,1); zw(kZoneLeft,0.9); zw(kZoneRight,0.9);
            zw(kZoneBack,0.85); zw(kZoneOverhead,0.8); zw(kZoneFloor,0.6);
            zw(kZoneAudience,0.25); break;
        case Spatial::CenterFocus:
            zw(kZoneFront,0.7); zw(kZoneCenter,1); zw(kZoneLeft,0.35); zw(kZoneRight,0.35);
            zw(kZoneBack,0.4); zw(kZoneOverhead,0.5); zw(kZoneFloor,0.3);
            zw(kZoneAudience,0.1); break;
        case Spatial::Symmetric:
            zw(kZoneFront,0.75); zw(kZoneCenter,0.85); zw(kZoneLeft,1); zw(kZoneRight,1);
            zw(kZoneBack,0.8); zw(kZoneOverhead,0.7); zw(kZoneFloor,0.5);
            zw(kZoneAudience,0.2); break;
        case Spatial::Alternating:
            zw(kZoneFront,0.8); zw(kZoneCenter,0.9); zw(kZoneLeft,1); zw(kZoneRight,1);
            zw(kZoneBack,0.9); zw(kZoneOverhead,0.85); zw(kZoneFloor,0.7);
            zw(kZoneAudience,0.3); break;
        case Spatial::Zones:
            zw(kZoneFront,0.7); zw(kZoneCenter,0.9); zw(kZoneLeft,0.8); zw(kZoneRight,0.8);
            zw(kZoneBack,0.8); zw(kZoneOverhead,0.7); zw(kZoneFloor,0.6);
            zw(kZoneAudience,0.2); break;
        case Spatial::AudienceWash:
            zw(kZoneFront,0.85); zw(kZoneCenter,1); zw(kZoneLeft,0.9); zw(kZoneRight,0.9);
            zw(kZoneBack,0.8); zw(kZoneOverhead,0.75); zw(kZoneFloor,0.6);
            zw(kZoneAudience,0.85); break;
    }
    zw(kZoneHouse, cond.houseLevel);
    if (cond.faceLevel > 0) {
        in.zoneWeights[kZoneFront] = clamp01(std::max(in.zoneWeights[kZoneFront], cond.faceLevel));
        in.rationale.push_back("faces:front_raised");
    }
    if (kind == SituationKind::Emergency) {
        for (auto& [id, w] : in.zoneWeights) w = 1.0;
        in.saturation = 0; in.strobeHz = 0; in.movement = Movement::Static;
        in.movementAmplitude = in.movementSpeed = 0;
        in.rationale.push_back("emergency:house_full_effects_off");
    }
    in.confidence = kind == SituationKind::Emergency || isHouseSituation(kind)
                        ? 1.0
                        : clamp01(0.25 + 0.75 * clamp01(s.sectionConfidence));
    in.normalize();
    return in;
}

Intent blendIntents(const Intent& a, const Intent& b, double t) {
    t = clamp01(t);
    if (t == 0) return a;
    if (t == 1) return b;
    Intent o = t < 0.5 ? a : b;  // discrete fields switch at midpoint
    o.intensity = lerp(a.intensity, b.intensity, t);
    o.contrast = lerp(a.contrast, b.contrast, t);
    o.saturation = lerp(a.saturation, b.saturation, t);
    o.movementAmplitude = lerp(a.movementAmplitude, b.movementAmplitude, t);
    o.movementSpeed = lerp(a.movementSpeed, b.movementSpeed, t);
    o.beamSpread = lerp(a.beamSpread, b.beamSpread, t);
    o.confidence = lerp(a.confidence, b.confidence, t);
    o.transitionSec = lerp(a.transitionSec, b.transitionSec, t);
    o.strobeHz = lerp(a.strobeHz, b.strobeHz, t);
    const std::size_t n = std::max(a.paletteHues.size(), b.paletteHues.size());
    o.paletteHues.clear();
    for (std::size_t i = 0; i < n; ++i) {
        double ha = a.paletteHues.empty() ? 0.66 : a.paletteHues[i % a.paletteHues.size()];
        double hb = b.paletteHues.empty() ? 0.66 : b.paletteHues[i % b.paletteHues.size()];
        o.paletteHues.push_back(hueLerp(ha, hb, t));
    }
    o.zoneWeights.clear();
    for (auto& [id, w] : a.zoneWeights) o.zoneWeights[id] = lerp(w, b.zoneWeight(id, 0), t);
    for (auto& [id, w] : b.zoneWeights)
        if (!a.zoneWeights.count(id)) o.zoneWeights[id] = lerp(0, w, t);
    o.rationale = {"blend:" + std::string(toString(a.situation)) + "->" +
                   toString(b.situation)};
    o.provenance = a.provenance;
    o.normalize();
    return o;
}

double intentDistance(const Intent& a, const Intent& b) {
    double d = 0;
    d += 0.25 * std::abs(clamp01(a.intensity) - clamp01(b.intensity));
    d += 0.10 * std::abs(clamp01(a.contrast) - clamp01(b.contrast));
    d += 0.10 * std::abs(clamp01(a.saturation) - clamp01(b.saturation));
    d += 0.10 * std::abs(clamp01(a.movementAmplitude) - clamp01(b.movementAmplitude));
    d += 0.05 * std::abs(clamp01(a.movementSpeed) - clamp01(b.movementSpeed));
    if (a.movement != b.movement) d += 0.10;
    if (a.spatial != b.spatial) d += 0.10;
    double hue = 0.5;
    if (!a.paletteHues.empty() && !b.paletteHues.empty())
        hue = hueDistance(a.paletteHues[0], b.paletteHues[0]);
    d += 0.20 * (hue / 0.5);
    return clamp01(d);
}

std::string explainIntent(const Intent& in) {
    char buf[512];
    std::snprintf(buf, sizeof buf,
        "%s look: intensity %.2f, contrast %.2f, %s movement (amp %.2f, "
        "speed %.2f), %s spatial, %s transition %.2fs, strobe %.1fHz, "
        "confidence %.2f. Rationale: %s. Provenance: %s.",
        toString(in.situation), in.intensity, in.contrast, toString(in.movement),
        in.movementAmplitude, in.movementSpeed, toString(in.spatial),
        toString(in.transition), in.transitionSec, in.strobeHz, in.confidence,
        join(in.rationale, ", ").c_str(), in.provenance.c_str());
    return buf;
}

} // namespace lumen::director2
