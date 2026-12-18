// LUMEN converse depth-4: session memory, teach preferences, what-if
// branching, summarisation and dialogue health (converse4 slice).
//
// Depth over converse (dialogue), converse2 (extraction/routing/handoff)
// and converse3 (local LM abstraction). This layer is what makes a long
// conversation usable over hours / across restarts:
//   * durable, checksummed session transcripts with PII-redacted export;
//   * entity working-memory + IT/EN coreference ("quelli", "the same");
//   * Teach preference learning from accept/reject/edit feedback, with
//     decay, confidence and explanations — safety attributes can never
//     be learned away;
//   * what-if branching over a generic key/value show state with
//     three-way merge, conflict reporting and per-branch undo/redo;
//   * extractive conversation summary (decisions / open questions /
//     assumptions / action items / topics), IT + EN rendering;
//   * dialogue health: repetition loops, frustration signals,
//     unanswered questions, topic drift, and misunderstanding repair.
//
// All local, deterministic, stdlib-only, no model, no network, no file
// I/O (callers own persistence of the serialised strings). Demo mode
// only: nothing here emits intents or physical-output vocabulary; the
// validated-intent path of converse/converse2 remains the only exit.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::converse4 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s);
std::string toLowerAscii(std::string s);
// Lowercase + fold common IT accented vowels to ASCII (for matching).
std::string foldText(const std::string& s);
std::string trim(const std::string& s);
// Escape for the canonical line formats below (\, tab, LF, CR, comma).
std::string escapeField(const std::string& s);
std::optional<std::string> unescapeField(const std::string& s);
// Redact e-mails, phone-like digit runs (>=7 digits, separators allowed)
// and long digit runs (cards/ids). Returns redacted copy.
std::string redactPii(const std::string& s);

// ------------------------------------------------------------- session
enum class Role { User, Assistant, System };
const char* roleName(Role r);

struct TurnRecord {
    std::uint64_t id = 0;          // assigned by Session::addTurn
    Role role = Role::User;
    std::string text;
    std::int64_t timestamp = 0;    // caller clock, seconds; 0 = unknown
    std::string intent;            // optional converse/converse2 label
    double confidence = -1.0;      // -1 = unknown, else 0..1 (clamped)
    std::vector<std::string> tags;
};

class Session {
public:
    static constexpr std::size_t kMaxTurns = 2000;
    static constexpr std::size_t kMaxTextChars = 4000;

    // Appends (text truncated to kMaxTextChars, oldest turns evicted
    // past kMaxTurns). Returns the assigned monotonically increasing id.
    std::uint64_t addTurn(TurnRecord t);
    std::uint64_t addTurn(Role role, std::string text,
                          std::int64_t timestamp = 0);
    const std::vector<TurnRecord>& turns() const { return turns_; }
    std::size_t size() const { return turns_.size(); }
    bool empty() const { return turns_.empty(); }
    std::optional<TurnRecord> last(Role role) const;
    std::vector<TurnRecord> byTag(const std::string& tag) const;
    // Case/accent-insensitive substring search over turn text.
    std::vector<TurnRecord> search(const std::string& needle) const;
    void clear();

    // Canonical text form + FNV-1a checksum line. Round-trips exactly.
    std::string serialize() const;
    // nullopt + *error on bad header / checksum / malformed line.
    static std::optional<Session> deserialize(const std::string& data,
                                              std::string* error = nullptr);
    // Human-readable transcript with redactPii applied to every turn.
    std::string exportRedacted() const;

private:
    std::vector<TurnRecord> turns_;
    std::uint64_t nextId_ = 1;
};

// ------------------------------------------------------ entity memory
enum class EntityKind {
    FixtureGroup, Colour, Phase, Effect, Place, Person, Other
};
const char* entityKindName(EntityKind k);

struct Entity {
    std::string id;
    std::string name;
    EntityKind kind = EntityKind::Other;
    std::vector<std::string> aliases;
    int mentions = 0;
    std::int64_t lastMentionTurn = -1;
};

enum class ResolutionStatus { Resolved, Ambiguous, None };
struct Resolution {
    ResolutionStatus status = ResolutionStatus::None;
    std::string entityId;                 // when Resolved
    std::vector<std::string> candidates;  // ranked, best first
    double confidence = 0.0;              // 0..1
    bool referenceDetected = false;       // pronoun/"same" phrase found
    std::string explanation;
};

class EntityMemory {
public:
    static constexpr std::size_t kMaxEntities = 256;
    // Register (or update) a known entity. False on empty id/name or
    // when full and the id is new.
    bool registerEntity(Entity e);
    // Scan text for name/alias mentions (word-boundary, folded);
    // updates mention counts + recency. Returns matched entity ids.
    std::vector<std::string> observe(const std::string& text,
                                     std::int64_t turnId);
    // Salience at a turn: mentions discounted by age. 0 if unknown id.
    double salience(const std::string& id, std::int64_t atTurn) const;
    std::vector<Entity> ranked(std::int64_t atTurn,
                               std::optional<EntityKind> kind = std::nullopt) const;
    // Resolve a referential utterance ("metti quelli in blu",
    // "make them warmer", "lo stesso colore"). Ambiguous when the top
    // two candidates are within 15% salience — caller should clarify,
    // never guess. No reference phrase -> None (referenceDetected=false)
    // unless the text itself names an entity, which resolves directly.
    Resolution resolve(const std::string& text, std::int64_t atTurn,
                       std::optional<EntityKind> kind = std::nullopt) const;
    std::size_t size() const { return entities_.size(); }
    void clear() { entities_.clear(); }
    // Drop entities not mentioned for > maxAge turns (mentions==0 kept
    // only if registered within the window is unknowable -> dropped too
    // when lastMentionTurn < 0 and maxAge finite? No: never-mentioned
    // registered entities are kept; they are vocabulary, not memory).
    std::size_t prune(std::int64_t atTurn, std::int64_t maxAge);

private:
    std::vector<Entity> entities_;
};

// ------------------------------------------------- teach preferences
enum class FeedbackKind { Accept, Reject, Edit };
struct Feedback {
    std::string attribute;       // e.g. "palette", "movement_speed"
    std::string value;           // accepted / rejected / new value
    FeedbackKind kind = FeedbackKind::Accept;
    std::string replacedValue;   // for Edit: what the user changed away
    double weight = 1.0;         // clamped 0..5
    std::int64_t timestamp = 0;
};

// Attributes that learning must never move (safety envelope). Recording
// feedback for them is refused; scoring them always yields 0.
bool isSafetyAttribute(const std::string& attribute);

class PreferenceLearner {
public:
    static constexpr std::size_t kMaxEvents = 500;
    // Half-life for time decay when timestamps are supplied.
    static constexpr double kHalfLifeSec = 30.0 * 24 * 3600;

    bool record(Feedback f);  // false: empty attr/value or safety attr
    // Signed score for (attribute,value) at `now` (0 = no time decay).
    // Accept +w, Reject -w, Edit +w for new value and -0.7w for replaced.
    double score(const std::string& attribute, const std::string& value,
                 std::int64_t now = 0) const;
    // Best value for an attribute + confidence 0..1 (margin-based).
    // nullopt when no evidence or best score <= 0.
    std::optional<std::pair<std::string, double>> bestValue(
        const std::string& attribute, std::int64_t now = 0) const;
    std::vector<std::pair<std::string, double>> rankedValues(
        const std::string& attribute, std::int64_t now = 0) const;
    std::string explain(const std::string& attribute,
                        std::int64_t now = 0) const;
    std::size_t eventCount() const { return events_.size(); }
    void reset(const std::string& attribute = "");  // "" = all
    std::string serialize() const;
    static std::optional<PreferenceLearner> deserialize(
        const std::string& data, std::string* error = nullptr);

private:
    std::vector<Feedback> events_;
};

// ------------------------------------------------------ what-if state
using StateMap = std::map<std::string, std::string>;

struct StateChange {
    std::string key;
    std::optional<std::string> before;  // nullopt = absent
    std::optional<std::string> after;
};
struct StateDiff {
    std::vector<StateChange> changes;   // sorted by key
    bool empty() const { return changes.empty(); }
    std::string render() const;         // "key: old -> new" lines
};
StateDiff diffStates(const StateMap& a, const StateMap& b);

struct MergeResult {
    bool ok = false;
    StateMap merged;                    // valid only when ok
    std::vector<std::string> conflicts; // keys changed both ways
};

class BranchManager {
public:
    static constexpr std::size_t kMaxUndo = 100;
    explicit BranchManager(StateMap base = {});
    // Create branch from current state of `from` (default "main").
    bool createBranch(const std::string& name,
                      const std::string& from = "main");
    bool deleteBranch(const std::string& name);  // "main" undeletable
    std::vector<std::string> branches() const;   // sorted
    bool exists(const std::string& name) const;
    std::optional<StateMap> state(const std::string& name) const;
    std::optional<std::string> get(const std::string& branch,
                                   const std::string& key) const;
    // Mutations push an undo snapshot (bounded). False: unknown branch
    // or empty key. Setting the same value / erasing absent key is a
    // no-op success without an undo entry.
    bool set(const std::string& branch, const std::string& key,
             const std::string& value);
    bool erase(const std::string& branch, const std::string& key);
    bool undo(const std::string& branch);
    bool redo(const std::string& branch);
    bool canUndo(const std::string& branch) const;
    bool canRedo(const std::string& branch) const;
    // Three-way merge src into dst against their common ancestor
    // snapshot (recorded at branch creation). On conflict nothing is
    // applied and the conflicting keys are reported. On success dst
    // gains an undo entry.
    MergeResult merge(const std::string& src, const std::string& dst);

private:
    struct Branch {
        StateMap state;
        StateMap ancestor;  // state when branched (merge base)
        std::vector<StateMap> undoStack;
        std::vector<StateMap> redoStack;
    };
    std::map<std::string, Branch> branches_;
};

// ---------------------------------------------------------- summary
struct ConversationSummary {
    std::vector<std::string> decisions;
    std::vector<std::string> openQuestions;
    std::vector<std::string> assumptions;
    std::vector<std::string> actionItems;
    std::vector<std::string> topics;  // frequent content words, ranked
    int userTurns = 0;
    int assistantTurns = 0;
};
// Extractive, deterministic IT/EN keyword classification. A question is
// "open" when no later assistant turn follows it, or the following
// assistant turn abstains. Duplicates (folded) are removed.
ConversationSummary summarize(const std::vector<TurnRecord>& turns);
std::string renderSummary(const ConversationSummary& s,
                          const std::string& lang = "it");

// ---------------------------------------------------- dialogue health
struct HealthReport {
    bool loopDetected = false;      // same user request >=3 times
    int repeatedTurns = 0;          // extra copies beyond the first
    double frustrationScore = 0.0;  // 0..1
    bool escalateSuggested = false; // loop or high frustration
    std::vector<std::string> unansweredQuestions;
    double topicDrift = 0.0;        // 0 same vocab .. 1 disjoint halves
    std::vector<std::string> notes; // human-readable, English (logs)
};
HealthReport analyzeHealth(const std::vector<TurnRecord>& turns);

struct RepairPlan {
    bool isCorrection = false;
    std::string correctedText;   // what the user actually wants
    double confidence = 0.0;
    std::string suggestedReply;  // acknowledge + restate, user's lang
};
// Detect "no, intendevo…", "non quello", "hai capito male",
// "no, I meant…", "not that", "you misunderstood" etc.
RepairPlan detectRepair(const std::string& text);

}  // namespace lumen::converse4
