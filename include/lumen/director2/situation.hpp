#pragma once
// Situation model: the context an intent is conditioned on. A chorus in a
// club with haze and a chorus in a theatre with speech right after are
// different situations and must not produce the same look.
#include "lumen/director2/common.hpp"

namespace lumen::director2 {

enum class Section { Intro, Verse, Build, Chorus, Drop, Breakdown, Bridge, Outro, Unknown };
enum class ShowPhase { PreShow, WalkIn, Performance, Intermission, Encore, PostShow };
enum class VenueKind { Club, Concert, Theatre, Corporate, Worship, OutdoorFestival, Unknown };
enum class SituationKind {
    PreShow, WalkIn, Intermission, PostShow,   // house states
    Intro, Verse, Build, Chorus, Drop, Breakdown, Bridge, Outro, Encore,
    Speech,        // spoken word over / between music: faces first
    Silence,       // no signal: hold a conservative look, never hunt
    Emergency,     // operator-declared: house full, effects off
    Unknown        // low confidence: conservative musical look
};
const char* toString(Section s);
const char* toString(ShowPhase p);
const char* toString(VenueKind v);
const char* toString(SituationKind k);
bool isHouseSituation(SituationKind k);   // PreShow/WalkIn/Intermission/PostShow
bool isHighEnergy(SituationKind k);       // Chorus/Drop/Encore

struct Situation {
    Section section = Section::Unknown;
    ShowPhase phase = ShowPhase::Performance;
    VenueKind venue = VenueKind::Unknown;
    double sectionConfidence = 0;   // [0,1]
    double energy = 0;              // [0,1] musical energy
    double tension = 0;             // [0,1] harmonic/rhythmic tension
    double bpm = 0;                 // 0 = unknown
    double beatPhase = 0;           // [0,1)
    double barPhase = 0;            // [0,1) within the bar
    double crowdEnergy = -1;        // [0,1], -1 = unknown (not guessed)
    double ambientLight = 0;        // [0,1] house/daylight spill
    bool silence = true;
    bool speech = false;            // voice detected / operator flag
    bool performerOnStage = true;
    bool hazeAvailable = false;     // beams read only with haze
    bool emergency = false;         // operator-declared only, never inferred
    std::int64_t atMs = 0;          // sample timestamp (monotonic ms)
    // All numeric fields finite and in range; bpm 0 or [30,300].
    bool valid(std::string* err = nullptr) const;
};

// Pure classification. Precedence: Emergency > house phases > Speech >
// Silence > low-confidence Unknown > section. Encore only in Encore phase.
SituationKind classify(const Situation& s);

// Stateful classifier with hysteresis: a new kind must persist for
// `dwellMs` (or arrive with confidence >= instantConfidence) before it
// replaces the current one, so section flicker cannot strobe the rig
// between looks. Emergency and house phases switch instantly (safety /
// operator intent must never wait for a dwell timer).
class SituationTracker {
public:
    struct Config {
        std::int64_t dwellMs = 1200;
        double instantConfidence = 0.9;
    };
    SituationTracker() = default;
    explicit SituationTracker(Config cfg) : cfg_(cfg) {}
    SituationKind update(const Situation& s);
    SituationKind current() const { return current_; }
    SituationKind pending() const { return pending_; }
    std::int64_t sinceMs() const { return sinceMs_; }  // when current began
    int switches() const { return switches_; }
    void reset();
private:
    Config cfg_;
    SituationKind current_ = SituationKind::Unknown;
    SituationKind pending_ = SituationKind::Unknown;
    std::int64_t pendingSinceMs_ = -1;
    std::int64_t sinceMs_ = 0;
    int switches_ = 0;
    bool started_ = false;
};

// Conditioning multipliers derived from a situation. This is the seam a
// learned model would later predict into; today it is documented rules.
struct Conditioning {
    double intensityScale = 1;    // multiplies base intensity
    double movementScale = 1;     // <1 calmer
    double saturationScale = 1;
    double strobeScale = 1;       // 0 = no strobe in this situation
    double contrastScale = 1;
    double transitionScale = 1;   // >1 slower fades
    double houseLevel = 0;        // [0,1] house/audience zone target
    double faceLevel = 0;         // [0,1] front/performer zone target
    std::vector<std::string> rationale;  // stable codes, e.g. "venue:theatre"
};
Conditioning conditioningFor(const Situation& s, SituationKind kind);

} // namespace lumen::director2
