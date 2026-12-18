// LUMEN converse depth-5: dialogue governance and multi-step execution
// (converse5 slice).
//
// Depth over converse (dialogue), converse2 (extraction/routing/handoff),
// converse3 (local LM abstraction) and converse4 (session memory, teach
// preferences, what-if branching, summary/health). This layer governs
// *whether and how* a conversation may act, and proves it behaved:
//
//   * risk-tiered confirmation policy + gate: info / reversible /
//     consequential / safety-critical proposals, IT/EN confirm/deny
//     parsing where a bare "ok" never satisfies an explicit confirmation,
//     expiring pending confirmations, ambiguity budget;
//   * opt-in consent ledger (memory / teach / proactive / export / voice /
//     diagnostics), default-denied, expiring grants, audit trail,
//     checksummed persistence;
//   * multi-step task plans: dependency DAG with cycle/unknown-dep
//     validation, strict state machine, retry budgets, failure blocking
//     dependents, rollback order, checksummed persistence;
//   * claim-level grounding verification: every number in an assistant
//     claim must appear in its cited evidence, citations must exist,
//     uncited factual claims are flagged (structured, per-claim verdicts);
//   * turn-taking: priority queue (safety > correction > command > chat)
//     with duplicate/coalesce/stale handling, and barge-in decisions
//     while the assistant is speaking;
//   * proactive-suggestion budget: consent + live-show suppression,
//     per-topic cooldown, dismissal learning, window rate limit;
//   * language/style adaptation: IT/EN/mixed detection, formality and
//     verbosity profiling, reply-length budget, style instruction;
//   * dialogue evaluation: answered/clarification/repair rates,
//     confirmation compliance, latency percentiles, weighted score and
//     regression comparison against a baseline.
//
// All local, deterministic, stdlib-only, no model, no network, no file
// I/O (callers own persistence of the serialised strings). Demo mode
// only: safety-critical proposals are always Blocked here; nothing in
// this slice emits intents or physical-output vocabulary. The validated
// -intent path of converse/converse2 remains the only exit, and this
// layer can only ever *withhold* or *delay* it, never widen it.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::converse5 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s);
// Lowercase + fold common IT accented vowels to ASCII (for matching).
std::string foldText(const std::string& s);
std::string trim(const std::string& s);
// Word-boundary phrase search on folded text ("ok" does not match "okay"
// as a phrase "ok"? It requires non-alnum boundaries on both sides).
bool containsPhrase(const std::string& foldedHaystack,
                    const std::string& foldedPhrase);
// Escape for the canonical line formats below (\\, tab, LF, CR, comma).
std::string escapeField(const std::string& s);
std::optional<std::string> unescapeField(const std::string& s);
std::vector<std::string> splitWords(const std::string& folded);

// -------------------------------------------------- confirmation policy
enum class RiskTier { Info, Reversible, Consequential, SafetyCritical };
const char* riskTierName(RiskTier r);

enum class ConfirmDecision { Allow, ConfirmOnce, ConfirmExplicit, Block };
const char* confirmDecisionName(ConfirmDecision d);

struct ActionProposal {
    std::string id;
    std::string description;
    RiskTier risk = RiskTier::Info;
    bool liveShow = false;      // audience present / show running
    bool affectsMany = false;   // many fixtures / whole rig scope
    bool irreversible = false;  // cannot be undone
    double confidence = 1.0;    // parser/model confidence, clamped 0..1
};

struct PolicyVerdict {
    ConfirmDecision decision = ConfirmDecision::Block;
    std::string reason;
    bool requiresTypedPhrase() const {
        return decision == ConfirmDecision::ConfirmExplicit;
    }
};

// Deterministic policy. SafetyCritical is always Block (demo envelope).
// Low confidence (<0.5) escalates any acting tier to ConfirmExplicit;
// <0.8 escalates one level. Live show / wide scope / irreversibility
// each escalate consequential work to explicit confirmation.
PolicyVerdict evaluateProposal(const ActionProposal& p);

enum class ConfirmationReply { Confirmed, Denied, Ambiguous, None };
// Parse a user reply to a confirmation prompt (IT/EN). Deny wins over
// confirm when both appear ("no, non confermo"). When explicitRequired,
// only an explicit phrase ("confermo", "confirm", "sì, confermo", ...)
// confirms; a bare "ok/sì/yes/vai" is Ambiguous, never Confirmed.
ConfirmationReply parseConfirmation(const std::string& text,
                                    bool explicitRequired);

enum class GateOutcome {
    NoPending, Approved, Denied, AmbiguousKept, Expired, Blocked,
    AllowedImmediately
};

class ConfirmationGate {
public:
    static constexpr std::int64_t kDefaultTtlSec = 120;
    static constexpr int kMaxAmbiguous = 3;

    // Evaluate and, if confirmation is needed, remember the proposal as
    // pending until now+ttl. A new request replaces any pending one.
    // Block/Allow clear pending. Returns the verdict.
    PolicyVerdict request(const ActionProposal& p, std::int64_t now,
                          std::int64_t ttlSec = kDefaultTtlSec);
    // Resolve the pending confirmation with the user's reply.
    GateOutcome resolve(const std::string& reply, std::int64_t now);
    bool hasPending() const { return pending_.has_value(); }
    std::optional<ActionProposal> pending() const { return pending_; }
    int ambiguousCount() const { return ambiguous_; }
    void cancel() { pending_.reset(); ambiguous_ = 0; }

private:
    std::optional<ActionProposal> pending_;
    bool explicitRequired_ = false;
    std::int64_t expiresAt_ = 0;
    int ambiguous_ = 0;
};

// --------------------------------------------------------- consent
enum class ConsentScope {
    Memory, Teach, Proactive, Export, VoiceInput, Diagnostics
};
const char* consentScopeName(ConsentScope s);
std::optional<ConsentScope> consentScopeFromName(const std::string& name);

struct ConsentEvent {
    ConsentScope scope = ConsentScope::Memory;
    bool granted = false;
    std::int64_t at = 0;
    std::int64_t expiresAt = 0;  // 0 = no expiry (grants only)
};

// Opt-in only: every scope starts denied. Grants may expire; revocation
// is immediate. Every change is audit-logged.
class ConsentLedger {
public:
    static constexpr std::size_t kMaxEvents = 1000;
    void grant(ConsentScope s, std::int64_t now, std::int64_t ttlSec = 0);
    void revoke(ConsentScope s, std::int64_t now);
    bool allowed(ConsentScope s, std::int64_t now) const;
    const std::vector<ConsentEvent>& audit() const { return events_; }
    std::string serialize() const;
    static std::optional<ConsentLedger> deserialize(
        const std::string& data, std::string* error = nullptr);

private:
    std::vector<ConsentEvent> events_;
};

// --------------------------------------------------------- task plan
enum class StepState { Pending, Ready, Running, Done, Failed, Skipped,
                       Blocked };
const char* stepStateName(StepState s);

struct PlanStep {
    std::string id;
    std::string title;
    std::vector<std::string> deps;  // ids that must be Done/Skipped first
    bool reversible = true;
    int maxRetries = 0;
    StepState state = StepState::Pending;  // managed by TaskPlan
    int attempts = 0;                      // managed by TaskPlan
};

// Multi-step plan as a dependency DAG. Steps may be added in any order
// (forward references allowed); validate() reports unknown deps, self
// deps and cycles. State machine is strict: only Ready steps start,
// only Running steps complete/fail, only Pending/Ready steps skip.
// A permanently failed step blocks its (transitive) dependents.
class TaskPlan {
public:
    static constexpr std::size_t kMaxSteps = 256;
    // False on empty/duplicate id or when full.
    bool addStep(PlanStep step);
    // Human-readable problems; empty means the DAG is executable.
    std::vector<std::string> validate() const;
    bool valid() const { return validate().empty(); }
    const std::vector<PlanStep>& steps() const { return steps_; }
    std::optional<PlanStep> step(const std::string& id) const;
    // Pending steps whose deps are all Done/Skipped (also refreshes the
    // stored state of such steps to Ready). Sorted by insertion order.
    std::vector<std::string> readySteps();
    bool start(const std::string& id);
    bool complete(const std::string& id);
    // Fail a Running step: retries left -> back to Ready (attempts kept),
    // else Failed and dependents become Blocked.
    bool fail(const std::string& id);
    bool skip(const std::string& id);
    // Reset Failed/Blocked steps to Pending (attempts cleared) so the
    // plan can be re-run after the operator fixes the cause.
    std::size_t resetFailed();
    double progress() const;  // (Done+Skipped)/total, 1.0 when empty
    bool isComplete() const;  // all Done/Skipped (and at least one step)
    bool hasFailure() const;
    // Done, reversible steps in reverse topological order: undo these
    // first-to-last to roll the plan back.
    std::vector<std::string> rollbackOrder() const;
    std::string serialize() const;
    static std::optional<TaskPlan> deserialize(
        const std::string& data, std::string* error = nullptr);

private:
    std::vector<PlanStep> steps_;
    PlanStep* find(const std::string& id);
    const PlanStep* find(const std::string& id) const;
    bool depsSatisfied(const PlanStep& s) const;
    void refreshBlocked();
};

// -------------------------------------------------- claim verification
struct EvidenceItem {
    int id = 0;  // citation number, e.g. 1 for [1]
    std::string text;
};

struct ClaimVerdict {
    std::string claim;
    bool supported = false;
    bool hasCitation = false;
    std::vector<int> citations;
    std::vector<int> badCitations;            // cited ids not in evidence
    std::vector<std::string> unsupportedNumbers;  // not in cited evidence
    std::string reason;
};

// Numbers in text, normalised (decimal comma -> dot, trailing % kept
// out, thousands separators removed). Citation markers [n] excluded.
std::vector<std::string> extractNumbers(const std::string& text);
std::vector<int> extractCitations(const std::string& text);

// A claim is supported iff: every citation exists, every number in the
// claim appears in the cited evidence (numbers with no citation are
// unsupported), and a claim with neither numbers nor citations is
// flagged as needing a citation (unsupported) unless it is clearly
// non-factual (question / short acknowledgement, see implementation).
ClaimVerdict verifyClaim(const std::string& claim,
                         const std::vector<EvidenceItem>& evidence);
// Split an answer into sentences and verify each; empty sentences drop.
std::vector<ClaimVerdict> verifyAnswer(
    const std::string& answer, const std::vector<EvidenceItem>& evidence);
double supportedRatio(const std::vector<ClaimVerdict>& verdicts);

// ------------------------------------------------------- turn-taking
enum class TurnPriority { Chat = 0, Command = 1, Correction = 2,
                          Safety = 3 };
const char* turnPriorityName(TurnPriority p);
// Classify an utterance for queueing: stop/emergency vocabulary is
// Safety, repair vocabulary is Correction, imperative show vocabulary
// is Command, everything else Chat. IT + EN.
TurnPriority classifyPriority(const std::string& text);

struct QueuedTurn {
    std::uint64_t id = 0;  // assigned by TurnQueue::push
    std::string text;
    TurnPriority priority = TurnPriority::Chat;
    std::int64_t enqueuedAt = 0;
    std::string intentKey;  // optional; same key coalesces
};

enum class PushResult { Queued, Coalesced, DroppedDuplicate,
                        RejectedFull, RejectedEmpty };

class TurnQueue {
public:
    explicit TurnQueue(std::size_t capacity = 32) : capacity_(capacity) {}
    // Duplicate folded text already queued -> DroppedDuplicate. Same
    // non-empty intentKey at same priority -> Coalesced (text replaced,
    // original id/position kept, enqueuedAt refreshed). Full queue only
    // accepts Safety, evicting the lowest-priority oldest turn.
    PushResult push(QueuedTurn t);
    // Highest priority first, FIFO within a priority. Turns older than
    // maxAgeSec are dropped as stale — except Safety, which never goes
    // stale. maxAgeSec <= 0 disables staleness.
    std::optional<QueuedTurn> popNext(std::int64_t now,
                                      std::int64_t maxAgeSec = 0);
    std::size_t size() const { return queue_.size(); }
    bool empty() const { return queue_.empty(); }
    std::size_t count(TurnPriority p) const;
    void clear() { queue_.clear(); }
    std::size_t droppedStale() const { return droppedStale_; }

private:
    std::size_t capacity_;
    std::vector<QueuedTurn> queue_;
    std::uint64_t nextId_ = 1;
    std::size_t droppedStale_ = 0;
};

enum class BargeInDecision { LetFinish, InterruptNow, QueueAfter };
// While the assistant speaks: safety/correction utterances interrupt
// immediately; anything else queues, unless the assistant has already
// spoken past longSpeechMs, in which case a command may interrupt.
// Not speaking -> InterruptNow is meaningless, returns QueueAfter
// (caller just processes the turn).
BargeInDecision bargeIn(const std::string& userText, bool assistantSpeaking,
                        std::int64_t speakingForMs,
                        std::int64_t longSpeechMs = 8000);

// ------------------------------------------------- proactive budget
enum class ProactiveDecision {
    Show, SuppressNoConsent, SuppressLiveShow, SuppressCooldown,
    SuppressBudget, SuppressLowScore, SuppressDismissed
};
const char* proactiveDecisionName(ProactiveDecision d);

struct Suggestion {
    std::string topic;
    double score = 0.0;  // 0..1, clamped
};

class ProactiveBudget {
public:
    ProactiveBudget(int maxPerWindow = 3, std::int64_t windowSec = 600,
                    std::int64_t cooldownSec = 300,
                    double minScore = 0.6)
        : maxPerWindow_(maxPerWindow), windowSec_(windowSec),
          cooldownSec_(cooldownSec), minScore_(minScore) {}
    // Pure check (does not record). Order: consent, live show, score,
    // dismissed-topic, cooldown, window budget.
    ProactiveDecision consider(const Suggestion& s, std::int64_t now,
                               bool consentGranted, bool liveShow) const;
    void recordShown(const std::string& topic, std::int64_t now);
    // Two dismissals of a topic suppress it until resetTopic().
    void recordDismissed(const std::string& topic, std::int64_t now);
    void resetTopic(const std::string& topic);
    int shownInWindow(std::int64_t now) const;
    int dismissals(const std::string& topic) const;

private:
    int maxPerWindow_;
    std::int64_t windowSec_, cooldownSec_;
    double minScore_;
    std::vector<std::pair<std::string, std::int64_t>> shown_;  // topic, at
    std::map<std::string, int> dismissals_;
    std::map<std::string, std::int64_t> lastShownByTopic_;
};

// ------------------------------------------------------ style profile
enum class Lang5 { It, En, Mixed, Unknown };
const char* lang5Name(Lang5 l);
// Stopword-scored IT/EN detection; Mixed when both score and neither
// dominates 2:1; Unknown when no stopword evidence.
Lang5 detectLanguage(const std::string& text);

struct StyleProfile {
    Lang5 lang = Lang5::Unknown;
    double formality = 0.0;   // 0 informal (tu/hey) .. 1 formal (Lei/sir)
    double verbosity = 0.5;   // 0 terse .. 1 expansive (avg turn length)
    double avgWordsPerTurn = 0.0;
    int turnsAnalyzed = 0;
};
StyleProfile analyzeStyle(const std::vector<std::string>& userTurns);
// Suggested reply length in words for a topic of complexity 0..1,
// adapted to the user's verbosity; clamped to [15, 220].
int replyBudgetWords(const StyleProfile& p, double complexity);
// One-line instruction for a reply generator, in the user's language.
std::string styleInstruction(const StyleProfile& p, double complexity);

// --------------------------------------------------------- evaluation
struct EvalTurn {
    bool isUser = true;
    bool isQuestion = false;             // user asked something
    bool answered = false;               // assistant answered it
    bool clarification = false;          // assistant asked to clarify
    bool repair = false;                 // user corrected a misunderstanding
    bool confirmationRequired = false;   // action needed confirmation
    bool confirmationObtained = false;   // ... and it was obtained
    double latencyMs = -1.0;             // assistant latency, -1 unknown
};

struct EvalReport {
    int userTurns = 0;
    int assistantTurns = 0;
    double answeredRate = 1.0;    // of user questions; 1 when none
    double clarificationRate = 0.0;  // of assistant turns
    double repairRate = 0.0;         // of user turns
    double confirmationCompliance = 1.0;  // 1 when none required
    double latencyP50Ms = -1.0;
    double latencyP95Ms = -1.0;
    double score = 0.0;  // 0..100 weighted
    std::vector<std::string> flags;
};
EvalReport evaluateDialogue(const std::vector<EvalTurn>& turns);
// Metric regressions vs a baseline beyond tolerance (rates) / 25%
// (latency p95) / 5 points (score). Empty = no regression.
std::vector<std::string> regressionsVs(const EvalReport& current,
                                       const EvalReport& baseline,
                                       double rateTolerance = 0.05);

}  // namespace lumen::converse5
