#include "lumen/net2/backup_sync.hpp"

#include <algorithm>

namespace lumen::net2 {

const char* consoleRoleName(ConsoleRole r) {
    switch (r) {
        case ConsoleRole::Standalone: return "standalone";
        case ConsoleRole::Primary: return "primary";
        case ConsoleRole::Backup: return "backup";
    }
    return "?";
}
const char* syncStateName(SyncState s) {
    switch (s) {
        case SyncState::Unknown: return "unknown";
        case SyncState::InSync: return "in-sync";
        case SyncState::Behind: return "behind";
        case SyncState::Diverged: return "diverged";
        case SyncState::Transferring: return "transferring";
    }
    return "?";
}

ShowSnapshotMeta makeSnapshotMeta(std::string showName, std::uint64_t revision,
                                  const std::string& serialisedShow) {
    return {std::move(showName), revision, fnv1a64(serialisedShow),
            serialisedShow.size()};
}

Result Heartbeat::validate() const {
    if (consoleId.empty()) return Result::fail("heartbeat: empty console id");
    if (epoch == 0) return Result::fail("heartbeat: epoch starts at 1");
    return Result::success();
}

Result SnapshotTransfer::begin(ShowSnapshotMeta meta, std::size_t chunkSize) {
    if (chunkSize == 0) return Result::fail("transfer: chunk size is 0");
    meta_ = std::move(meta);
    chunkSize_ = chunkSize;
    chunkCount_ = meta_.sizeBytes == 0
                      ? 0
                      : static_cast<std::uint32_t>(
                            (meta_.sizeBytes + chunkSize - 1) / chunkSize);
    chunks_.clear();
    return Result::success();
}

Result SnapshotTransfer::offerChunk(std::uint32_t index,
                                    const std::string& data,
                                    std::uint64_t checksum) {
    if (index >= chunkCount_)
        return Result::fail("transfer: chunk index out of range");
    const std::uint64_t offset =
        static_cast<std::uint64_t>(index) * chunkSize_;
    const std::size_t expected = static_cast<std::size_t>(
        std::min<std::uint64_t>(chunkSize_, meta_.sizeBytes - offset));
    if (data.size() != expected)
        return Result::fail("transfer: chunk size mismatch");
    if (fnv1a64(data) != checksum)
        return Result::fail("transfer: chunk checksum mismatch (corrupt)");
    auto [it, inserted] = chunks_.try_emplace(index, data);
    if (!inserted && it->second != data)
        return Result::fail("transfer: conflicting data for same chunk");
    return Result::success(); // duplicates with identical data are fine
}

std::vector<std::uint32_t> SnapshotTransfer::missingChunks() const {
    std::vector<std::uint32_t> missing;
    for (std::uint32_t i = 0; i < chunkCount_; ++i)
        if (!chunks_.count(i)) missing.push_back(i);
    return missing;
}
int SnapshotTransfer::progressPermille() const {
    if (chunkCount_ == 0) return 1000;
    return static_cast<int>(chunks_.size() * 1000 / chunkCount_);
}
bool SnapshotTransfer::complete() const { return chunks_.size() == chunkCount_; }
std::string SnapshotTransfer::assemble() const {
    if (!complete()) return {};
    std::string out;
    out.reserve(static_cast<std::size_t>(meta_.sizeBytes));
    for (std::uint32_t i = 0; i < chunkCount_; ++i) out += chunks_.at(i);
    return out;
}
bool SnapshotTransfer::verifyDigest() const {
    return complete() && fnv1a64(assemble()) == meta_.digest;
}

Result BackupSyncMonitor::observe(const Heartbeat& hb, std::int64_t nowMs) {
    if (auto r = hb.validate(); !r) return r;
    auto it = latest_.find(hb.consoleId);
    if (it != latest_.end()) {
        if (hb.sequence <= it->second.hb.sequence)
            return Result::fail("heartbeat: sequence regression from " +
                                hb.consoleId + " (replayed/reordered)");
        if (hb.epoch < it->second.hb.epoch)
            return Result::fail("heartbeat: stale epoch from " + hb.consoleId +
                                " (fenced by a takeover)");
    }
    latest_[hb.consoleId] = {hb, nowMs};
    return Result::success();
}

SyncAssessment BackupSyncMonitor::assess(std::int64_t nowMs) const {
    SyncAssessment a;
    const Seen* primary = nullptr;
    const Seen* backup = nullptr;
    int livePrimaries = 0;
    for (const auto& [id, seen] : latest_) {
        const bool alivePrimary =
            seen.hb.role == ConsoleRole::Primary &&
            nowMs - seen.receivedMs <= config_.heartbeatTimeoutMs;
        const bool aliveBackup =
            seen.hb.role == ConsoleRole::Backup &&
            nowMs - seen.receivedMs <= config_.backupTimeoutMs;
        if (alivePrimary) {
            ++livePrimaries;
            a.epoch = std::max(a.epoch, seen.hb.epoch);
            if (!primary || seen.hb.epoch > primary->hb.epoch) primary = &seen;
        }
        if (aliveBackup && !backup) backup = &seen;
    }
    a.primaryAlive = primary != nullptr;
    a.backupAlive = backup != nullptr;
    a.splitBrain = livePrimaries >= 2;
    if (primary) a.primaryId = primary->hb.consoleId;
    if (backup) a.backupId = backup->hb.consoleId;
    if (a.splitBrain)
        a.alarms.push_back(
            "SPLIT-BRAIN: " + std::to_string(livePrimaries) +
            " live primaries; demote all but one manually before any takeover.");
    if (!a.primaryAlive && a.backupAlive)
        a.alarms.push_back("Primary heartbeat lost; backup " + a.backupId +
                           " is standing by.");
    if (a.primaryAlive && !a.backupAlive)
        a.alarms.push_back("No live backup console; show has no failover.");

    // Sync state compares the backup's show against the primary's. With no
    // live primary, compare against the freshest primary heartbeat we have
    // (its last known show is what the backup must match to take over).
    const Seen* reference = primary;
    if (!reference)
        for (const auto& [id, seen] : latest_)
            if (seen.hb.role == ConsoleRole::Primary &&
                (!reference || seen.receivedMs > reference->receivedMs))
                reference = &seen;
    if (reference) a.epoch = std::max(a.epoch, reference->hb.epoch);
    if (!reference || !backup) {
        a.sync = SyncState::Unknown;
    } else if (backup->hb.show == reference->hb.show) {
        a.sync = SyncState::InSync;
    } else if (backup->hb.show.revision < reference->hb.show.revision &&
               backup->hb.show.showName == reference->hb.show.showName) {
        a.sync = SyncState::Behind;
        a.alarms.push_back("Backup is behind: revision " +
                           std::to_string(backup->hb.show.revision) + " vs " +
                           std::to_string(reference->hb.show.revision) + ".");
    } else {
        a.sync = SyncState::Diverged;
        a.alarms.push_back(
            "Backup show diverged from primary (same/newer revision, "
            "different digest or different show); manual reconciliation "
            "required.");
    }
    return a;
}

TakeoverDecision BackupSyncMonitor::requestTakeover(
    bool operatorConfirmed, bool allowOutOfSyncOverride,
    std::int64_t nowMs) const {
    const SyncAssessment a = assess(nowMs);
    TakeoverDecision d;
    d.newEpoch = a.epoch + 1;
    if (!operatorConfirmed)
        d.reasons.push_back("blocked: takeover needs explicit operator "
                            "confirmation (never automatic)");
    if (!a.backupAlive)
        d.reasons.push_back("blocked: no live backup console");
    if (a.splitBrain)
        d.reasons.push_back("blocked: split-brain, resolve primaries first");
    else if (a.primaryAlive)
        d.reasons.push_back("blocked: primary " + a.primaryId +
                            " is still alive");
    if (a.sync != SyncState::InSync) {
        if (allowOutOfSyncOverride)
            d.reasons.push_back("warning: operator overrode out-of-sync "
                                "backup (state=" +
                                std::string(syncStateName(a.sync)) + ")");
        else
            d.reasons.push_back("blocked: backup is not in sync (state=" +
                                std::string(syncStateName(a.sync)) +
                                "); sync it or explicitly override");
    }
    d.allowed = operatorConfirmed && a.backupAlive && !a.splitBrain &&
                !a.primaryAlive &&
                (a.sync == SyncState::InSync || allowOutOfSyncOverride);
    if (d.allowed)
        d.reasons.push_back("allowed: backup " + a.backupId +
                            " may take over at epoch " +
                            std::to_string(d.newEpoch) +
                            " (advisory only; output enable stays manual)");
    return d;
}

std::string explainAssessment(const SyncAssessment& a) {
    std::string out = "Primary: " +
                      (a.primaryAlive ? a.primaryId + " (alive)" : std::string("not alive")) +
                      "; backup: " +
                      (a.backupAlive ? a.backupId + " (alive)" : std::string("not alive")) +
                      "; sync: " + syncStateName(a.sync) +
                      "; epoch: " + std::to_string(a.epoch) + ".";
    for (const auto& alarm : a.alarms) out += "\n- " + alarm;
    if (a.alarms.empty()) out += "\nNo alarms.";
    return out;
}

} // namespace lumen::net2
