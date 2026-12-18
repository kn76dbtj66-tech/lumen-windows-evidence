#pragma once
// Per-situation safety gate: the final clamp after director2's
// SafetyEnvelope. The envelope handles time (slew, flash budget,
// staleness) and operator precedence (emergency > blackout > manual);
// safety19 handles *context*: what is allowed in THIS situation.
// It only ever tightens — it never raises intensity, strobe or zone
// weights — with the single exception of Emergency house-full, which
// is egress lighting and beats blackout and grand master alike.
// Every change records a stable violation code; nothing is silent.
//
// Defaults are conservative placeholders aligned with SAFETY.md and
// director2 (<=3 flashes/s general-flash guidance), NOT a medical
// guarantee; venue warnings and operator judgement remain required.
#include "lumen/director3/intent19.hpp"

namespace lumen::director3 {

struct Safety19Config {
    bool photosensitiveMode = false;  // venue-declared: strobe off everywhere
    bool audiencePresent = true;      // false: audience zone capped harder
    double globalStrobeCapHz = 3.0;   // absolute ceiling, any situation
    double redDominance = 0.8;        // saturated-red strobe denial
    bool allowRedStrobe = false;
    double minTransitionSec = 0.05;   // no true zero-time snaps
    bool valid(std::string* err = nullptr) const;
};

struct Guarded19 {
    d2::Intent intent;                        // granted intent (render this)
    std::vector<std::string> violations;      // stable codes, one per change
    bool clamped() const { return !violations.empty(); }
};

// Apply per-situation caps to an intent that already passed (or will
// pass) director2's envelope. `blackout` mirrors OperatorState: a
// blacked-out intent stays black — safety19 must not resurrect it by
// re-applying house/face levels. Emergency ignores blackout.
Guarded19 guardIntent19(const d2::Intent& requested, Situation19 kind,
                        const Safety19Config& cfg = {}, bool blackout = false);

// Effective caps for a situation under a config (diagnostics / UI).
struct EffectiveCaps {
    double intensityCap;
    double strobeCapHz;
    double audienceCap;
    double houseCap;
    double movementSpeedCap;
};
EffectiveCaps effectiveCaps(Situation19 k, const Safety19Config& cfg = {});

std::string explainGuarded19(const Guarded19& g);

} // namespace lumen::director3
