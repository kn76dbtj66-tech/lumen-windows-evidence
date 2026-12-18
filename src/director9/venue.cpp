#include "lumen/director9/venue.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::director9 {
namespace {
void downgradeStrobe(d2::Intent& in) {
    if (in.strobeHz <= 0 && in.movement == d2::Movement::StrobeBurst)
        in.movement = d2::Movement::BeatPulse;
}
} // namespace

const char* toString(VenueKind9 v) {
    switch (v) {
        case VenueKind9::Generic: return "generic";
        case VenueKind9::Theatre: return "theatre";
        case VenueKind9::Club: return "club";
        case VenueKind9::Arena: return "arena";
        case VenueKind9::OutdoorDay: return "outdoor_day";
        case VenueKind9::OutdoorNight: return "outdoor_night";
        case VenueKind9::Broadcast: return "broadcast";
        case VenueKind9::Intimate: return "intimate";
    }
    return "generic";
}

std::optional<VenueKind9> parseVenueKind9(const std::string& id) {
    for (VenueKind9 v : {VenueKind9::Generic, VenueKind9::Theatre,
                         VenueKind9::Club, VenueKind9::Arena,
                         VenueKind9::OutdoorDay, VenueKind9::OutdoorNight,
                         VenueKind9::Broadcast, VenueKind9::Intimate})
        if (id == toString(v)) return v;
    return std::nullopt;
}

bool VenueCaps::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!d2::finite01(intensityCap) || intensityCap <= 0)
        return fail("venue_intensity_cap");
    if (!d2::finite01(movementCap)) return fail("venue_movement_cap");
    if (!d2::finite01(audienceCap)) return fail("venue_audience_cap");
    if (!d2::finite01(saturationCap) || saturationCap <= 0)
        return fail("venue_saturation_cap");
    if (!d2::finite01(contrastCap) || contrastCap <= 0)
        return fail("venue_contrast_cap");
    if (!std::isfinite(strobeCapHz) ||
        (strobeCapHz < 0 && strobeCapHz != -1) || strobeCapHz > 30)
        return fail("venue_strobe_cap");
    if (!d2::finite01(daylightFloor)) return fail("venue_daylight_floor");
    return true;
}

VenueCaps venueProfile(VenueKind9 v) {
    VenueCaps c;
    switch (v) {
        case VenueKind9::Generic: break;
        case VenueKind9::Theatre:
            c.intensityCap = 0.85; c.movementCap = 0.70;
            c.audienceCap = 0.20; c.strobeCapHz = 2.0;
            break;
        case VenueKind9::Club:
            c.audienceCap = 0.60; c.strobeCapHz = 3.0;
            break;
        case VenueKind9::Arena:
            c.audienceCap = 0.50; c.movementCap = 0.90;
            break;
        case VenueKind9::OutdoorDay:
            // Daylight washes the rig out; the shortfall is unmet
            // demand for the operator, never an invented raise.
            c.audienceCap = 0.30; c.saturationCap = 0.85;
            c.daylightFloor = 0.70;
            break;
        case VenueKind9::OutdoorNight:
            c.intensityCap = 0.90; c.audienceCap = 0.35;  // spill
            break;
        case VenueKind9::Broadcast:
            // Camera flicker / colour clipping house policy.
            c.intensityCap = 0.90; c.movementCap = 0.60;
            c.audienceCap = 0.25; c.saturationCap = 0.70;
            c.contrastCap = 0.65; c.strobeCapHz = 0.0;
            break;
        case VenueKind9::Intimate:
            c.intensityCap = 0.55; c.movementCap = 0.40;
            c.audienceCap = 0.15; c.strobeCapHz = 0.0;
            break;
    }
    return c;
}

bool VenueConfig::valid(std::string* err) const {
    return custom.valid(err);
}

VenueCaps effectiveCaps(const VenueConfig& cfg) {
    VenueCaps c = venueProfile(cfg.venue);
    if (!cfg.customEnabled) return c;
    const VenueCaps& x = cfg.custom;
    c.intensityCap = std::min(c.intensityCap, x.intensityCap);
    c.movementCap = std::min(c.movementCap, x.movementCap);
    c.audienceCap = std::min(c.audienceCap, x.audienceCap);
    c.saturationCap = std::min(c.saturationCap, x.saturationCap);
    c.contrastCap = std::min(c.contrastCap, x.contrastCap);
    c.daylightFloor = std::max(c.daylightFloor, x.daylightFloor);
    if (x.strobeCapHz >= 0)
        c.strobeCapHz = c.strobeCapHz < 0
                            ? x.strobeCapHz
                            : std::min(c.strobeCapHz, x.strobeCapHz);
    return c;
}

GuardedVenue applyVenue(const d2::Intent& granted, d3::Situation19 kind,
                        const VenueConfig& cfg) {
    GuardedVenue out;
    out.intent = granted;
    out.caps = effectiveCaps(cfg.valid() ? cfg : VenueConfig{});
    const VenueCaps& c = out.caps;
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("venue:emergency_passthrough");
        return out;
    }
    const bool house = d3::isHouse19(kind);
    const bool blackout = std::isfinite(granted.intensity) &&
                          granted.intensity <= 0;
    auto cap = [&](double& field, double ceiling, const char* code) {
        if (std::isfinite(field) && field > ceiling) {
            field = ceiling;
            out.codes.push_back(code);
        }
    };
    if (c.strobeCapHz >= 0) {
        cap(out.intent.strobeHz, c.strobeCapHz,
            c.strobeCapHz == 0 ? "venue:strobe_removed"
                               : "venue:strobe_capped");
        downgradeStrobe(out.intent);
    }
    if (house) {
        out.codes.push_back("venue:house_never_dimmed");
        return out;
    }
    if (blackout) {
        out.codes.push_back("venue:blackout_held");
        return out;
    }
    cap(out.intent.intensity, c.intensityCap, "venue:intensity_capped");
    cap(out.intent.movementSpeed, c.movementCap, "venue:movement_capped");
    cap(out.intent.movementAmplitude, c.movementCap,
        "venue:movement_capped");
    cap(out.intent.saturation, c.saturationCap, "venue:saturation_capped");
    cap(out.intent.contrast, c.contrastCap, "venue:contrast_capped");
    auto aud = out.intent.zoneWeights.find(d2::kZoneAudience);
    if (aud != out.intent.zoneWeights.end())
        cap(aud->second, c.audienceCap, "venue:audience_capped");
    if (c.daylightFloor > 0 &&
        out.intent.intensity < c.daylightFloor) {
        out.unmetDaylight = true;
        out.codes.push_back("venue:unmet_daylight_demand");
    }
    if (out.codes.empty()) out.codes.push_back("venue:within_profile");
    return out;
}

} // namespace lumen::director9
