#pragma once
// Per-situation intent profiles for all 19 situations, deterministic
// intent generation conditioned on venue/energy/tension/crowd/ambient/
// haze/taste, a transition planner between situations, and a validator
// for whole-show situation sequences (rehearsal / setlist sanity).
#include "lumen/director3/situation19.hpp"

namespace lumen::director3 {

// One row per situation: the look it wants AND the caps safety19 will
// enforce. Keeping request and cap in the same table makes drift
// between "what the Director asks" and "what safety allows" impossible
// to hide — validateProfiles() checks every row's invariants.
struct Profile19 {
    Situation19 kind;
    double baseIntensity;    // [0,1] requested look intensity
    double intensityCap;     // [0,1] hard ceiling safety19 enforces
    double saturation;       // [0,1]
    double contrast;         // [0,1]
    d2::Movement movement;
    double movementAmplitude;  // [0,1]
    double movementSpeed;      // [0,1]
    d2::Spatial spatial;
    d2::Transition transition;
    double transitionSec;    // requested fade duration
    double strobeRequestHz;  // requested; 0 in 15 of 19 situations
    double strobeCapHz;      // hard cap; 0 = strobe forbidden here
    double beamSpread;       // [0,1] narrow beams .. wide wash
    double baseHue;          // [0,1) palette anchor (original choices)
    double houseLevel;       // [0,1] house zone target
    double faceLevel;        // [0,1] front/performer zone target
    double audienceCap;      // [0,1] audience zone weight ceiling
    std::int64_t dwellMs;    // tracker hysteresis for entering this kind
    bool instantSwitch;      // emergency / house / speech: no dwell
    const char* rationale;   // stable code, e.g. "solo:spotlight_soloist"
};

const Profile19& profileFor(Situation19 k);
const std::array<Profile19, kSituationCount>& allProfiles();
// Invariants: 19 rows in enum order, unique rationale codes, caps >=
// base (except Emergency house-full), strobe only where allowed and
// never above 3 Hz, calm situations request no strobe and slow moves,
// face/house/audience levels in range. Empty result = table is sound.
std::vector<std::string> validateProfiles();

// Deterministic decision: same situation + signals + taste -> same
// intent. Returns a director2 Intent (situation = toDirector2(kind)) so
// the existing envelope/adapter consume it unchanged; rationale carries
// "director3:<id>" plus the profile code, provenance states rule-based.
d2::Intent decideIntent19(const d2::Situation& s, Situation19 kind,
                          const Signals3& sig = {},
                          const d2::TasteProfile& taste = {});

// --- Transition planner -------------------------------------------------
struct TransitionPlan {
    Situation19 from, to;
    double durationSec = 1.0;   // recommended crossfade duration
    d2::Transition style = d2::Transition::Fade;
    bool dipToBlack = false;    // brief blackout dip reads as punctuation
    bool houseRise = false;     // bring house up during the transition
    bool instant = false;       // emergency / house: do not crossfade slowly
    std::vector<std::string> rationale;
};
// Rules: into Emergency = instant house-full; into house/Speech/Applause
// = house rises, gentle fade; Build->Drop and Breakdown->Chorus snap on
// the beat; Drop->Breakdown/Silence dips; same->same is a no-op hold.
TransitionPlan planTransition(Situation19 from, Situation19 to);

// --- Sequence validation ------------------------------------------------
struct SequenceIssue {
    std::size_t index;        // position in the sequence (second element)
    std::string code;         // stable code, e.g. "encore_before_outro"
    bool error = false;       // error = implausible show flow; else warning
};
// Checks a planned/observed situation sequence for implausible flow:
// PostShow followed by performance, Encore with no preceding Outro/
// Applause/Intermission, Intermission straight out of Drop/Chorus,
// repeated Emergency, WalkIn after performance started, etc. Emergency
// entry/exit itself is always allowed (safety beats dramaturgy).
std::vector<SequenceIssue> validateSequence(const std::vector<Situation19>& seq);

// How distinct the 19 looks are: pairwise intent distance of the
// canonical (concert, mid-energy) intent per situation. Used by tests
// and diagnostics to prove no two situations collapse to the same look
// (house neighbours PreShow/PostShow are the closest pair by design).
double profileDistance(Situation19 a, Situation19 b);
std::pair<Situation19, Situation19> closestProfilePair();

std::string explainIntent19(Situation19 kind, const d2::Intent& in);

} // namespace lumen::director3
