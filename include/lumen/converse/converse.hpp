#pragma once
// LUMEN conversational AI foundation (converse slice).
//
// The user talks to LUMEN: describes the situation (venue / event / style),
// the assistant asks only the missing questions that matter, proposes a
// complete setup (rig, groups, palettes, cue skeleton, Director mode) and,
// after explicit confirmation, hands validated intents to the console /
// Neural Director. The same conversation is the technician help desk: it
// knows the whole program through the existing copilot RAG index
// (manual + docs + ledger, TF-IDF/BM25) plus a live program-state snapshot,
// and answers how-to / find-feature / troubleshoot questions with citations
// or an honest abstention.
//
// ALL LOCAL, low-power-PC first:
//  - The rule/extractive path is complete with NO model installed
//    (copilot::NullLm). Nothing here downloads anything, ever.
//  - An optional small quantized GGUF model (llama.cpp pattern, via
//    copilot::LocalLm) may only *rephrase* grounded answers; its output is
//    validated (copilot::validateLmOutput) and any failure/timeout falls
//    back to the extractive answer. The LM never emits intents directly:
//    intents come only from the deterministic grammar + safety gates.
//  - Perf tiers (RAM / CPU / latency budgets) select model size, context
//    and RAG depth, and degrade gracefully under load/heat/battery.
//
// Safety (SAFETY.md, demo mode): no physical-output intent exists in this
// layer; requests for one are refused, not translated. Strobe is capped
// (copilot::kMaxStrobeHz) and forced to 0 for photosensitivity risk,
// children, theatre/worship/conference-style situations. Blackout is always
// allowed immediately. Setup apply and Director start need an explicit
// confirmation turn. Human override always wins over Director mode.
//
// This slice owns dialogue/situation/intent logic only. It emits
// engine::AiIntent drafts + a DirectorSetup; applying them is the console's
// job through AiHookRegistry / SafetyGuards (validated, undoable, audited).
#include "lumen/copilot/copilot.hpp"
#include "lumen/engine/ai_hooks.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse {

// ============================ situations ============================
// Exactly 19 situation categories. Unknown = not yet classified (not a
// category). Each category carries a lighting profile used for the setup
// proposal and for safety defaults.
enum class SituationCategory {
    Unknown = 0,
    Wedding,
    CorporateConference,
    TheatreDrama,
    Musical,
    LiveRockConcert,
    PopConcert,
    DjClubNight,
    FestivalOutdoor,
    WorshipService,
    SchoolShow,
    DanceRecital,
    FashionRunway,
    ProductLaunch,
    GalaDinner,
    SportsArena,
    BroadcastTv,
    HouseParty,
    BarPubLive,
    ExhibitionMuseum,
};
inline constexpr int kSituationCategoryCount = 19;
const char* toString(SituationCategory c);
std::vector<SituationCategory> allSituationCategories();  // 19, no Unknown

struct CategoryProfile {
    SituationCategory category = SituationCategory::Unknown;
    std::vector<std::string> palette;      // named colours, house style
    double baseIntensity = 0.7;            // 0..1
    double movementEnergy = 0.4;           // 0 static .. 1 frantic
    bool strobeAllowed = false;            // category-level permission
    double maxStrobeHz = 0.0;              // further capped globally
    bool hazeSuggested = false;
    bool audienceLight = false;            // house/audience wash matters
    bool faceLightCritical = false;        // key light on people is sacred
    std::string directorMode;              // suggest | assisted | automatic
    std::string note;                      // one-line rationale (EN)
};
CategoryProfile profileFor(SituationCategory c);

enum class VenueKind { Unknown, Indoor, Outdoor, Tent, Arena, Club, Church,
                       Theatre, Restaurant, SchoolHall, Studio, Home, Museum };
const char* toString(VenueKind v);

// Slots extracted from free text (IT/EN). optionals = not yet known; the
// dialogue asks about the highest-value missing slots, max 2 per turn.
struct Situation {
    SituationCategory category = SituationCategory::Unknown;
    double categoryConfidence = 0.0;       // 0..1, keyword-score based
    std::map<SituationCategory, double> categoryScores;  // audit/explain
    VenueKind venue = VenueKind::Unknown;
    std::optional<int> audienceSize;
    std::optional<double> stageWidthM;
    std::optional<int> fixtureCount;       // rig the user already has
    std::optional<bool> hasMovingHeads;
    std::optional<bool> hasHaze;
    std::optional<double> durationHours;
    std::string genre;                     // rock/techno/jazz/... if said
    std::string mood;                      // elegant/wild/intimate/...
    std::vector<std::string> colorsWanted;
    std::vector<std::string> colorsForbidden;
    std::optional<double> energy;          // 0 calm .. 1 wild, if stated
    bool childrenPresent = false;
    bool photosensitivityRisk = false;     // epilepsy/photosensitive guests
    bool strobeForbidden = false;          // user said no strobe/flash
    bool formal = false;
    std::string rawText;                   // accumulated user description
    // 0..1 completeness of the slots that change the proposal.
    [[nodiscard]] double completeness() const;
    [[nodiscard]] bool strobePermitted() const;  // category+user+risk gate
    [[nodiscard]] double strobeCapHz() const;     // 0 when not permitted
};

// Merge-extract: parse `text` and fill/override slots of `into` (later
// statements win, so corrections work: "anzi, all'aperto" flips venue).
void extractSituation(const std::string& text, Situation& into);
Situation extractSituation(const std::string& text);
// Missing-slot questions, priority ordered, in `lang` ("it"|"en").
std::vector<std::string> clarifyingQuestions(const Situation& s,
                                             const std::string& lang,
                                             std::size_t maxQuestions = 2);

// ============================ intents ============================
enum class IntentKind {
    Unknown, Greeting, Help, DescribeSituation, RequestSetup,
    ConfirmSetup, RejectSetup, ModifySetup, StartDirector, StopDirector,
    SetMood, SetPalette, SetIntensity, SetMovement, Blackout,
    ReleaseBlackout, TechnicianHowTo, FindFeature, Troubleshoot,
    ExplainDecision, Undo, PhysicalOutputRequest,  // always refused
};
const char* toString(IntentKind k);

struct ConverseIntent {
    IntentKind kind = IntentKind::Unknown;
    double confidence = 0.0;
    std::string sourceText;
    std::string language = "en";
    std::map<std::string, double> numbers;   // intensity, strobe_hz, ...
    std::map<std::string, std::string> strings;  // mood, color, mode, ...
    bool needsConfirmation = false;          // setup apply / director start
    bool immediate = false;                  // blackout: never gated
};
// Deterministic IT/EN grammar. State matters ("sì" only confirms when a
// proposal is pending), hence the dialogue state parameter (fwd declared).
enum class DialogueState;
ConverseIntent parseIntent(const std::string& text, DialogueState state);

// ============================ safety gates ============================
struct GateResult {
    bool allowed = false;
    bool needsConfirmation = false;
    std::vector<std::string> blocks;     // hard refusals, user-readable
    std::vector<std::string> warnings;   // applied caps / cautions
    ConverseIntent intent;               // possibly capped copy
};
// The single choke point every conversational intent passes. Caps strobe
// and intensity, refuses physical output, requires confirmation and a
// classified situation for Director start, lets blackout straight through.
GateResult applySafetyGates(ConverseIntent intent, const Situation& situation,
                            bool setupConfirmed);

// ============================ setup proposal ============================
struct RigSuggestion {
    int wash = 0, spot = 0, beam = 0, strobe = 0, ledBar = 0, house = 0;
    [[nodiscard]] int total() const {
        return wash + spot + beam + strobe + ledBar + house;
    }
};
struct CueSkeleton {
    std::string name;        // Doors / Intro / Main / Peak / Closing ...
    double intensity = 0.7;  // 0..1, safety-capped
    std::string movement;    // static|slow_sweep|beat_pulse|fast_chase
    double strobeHz = 0.0;   // 0 unless permitted, capped
    std::string note;
};
// Everything Director mode needs, in Director vocabulary (mirrors
// lumen::audio::LightingIntent fields without depending on the audio slice).
struct DirectorSetup {
    std::string mode = "suggest";  // suggest|assisted|automatic
    std::vector<std::string> palette;
    double intensity = 0.7;
    double movementEnergy = 0.4;
    double strobeCapHz = 0.0;
    bool haze = false;
    bool audienceLight = false;
    double confidence = 0.0;
    std::string provenance;
};
struct SetupProposal {
    Situation situation;
    RigSuggestion rig;
    bool rigIsExisting = false;  // true: sized to user's fixtures, not ideal
    std::vector<std::string> groups;       // Front Wash, Back, Movers, ...
    std::vector<CueSkeleton> cues;
    DirectorSetup director;
    std::vector<engine::AiIntent> draftIntents;  // validated, NOT applied
    std::vector<std::string> rationale;
    std::vector<std::string> warnings;
    double confidence = 0.0;
    [[nodiscard]] std::string render(const std::string& lang) const;
};
// Pure function of the situation; safe defaults when slots are missing.
SetupProposal proposeSetup(const Situation& s);
// Re-validate every draft intent of a proposal (defence in depth: the
// console re-validates again in AiHookRegistry before applying).
copilot::Validation validateProposal(const SetupProposal& p);

// ============================ program state (technician) ============================
// Snapshot the console injects each turn so help answers know the *current*
// program, not just the manual. All fields optional-ish with safe defaults;
// physicalOutputEnabled is informational only — converse never enables it.
struct ProgramState {
    std::string mode = "demo";           // demo (only mode that exists)
    bool blackout = false;
    double grandMaster = 1.0;            // 0..1
    int patchedFixtures = 0;
    int universes = 1;
    bool directorActive = false;
    std::string directorMode = "suggest";
    double directorConfidence = 0.0;
    std::string currentCue;              // "" = none fired
    std::string selectedGroup;
    bool manualOverride = false;
    std::vector<std::string> recentErrors;  // LUMEN-Exxx codes
    std::string activePage;
};
// State-aware diagnosis for symptom questions ("perché è tutto nero?").
// Returns "" when the state does not explain the symptom (fall to RAG).
std::string diagnoseFromState(const std::string& text, const ProgramState& st,
                              const std::string& lang);

// ============================ perf tiers / model ============================
enum class ModelTier { RuleOnly, Nano, Small, Medium };
const char* toString(ModelTier t);
struct PerfBudget {
    ModelTier tier = ModelTier::RuleOnly;
    std::size_t modelRamMb = 0;        // resident budget for the LM
    std::size_t contextTokens = 0;     // prompt budget (0 = no LM)
    std::size_t maxReplyTokens = 0;
    std::size_t ragChunks = 5;         // retrieval depth
    int cpuThreads = 1;                // cap: leave cores for the show
    double latencyTargetMs = 300;      // per-turn soft budget
    double minTokensPerSec = 0;        // below: degrade a tier
};
PerfBudget budgetFor(ModelTier t);

struct HardwareProfile {
    std::size_t freeRamMb = 2048;
    int cpuCores = 4;
    bool onBattery = false;
    bool thermallyThrottled = false;
    bool modelFilePresent = false;     // verified GGUF on disk (user-placed)
    std::size_t modelSizeMb = 0;
};
// Pick the highest tier the hardware + budgets allow. No model file, low
// RAM, battery or thermal pressure all degrade toward RuleOnly — the
// conversation keeps working at every tier.
ModelTier selectTier(const HardwareProfile& hw);

// Rolling latency monitor: sustained over-budget turns downgrade the tier
// (and shorten RAG/context via budgetFor); recovery needs a cool-down so
// the tier does not flap mid-show.
class PerfMonitor {
public:
    explicit PerfMonitor(ModelTier start = ModelTier::RuleOnly)
        : tier_(start) {}
    void recordTurn(double latencyMs);
    [[nodiscard]] ModelTier tier() const { return tier_; }
    [[nodiscard]] double emaLatencyMs() const { return emaMs_; }
    [[nodiscard]] int downgrades() const { return downgrades_; }
    void forceTier(ModelTier t) { tier_ = t; overStreak_ = 0; }

private:
    ModelTier tier_;
    double emaMs_ = 0;
    int overStreak_ = 0, underStreak_ = 0, downgrades_ = 0;
};

// Validate a user-supplied model spec BEFORE any (future, consented)
// download step: https only, pinned SHA-256, size fits the tier, licence
// present. This slice performs no download and no file access.
copilot::Validation validateModelSpec(const copilot::ModelSpec& spec,
                                      ModelTier tier);
// Trim retrieved evidence to the tier's context budget (chars ≈ 4/token),
// keeping whole chunks in rank order. RuleOnly keeps everything (extractive
// answers are not prompt-bound) but caps chunks via PerfBudget::ragChunks.
std::vector<copilot::Chunk> trimToContext(std::vector<copilot::Chunk> chunks,
                                          const PerfBudget& budget);

// ============================ dialogue ============================
enum class DialogueState {
    Idle, GatheringSituation, Clarifying, ProposingSetup,
    AwaitingConfirmation, DirectorActive, TechnicianHelp, SafetyHold, Ended,
};
const char* toString(DialogueState s);
// Legal transitions of the dialogue machine (single source of truth).
bool transitionAllowed(DialogueState from, DialogueState to);

struct Turn {
    std::string userText;
    std::string replyText;
    IntentKind intent = IntentKind::Unknown;
    DialogueState stateAfter = DialogueState::Idle;
};
struct Reply {
    std::string text;
    std::string language = "en";
    DialogueState state = DialogueState::Idle;
    ConverseIntent intent;
    GateResult gate;                          // verdict on the intent
    std::vector<std::string> questions;       // clarifying, if any
    std::optional<SetupProposal> proposal;    // when (re)proposed
    std::vector<engine::AiIntent> draftIntents;  // to console, unapplied
    std::vector<copilot::Citation> citations;    // technician answers
    bool abstained = false;                   // honest "not in the docs"
    bool degraded = false;                    // LM/perf fallback happened
    double confidence = 0.0;
    std::vector<std::string> safetyNotes;
};

struct EngineConfig {
    std::size_t maxHistoryTurns = 40;    // bounded memory, ring semantics
    std::size_t maxInputChars = 4000;    // paste-bomb guard
    double minSituationConfidence = 0.35;
    double confirmTtlSeconds = copilot::kConfirmTtlSeconds;
};

// The conversation engine. Owns dialogue state + situation + history;
// borrows the RAG index (may be null: technician help then abstains) and
// the optional LM (default NullLm = rule/extractive only).
class ConverseEngine {
public:
    explicit ConverseEngine(const copilot::HybridIndex* index = nullptr,
                            EngineConfig cfg = {},
                            std::function<double()> clock = nullptr);
    void setLm(std::shared_ptr<copilot::LocalLm> lm) { lm_ = std::move(lm); }
    void setHardware(HardwareProfile hw);
    [[nodiscard]] ModelTier tier() const { return perf_.tier(); }
    [[nodiscard]] DialogueState state() const { return state_; }
    [[nodiscard]] const Situation& situation() const { return situation_; }
    [[nodiscard]] const std::vector<Turn>& history() const { return history_; }
    [[nodiscard]] bool setupConfirmed() const { return setupConfirmed_; }
    [[nodiscard]] const std::optional<SetupProposal>& pendingProposal() const {
        return pending_;
    }
    void reset();

    // One conversational turn. Never throws on user input; never applies
    // anything itself — confirmed work leaves as draftIntents in the Reply.
    Reply handle(const std::string& userText,
                 const ProgramState& program = {});

private:
    Reply technicianAnswer(const std::string& text, const ProgramState& program,
                           ConverseIntent intent, const std::string& lang);
    bool moveTo(DialogueState next);  // false + SafetyHold on illegal move
    const copilot::HybridIndex* index_;
    EngineConfig cfg_;
    std::function<double()> clock_;
    std::shared_ptr<copilot::LocalLm> lm_;
    PerfMonitor perf_;
    DialogueState state_ = DialogueState::Idle;
    Situation situation_;
    std::optional<SetupProposal> pending_;
    bool setupConfirmed_ = false;
    double proposalExpiresAt_ = 0;
    std::vector<Turn> history_;
    std::string language_ = "en";
};

}  // namespace lumen::converse
