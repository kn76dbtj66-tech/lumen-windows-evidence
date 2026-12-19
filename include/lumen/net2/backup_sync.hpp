#pragma once
// Backup-console synchronisation model: primary/backup roles, heartbeats,
// show-snapshot identity (revision + digest), chunked snapshot transfer with
// resume, split-brain detection and takeover *eligibility*.
// A takeover decision here is advisory data only: executing it (and any DMX
// output) is outside this module and remains blocked by the demo guard.
#include "lumen/net2/common.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::net2 {

enum class ConsoleRole { Standalone, Primary, Backup };
const char* consoleRoleName(ConsoleRole r);

enum class SyncState { Unknown, InSync, Behind, Diverged, Transferring };
const char* syncStateName(SyncState s);

struct ShowSnapshotMeta {
    std::string showName;
    std::uint64_t revision = 0; // monotonic per show edit history
    std::uint64_t digest = 0;   // fnv1a64 of the serialised show
    std::uint64_t sizeBytes = 0;
    friend bool operator==(const ShowSnapshotMeta&,
                           const ShowSnapshotMeta&) = default;
};
ShowSnapshotMeta makeSnapshotMeta(std::string showName, std::uint64_t revision,
                                  const std::string& serialisedShow);

struct Heartbeat {
    std::string consoleId;
    ConsoleRole role = ConsoleRole::Standalone;
    std::uint64_t epoch = 1;    // fencing token: bumps on every takeover
    std::uint64_t sequence = 0; // per-console, strictly increasing
    std::int64_t sentMs = 0;
    ShowSnapshotMeta show;
    Result validate() const;
};

// Chunked, resumable snapshot transfer (in-memory model of the wire format).
// Chunks may arrive out of order / duplicated; each carries its own digest.
class SnapshotTransfer {
public:
    Result begin(ShowSnapshotMeta meta, std::size_t chunkSize);
    // checksum must equal fnv1a64(data); wrong-size or corrupt chunks reject.
    Result offerChunk(std::uint32_t index, const std::string& data,
                      std::uint64_t checksum);
    std::vector<std::uint32_t> missingChunks() const;
    std::uint32_t chunkCount() const { return chunkCount_; }
    int progressPermille() const; // 0..1000
    bool complete() const;
    // Assembled payload; empty unless complete(). Digest is verified against
    // the announced meta in verifyDigest().
    std::string assemble() const;
    bool verifyDigest() const;
    const ShowSnapshotMeta& meta() const { return meta_; }

private:
    ShowSnapshotMeta meta_;
    std::size_t chunkSize_ = 0;
    std::uint32_t chunkCount_ = 0;
    std::map<std::uint32_t, std::string> chunks_;
};

struct SyncConfig {
    std::int64_t heartbeatTimeoutMs = 3000; // primary silent longer => dead?
    std::int64_t backupTimeoutMs = 3000;
};

struct SyncAssessment {
    bool primaryAlive = false;
    bool backupAlive = false;
    bool splitBrain = false; // two live primaries: never auto-resolve
    SyncState sync = SyncState::Unknown;
    std::string primaryId;
    std::string backupId;
    std::uint64_t epoch = 0; // highest epoch seen among live primaries
    std::vector<std::string> alarms;
};

struct TakeoverDecision {
    bool allowed = false;
    std::uint64_t newEpoch = 0; // epoch the backup must adopt if it proceeds
    std::vector<std::string> reasons; // why allowed / why blocked
};

// Tracks the latest heartbeat per console and answers: are we in sync, is
// something wrong, and may the backup take over (operator-confirmed only)?
class BackupSyncMonitor {
public:
    explicit BackupSyncMonitor(SyncConfig config = {}) : config_(config) {}

    // Rejects invalid heartbeats and per-console sequence regressions
    // (replayed / reordered packets must not resurrect a dead primary).
    Result observe(const Heartbeat& hb, std::int64_t nowMs);

    SyncAssessment assess(std::int64_t nowMs) const;

    // Takeover is allowed only when: a backup is alive, no live primary
    // exists (split-brain or healthy primary both block), the operator
    // explicitly confirmed, and the backup is InSync — unless the operator
    // explicitly overrides an out-of-sync backup (recorded in reasons).
    TakeoverDecision requestTakeover(bool operatorConfirmed,
                                     bool allowOutOfSyncOverride,
                                     std::int64_t nowMs) const;

    std::size_t consoleCount() const { return latest_.size(); }

private:
    struct Seen {
        Heartbeat hb;
        std::int64_t receivedMs = 0;
    };
    SyncConfig config_;
    std::map<std::string, Seen> latest_; // by consoleId
};

// Read-only AI/explain hook for the assessment (suggests, never applies).
std::string explainAssessment(const SyncAssessment& a);

} // namespace lumen::net2
