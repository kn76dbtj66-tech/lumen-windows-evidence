#include "lumen/director5/spatial.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director5 {
namespace {
bool fin(double v) { return std::isfinite(v); }
double zw(const d2::Intent& in, const char* z) { return in.zoneWeight(z, 0); }
} // namespace

const char* toString(ChoreoPattern p) {
    switch (p) {
    case ChoreoPattern::None: return "none";
    case ChoreoPattern::PerformerFocus: return "performer_focus";
    case ChoreoPattern::Symmetric: return "symmetric";
    case ChoreoPattern::Alternating: return "alternating";
    case ChoreoPattern::ChaseLR: return "chase_lr";
    case ChoreoPattern::CenterOut: return "center_out";
    case ChoreoPattern::EdgesIn: return "edges_in";
    }
    return "none";
}
std::optional<ChoreoPattern> parseChoreoPattern(const std::string& id) {
    for (auto p : {ChoreoPattern::None, ChoreoPattern::PerformerFocus,
                   ChoreoPattern::Symmetric, ChoreoPattern::Alternating,
                   ChoreoPattern::ChaseLR, ChoreoPattern::CenterOut,
                   ChoreoPattern::EdgesIn})
        if (id == toString(p)) return p;
    return std::nullopt;
}
bool SpatialConfig::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!d2::finite01(symmetryTolerance)) return bad("symmetry_tolerance_range");
    if (!d2::finite01(audienceSpillCap)) return bad("spill_cap_range");
    if (!fin(focusWidth) || focusWidth <= 0 || focusWidth > 2)
        return bad("focus_width_range");
    return true;
}
bool SpatialInput::valid(std::string* err) const {
    auto bad = [&](const char* m) { if (err) *err = m; return false; };
    if (!fin(performerX) || performerX < -1 || performerX > 1)
        return bad("performer_x_range");
    if (!fin(phase) || phase < 0 || phase >= 1) return bad("phase_range");
    return true;
}

ChoreoPattern suggestedPattern(d3::Situation19 kind, bool performerTracked) {
    using K = d3::Situation19;
    switch (kind) {
    case K::Solo: case K::Speech:
        return performerTracked ? ChoreoPattern::PerformerFocus
                                : ChoreoPattern::CenterOut;
    case K::Drop: case K::Encore: return ChoreoPattern::Alternating;
    case K::Chorus: case K::Build: return ChoreoPattern::Symmetric;
    case K::Intro: case K::Bridge: return ChoreoPattern::CenterOut;
    case K::Verse: return performerTracked ? ChoreoPattern::PerformerFocus
                                           : ChoreoPattern::None;
    default: return ChoreoPattern::None;  // house/calm/fail-safe
    }
}

GuardedSpatial applySpatial(const d2::Intent& granted, d3::Situation19 kind,
                            const SpatialInput& inIn,
                            const SpatialConfig& cfgIn) {
    GuardedSpatial out; out.intent = granted;
    SpatialConfig cfg = cfgIn.valid() ? cfgIn : SpatialConfig{};
    auto finish = [&]() {
        double l = zw(out.intent, d2::kZoneLeft);
        double r = zw(out.intent, d2::kZoneRight);
        out.balance = (l + r) > 1e-9 ? (r - l) / (l + r) : 0;
        out.spill = zw(out.intent, d2::kZoneAudience);
        return out;
    };
    if (!inIn.valid()) { out.codes.push_back("spatial:invalid_input_held"); return finish(); }
    if (kind == d3::Situation19::Emergency || d3::isHouse19(kind) ||
        granted.intensity <= 0) {
        out.codes.push_back("spatial:passthrough");
        return finish();
    }
    const SpatialInput& in = inIn;
    d2::Intent& o = out.intent;
    // Stage-zone ceiling: brightest granted stage zone (else intensity).
    double cap = 0;
    for (auto& [z, w] : granted.zoneWeights)
        if (z != d2::kZoneAudience && z != d2::kZoneHouse)
            cap = std::max(cap, w);
    if (cap == 0) cap = granted.intensity;
    auto setStage = [&](const char* z, double v) {
        o.zoneWeights[z] = d2::clampd(v, 0, cap);
    };
    const double L = zw(granted, d2::kZoneLeft), R = zw(granted, d2::kZoneRight);
    const double C = zw(granted, d2::kZoneCenter);

    switch (in.pattern) {
    case ChoreoPattern::None:
        out.codes.push_back("spatial:none"); break;
    case ChoreoPattern::Symmetric: {
        double avg = 0.5 * (L + R);
        if (std::abs(L - R) > cfg.symmetryTolerance) {
            setStage(d2::kZoneLeft, avg); setStage(d2::kZoneRight, avg);
            o.spatial = d2::Spatial::Symmetric;
            out.codes.push_back("spatial:symmetrised");
        } else out.codes.push_back("spatial:already_symmetric");
        break;
    }
    case ChoreoPattern::PerformerFocus: {
        if (!in.performerTracked) {
            out.codes.push_back("spatial:focus_untracked_held"); break;
        }
        // Gaussian-ish falloff across L(-1)/C(0)/R(+1); front follows.
        auto fall = [&](double zoneX) {
            double d = (in.performerX - zoneX) / cfg.focusWidth;
            return std::exp(-d * d);
        };
        setStage(d2::kZoneLeft, cap * fall(-1));
        setStage(d2::kZoneCenter, cap * fall(0));
        setStage(d2::kZoneRight, cap * fall(1));
        setStage(d2::kZoneFront,
                 std::min(zw(granted, d2::kZoneFront) > 0
                              ? zw(granted, d2::kZoneFront) : cap,
                          cap * (0.5 + 0.5 * fall(0))));
        o.spatial = d2::Spatial::CenterFocus;
        out.codes.push_back("spatial:performer_focus");
        break;
    }
    case ChoreoPattern::Alternating: {
        bool leftOn = in.phase < 0.5;
        if (in.reverse) leftOn = !leftOn;
        double hi = std::max(L, R);
        setStage(d2::kZoneLeft, leftOn ? hi : hi * 0.25);
        setStage(d2::kZoneRight, leftOn ? hi * 0.25 : hi);
        o.spatial = d2::Spatial::Alternating;
        out.codes.push_back(leftOn ? "spatial:alternating_left"
                                   : "spatial:alternating_right");
        break;
    }
    case ChoreoPattern::ChaseLR: {
        double p = in.reverse ? 1.0 - in.phase : in.phase;  // sweep pos
        auto tri = [&](double zonePos) {
            return std::max(0.15, 1.0 - 1.6 * std::abs(p - zonePos));
        };
        setStage(d2::kZoneLeft, cap * tri(0.0));
        setStage(d2::kZoneCenter, cap * tri(0.5));
        setStage(d2::kZoneRight, cap * tri(1.0));
        o.spatial = d2::Spatial::Zones;
        out.codes.push_back(in.reverse ? "spatial:chase_rl" : "spatial:chase_lr");
        break;
    }
    case ChoreoPattern::CenterOut: {
        setStage(d2::kZoneCenter, cap);
        setStage(d2::kZoneLeft, std::min(L, cap * 0.55));
        setStage(d2::kZoneRight, std::min(R, cap * 0.55));
        (void)C;
        o.spatial = d2::Spatial::CenterFocus;
        out.codes.push_back("spatial:center_out");
        break;
    }
    case ChoreoPattern::EdgesIn: {
        setStage(d2::kZoneLeft, cap);
        setStage(d2::kZoneRight, cap);
        setStage(d2::kZoneCenter, std::min(C, cap * 0.45));
        o.spatial = d2::Spatial::Symmetric;
        out.codes.push_back("spatial:edges_in");
        break;
    }
    }
    // Audience spill: tighten-only cap, whatever the pattern did.
    double aud = zw(o, d2::kZoneAudience);
    double audCap = std::min(cfg.audienceSpillCap,
                             zw(granted, d2::kZoneAudience));
    if (aud > audCap) {
        o.zoneWeights[d2::kZoneAudience] = audCap;
        out.codes.push_back("spatial:audience_spill_capped");
    }
    // House never rises through choreography.
    if (zw(o, d2::kZoneHouse) > zw(granted, d2::kZoneHouse))
        o.zoneWeights[d2::kZoneHouse] = zw(granted, d2::kZoneHouse);
    o.intensity = std::min(o.intensity, granted.intensity);
    o.strobeHz = std::min(o.strobeHz, granted.strobeHz);
    o.movementSpeed = std::min(o.movementSpeed, granted.movementSpeed);
    o.movementAmplitude =
        std::min(o.movementAmplitude, granted.movementAmplitude);
    o.normalize();
    return finish();
}

} // namespace lumen::director5
