#pragma once
// LUMEN director3 — depth wave over director2: the situation taxonomy
// grows from 17 to exactly 19 kinds (adds Solo and Applause, the two
// moments director2 had to fold into Chorus/Outro), every one of the 19
// gets its own intent profile and its own safety caps, plus a transition
// planner and a show-sequence validator.
//
// HONESTY / SAFETY: deterministic rule-based conditioning, NOT a trained
// model (provenance says so on every intent). Demo / virtual only:
// intents are data for the visualizer and channel monitor — no DMX,
// network or hardware output, and no output-enable path exists here.
// Emergency is operator-declared only, never inferred from audio.
#include "lumen/director2/director2.hpp"
#include <array>
#include <optional>

namespace lumen::director3 {

namespace d2 = lumen::director2;

// Exactly 19 situations. Order is show order (house -> performance ->
// special), which sequence validation and the profile table rely on.
enum class Situation19 {
    PreShow, WalkIn,                       // house, before
    Intro, Verse, Build, Chorus, Drop, Breakdown, Bridge, Solo, Outro,
    Encore,                                // performance
    Speech, Applause,                      // people, not music sections
    Intermission, PostShow,                // house, between / after
    Silence, Emergency, Unknown            // fail-safe states
};
inline constexpr std::size_t kSituationCount = 19;
static_assert(static_cast<std::size_t>(Situation19::Unknown) + 1 == kSituationCount,
              "director3 taxonomy must stay at exactly 19 situations");

const std::array<Situation19, kSituationCount>& allSituations();
const char* toString(Situation19 k);                       // stable snake_case id
std::optional<Situation19> parseSituation19(const std::string& id);

enum class SituationCategory { House, Performance, People, FailSafe };
SituationCategory categoryOf(Situation19 k);
bool isHouse19(Situation19 k);        // PreShow/WalkIn/Intermission/PostShow
bool isHighEnergy19(Situation19 k);   // Chorus/Drop/Encore
bool isCalm19(Situation19 k);         // house + Speech/Applause/Silence/Unknown
bool strobeEverAllowed19(Situation19 k);  // Build/Chorus/Drop/Encore only

// Bridge to director2 (17 kinds): Solo folds to Chorus (high-energy
// conditioning), Applause folds to Outro (house coming up). Everything
// else maps 1:1, and fromDirector2 is its exact inverse on those 17.
d2::SituationKind toDirector2(Situation19 k);
Situation19 fromDirector2(d2::SituationKind k);

// Extra signals director2's Situation cannot express. All levels are
// [0,1]; -1 means "unknown, do not guess" where noted.
struct Signals3 {
    double applauseLevel = -1;    // [0,1] or -1 unknown
    bool soloActive = false;      // featured soloist (detector or operator)
    double soloConfidence = 0;    // [0,1]
    double speechConfidence = 0;  // [0,1]; >=0.7 counts as speech even if
                                  // Situation::speech flag was not set
    bool audiencePresent = true;  // false tightens audience-zone caps
    bool valid(std::string* err = nullptr) const;
};

// Pure classification over director2 Situation + Signals3.
// Precedence (highest first):
//   Emergency (operator-declared) > house phases > Speech > Applause
//   (only between songs: silence / outro / unknown section / low energy,
//   never over a chorus) > Silence > Solo (never over a Drop) >
//   Encore phase > low-confidence Unknown > musical section.
Situation19 classify19(const d2::Situation& s, const Signals3& sig = {});

// Confidence the classifier has in `k` for these inputs, [0,1]. House and
// Emergency are operator/phase facts (1.0); Solo/Applause/Speech report
// their detector confidence; sections report sectionConfidence.
double confidence19(const d2::Situation& s, const Signals3& sig, Situation19 k);

// Stateful tracker with per-situation dwell (from the profile table):
// a candidate must persist for its dwell, or arrive with confidence
// >= instantConfidence, before it replaces the current situation.
// Emergency, house phases and Speech switch instantly — safety and
// operator intent never wait for a dwell timer. Non-monotonic
// timestamps are clamped, never trusted to rewind the dwell clock.
class SituationTracker19 {
public:
    struct Config { double instantConfidence = 0.9; };
    SituationTracker19() = default;
    explicit SituationTracker19(Config cfg) : cfg_(cfg) {}
    Situation19 update(const d2::Situation& s, const Signals3& sig = {});
    Situation19 current() const { return current_; }
    Situation19 pending() const { return pending_; }
    std::int64_t sinceMs() const { return sinceMs_; }
    int switches() const { return switches_; }
    void reset();
private:
    Config cfg_;
    Situation19 current_ = Situation19::Unknown;
    Situation19 pending_ = Situation19::Unknown;
    std::int64_t pendingSinceMs_ = -1;
    std::int64_t sinceMs_ = 0;
    std::int64_t lastMs_ = -1;
    int switches_ = 0;
    bool started_ = false;
};

} // namespace lumen::director3
