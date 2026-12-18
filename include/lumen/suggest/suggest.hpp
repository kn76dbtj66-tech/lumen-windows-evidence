// M14.06 Suggestion UI with accept/reject diff — engine model.
// Proposals are INJECTED by the caller or produced by deterministic SIM
// rules labelled as such. No AI model is claimed or run here. Applying a
// suggestion only mutates this in-memory state snapshot through validated
// typed ops and always yields inverse ops (undo). Demo only: nothing is
// transmitted to fixtures/DMX/network.
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::suggest {

enum class OpKind { SetFixtureAttr, RecallPreset, CueEdit };
enum class Source { Injected, SimRule, Operator };
enum class Decision { Pending, Accepted, Rejected };
enum class Status { Pending, PartiallyApplied, Applied, Rejected, Expired, Conflicted };
enum class Error {
    None, EmptyOps, BadConfidence, BadValue, BadField, DuplicateKey,
    UnknownSuggestion, BadItemIndex, AlreadyResolved, Expired,
    NoAcceptedItems, Conflict, NothingToUndo, BadTtl
};

const char* toString(OpKind k);
const char* toString(Source s);
const char* toString(Decision d);
const char* toString(Status s);
const char* toString(Error e);

struct Op {
    OpKind kind = OpKind::SetFixtureAttr;
    std::string target;   // e.g. "fixture.1", "preset.3", "cue.2"
    std::string field;    // e.g. "intensity", "recall", "fadeTime"
    double value = 0.0;
    bool remove = false;  // inverse-op marker: delete the key
    std::string key() const { return target + "/" + field; }
};

struct Item {
    Op op;
    Decision decision = Decision::Pending;
    std::optional<double> baseValue;  // value at proposal time (nullopt=absent)
};

struct Suggestion {
    std::uint64_t id = 0;
    std::string title;
    std::string rationale;
    double confidence = 0.0;  // 0..1, caller-supplied, never invented here
    Source source = Source::Injected;
    double createdAt = 0.0;
    double expiresAt = 0.0;
    std::uint64_t baseVersion = 0;
    Status status = Status::Pending;
    std::vector<Item> items;
};

struct DiffEntry {
    std::string key;
    OpKind kind = OpKind::SetFixtureAttr;
    std::optional<double> oldValue;   // current state value
    double newValue = 0.0;
    bool changed = false;             // old != new (or absent)
    bool conflict = false;            // current != value at proposal time
    Decision decision = Decision::Pending;
};

struct AuditEntry {
    std::uint64_t seq = 0;
    double at = 0.0;
    std::string action;  // propose/decide/decide_all/apply/reject/expire/conflict/undo/external
    std::uint64_t suggestionId = 0;
    std::string detail;
};

struct ApplyResult {
    std::map<std::string, double> newState;
    std::vector<Op> inverseOps;  // applying these restores the prior state
    int appliedItems = 0;
    bool partial = false;
};

template <typename T>
struct Result {
    bool ok = false;
    Error error = Error::None;
    T value{};
    explicit operator bool() const { return ok; }
};
struct VoidResult {
    bool ok = false;
    Error error = Error::None;
    explicit operator bool() const { return ok; }
};

class Engine {
public:
    // Seed/replace the state snapshot (no version bump per field).
    void initState(std::map<std::string, double> state);
    // External/operator mutation of the live state (bumps version); this is
    // what makes a pending proposal conflict.
    VoidResult setStateField(const std::string& key, double value, double now);
    const std::map<std::string, double>& state() const { return state_; }
    std::uint64_t version() const { return version_; }

    Result<std::uint64_t> propose(std::string title, std::string rationale,
                                  double confidence, Source source,
                                  std::vector<Op> ops, double now, double ttlSeconds);
    // Deterministic SIM rules over the current snapshot (labelled SimRule).
    // Returns number of suggestions created. Synthetic demo state only.
    int proposeSim(double now);
    void seedDemoState();

    Result<std::vector<DiffEntry>> diff(std::uint64_t id) const;
    const Suggestion* find(std::uint64_t id) const;
    std::vector<const Suggestion*> suggestions() const;  // id order
    int pendingCount() const;

    VoidResult decide(std::uint64_t id, std::size_t itemIndex, bool accept, double now);
    VoidResult decideAll(std::uint64_t id, bool accept, double now);
    // Applies ACCEPTED items only (partial accept supported), atomically:
    // any conflict on an accepted item aborts with no mutation.
    Result<ApplyResult> apply(std::uint64_t id, double now);
    // Undo the most recent applied batch via its inverse ops.
    VoidResult undo(double now);
    std::size_t undoDepth() const { return undoStack_.size(); }

    int expireSweep(double now);  // returns how many expired
    const std::vector<AuditEntry>& audit() const { return audit_; }
    // Teach feedback: operator decisions recorded so far.
    int teachAccepted() const { return teachAccepted_; }
    int teachRejected() const { return teachRejected_; }

    static bool validateOp(const Op& op, Error& err);

private:
    Suggestion* findMut(std::uint64_t id);
    void log(double now, std::string action, std::uint64_t id, std::string detail);
    bool isExpired(const Suggestion& s, double now) const { return now > s.expiresAt; }

    std::map<std::string, double> state_;
    std::uint64_t version_ = 0;
    std::uint64_t nextId_ = 1;
    std::map<std::uint64_t, Suggestion> suggestions_;
    std::vector<std::vector<Op>> undoStack_;
    std::vector<AuditEntry> audit_;
    int teachAccepted_ = 0;
    int teachRejected_ = 0;
};

}  // namespace lumen::suggest
