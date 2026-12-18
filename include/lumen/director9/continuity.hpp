#pragma once
// LUMEN director9 — depth wave over director8 (access / palette /
// plan / fatigue). Director8 asked who is in the audience and whether
// the picture reads; director9 asks whether the show *flows*, where
// it is playing, what it costs to run, and how it recovers when
// something goes wrong in the room: look-to-look continuity, venue
// profile, parametric energy budget, disturbance recovery.
//
// HONESTY / SAFETY: deterministic rule logic, NOT a trained model,
// NOT an electrical, venue or crowd-safety certification — every cap
// below is parametric house policy. Demo / virtual only: intents are
// data for the visualizer and channel monitor — no DMX, network or
// hardware output, and no output-enable path exists here. Every
// director9 stage only tightens what director8 granted (intensity /
// strobe / movement speed+amplitude / audience+house weights /
// saturation / contrast never rise). The one numeric increase is
// transitionSec (a slower fade is a tightening), never applied to
// Emergency, house looks, or a blackout. Emergency passes through
// exactly; house is never dimmed (strobe rules still bind); unmet
// demand (daylight) is recorded, never invented as a raise.
#include "lumen/director8/director8.hpp"
#include <optional>

namespace lumen::director9 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d5 = lumen::director5;
namespace d7 = lumen::director7;
namespace d8 = lumen::director8;

// --- Look-to-look continuity --------------------------------------------
// Director2 slews within one decision and director5 checks the path
// between two named looks; nothing remembered the last look actually
// granted to the virtual output. ContinuityGuard does: an upward jump
// in intensity / saturation / movement / audience weight beyond the
// per-tick rise limit is capped toward the previous granted look, a
// large dominant-hue jump at high saturation is desaturated and given
// a longer fade (hues are never moved — recolouring is not a guard's
// job). Downward jumps are labelled, never raised back: a tighten-only
// stage must not undo a deliberate drop or a blackout. Emergency,
// house and blackout looks pass through and are not observed, so
// egress light never becomes the continuity reference.
struct ContinuityConfig {
    double maxIntensityRise = 0.35;   // per granted tick, [0,1]
    double maxSaturationRise = 0.40;
    double maxMovementRise = 0.40;    // speed and amplitude
    double maxAudienceRise = 0.30;
    double hueJumpThreshold = 0.25;   // circular hue distance [0,0.5]
    double hueJumpSaturation = 0.70;  // only desaturate above this
    double hueJumpSaturationFactor = 0.70;
    double jumpMinTransitionSec = 1.0;  // fade floor on a capped jump
    bool valid(std::string* err = nullptr) const;
};

struct JumpReport {
    bool hasPrevious = false;
    double intensityDelta = 0;   // requested - previous (signed)
    double saturationDelta = 0;
    double movementDelta = 0;    // max of speed/amplitude deltas
    double audienceDelta = 0;
    double hueDistance = -1;     // -1 = no comparable dominant hue
    bool capped = false;         // any rise was capped
    bool unavoidableDrop = false;
    std::vector<std::string> codes;
};

class ContinuityGuard {
public:
    explicit ContinuityGuard(ContinuityConfig cfg = {})
        : cfg_(cfg.valid() ? cfg : ContinuityConfig{}) {}
    const ContinuityConfig& config() const { return cfg_; }
    bool hasPrevious() const { return previous_.has_value(); }
    int observedCount() const { return observed_; }
    int cappedCount() const { return capped_; }

    struct Guarded {
        d2::Intent intent;
        JumpReport report;
        std::vector<std::string> codes;
    };
    // Pure gate against the last granted look (does not observe).
    Guarded gate(const d2::Intent& granted, d3::Situation19 kind) const;
    // Observe a look actually granted to the virtual output.
    // Emergency/house/blackout are ignored (see header note).
    void observe(const d2::Intent& shown, d3::Situation19 kind);
    void reset() { previous_.reset(); observed_ = 0; capped_ = 0; }
    std::string serialize() const;
    static std::optional<ContinuityGuard> parse(
        const std::string& text, ContinuityConfig cfg = {},
        std::string* err = nullptr);
private:
    ContinuityConfig cfg_;
    std::optional<d2::Intent> previous_;
    int observed_ = 0;
    mutable int capped_ = 0;  // gate() is const but counts its caps
};

} // namespace lumen::director9
