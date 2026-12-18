#pragma once
// LUMEN converse depth layer (converse2 slice).
//
// Depth over lumen::converse (v1 dialogue/situation/proposal engine):
//
//  1. SITUATION EXTRACTION IT/EN, deeper: extended slots (schedule,
//     stage depth, ceiling, power, music source, show phases, haze
//     permission, camera/livestream, LED wall, curfew, budget tier),
//     number words and ranges in both languages, feet->metres, stage
//     "6x4", clock ranges across midnight, explicit corrections that
//     *retract* a category or a safety flag ("non e' un matrimonio",
//     "niente bambini") — v1 scores only accumulate — plus per-slot
//     provenance, contradiction records and category ambiguity margin.
//  2. CLARIFICATION PLANNER: value-of-information ranking of missing /
//     ambiguous / contradictory slots (safety slots first), quick-reply
//     options, no re-asking answered or declined questions, answer
//     parsing back into slots, "fai tu / just do it" stop with an
//     explicit, reversible assumptions ledger.
//  3. DIRECTOR HANDOFF VALIDATION: a versioned, checksummed, expiring
//     handoff bundle built from a confirmed SetupProposal, bound to the
//     exact situation it was proposed for (stale if the situation moved
//     on), fully validated (mode/category fit, palette vs forbidden
//     colours, strobe/intensity caps, face/audience light duties, cue
//     caps, intent whitelist, no physical-output vocabulary anywhere),
//     with non-silent auto-repair (clamp/downgrade + diff list) and a
//     canonical text serialisation with tamper detection.
//  4. TECH-HELP ROUTING: deterministic IT/EN router mirroring the
//     ai/techhelp routes (error code / symptom flow / feature finder /
//     manual how-to / status / director explain / safety refusal /
//     situation setup / abstain), with symptom topics, urgency (live
//     show), multi-intent splitting, matched-signal audit and an
//     IT->EN synonym-expanded query rewrite for the RAG index.
//
// All local, deterministic, no model required, demo mode only: nothing
// here emits a physical-output intent; requests for one route to a
// refusal. This slice never applies anything — handoffs are validated
// data for the console / AiHookRegistry to consume.
#include "lumen/converse/converse.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse2 {

using converse::Situation;
using converse::SituationCategory;
using converse::VenueKind;

// ============================ language ==============================
enum class Lang { It, En, Mixed, Unknown };
const char* toString(Lang l);
// Stopword + domain-lexicon vote; Mixed when both sides score strongly
// (code-switching is normal for technicians: "il patch dei fixture").
Lang detectLanguage(const std::string& text);

// ===================== extended situation ===========================
enum class MusicSource { Unknown, LiveBand, Dj, Playlist, Orchestra, SpeechOnly, Mixed };
const char* toString(MusicSource m);
enum class BudgetTier { Unknown, Low, Standard, Premium };
const char* toString(BudgetTier b);
// Show phases the lighting must serve, in running order.
enum class ShowPhase { Doors, Ceremony, Speech, Dinner, Performance, Party, Awards, Closing };
const char* toString(ShowPhase p);

struct SlotProvenance {
    std::string slot;        // "audience_size", "category", ...
    std::string value;       // rendered value at extraction time
    std::string sourceText;  // utterance that set it (trimmed)
    int turn = 0;            // 1-based extraction turn
    double confidence = 0.0; // 0..1
    bool corrected = false;  // this entry retracted/overrode an earlier one
};
struct Contradiction {
    std::string slot;
    std::string earlier;   // rendered earlier value
    std::string later;     // rendered later value (wins)
    std::string note;      // human-readable, EN
    bool safetyRelevant = false;
};

struct ExtendedSituation {
    Situation base;  // v1 slots (category, venue, audience, rig, safety)
    std::optional<double> stageDepthM;
    std::optional<double> ceilingHeightM;
    std::optional<double> powerKw;          // available power, if stated
    std::optional<int> audienceMin, audienceMax;  // when a range was given
    std::optional<double> startHour;        // 0..24 local
    std::optional<double> endHour;          // may exceed 24 (after midnight)
    MusicSource music = MusicSource::Unknown;
    BudgetTier budget = BudgetTier::Unknown;
    std::vector<ShowPhase> phases;          // ordered, deduped
    std::optional<bool> hazeAllowed;        // venue permission (≠ has haze)
    bool cameraOrStream = false;            // flicker/face-light duties
    bool ledWall = false;
    bool followspotWanted = false;
    bool noiseCurfew = false;               // neighbours / venue curfew
    bool outdoorWeatherRisk = false;
    std::vector<std::string> brandColors;   // "#RRGGBB" literals stated
    // Audit trail.
    std::vector<SlotProvenance> provenance;
    std::vector<Contradiction> contradictions;
    double categoryMargin = 1.0;  // (best-second)/best; low = ambiguous
    bool categoryAmbiguous = false;
    int turns = 0;
    std::string language = "en";  // last detected: it|en

    // Extended completeness incl. the slots that change a handoff.
    [[nodiscard]] double completeness() const;
    // Strobe gate incl. camera duty: broadcast-style flicker ban.
    [[nodiscard]] bool strobePermitted() const;
    [[nodiscard]] double strobeCapHz() const;
    // Haze may be used only if owned AND not venue-banned.
    [[nodiscard]] bool hazeUsable() const;
    // Stable fingerprint of every slot that affects a proposal; a
    // handoff bound to a different fingerprint is stale.
    [[nodiscard]] std::string fingerprint() const;
};

// Merge-extract one utterance (later statements win; explicit negations
// retract). Never throws on user input; oversized input is truncated.
void extractExtended(const std::string& text, ExtendedSituation& into);
ExtendedSituation extractExtended(const std::string& text);

// Number parsing shared by extraction + clarification answers:
// digits with IT/EN thousand separators, decimal comma/dot, and number
// words ("duecento", "twenty", "un centinaio", "a couple hundred").
// Returns nullopt when no number is present.
std::optional<double> parseNumber(const std::string& text);

// ===================== clarification planner ========================
enum class SlotId {
    Category, CategoryAmbiguity, Audience, Fixtures, Venue, MoodEnergy,
    StageSize, MusicSource, Schedule, HazePermission, SafetyAudience,
    CameraStream, Power, Budget,
};
const char* toString(SlotId s);

struct ClarifyingQuestion {
    SlotId slot = SlotId::Category;
    std::string text;                    // in the conversation language
    std::vector<std::string> options;    // quick replies (may be empty)
    double value = 0.0;                  // value-of-information score
    bool safety = false;                 // safety slots always rank first
    std::string why;                     // explainability, EN
};

struct Assumption {
    SlotId slot = SlotId::Category;
    std::string assumed;   // rendered default that will be used
    std::string basis;     // why this default (category profile, ...)
    bool reversible = true;
};

struct ClarificationPlan {
    std::vector<ClarifyingQuestion> questions;  // ranked, capped
    bool readyToPropose = false;   // completeness/ambiguity thresholds met
    bool userWantsDefaults = false;  // "fai tu" / "just do it" seen
    std::vector<Assumption> assumptions;  // filled when proceeding anyway
    double completeness = 0.0;
};

// Stateful planner: remembers asked/declined slots so it never nags.
// A slot answered in the situation is never re-asked; a declined slot
// ("non lo so") is asked at most once more, and only if safety.
class ClarificationPlanner {
public:
    struct Config {
        std::size_t maxQuestionsPerTurn = 2;
        double readyCompleteness = 0.62;
        double ambiguityMargin = 0.25;  // below: ask to disambiguate
    };
    ClarificationPlanner() = default;
    explicit ClarificationPlanner(Config cfg) : cfg_(cfg) {}

    // Rank what is worth asking about `s` now. `lastUserText` lets the
    // planner honour "fai tu / proponi tu / just do it" (stop asking,
    // proceed on stated assumptions) and declines ("non lo so").
    ClarificationPlan plan(const ExtendedSituation& s,
                           const std::string& lastUserText = "");
    // Apply a free-text answer to the question that was asked. Returns
    // true when the answer filled/changed the slot; false = declined
    // or unparsable (recorded, not re-asked unless safety).
    bool applyAnswer(SlotId slot, const std::string& answer,
                     ExtendedSituation& s);
    void markDeclined(SlotId slot) { declined_[slot]++; }
    [[nodiscard]] int timesAsked(SlotId slot) const;
    [[nodiscard]] int timesDeclined(SlotId slot) const;
    void reset() { asked_.clear(); declined_.clear(); }

private:
    Config cfg_;
    std::map<SlotId, int> asked_, declined_;
};

// Defaults that would be assumed for every still-missing slot of `s`
// (used when the user says "just do it" and shown before confirming).
std::vector<Assumption> assumptionsFor(const ExtendedSituation& s);

// ===================== director handoff =============================
inline constexpr int kHandoffSchemaVersion = 1;

struct DirectorHandoff {
    int schemaVersion = kHandoffSchemaVersion;
    std::string id;                    // "handoff-<seq>-<checksum8>"
    double createdAt = 0;              // seconds, caller's clock
    double expiresAt = 0;              // createdAt + confirm TTL
    bool confirmed = false;            // explicit user confirmation
    std::string situationFingerprint;  // ExtendedSituation::fingerprint()
    SituationCategory category = SituationCategory::Unknown;
    converse::DirectorSetup director;
    std::vector<converse::CueSkeleton> cues;
    std::vector<std::string> groups;
    converse::RigSuggestion rig;
    std::vector<engine::AiIntent> intents;  // validated drafts, unapplied
    std::vector<Assumption> assumptions;
    std::vector<std::string> safetyNotes;
    double confidence = 0.0;
    std::string provenance;
    std::string checksum;  // FNV-1a64 hex over canonical serialisation
};

struct HandoffValidation {
    bool ok = false;
    std::vector<std::string> errors;    // hard: handoff must not start
    std::vector<std::string> warnings;  // soft: shown, start allowed
    bool stale = false;    // situation changed since proposal
    bool expired = false;
    bool tampered = false; // checksum mismatch
};

// Build a handoff from a v1 proposal + the extended situation it came
// from. `confirmed` must reflect an explicit confirmation turn; an
// unconfirmed handoff is buildable for preview but never validates ok.
DirectorHandoff buildHandoff(const converse::SetupProposal& proposal,
                             const ExtendedSituation& situation,
                             bool confirmed, double nowSeconds,
                             double ttlSeconds = copilot::kConfirmTtlSeconds,
                             std::uint64_t sequence = 1);

// Full validation against the *current* situation and clock.
HandoffValidation validateHandoff(const DirectorHandoff& h,
                                  const ExtendedSituation& current,
                                  double nowSeconds);

struct RepairResult {
    DirectorHandoff handoff;             // repaired copy (input untouched)
    std::vector<std::string> changes;    // every change, human-readable
    HandoffValidation validation;        // re-validation of the copy
};
// Non-silent repair: clamp strobe/intensity, drop forbidden colours,
// downgrade automatic mode where the category forbids it, strip
// physical-output vocabulary. Never invents confirmation, never
// un-expires, never rebinds a stale fingerprint.
RepairResult repairHandoff(const DirectorHandoff& h,
                           const ExtendedSituation& current,
                           double nowSeconds);

// Canonical text form (stable key order, escaped) + inverse. The
// checksum covers everything except the checksum line itself.
std::string serializeHandoff(const DirectorHandoff& h);
std::optional<DirectorHandoff> deserializeHandoff(const std::string& text);
std::string handoffChecksum(const DirectorHandoff& h);  // recompute

// ===================== tech-help routing ============================
enum class TechRoute {
    ErrorCode,        // explicit LUMEN-Exxx -> error knowledge
    SymptomFlow,      // symptom -> guided troubleshooting flow
    FeatureFinder,    // where/status/list/gaps -> ledger finder
    ManualHowTo,      // how do I ... -> manual RAG
    StatusQuery,      // what is active/blocked/planned -> status
    DirectorExplain,  // why did the Director do X -> explainability
    SafetyRefusal,    // physical output / disable safety -> refuse
    SituationSetup,   // describes an event -> converse setup flow
    LiveControl,      // blackout / intensity now -> live intent path
    Abstain,          // out of scope / too vague: say so honestly
};
const char* toString(TechRoute r);

enum class SymptomTopic {
    None, DarkNoOutput, Flicker, Movement, AudioDirector, Patch,
    SaveLoad, CrashFreeze, Performance, NetworkOutput, Colour, Other,
};
const char* toString(SymptomTopic t);

struct RouteDecision {
    TechRoute route = TechRoute::Abstain;
    double confidence = 0.0;
    std::string language = "en";       // it|en
    std::string errorCode;             // normalised "LUMEN-E042" if any
    bool errorCodeUnknown = false;     // code-shaped but not in registry
    std::string featureId;             // "S12.3" / "M4" if mentioned
    SymptomTopic topic = SymptomTopic::None;
    bool urgent = false;               // live show: answer fast + safe
    std::vector<std::string> signals;  // matched markers (audit)
    std::string rewrittenQuery;        // synonym-expanded, for RAG
    std::string handler;               // suggested downstream handler id
    std::string explanation;           // why this route, EN
};

// Route one utterance. `program` (optional) sharpens symptom routing:
// e.g. darkness + blackout active is a state diagnosis, still flow.
RouteDecision routeTechHelp(const std::string& text,
                            const converse::ProgramState* program = nullptr);
// Multi-intent: split on conjunctions/question marks, route each part
// (single-part input returns exactly one decision).
std::vector<RouteDecision> routeTechHelpMulti(
    const std::string& text, const converse::ProgramState* program = nullptr);
// IT->EN domain synonym expansion for retrieval ("strobo" -> "strobe").
std::string expandQuery(const std::string& text);

}  // namespace lumen::converse2
