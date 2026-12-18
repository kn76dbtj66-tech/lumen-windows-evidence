#pragma once
// S40.15 pisync — Show backup/restore & sync with desktop, Pi (model only).
// Backup snapshot registry, sync plan/conflict model, restore checks,
// presets/templates, import/export, search/filter/sort, checksummed codec.
// Deterministic demo: NO OS, filesystem or network calls, no physical output.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::pisync {

enum class Origin { Pi, Desktop, Imported };
enum class Kind { Full, Incremental, Checkpoint, Template };
enum class SyncState { LocalOnly, Pending, Synced, Conflict, Outdated };
enum class SortKey { Registry, Name, Created, Revision, Size, Show };
enum class MergePolicy { SkipExisting, ReplaceExisting, RenameIncoming };
enum class ReportFormat { Text, Csv, Markdown };
enum class SyncDirection { Bidirectional, PushOnly, PullOnly };
enum class PlanAction { Push, Pull, Skip, Conflict, Verify };
enum class ConflictStrategy { KeepLocal, KeepRemote, KeepBoth, Manual };

struct Snapshot {
    std::string id;       // slug [a-z0-9][a-z0-9-_]{0,63}
    std::string name;     // 1..80 chars, no control chars
    std::string showId;   // slug, show this backup belongs to
    Origin origin = Origin::Pi;
    Kind kind = Kind::Full;
    int createdDay = 0;   // deterministic day [0,100000]
    int revision = 1;     // [1,1000000]
    int baseRevision = 0; // [0,revision], incremental base
    int sizeKb = 0;       // [0,100000000]
    int itemCount = 0;    // [0,1000000] cues/presets/fixtures etc.
    std::string checksum; // 8..32 lowercase hex chars
    std::vector<std::string> tags; // <=16 unique lowercase slugs
    std::string notes;    // <=240 chars, no control chars
    bool verified = false; // integrity check passed (model flag)
    bool pinned = false;   // pinned snapshots survive retention pruning
    bool locked = false;   // locked snapshots reject mutation/removal
    bool isTemplate = false;
    bool builtin = false;  // builtin implies isTemplate
    bool favorite = false;
    SyncState syncState = SyncState::LocalOnly;
    int lastSyncDay = -1;  // -1 = never, else [0,100000]
    bool operator==(const Snapshot&) const = default;
};

enum class IssueCode {
    BadId, BadName, BadShowId, BadChecksum, BadTag, DuplicateTag, TooManyTags,
    BadNotes, DayOutOfRange, RevisionOutOfRange, BaseRevisionOutOfRange,
    SizeOutOfRange, ItemCountOutOfRange, BuiltinNotTemplate,
    TemplateKindMismatch, SyncDayOutOfRange, DuplicateId
};
struct Issue {
    IssueCode code; std::string field; std::string message;
    bool operator==(const Issue&) const = default;
};

struct Filter {
    std::string query; // case-insensitive: id/name/show/notes/tags/origin/kind/state
    std::string tag;
    std::string showId;
    std::optional<Origin> origin;
    std::optional<Kind> kind;
    std::optional<SyncState> syncState;
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool pinnedOnly = false;
    bool verifiedOnly = false;
    int minRevision = 0;
    SortKey sort = SortKey::Registry;
    bool ascending = true;
};

struct BatchResult { int changed = 0; int missing = 0; int skippedLocked = 0; };
struct ImportResult {
    int added = 0; int replaced = 0; int renamed = 0; int skipped = 0;
    int invalid = 0; // 1 = whole payload rejected, registry untouched
};
struct Stats {
    std::size_t total = 0, templates = 0, favorites = 0, pinned = 0;
    std::size_t verified = 0, conflicts = 0, pending = 0, synced = 0;
    std::size_t shows = 0; // distinct show ids
    long long totalSizeKb = 0;
    int highestRevision = 0;
    std::string newestId, largestId; // empty when registry empty
};
struct A11yNode {
    std::string id, label, role, description;
    bool focusable = true, selected = false;
};
// AI hook: sync/restore is only ever a validated, previewable intent.
struct Intent {
    bool valid = false;
    std::string snapshotId;
    double confidence = 0.0;
    std::string explanation;
    bool requiresConfirmation = true;
    bool physicalOutputBlocked = true;
};

// Remote (desktop) manifest entry: pure data, no transport.
struct RemoteEntry {
    std::string id, showId, checksum;
    int revision = 1, sizeKb = 0, updatedDay = 0;
    bool operator==(const RemoteEntry&) const = default;
};
struct PlanEntry {
    std::string id;
    PlanAction action = PlanAction::Skip;
    std::string reason;
    int transferKb = 0;
    bool operator==(const PlanEntry&) const = default;
};
struct SyncPlan {
    std::vector<PlanEntry> entries; // sorted by id
    int push = 0, pull = 0, skip = 0, conflicts = 0, verify = 0;
    long long transferKb = 0;
    bool feasible = true; // no conflicts
};
struct RestoreCheck {
    bool ok = false;
    std::vector<std::string> errors, warnings;
};
struct SyncPreset {
    std::string id, name;
    SyncDirection direction = SyncDirection::Bidirectional;
    bool includeTemplates = false;
    bool verifyAfterSync = true;
    int keepSnapshots = 10;
    bool operator==(const SyncPreset&) const = default;
};

std::string originName(Origin v); std::optional<Origin> parseOrigin(std::string_view t);
std::string kindName(Kind v); std::optional<Kind> parseKind(std::string_view t);
std::string syncStateName(SyncState v); std::optional<SyncState> parseSyncState(std::string_view t);
std::string planActionName(PlanAction v);
std::string issueCodeName(IssueCode c);
bool validChecksum(std::string_view t);
std::vector<Issue> validateSnapshot(const Snapshot& s);
bool validSnapshot(const Snapshot& s);
std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Snapshot>& snapshots);
std::vector<Snapshot> builtinTemplates();
std::vector<SyncPreset> builtinSyncPresets();

class Registry {
public:
    bool add(Snapshot s);
    bool remove(std::string_view id);
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Snapshot* find(std::string_view id) const;
    std::size_t size() const { return snapshots_.size(); }
    bool empty() const { return snapshots_.empty(); }
    const std::vector<Snapshot>& snapshots() const { return snapshots_; }
    std::vector<std::string> ids() const;

    bool setFavorite(std::string_view id, bool v);
    bool setPinned(std::string_view id, bool v);
    bool setLocked(std::string_view id, bool v); // unlocking always allowed
    bool setVerified(std::string_view id, bool v);
    bool setNotes(std::string_view id, std::string notes);
    bool setTags(std::string_view id, std::vector<std::string> tags);
    bool addTag(std::string_view id, std::string tag);
    bool removeTag(std::string_view id, std::string_view tag);
    bool setSyncState(std::string_view id, SyncState state, int day = -1);
    bool markSynced(std::string_view id, int day);
    bool bumpRevision(std::string_view id, std::string checksum, int day);
    bool move(std::string_view id, std::size_t newIndex);

    int loadTemplates(); // existing ids skipped
    bool instantiateTemplate(std::string_view templateId, std::string newId,
                             std::string showId, int day, int revision);

    std::vector<std::string> search(const Filter& f) const;
    std::vector<std::pair<std::string, int>> shows() const;
    std::vector<std::pair<std::string, int>> tags() const;
    Stats stats() const;
    std::vector<std::pair<std::string, std::vector<Issue>>> validateAll() const;

    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool v);
    BatchResult batchSetPinned(const std::vector<std::string>& ids, bool v);
    BatchResult batchAddTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchMarkSynced(const std::vector<std::string>& ids, int day);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    // Sync planning against a desktop manifest (no network). Templates are
    // excluded unless includeTemplates. Direction filters push/pull to Skip.
    SyncPlan planSync(const std::vector<RemoteEntry>& remote,
                      SyncDirection direction = SyncDirection::Bidirectional,
                      bool includeTemplates = false) const;
    // Apply a conflict decision locally (model only). KeepLocal bumps the
    // local revision and marks Pending; KeepRemote replaces with `remote`
    // (id must match); KeepBoth adds `remote` under newId; Manual flags it.
    bool resolveConflict(std::string_view id, const Snapshot& remote,
                         ConflictStrategy strategy, std::string newId = "");

    // Restore safety checks + deterministic step list (no filesystem).
    RestoreCheck checkRestore(std::string_view id, std::string_view expectedShow,
                              int currentRevision, int freeKb, int today,
                              bool allowRollback = false) const;
    std::vector<std::string> restoreSteps(std::string_view id) const;
    // Retention: oldest unpinned/unlocked/non-template ids beyond keepCount
    // or older than maxAgeDays (maxAgeDays < 0 disables the age rule).
    std::vector<std::string> pruneSuggestions(int keepCount, int maxAgeDays,
                                              int today) const;

    std::string report(ReportFormat format, const Filter& f = Filter{}) const;
    std::string exportText(const std::vector<std::string>& ids = {}) const;
    ImportResult importText(std::string_view text, MergePolicy policy);

    std::vector<A11yNode> a11yNodes() const;
    std::string announce(std::string_view id) const;

    bool undo(); bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    Intent proposeSync(std::string_view id) const;
    Intent proposeRestore(std::string_view id, int currentRevision) const;

    std::string encode() const;
    bool decode(std::string_view text); // all-or-nothing, replaces registry

private:
    void pushHistory();
    void pushSnapshot(std::vector<Snapshot> snap);
    bool commitEdit(std::size_t index, Snapshot copy);
    Snapshot* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;
    static std::optional<std::vector<Snapshot>> parseProfile(std::string_view text);
    static std::string encodeSnapshots(const std::vector<Snapshot>& v);

    std::vector<Snapshot> snapshots_;
    std::vector<std::vector<Snapshot>> undo_, redo_;
};

} // namespace lumen::pisync
