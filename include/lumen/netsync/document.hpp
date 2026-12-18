#pragma once
// Replicated show-state document: key -> VersionedValue, with tombstones,
// conflict log + manual queue, deterministic hash and snapshot codec.
// Keys are namespaced strings chosen by the caller, e.g. "cue:12:fade",
// "fader:3:level", "patch:fixture-7". Values are opaque strings.
#include "lumen/netsync/conflict.hpp"

#include <map>
#include <optional>
#include <vector>

namespace lumen::netsync {

enum class ApplyOutcome {
    Applied,        // remote version stored (newer, or won a conflict)
    KeptLocal,      // local version already newer / won a conflict
    Duplicate,      // identical version already stored
    QueuedManual,   // conflict parked for the operator; local kept
};
std::string toString(ApplyOutcome o);

struct MergeReport {
    int applied = 0;
    int kept = 0;
    int duplicates = 0;
    int conflicts = 0;
    int queuedManual = 0;
};

class ReplicatedDocument {
public:
    // Unconditional local store (the writer just made this version).
    void setLocal(const std::string& key, VersionedValue v);
    // Merge one remote version under `policy`.
    ApplyOutcome applyRemote(const std::string& key, const VersionedValue& remote,
                             ConflictPolicy policy, const std::string& primaryId,
                             std::int64_t nowMs);
    // Merge a whole document (snapshot / anti-entropy). Order-independent
    // for symmetric policies.
    MergeReport mergeFrom(const ReplicatedDocument& other, ConflictPolicy policy,
                          const std::string& primaryId, std::int64_t nowMs);

    std::optional<std::string> get(const std::string& key) const; // nullopt: absent/tombstone
    const VersionedValue* entry(const std::string& key) const;
    const std::map<std::string, VersionedValue>& entries() const { return entries_; }
    std::size_t size() const { return entries_.size(); }          // incl. tombstones
    std::size_t visibleSize() const;
    bool empty() const { return entries_.empty(); }

    // FNV-1a over sorted entries (key, content, writer, lamport, clock).
    // Two consoles with equal hashes hold identical replicated state.
    std::uint64_t hash() const;
    std::string hashHex() const { return hex64(hash()); }

    const std::vector<Conflict>& conflictLog() const { return conflictLog_; }
    const std::vector<Conflict>& manualQueue() const { return manualQueue_; }
    // Operator decision for a queued conflict. Stores the chosen content
    // with a clock merging both sides (so the decision dominates both and
    // propagates). Returns the stored version, or nullopt if not queued.
    std::optional<VersionedValue> resolveManual(const std::string& key, bool takeRemote);

    // Snapshot codec: header + one escaped line per entry. Round-trips
    // arbitrary bytes in keys/values. Deserialize validates strictly.
    std::string serialize() const;
    static Result deserialize(const std::string& text, ReplicatedDocument& out);

private:
    std::map<std::string, VersionedValue> entries_;
    std::vector<Conflict> conflictLog_;
    std::vector<Conflict> manualQueue_;
};

} // namespace lumen::netsync
