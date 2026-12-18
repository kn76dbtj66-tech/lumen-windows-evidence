#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::autoconf {

// Pure data model: callers provide snapshots; this module performs no file I/O.
struct Snapshot {
    bool exists{true};
    std::string content;
    std::string revision;
};

enum class ExternalChangeKind {
    UnknownBaseline,
    UnknownObserved,
    Unchanged,
    Created,
    Deleted,
    ContentChanged,
    MetadataChanged
};

enum class ConflictKind {
    NoConflict = 0,
    LocalOnly = 1,
    ExternalOnly = 2,
    Converged = 3,
    ContentConflict = 4,
    DeleteModifyConflict = 5,
    CreationConflict = 6
};

enum class ResolutionStrategy {
    KeepMine = 0,
    KeepTheirs = 1,
    Merge = 2,
    Backup = 3
};

bool same_content(const Snapshot& left, const Snapshot& right);

ExternalChangeKind detect_external_change(
    const std::optional<Snapshot>& baseline,
    const std::optional<Snapshot>& observed);

ConflictKind classify_conflict(
    const Snapshot& baseline,
    const Snapshot& mine,
    const Snapshot& theirs);

struct Resolution {
    bool applied{false};
    Snapshot selected;
    std::optional<Snapshot> backup;
    std::string error;
};

Resolution resolve_conflict(
    const Snapshot& baseline,
    const Snapshot& mine,
    const Snapshot& theirs,
    ResolutionStrategy strategy);

struct ConflictRecord {
    std::uint32_t version{1};
    std::string document_id;
    ConflictKind classification{ConflictKind::NoConflict};
    ResolutionStrategy strategy{ResolutionStrategy::KeepMine};
    Snapshot baseline;
    Snapshot mine;
    Snapshot theirs;
};

// Records use a versioned, tab-separated format with hex-encoded string fields.
// Invalid or inconsistent records return nullopt.
std::optional<std::string> encode_conflict_record(const ConflictRecord& record);
std::optional<ConflictRecord> decode_conflict_record(std::string_view encoded);

struct JournalEntry {
    std::uint64_t sequence{0};
    std::string document_id;
    Snapshot snapshot;
};

// In-memory autosave journal model. It does not persist data or touch files.
class AutosaveJournal {
public:
    std::optional<std::uint64_t> append(
        std::string document_id,
        Snapshot snapshot);

    std::optional<JournalEntry> latest(std::string_view document_id) const;
    std::size_t erase_document(std::string_view document_id);
    void clear();

    std::size_t size() const;
    const std::vector<JournalEntry>& entries() const;

private:
    std::uint64_t next_sequence_{1};
    std::vector<JournalEntry> entries_;
};

}  // namespace lumen::autoconf
