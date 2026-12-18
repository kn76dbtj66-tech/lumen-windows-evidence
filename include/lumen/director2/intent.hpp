#pragma once
// Situation-conditioned intents: semantic, look-level requests (palette,
// movement, spatial pattern, zone weights) — never raw channels. Every
// intent carries confidence, rationale codes and honest provenance, and
// must still pass SafetyEnvelope before the Stage Adapter renders it.
#include "lumen/director2/situation.hpp"
#include <array>
#include <map>

namespace lumen::director2 {

enum class Movement { Static, SlowSweep, BeatPulse, FastChase, StrobeBurst };
enum class Spatial { FullStage, CenterFocus, Symmetric, Alternating, Zones, AudienceWash };
enum class Transition { Fade, Snap, BeatSync };
const char* toString(Movement m);
const char* toString(Spatial s);
const char* toString(Transition t);

// Canonical zone ids the adapter understands; shows may add custom zones,
// addressed by the same string ids in Intent::zoneWeights.
inline constexpr const char* kZoneFront = "front";
inline constexpr const char* kZoneCenter = "center";
inline constexpr const char* kZoneLeft = "left";
inline constexpr const char* kZoneRight = "right";
inline constexpr const char* kZoneBack = "back";
inline constexpr const char* kZoneOverhead = "overhead";
inline constexpr const char* kZoneFloor = "floor";
inline constexpr const char* kZoneAudience = "audience";
inline constexpr const char* kZoneHouse = "house";

struct Intent {
    std::vector<double> paletteHues;      // [0,1) each, >=1 when valid
    double saturation = 0.8;              // [0,1]
    double intensity = 0;                 // [0,1] master look intensity
    double contrast = 0.5;                // [0,1] lit vs dark separation
    Movement movement = Movement::Static;
    double movementAmplitude = 0;         // [0,1]
    double movementSpeed = 0;             // [0,1]
    Spatial spatial = Spatial::FullStage;
    Transition transition = Transition::Fade;
    double transitionSec = 1.0;           // requested fade duration
    double strobeHz = 0;                  // requested; envelope caps it
    double beamSpread = 0.5;              // [0,1] narrow beams .. wide wash
    std::map<std::string, double> zoneWeights;  // zone id -> [0,1]
    double confidence = 0;                // [0,1]
    SituationKind situation = SituationKind::Unknown;
    std::vector<std::string> rationale;   // stable codes explaining the look
    std::string provenance =
        "director2 rule-based situation conditioning (not a trained model)";
    bool valid(std::string* err = nullptr) const;
    // Repair in place: clamp ranges, drop non-finite hues/weights, ensure
    // at least one hue. Returns codes for every repair applied.
    std::vector<std::string> normalize();
    double zoneWeight(const std::string& zoneId, double fallback = 1.0) const;
    Rgb paletteColor(std::size_t i, double value) const;  // wraps palette
};

// Operator taste (TeachAI seam): shapes intents, never overrides safety.
struct TasteProfile {
    std::string name = "default";
    std::vector<double> paletteOverride;  // empty = director palette
    double intensityScale = 1.0;          // clamped [0.2, 1.5] on use
    double movementEnergy = 1.0;          // clamped [0, 2]
    double saturationScale = 1.0;
    bool strobeAllowed = true;
    bool valid(std::string* err = nullptr) const;
};

// Deterministic decision: same situation + taste -> same intent.
// `kind` normally comes from SituationTracker (hysteresis); pass
// classify(s) for a stateless decision.
Intent decideIntent(const Situation& s, SituationKind kind,
                    const TasteProfile& taste = {});

// Crossfade two intents (situation change): numeric fields lerp, hues take
// the shortest arc, discrete fields switch at t>=0.5, zone weights union-
// lerp, rationale/provenance record the blend. t clamped [0,1].
Intent blendIntents(const Intent& a, const Intent& b, double t);

// How different two intents are, [0,1]: 0 identical look, 1 unrelated.
// Used to suppress no-op re-fires and to size transition times.
double intentDistance(const Intent& a, const Intent& b);

// Human-readable one-paragraph explanation (AI hook: explain).
std::string explainIntent(const Intent& in);

} // namespace lumen::director2
