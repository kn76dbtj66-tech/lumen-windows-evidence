#pragma once
// LUMEN director8 — depth wave over director7 (consensus / budget /
// calibration / scenario). Director7 asked who else is in the room and
// what the show can afford; director8 asks who is in the *audience*,
// whether the picture reads, what the plan said, and when the room
// needs a rest: accessibility needs, palette legibility, show-plan
// adherence, and visual-fatigue rest latching.
//
// HONESTY / SAFETY: deterministic rule logic, NOT a trained model and
// NOT a medical/accessibility certification — caps below are
// parametric house policy an operator sets for a relaxed /
// sensory-friendly or photosensitive-strict performance. Demo /
// virtual only: intents are data for the visualizer and channel
// monitor — no DMX, network or hardware output, and no output-enable
// path exists here. Every director8 stage only tightens what
// director7 granted (intensity / strobe / movement speed+amplitude /
// audience+house weights / saturation / contrast never rise). The one
// numeric increase is transitionSec (a slower fade is a tightening),
// and it is never applied to Emergency, house looks, or a blackout
// (a blackout must never be delayed). Emergency passes through
// exactly; house is never dimmed (its strobe is still removed).
#include "lumen/director7/director7.hpp"
#include <optional>

namespace lumen::director8 {

namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
namespace d4 = lumen::director4;
namespace d5 = lumen::director5;
namespace d6 = lumen::director6;
namespace d7 = lumen::director7;

// --- Audience accessibility needs ---------------------------------------
// Composable, because a real relaxed performance can be several of
// these at once. Relaxed and photosensitive-strict only ever cap;
// low-vision needs *more* light/contrast, which a tighten-only stage
// must never invent — it is recorded as unmet demand for the operator
// (who can raise the base look upstream), exactly like director7's
// "too dim" teach verdicts.
struct AccessNeeds {
    bool relaxed = false;              // sensory-friendly performance
    bool photosensitiveStrict = false; // stricter than the envelope
    bool lowVision = false;            // recorded, never auto-raised
    bool any() const {
        return relaxed || photosensitiveStrict || lowVision;
    }
    bool operator==(const AccessNeeds&) const = default;
};
// "standard" | any '+'-join of relaxed / photosensitive_strict /
// low_vision (order-free, duplicates rejected). nullopt on garbage.
std::optional<AccessNeeds> parseAccessNeeds(const std::string& text);
std::string toString(const AccessNeeds& needs);

struct AccessConfig {
    double relaxedIntensityCap = 0.65;
    double relaxedMovementCap = 0.35;   // speed and amplitude
    double relaxedAudienceCap = 0.25;
    double relaxedMinTransitionSec = 2.5;
    double strictIntensityCap = 0.8;
    double strictStrobeCapHz = 0.0;     // strict means no strobe
    double strictContrastCap = 0.6;
    double strictMinTransitionSec = 1.5;
    double lowVisionIntensityFloor = 0.5;  // unmet-demand threshold
    double lowVisionContrastFloor = 0.65;
    bool valid(std::string* err = nullptr) const;
};

struct AccessAssessment {
    bool active = false;              // any cap actually in force
    double intensityCap = 1.0;
    double movementCap = 1.0;
    double audienceCap = 1.0;
    double contrastCap = 1.0;
    double strobeCapHz = -1.0;        // -1 = no access strobe cap
    double minTransitionSec = 0.0;
    bool conflict = false;            // relaxed caps vs low-vision floor
    std::vector<std::string> codes;
};

AccessAssessment assessAccess(const AccessNeeds& needs,
                              const AccessConfig& cfg = {});

struct GuardedAccess {
    d2::Intent intent;
    AccessAssessment assessment;
    std::vector<std::string> codes;
};

// Apply the caps. Emergency: exact passthrough. House: never dimmed,
// strobe still capped/removed, transition untouched. Blackout
// (intensity 0): held, transition never lengthened. A Snap transition
// under a minimum-fade need becomes a Fade (abrupt cuts are the point
// of the need). Low-vision shortfalls are labelled, never raised.
GuardedAccess applyAccess(const d2::Intent& granted, d3::Situation19 kind,
                          const AccessNeeds& needs,
                          const AccessConfig& cfg = {});

} // namespace lumen::director8
