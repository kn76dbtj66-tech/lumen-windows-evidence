// LUMEN converse depth-7: pragmatics, reference and repair
// (converse7 slice).
//
// Depth over converse (dialogue), converse2 (extraction/routing/
// handoff), converse3 (local LM abstraction), converse4 (session
// memory/teach/what-if/summary), converse5 (governance/plans/
// verification/turns) and converse6 (common ground, incremental
// speech, multi-operator, accessibility, negotiation, temporal).
// Those layers decide what was said and whether it may act; this
// layer covers what an utterance *does* and what it *points at*:
//
//   * speech acts: IT/EN classification (assert / ask / request /
//     offer / promise / correct / complain / ...), indirect requests
//     ("potresti...?"), politeness / urgency / hedging scores,
//     question kind (wh / yes-no / choice / tag) and presupposition
//     flags ("perche' hai...?" presupposes the event happened) so a
//     false premise is surfaced, never silently accepted;
//   * reference resolution: ordinal ("il secondo"), spatial
//     ("quello a sinistra / in alto / piu' vicino"), relational
//     ("accanto a X", "tra X e Y"), selected/highlighted and
//     label/group mentions over caller-supplied candidates, with
//     explicit ambiguity instead of a silent guess;
//   * set expressions: "tutti tranne i wash", "solo i selezionati",
//     "almeno tre", "i primi due", "nessuno" over named items;
//   * vague quantification: comparatives and hedged magnitudes
//     ("un po' piu'", "molto meno", "il doppio", "del 10%") mapped
//     to bounded, clamped deltas with saturation reporting, plus
//     quantity/range/proportion parsing and unit conversion;
//   * repair planning: failure kind + attempt + stakes -> an ordered
//     strategy sequence (rephrase, choices, example, spelling,
//     readback, narrow, escalate) that learns per-strategy success
//     rates from recorded outcomes, deterministically;
//   * topic agenda: push / digress / return / complete stack with
//     priorities and staleness, checksummed persistence;
//   * commitment ledger: promises with due times, overdue /
//     due-within queries, fulfil/cancel, checksummed persistence,
//     and conservative extraction of "prometto di..." utterances;
//   * confidence calibration: reliability bins, Brier score, ECE,
//     precision-target threshold choice, reliability-weighted
//     log-odds evidence fusion with decay towards uncertainty;
//   * dialogue simulation scoring: scripted steps (expected speech
//     act + expected reply content) scored against a transcript,
//     label coverage and confusion pairs for regression suites.
//
// All local, deterministic, stdlib-only, no model, no network, no
// file I/O (callers own persistence of the serialised strings).
// Demo mode only: nothing here emits intents or physical-output
// vocabulary; an urgent-stop act is a conversational signal for the
// caller, never an output command. This layer can only clarify,
// delay or withhold the validated-intent path, never widen it.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::converse7 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s);
// Lowercase + fold common IT accented vowels to ASCII (for matching).
std::string foldText(const std::string& s);
std::string trim(const std::string& s);
std::vector<std::string> splitWords(const std::string& s);
// Escape for the canonical line formats below (\\, tab, LF, CR, comma).
std::string escapeField(const std::string& s);
std::optional<std::string> unescapeField(const std::string& s);
double clamp01(double v);
// Whole-phrase match on already-folded text (word boundaries are any
// non-alphanumeric character). Needle must already be folded.
bool containsPhrase(const std::string& foldedHaystack,
                    const std::string& foldedNeedle);
// Small number words IT/EN ("tre", "twelve") and plain digits.
// Nullopt when the token is not a number in 0..999.
std::optional<double> parseSmallNumber(const std::string& token);

// ----------------------------------------------------------- speech acts
enum class SpeechAct {
    Unknown, Assert, AskInfo, AskConfirm, RequestAction,
    RequestPermission, Offer, Promise, Apologize, Thank, Greet,
    Farewell, Correct, Complain, UrgentStop
};
const char* speechActName(SpeechAct a);
std::optional<SpeechAct> speechActFromName(const std::string& name);

enum class QuestionKind { None, Wh, YesNo, Choice, Tag };
const char* questionKindName(QuestionKind k);

struct ActAnalysis {
    SpeechAct act = SpeechAct::Unknown;
    double confidence = 0.0;   // 0..1, rule strength, not a probability
    bool indirect = false;     // "potresti...?" / "could you...?"
    double politeness = 0.0;   // 0..1
    double urgency = 0.0;      // 0..1
    bool hedged = false;       // forse / magari / maybe / probably
    QuestionKind question = QuestionKind::None;
    // Presuppositions the utterance smuggles in, e.g.
    // "event-happened", "prior-occurrence", "ongoing-action".
    std::vector<std::string> presuppositions;
    std::vector<std::string> signals;  // matched cues, for explainability
};

// Deterministic IT/EN rule classification. Priority: urgent stop >
// apology/thanks/greeting/farewell > correction > promise > offer >
// permission > confirmation question > information question >
// (indirect) request > complaint > assertion. Empty text -> Unknown.
ActAnalysis classifyAct(const std::string& text);

// ------------------------------------------------------------- reference
struct Candidate {
    std::string id;
    std::string label;   // e.g. "Wash Front"
    std::string group;   // e.g. "wash"
    double x = 0.0;      // caller stage space; x right, y up, z depth
    double y = 0.0;
    double z = 0.0;
    bool selected = false;
    bool highlighted = false;
    int order = 0;       // display order for ordinals (ties: input order)
};

enum class RefStatus { Resolved, Ambiguous, None };
const char* refStatusName(RefStatus s);

struct RefResult {
    RefStatus status = RefStatus::None;
    std::vector<std::string> ids;  // winner, or tied candidates if ambiguous
    double score = 0.0;            // winner score (higher = better fit)
    std::vector<std::string> reasons;
};

// Resolve a referring expression over candidates. Recognises, IT/EN:
// ordinals (primo..decimo, first..tenth, ultimo/last), spatial
// (sinistra/destra/centro/alto/basso, left/right/center/top/bottom),
// proximity (vicino/lontano, near/far — to focusId when given, else
// to the origin), relational (accanto a / next to <label>,
// tra / between <label> e/and <label>), state (selezionato/selected,
// evidenziato/highlighted) and label/group mentions. Explicit
// constraints filter; spatial terms rank. Two candidates within a
// small score margin yield Ambiguous with both ids — never a guess.
RefResult resolveReference(const std::string& text,
                           const std::vector<Candidate>& candidates,
                           const std::string& focusId = "");

// -------------------------------------------------------- set expressions
struct SetItem {
    std::string id;
    std::vector<std::string> groups;  // folded comparison
    bool selected = false;
};

struct SetResult {
    std::vector<std::string> ids;  // input order preserved
    std::string operation;         // e.g. "all-except", "only", "at-least"
    bool truncated = false;        // a count cap cut the result
    bool underfilled = false;      // fewer items than the asked count
};

// "tutti / all", "nessuno / none", "solo <gruppo> / only <group>",
// "tutti tranne <gruppo> / all except <group>", "senza <gruppo> /
// without <group>", "selezionati / selected", "i primi N / first N",
// "almeno N / at least N" (first N, underfilled flagged),
// "al massimo N / at most N", "esattamente N / exactly N".
// A bare group mention selects that group. No recognisable
// expression yields operation "none-recognised" and empty ids.
SetResult applySetExpression(const std::string& text,
                             const std::vector<SetItem>& items);

// Sorted-unique set helpers (ids are opaque strings).
std::vector<std::string> setUnion(const std::vector<std::string>& a,
                                  const std::vector<std::string>& b);
std::vector<std::string> setIntersect(const std::vector<std::string>& a,
                                      const std::vector<std::string>& b);
std::vector<std::string> setDifference(const std::vector<std::string>& a,
                                       const std::vector<std::string>& b);

// ------------------------------------------------- vague quantification
enum class AdjustDirection { Unknown, Increase, Decrease, SetAbsolute };
const char* adjustDirectionName(AdjustDirection d);

struct Adjustment {
    AdjustDirection direction = AdjustDirection::Unknown;
    double delta = 0.0;        // signed, in target units, after clamping
    double target = 0.0;       // clamped resulting value
    bool saturated = false;    // clamping changed the requested target
    std::string magnitude;     // tiny|small|medium|large|exact|""
    double confidence = 0.0;
    std::string explanation;   // plain IT/EN-neutral rule trace
};

// Map a vague or exact adjustment utterance onto a bounded value.
// Absolute: "a 50", "to 50", "imposta 50", "set 50%".
// Relative exact: "+10", "-5", "di 10", "by 10", "del 10%" (percent
// of current), "il doppio / double", "la meta' / half".
// Comparative vague: piu'/meno, alza/abbassa, increase/decrease,
// warmer/cooler-style direction words are the caller's vocabulary —
// generic verbs only. Magnitude words scale the step as a fraction
// of the [min,max] range: appena/leggermente/slightly 2%,
// un po'/a bit 5% (also the bare comparative), abbastanza/quite 10%,
// molto/a lot 25%, tantissimo/hugely 40%. Result is clamped to
// [min,max]; saturation is reported, never hidden. Invalid range
// (max<=min) or unrecognised text -> Unknown, delta 0, target=current.
Adjustment parseAdjustment(const std::string& text, double current,
                           double minValue, double maxValue);

struct Quantity {
    double value = 0.0;
    std::string unit;  // canonical: %, deg, m, ft, s, min, h, K, Hz, ""
};
// First number (digits, comma decimal, or small number word) with an
// optional following unit word. Nullopt when no number is present.
std::optional<Quantity> parseQuantity(const std::string& text);
// m<->ft, cm<->m, deg<->rad, s<->min<->h, %<->fraction, C<->F, K<->C.
// Same unit returns the value; unknown pair -> nullopt.
std::optional<double> convertUnit(double value, const std::string& from,
                                  const std::string& to);
// "tra 10 e 20" / "between 10 and 20" / "da 10 a 20" / "10-20".
// Returned as given (lo may exceed hi; caller decides), nullopt else.
std::optional<std::pair<double, double>> parseRange(const std::string& text);
// niente/none 0, un quarto/a quarter .25, un terzo/a third ~.333,
// meta'/half .5, tre quarti/three quarters .75, tutto/full 1,
// or an explicit "N%" / "N per cento". Nullopt when absent.
std::optional<double> parseProportion(const std::string& text);
// Compact formatting: trims trailing zeros, appends the unit.
std::string formatQuantity(double value, const std::string& unit);

// ---------------------------------------------------------------- repair
enum class FailureKind {
    NotUnderstood, Ambiguous, MissingSlot, Contradiction,
    LowConfidence, OutOfScope, ToolFailed, UserFrustrated
};
const char* failureKindName(FailureKind k);

enum class RepairStrategy {
    Rephrase, OfferChoices, GiveExample, AskSpelling, ConfirmReadback,
    NarrowScope, EscalateHuman, ApologizeAndReset, ShowState
};
const char* repairStrategyName(RepairStrategy s);

// Orders repair strategies for a failure. Base order depends on the
// failure kind; high stakes (>=0.7) promote ConfirmReadback for
// ambiguity/low-confidence; voice channel demotes AskSpelling;
// repeated attempts (>=2) promote EscalateHuman and ApologizeAndReset
// for frustration. Recorded outcomes adjust the order once a
// strategy has >=3 samples: proven strategies rise, failing ones
// sink. Fully deterministic; plan() never mutates the planner.
class RepairPlanner {
public:
    void record(RepairStrategy s, bool success);
    std::vector<RepairStrategy> plan(FailureKind kind, int attempt,
                                     double stakes,
                                     bool voiceChannel) const;
    std::optional<double> successRate(RepairStrategy s) const;
    int samples(RepairStrategy s) const;

private:
    std::map<RepairStrategy, std::pair<int, int>> stats_;  // ok,total
};

// ---------------------------------------------------------------- agenda
enum class AgendaState { Pending, Active, Done, Dropped };
const char* agendaStateName(AgendaState s);

struct AgendaItem {
    std::string id;
    std::string title;
    AgendaState state = AgendaState::Pending;
    int priority = 0;              // higher first among pending
    std::int64_t createdAt = 0;
    std::int64_t updatedAt = 0;
};

// Topic stack for digressions: digress() suspends the active topic
// and activates the new one; returnToPrevious() completes the
// digression and reactivates the suspended topic. One Active item
// at most, enforced by every transition.
class Agenda {
public:
    static constexpr std::size_t kMaxItems = 256;
    bool push(AgendaItem item);            // false: empty/duplicate/full
    bool activate(const std::string& id, std::int64_t now);
    bool complete(const std::string& id, std::int64_t now);
    bool drop(const std::string& id, std::int64_t now);
    // Push + activate, suspending the current topic on the stack.
    bool digress(AgendaItem item, std::int64_t now);
    // Complete active, reactivate the most recently suspended topic.
    std::optional<AgendaItem> returnToPrevious(std::int64_t now);
    std::optional<AgendaItem> current() const;
    // Pending items, priority desc then creation order.
    std::vector<AgendaItem> pending() const;
    // Pending/active items untouched for longer than maxAge.
    std::vector<AgendaItem> stale(std::int64_t now,
                                  std::int64_t maxAge) const;
    const std::vector<AgendaItem>& all() const { return items_; }
    std::string serialize() const;
    static std::optional<Agenda> deserialize(const std::string& data,
                                             std::string* error = nullptr);

private:
    std::vector<AgendaItem> items_;
    std::vector<std::string> stack_;  // suspended topic ids
    AgendaItem* find(const std::string& id);
};

// ------------------------------------------------------------ commitments
enum class CommitmentState { Open, Fulfilled, Cancelled };
const char* commitmentStateName(CommitmentState s);

struct Commitment {
    std::string id;
    std::string who;    // "assistant" / participant id
    std::string what;
    std::int64_t createdAt = 0;
    std::int64_t dueAt = 0;  // 0 = no deadline
    CommitmentState state = CommitmentState::Open;
};

class CommitmentLedger {
public:
    static constexpr std::size_t kMaxItems = 512;
    bool add(Commitment c);  // false: empty id/what, duplicate, full
    bool fulfill(const std::string& id);
    bool cancel(const std::string& id);
    std::vector<Commitment> open() const;  // due order, no-deadline last
    std::vector<Commitment> overdue(std::int64_t now) const;
    std::vector<Commitment> dueWithin(std::int64_t now,
                                      std::int64_t window) const;
    std::vector<Commitment> openBy(const std::string& who) const;
    const std::vector<Commitment>& all() const { return items_; }
    std::string serialize() const;
    static std::optional<CommitmentLedger> deserialize(
        const std::string& data, std::string* error = nullptr);

private:
    std::vector<Commitment> items_;
};

// Conservative extraction: "prometto di <what>", "i promise to
// <what>", "ricordami di <what>", "remind me to <what>", with an
// optional trailing "tra/in <n> minuti|minuti|ore|hours|minutes" or
// "entro domani / by tomorrow" (+24h) deadline. Anything else, or an
// empty <what>, yields nullopt — promises are never invented.
std::optional<Commitment> extractCommitment(const std::string& text,
                                            const std::string& id,
                                            const std::string& who,
                                            std::int64_t now);

// ------------------------------------------------------------ calibration
struct CalSample {
    double predicted = 0.5;  // clamped 0..1
    bool outcome = false;
};
struct CalBin {
    double lo = 0.0, hi = 0.0;
    int count = 0;
    double meanPredicted = 0.0;
    double observedRate = 0.0;
};
struct CalibrationReport {
    int n = 0;
    double brier = 0.0;          // mean squared error, lower better
    double ece = 0.0;            // expected calibration error
    double accuracyAtHalf = 0.0;
    std::vector<CalBin> bins;
};
CalibrationReport calibrate(const std::vector<CalSample>& samples,
                            int binCount = 10);

struct ThresholdChoice {
    double threshold = 0.0;
    double precision = 0.0;
    double recall = 0.0;
    int support = 0;  // samples at/above the threshold
};
// Lowest threshold (among observed predicted values) whose precision
// reaches the target, maximising recall under that constraint.
// Nullopt when no threshold reaches it (or no positive outcomes).
std::optional<ThresholdChoice> thresholdForPrecision(
    const std::vector<CalSample>& samples, double targetPrecision);

// Reliability-weighted log-odds fusion: each (probability,
// reliability 0..1) observation moves the prior by
// reliability * logit(p). Perfectly reliable agreeing evidence
// dominates; unreliable evidence barely moves the needle.
double fuseEvidence(double prior,
                    const std::vector<std::pair<double, double>>& obs);
// Decay a probability towards 0.5 with the given half-life:
// after one half-life the distance from 0.5 halves. Non-positive
// half-life or negative age returns the clamped input unchanged.
double decayEvidence(double prob, double age, double halfLife);

// ------------------------------------------------------------- simulation
struct SimStep {
    std::string userText;
    std::string expectedAct;      // speechActName, "" = don't check
    std::string expectedContains; // folded substring of the reply, "" = skip
};
struct SimResult {
    int total = 0;
    int passed = 0;
    int actChecked = 0;
    int actCorrect = 0;
    std::vector<std::string> failures;  // "step N: ..." lines
    double passRatio() const {
        return total ? static_cast<double>(passed) / total : 0.0;
    }
};
// Score a transcript against a script. replies[i] answers steps[i];
// a missing reply fails that step. Act checks use classifyAct on
// the scripted user text (regression-pins the classifier itself).
SimResult scoreTranscript(const std::vector<SimStep>& steps,
                          const std::vector<std::string>& replies);

struct CoverageReport {
    std::vector<std::string> covered;  // sorted
    std::vector<std::string> missing;  // sorted
    double ratio = 0.0;
};
CoverageReport coverageReport(const std::vector<std::string>& expected,
                              const std::vector<std::string>& observed);
// (expected, actual, count) for mismatches only, count desc then
// pair order. Pairs of unequal length compare up to the shorter.
std::vector<std::pair<std::pair<std::string, std::string>, int>>
confusionPairs(const std::vector<std::string>& expected,
               const std::vector<std::string>& actual);

}  // namespace lumen::converse7
