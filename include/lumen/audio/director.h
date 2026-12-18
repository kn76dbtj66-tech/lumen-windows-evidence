#pragma once
// "Neural Director" — HONEST BASELINE: this is a deterministic, rule-based
// director shaped by concert-lighting heuristics. It is NOT a trained neural
// network and makes no such claim; provenance strings say so on every intent.
// The semantic-intent interface is the seam where a trained model could later
// be dropped in without touching the Stage Adapter or Safety guards.
#include "lumen/audio/audio_intelligence.h"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::audio {

struct Rgb { double r = 0, g = 0, b = 0; };

enum class DirectorMode { Live, Track, Hybrid };
enum class Movement { Static, SlowSweep, BeatPulse, FastChase, StrobeBurst };
enum class Spatial { FullStage, CenterFocus, Symmetric, Alternating, Zones };
enum class Transition { Fade, Snap, BeatSync };

struct LightingIntent {
    std::vector<Rgb> palette;
    Movement movement = Movement::Static;
    double intensity = 0;              // [0,1]
    Spatial spatial = Spatial::FullStage;
    Transition transition = Transition::Fade;
    double strobeHz = 0;               // requested; Safety may cap it
    double confidence = 0;             // [0,1]
    std::string provenance;
};

// ---- TeachAI preference profiles (versioned data model) ----
enum class ProfileStatus { Draft, Approved, Superseded };
struct PreferenceProfile {
    std::uint64_t version = 0;
    std::string name;
    ProfileStatus status = ProfileStatus::Draft;
    std::vector<Rgb> paletteOverride;  // empty = director palette
    double intensityScale = 1.0;
    double movementEnergy = 1.0;       // <1 calmer, >1 more movement
    bool strobeAllowed = true;
    std::string note;
};
class ProfileStore {
public:
    ProfileStore();  // seeds approved v1 "default"
    // Create a draft derived from the active profile; returns its version.
    std::uint64_t createDraft(const std::string& name, const std::string& note = "");
    PreferenceProfile* draft(std::uint64_t version);       // editable while Draft
    bool approve(std::uint64_t version);                   // draft -> active
    bool rollback(std::uint64_t version);                  // re-activate an approved/superseded version
    const PreferenceProfile& active() const;
    const std::vector<PreferenceProfile>& history() const { return profiles_; }
private:
    std::vector<PreferenceProfile> profiles_;
    std::uint64_t activeVersion_ = 1;
};

// ---- Stage Adapter ----
enum class FixtureType { Wash, Spot, Beam, Strobe, Laser, LedBar };
struct FixtureCapability {
    std::string id;
    FixtureType type = FixtureType::Wash;
    std::string zone = "center";       // e.g. left/center/right/back
    bool hasColor = true;
    bool hasPanTilt = false;
    bool hasStrobe = false;
    double maxIntensity = 1.0;
    int symmetricPair = -1;            // index of mirror partner, or -1
};
struct FixtureCommand {
    std::string fixtureId;
    Rgb color;
    double intensity = 0;
    std::optional<double> pan;         // [-1,1], absent if unsupported
    std::optional<double> tilt;        // [-1,1]
    double strobeHz = 0;
    std::vector<std::string> fallbacks;  // declared capability fallbacks applied
};
class StageAdapter {
public:
    // Translate a semantic intent to per-fixture commands. Unsupported
    // capabilities degrade via declared fallbacks, never silently.
    std::vector<FixtureCommand> translate(const LightingIntent& intent,
                                          const std::vector<FixtureCapability>& fixtures,
                                          double beatPhase = 0) const;
};

// ---- Safety guards (always last, cannot be bypassed by the director) ----
struct SafetyConfig {
    double maxStrobeHz = 3.0;          // conservative photosafety cap
    double maxIntensity = 0.9;
    double minConfidence = 0.35;       // below: dim + no strobe
    double lowConfidenceIntensityCap = 0.3;
};
struct SafetyState {
    bool blackout = false;             // manual blackout wins over everything
    bool manualOverride = false;
    LightingIntent manualIntent;       // used when manualOverride (still safety-capped)
};
struct GuardedIntent {
    LightingIntent intent;
    std::vector<std::string> violations;  // every cap/override applied
};
class SafetyGuards {
public:
    explicit SafetyGuards(SafetyConfig cfg = {}) : cfg_(cfg) {}
    GuardedIntent apply(const LightingIntent& intent, const SafetyState& state) const;
    const SafetyConfig& config() const { return cfg_; }
private:
    SafetyConfig cfg_;
};

// ---- Director ----
struct DirectorInput {
    Section section = Section::Unknown;
    double sectionConfidence = 0;
    double bpm = 0, beatPhase = 0;
    double rms = 0, bassRatio = 0;
    bool onset = false;
    bool silence = true;
    DirectorMode mode = DirectorMode::Live;
    // Track-mode knowledge (from fingerprint recognition):
    bool trackKnown = false;
    double trackPositionSec = 0;
    double trackConfidence = 0;
};
class NeuralDirector {
public:
    // Rule-based baseline decision. `profile` shapes taste (TeachAI).
    LightingIntent decide(const DirectorInput& in, const PreferenceProfile& profile) const;
};

const char* toString(DirectorMode m);
const char* toString(Movement m);
const char* toString(Spatial s);

} // namespace lumen::audio
