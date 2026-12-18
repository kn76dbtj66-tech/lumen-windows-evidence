#pragma once
// LUMEN history2 — show backup manager: versioned, verified, rotated.
//
// Complements the undo tree (which lives in memory / project file) with
// on-disk backups that survive a corrupt project: manual snapshots,
// autosaves, pre-restore and pre-merge safety copies. Every backup file is
// self-describing (header + payload + CRC) and the index is rebuilt by
// scanning the directory, so there is no separate index file to corrupt.
// Corrupt backups are reported, never silently used or deleted.
//
// Retention is explicit and deterministic (injectable clock): keep-N per
// kind, max age, and grandfather-style daily thinning for autosaves.
// Pinned backups are exempt from every rule. Restore is itself undoable:
// restoring over a file first backs the current file up.
#include "lumen/history2/diff.hpp"
#include "lumen/history2/history2.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::history2 {
// F1 loader cap: a backup wraps a show or full history payload, hence the
// same 256 MiB ceiling as kMaxHistoryFileBytes.
inline constexpr std::uintmax_t kMaxHistoryBackupFileBytes = 256u * 1024 * 1024;

enum class BackupKind { Manual, Autosave, PreRestore, PreMerge, Export };
const char* backupKindName(BackupKind k);

struct BackupInfo {
    std::string id;              // file stem, stable handle
    std::string path;
    std::string showName;
    std::string label;
    BackupKind kind = BackupKind::Manual;
    std::int64_t createdMs = 0;
    std::uint64_t sequence = 0;  // monotonic within the directory
    std::size_t payloadBytes = 0;
    std::uint64_t payloadHash = 0;
    bool pinned = false;
    bool valid = false;          // header + CRC + hash all check out
    std::string problem;         // why invalid ("" when valid)
};

struct BackupResult {
    bool ok = false;
    std::string error;
    BackupInfo info;
    explicit operator bool() const { return ok; }
};

struct RetentionPolicy {
    std::size_t keepManual = 20;
    std::size_t keepAutosave = 30;
    std::size_t keepSafety = 10;      // PreRestore + PreMerge together
    std::int64_t maxAgeMs = 0;        // 0 = keep forever (age rule off)
    // Autosaves older than this are thinned to one per day bucket.
    std::int64_t thinAutosaveAfterMs = 0; // 0 = off
};

struct PruneReport {
    std::vector<std::string> removedIds;
    std::size_t kept = 0;
    std::size_t keptPinned = 0;
    std::size_t keptCorrupt = 0; // corrupt files are kept for forensics
};

struct AutosavePolicy {
    std::int64_t intervalMs = 60'000;
    std::size_t minEdits = 1;
    // Due when enough edits happened AND the interval elapsed (or never ran).
    [[nodiscard]] bool due(std::int64_t lastAutosaveMs, std::int64_t nowMs,
                           std::size_t editsSince) const;
};

class BackupManager {
public:
    // Directory is created on first write; scanning a missing dir = empty.
    explicit BackupManager(std::string directory);

    [[nodiscard]] const std::string& directory() const { return dir_; }
    // Newest first. Includes corrupt files (valid=false) so the UI can
    // show them instead of pretending they do not exist.
    [[nodiscard]] std::vector<BackupInfo> list() const;
    [[nodiscard]] std::vector<BackupInfo> list(BackupKind kind) const;
    [[nodiscard]] std::optional<BackupInfo> find(const std::string& id) const;
    [[nodiscard]] std::optional<BackupInfo> newestValid(
        std::optional<BackupKind> kind = std::nullopt) const;

    BackupResult create(const std::string& payload, const std::string& showName,
                        const std::string& label, BackupKind kind,
                        std::int64_t tsMs, bool pinned = false);
    BackupResult createFromDocument(const Document& doc, const std::string& label,
                                    BackupKind kind, std::int64_t tsMs,
                                    bool pinned = false);
    // Backup payload = serialized undo tree (document + full history).
    BackupResult createFromHistory(const HistoryTree& tree, const std::string& label,
                                   BackupKind kind, std::int64_t tsMs,
                                   bool pinned = false);

    // Verified payload read: refuses corrupt backups.
    bool read(const std::string& id, std::string& payloadOut, std::string& error) const;
    bool readDocument(const std::string& id, Document& out, std::string& error) const;
    bool readHistory(const std::string& id, HistoryTree& out, std::string& error) const;
    // Re-verify one backup against disk right now.
    [[nodiscard]] BackupInfo verify(const std::string& id) const;

    // Restore over a file atomically; the file being replaced is first
    // backed up as PreRestore (when it exists and differs), so a wrong
    // restore is itself undoable. preRestoreIdOut receives that backup.
    BackupResult restoreToFile(const std::string& id, const std::string& targetPath,
                               std::int64_t tsMs,
                               std::string* preRestoreIdOut = nullptr);
    bool setPinned(const std::string& id, bool pinned, std::string& error);
    bool remove(const std::string& id, std::string& error); // explicit only
    // Copy a verified backup out to a user-chosen path (export / USB), and
    // import one back in (validated before it joins the directory).
    BackupResult exportTo(const std::string& id, const std::string& destPath) const;
    BackupResult importFrom(const std::string& srcPath, std::int64_t tsMs);

    PruneReport prune(const RetentionPolicy& policy, std::int64_t nowMs);
    [[nodiscard]] std::string describe() const; // explain hook / diagnostics

private:
    std::string dir_;
    std::uint64_t nextSequence() const;
};

} // namespace lumen::history2
