#pragma once
// Spatial choreography: where the granted look lives on stage.
// director2 named the zones and capped audience/house; director5 shapes
// the stage picture — performer focus that follows a tracked position,
// left/right balance and symmetry enforcement, chase/alternating phase
// patterns, and audience spill control. Rebalancing only: master
// intensity / strobe / movement never rise, audience and house weights
// never rise, and no stage zone exceeds the brightest stage zone the
// granted look already had (or its intensity, if it named no zones).
#include "lumen/director5/candidates.hpp"

namespace lumen::director5 {

enum class ChoreoPattern {
    None,          // zones untouched
    PerformerFocus,// front/centre follow performer position
    Symmetric,     // left/right averaged (mirror picture)
    Alternating,   // left/right chase by phase
    ChaseLR,       // energy sweeps left->right (or reverse) by phase
    CenterOut,     // centre bright, edges fall off
    EdgesIn        // edges bright, centre pulled back
};
const char* toString(ChoreoPattern p);
std::optional<ChoreoPattern> parseChoreoPattern(const std::string& id);

struct SpatialConfig {
    double symmetryTolerance = 0.05;  // |L-R| allowed before correction
    double audienceSpillCap = 0.6;    // hard audience cap (tighten-only)
    double focusWidth = 0.6;          // performer-focus falloff width (0,2]
    bool valid(std::string* err = nullptr) const;
};

struct SpatialInput {
    ChoreoPattern pattern = ChoreoPattern::None;
    double performerX = 0;   // [-1,1] stage left..right; ignored if !tracked
    bool performerTracked = false;
    double phase = 0;        // [0,1) chase/alternating phase (beat/bar)
    bool reverse = false;    // chase direction
    bool valid(std::string* err = nullptr) const;
};

struct GuardedSpatial {
    d2::Intent intent;
    std::vector<std::string> codes;
    double balance = 0;      // (R-L)/(R+L) of result, 0 = balanced/empty
    double spill = 0;        // audience weight of result
};

// Apply choreography to a granted intent. Emergency / blackout / house
// kinds pass through untouched (house picture is not choreographed).
// Non-finite input fields fail closed to the untouched intent + code.
GuardedSpatial applySpatial(const d2::Intent& granted, d3::Situation19 kind,
                            const SpatialInput& in,
                            const SpatialConfig& cfg = {});

// Suggested pattern for a situation (advisory): Solo/Speech focus the
// performer, Drop/Encore alternate, Chorus symmetric, calm kinds none.
ChoreoPattern suggestedPattern(d3::Situation19 kind, bool performerTracked);

} // namespace lumen::director5
