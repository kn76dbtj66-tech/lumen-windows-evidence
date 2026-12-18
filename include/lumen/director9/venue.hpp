#pragma once
// Venue profile: the same granted look is not the same show in a
// 200-seat theatre, a broadcast studio (camera flicker / colour
// clipping), an intimate room, or outdoors in daylight (where the
// honest answer is often "more light than we may invent" — recorded
// as unmet demand, never raised). Profiles are parametric house
// policy caps, combined by minimum with an optional custom cap set.
// Not a venue, broadcast or safety certification.
#include "lumen/director9/continuity.hpp"
#include <optional>

namespace lumen::director9 {

enum class VenueKind9 {
    Generic, Theatre, Club, Arena,
    OutdoorDay, OutdoorNight, Broadcast, Intimate
};
const char* toString(VenueKind9 v);  // stable snake_case id
std::optional<VenueKind9> parseVenueKind9(const std::string& id);

struct VenueCaps {
    double intensityCap = 1.0;
    double movementCap = 1.0;    // speed and amplitude
    double audienceCap = 1.0;
    double saturationCap = 1.0;
    double contrastCap = 1.0;
    double strobeCapHz = -1.0;   // -1 = no venue strobe cap
    double daylightFloor = 0.0;  // unmet-demand threshold (outdoor day)
    bool valid(std::string* err = nullptr) const;
};
// Built-in parametric profile for a venue kind.
VenueCaps venueProfile(VenueKind9 v);

struct VenueConfig {
    VenueKind9 venue = VenueKind9::Generic;
    bool customEnabled = false;  // custom caps combine by minimum
    VenueCaps custom;
    bool valid(std::string* err = nullptr) const;
};
// Effective caps: profile, tightened by custom when enabled.
VenueCaps effectiveCaps(const VenueConfig& cfg);

struct GuardedVenue {
    d2::Intent intent;
    VenueCaps caps;
    bool unmetDaylight = false;
    std::vector<std::string> codes;
};

// Emergency: exact passthrough. House: never dimmed, strobe caps
// still bind. Blackout: held exactly. Daylight shortfall labelled.
GuardedVenue applyVenue(const d2::Intent& granted, d3::Situation19 kind,
                        const VenueConfig& cfg = {});

} // namespace lumen::director9
