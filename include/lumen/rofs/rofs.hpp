#pragma once
// S40.06 rofs — Read-only filesystem, SD/eMMC wear & power-loss recovery
// (model only, demo). Mount/overlay profile registry, writable-path policy,
// wear-budget model, power-loss recovery journal/checks model,
// presets/templates, import/export, search/filter/sort, checksummed codec.
// Deterministic demo model: NO OS/filesystem calls, no mounting, no device
// access, no physical output. Zero dependencies, C++20.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::rofs {

enum class Medium { SdCard, Emmc, UsbSsd, Nvme, RamDisk };
enum class MountMode { ReadOnly, Overlay, ReadWrite, Ephemeral };
enum class OverlayKind { None, TmpfsUpper, PersistentUpper };
enum class SyncPolicy { Never, OnCommit, Periodic, FsyncEach };
enum class RecoveryMode { JournalReplay, FsckCheck, SnapshotRollback, Manual };
enum class RecoveryState { Clean, Dirty, Recovered, Failed, Unknown };
enum class PathAccess { ReadOnly, Writable, Ephemeral, Forbidden };
enum class WearStatus { Unknown, Ok, Warn, Critical, Exhausted };
enum class JournalKind {
    Boot, Checkpoint, Commit, PowerLoss, RecoveryCheck, Rollback, CleanShutdown
};
enum class SortKey {
    Registry, Name, Medium, MountMode, Wear, DailyWrite, Lifetime, Updated, Usage
};
enum class MergePolicy { SkipExisting, ReplaceExisting, RenameIncoming };
enum class ReportFormat { Text, Csv, Markdown };

// One mount/writable-path policy rule. Paths are model strings only:
// absolute, no ".." segment, no empty segment, no trailing slash but root.
struct PathRule {
    std::string path; // e.g. "/var/lib/lumen" (model only, never opened)
    PathAccess access = PathAccess::ReadOnly;
    int quotaMiB = 0; // [0, 1048576]; must be 0 for ReadOnly/Forbidden
    bool operator==(const PathRule&) const = default;
};

struct Profile {
    std::string id;          // slug [a-z0-9][a-z0-9-_]{0,63}
    std::string name;        // 1..80 chars, no control chars
    std::string description; // <=240 chars, no control chars
    Medium medium = Medium::SdCard;
    MountMode mountMode = MountMode::Overlay;
    OverlayKind overlay = OverlayKind::TmpfsUpper;
    SyncPolicy sync = SyncPolicy::OnCommit;
    RecoveryMode recovery = RecoveryMode::JournalReplay;
    RecoveryState recoveryState = RecoveryState::Unknown;
    std::vector<PathRule> paths;        // 1..32 rules, unique paths
    std::vector<std::string> tags;      // <=16 lowercase slugs, unique
    int capacityGiB = 32;               // [1, 4096]
    double enduranceTbw = 0.0;          // [0, 10000], 0 = unknown, q. 0.1
    int dailyWriteMiB = 0;              // [0, 1048576] modelled write rate
    double wearLevelPercent = 0.0;      // [0,100], quantized to 0.001
    int reservedPercent = 5;            // [0,50] free-space reserve
    int overlayQuotaMiB = 512;          // [0, 1048576], <= capacity
    int journalSizeMiB = 64;            // [0, 65536]
    int checkpointIntervalMin = 15;     // [0,1440]; >0 when sync=Periodic
    int maxBootChecks = 3;              // [0,32] recovery checks per boot
    int powerLossCount = 0;             // [0, 1000000]
    int bootCount = 0;                  // [0, 1000000]
    bool favorite = false;
    bool locked = false;    // locked profiles reject mutation/removal/batch
    bool isTemplate = false;
    bool builtin = false;   // builtin implies isTemplate
    int updatedDay = 0;     // deterministic day number [0, 100000]
    int usageCount = 0;     // [0, 1000000]
    bool operator==(const Profile&) const = default;
};

// Wear-budget model result. Lifetime uses 1 TBW = 1048576 MiB (model unit).
struct WearBudget {
    WearStatus status = WearStatus::Unknown;
    double remainingMiB = -1.0;      // -1 when endurance unknown
    double projectedDays = -1.0;     // -1 unknown; large when no writes
    double projectedYears = -1.0;
    int dailyBudgetMiB = -1;         // budget for the target lifetime
    double headroomRatio = -1.0;     // dailyBudget / dailyWrite
    bool withinBudget = false;
};

// One deterministic recovery check line.
struct RecoveryCheck {
    std::string name;
    bool passed = false;
    std::string detail;
    bool operator==(const RecoveryCheck&) const = default;
};

struct RecoveryReport {
    bool valid = false; // profile found
    std::string profileId;
    RecoveryState state = RecoveryState::Unknown; // state after the model run
    bool recovered = false;
    double dataLossRisk = 1.0; // [0,1] modelled, quantized to 0.001
    std::vector<RecoveryCheck> checks;
    std::vector<std::string> actions; // modelled next steps, never executed
};

// Power-loss / boot journal entry (model only, sequence assigned by registry).
struct JournalEntry {
    int sequence = 0; // >=1, strictly increasing within a registry
    int day = 0;      // [0, 100000]
    JournalKind kind = JournalKind::Boot;
    std::string profileId; // slug, may reference a removed profile
    bool ok = true;
    std::string detail; // <=160 chars, no control chars
    bool operator==(const JournalEntry&) const = default;
};

// Validation issue taxonomy.
enum class IssueCode {
    BadId, BadName, BadDescription, BadTag, DuplicateTag, TooManyTags,
    NoPaths, TooManyPaths, BadPath, DuplicatePath, BadQuota,
    ReadOnlyQuota, ForbiddenQuota,
    CapacityOutOfRange, EnduranceOutOfRange, DailyWriteOutOfRange,
    WearOutOfRange, ReservedOutOfRange, OverlayQuotaOutOfRange,
    OverlayQuotaExceedsCapacity, JournalSizeOutOfRange,
    CheckpointOutOfRange, BootChecksOutOfRange, CounterOutOfRange,
    DayOutOfRange, UsageOutOfRange, BuiltinNotTemplate, DuplicateId,
    ReadOnlyPersistentWrite, ReadOnlyPersistentOverlay,
    OverlayMissing, OverlayQuotaMissing, ReadWriteOverlay,
    EphemeralPersistentWrite, JournalMissing, CheckpointMissing,
    RamDiskEndurance, RamDiskWear
};
struct Issue {
    IssueCode code;
    std::string field;
    std::string message;
    bool operator==(const Issue&) const = default;
};

struct Filter {
    std::string query; // CI substring: id/name/description/tags/paths/enum names
    std::string tag;   // exact tag, case-insensitive
    std::optional<Medium> medium;
    std::optional<MountMode> mountMode;
    std::optional<RecoveryState> recoveryState;
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool builtinOnly = false;
    bool readOnlyRootOnly = false; // ReadOnly or Overlay mount modes
    double maxWearPercent = 100.0;
    int minCapacityGiB = 0;
    SortKey sort = SortKey::Registry;
    bool ascending = true;
};

struct BatchResult {
    int changed = 0;
    int missing = 0;
    int skippedLocked = 0;
};

struct ImportResult {
    int added = 0;
    int replaced = 0;
    int renamed = 0;
    int skipped = 0;  // existing id (skip policy) or locked target (replace)
    int invalid = 0;  // 1 when the whole payload was rejected, registry untouched
};

struct Stats {
    std::size_t total = 0;
    std::size_t templates = 0;
    std::size_t favorites = 0;
    std::size_t readOnlyRoot = 0; // ReadOnly + Overlay profiles
    std::size_t sdOrEmmc = 0;
    std::size_t recovered = 0;
    std::size_t failed = 0;
    std::size_t journalEntries = 0;
    long long totalPowerLosses = 0;
    double averageWearPercent = 0.0;
    double averageDailyWriteMiB = 0.0;
    std::string mostWornId;   // empty when registry is empty
    std::string longestLifeId; // empty when no lifetime is projectable
};

struct A11yNode {
    std::string id;
    std::string label;
    std::string role;
    std::string description;
    bool focusable = true;
    bool selected = false;
};

// AI-native hook: applying a filesystem profile is only ever a validated,
// previewable intent. Nothing is mounted; physical output stays BLOCKED.
struct Intent {
    bool valid = false;
    std::string profileId;
    double confidence = 0.0;
    std::string explanation;
    bool requiresOutputEnable = true;
    bool physicalOutputBlocked = true;
};

struct TeachStats {
    int accepted = 0;
    int rejected = 0;
    int edited = 0;
};

std::string mediumName(Medium medium);
std::optional<Medium> parseMedium(std::string_view text);
std::string mountModeName(MountMode mode);
std::optional<MountMode> parseMountMode(std::string_view text);
std::string overlayKindName(OverlayKind kind);
std::optional<OverlayKind> parseOverlayKind(std::string_view text);
std::string syncPolicyName(SyncPolicy policy);
std::optional<SyncPolicy> parseSyncPolicy(std::string_view text);
std::string recoveryModeName(RecoveryMode mode);
std::optional<RecoveryMode> parseRecoveryMode(std::string_view text);
std::string recoveryStateName(RecoveryState state);
std::optional<RecoveryState> parseRecoveryState(std::string_view text);
std::string pathAccessName(PathAccess access);
std::optional<PathAccess> parsePathAccess(std::string_view text);
std::string wearStatusName(WearStatus status);
std::string journalKindName(JournalKind kind);
std::optional<JournalKind> parseJournalKind(std::string_view text);
std::string issueCodeName(IssueCode code);
bool validModelPath(std::string_view path);
std::vector<Issue> validateProfile(const Profile& profile);
bool validProfile(const Profile& profile);
// Whole-set validation: per-profile issues plus DuplicateId detection.
std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Profile>& profiles);
std::vector<Issue> validateJournalEntry(const JournalEntry& entry);
// Derived model queries (pure functions of a profile).
std::vector<PathRule> writablePaths(const Profile& profile); // Writable+Ephemeral
bool readOnlyRoot(const Profile& profile); // ReadOnly or Overlay mount mode
WearBudget wearBudget(const Profile& profile, int targetYears = 5);
double projectedLifetimeDays(const Profile& profile); // -1 when unknown
double dataLossRisk(const Profile& profile);          // [0,1] modelled
// Synthetic factory presets/templates (demo data only).
std::vector<Profile> builtinTemplates();

class Registry {
public:
    // Profile registry CRUD (undoable). Locked profiles reject mutation.
    bool add(Profile profile);
    bool remove(std::string_view id);
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Profile* find(std::string_view id) const;
    std::size_t size() const { return profiles_.size(); }
    bool empty() const { return profiles_.empty(); }
    const std::vector<Profile>& profiles() const { return profiles_; }
    std::vector<std::string> ids() const;

    // Single-profile edits (undoable, locked-safe, validated).
    bool setFavorite(std::string_view id, bool value);
    bool setLocked(std::string_view id, bool value); // unlocking always allowed
    bool setTemplate(std::string_view id, bool value);
    bool setDescription(std::string_view id, std::string description);
    bool setMedium(std::string_view id, Medium medium);
    bool setMountMode(std::string_view id, MountMode mode, OverlayKind overlay);
    bool setSyncPolicy(std::string_view id, SyncPolicy policy);
    bool setRecoveryMode(std::string_view id, RecoveryMode mode);
    bool setTags(std::string_view id, std::vector<std::string> tags);
    bool addTag(std::string_view id, std::string tag);
    bool removeTag(std::string_view id, std::string_view tag);
    bool setPaths(std::string_view id, std::vector<PathRule> paths);
    bool addPathRule(std::string_view id, PathRule rule);
    bool removePathRule(std::string_view id, std::string_view path);
    bool setCapacityGiB(std::string_view id, int value);
    bool setEnduranceTbw(std::string_view id, double value);
    bool setDailyWriteMiB(std::string_view id, int value);
    bool setWearLevelPercent(std::string_view id, double value);
    bool setReservedPercent(std::string_view id, int value);
    bool setOverlayQuotaMiB(std::string_view id, int value);
    bool setJournalSizeMiB(std::string_view id, int value);
    bool setCheckpointIntervalMin(std::string_view id, int value);
    bool setMaxBootChecks(std::string_view id, int value);
    bool recordUse(std::string_view id, int day); // usageCount+1, updatedDay=day
    bool move(std::string_view id, std::size_t newIndex); // registry reorder

    // Templates: load synthetic factory set (existing ids skipped), then
    // instantiate a template as an editable user profile (counters reset).
    int loadTemplates();
    bool instantiateTemplate(std::string_view templateId, std::string newId,
                             std::string name, int day);

    // Search / filter / sort.
    std::vector<std::string> search(const Filter& filter) const;
    std::vector<std::pair<std::string, int>> media() const;      // name-sorted
    std::vector<std::pair<std::string, int>> mountModes() const; // name-sorted
    std::vector<std::pair<std::string, int>> tags() const;       // name-sorted
    Stats stats() const;
    std::vector<std::pair<std::string, std::vector<Issue>>> validateAll() const;

    // Wear model over the registry.
    WearBudget wearBudgetFor(std::string_view id, int targetYears = 5) const;
    // Ids whose projected lifetime is under `days` (unknown excluded),
    // shortest lifetime first.
    std::vector<std::string> wearAlerts(double days) const;

    // Power-loss recovery journal/checks model (no OS calls, ever).
    // Non-mutating check run for a profile.
    RecoveryReport runRecoveryChecks(std::string_view id) const;
    // Mutating, undoable simulations: append journal entries and update the
    // profile counters/state. Locked profiles reject simulation.
    RecoveryReport simulatePowerLoss(std::string_view id, int day);
    bool recordBoot(std::string_view id, int day);
    bool recordCheckpoint(std::string_view id, int day);
    bool recordCleanShutdown(std::string_view id, int day);
    const std::vector<JournalEntry>& journal() const { return journal_; }
    std::vector<JournalEntry> journalFor(std::string_view profileId) const;
    std::vector<JournalEntry> journalOfKind(JournalKind kind) const;
    int pruneJournal(std::size_t maxEntries); // keeps newest, returns removed

    // Batch operations over explicit ids; locked profiles are skipped.
    // changed counts profiles whose value actually changed.
    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchResult batchAddTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag);
    BatchResult batchSetSyncPolicy(const std::vector<std::string>& ids, SyncPolicy policy);
    BatchResult batchSetDailyWriteMiB(const std::vector<std::string>& ids, int value);
    BatchResult batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    // Print/report model: deterministic text, CSV or Markdown table.
    std::string report(ReportFormat format, const Filter& filter = Filter{}) const;

    // Import/export: same checksummed text profile as the codec, profiles
    // only (journal is runtime/recovery state, exported via encode()).
    // exportText with empty ids exports everything; unknown ids are skipped.
    std::string exportText(const std::vector<std::string>& ids = {}) const;
    // Parse is all-or-nothing; merging then follows the policy per profile.
    ImportResult importText(std::string_view text, MergePolicy policy);

    // Accessibility hooks.
    std::vector<A11yNode> a11yNodes() const;
    std::string announce(std::string_view id) const;

    // Undo / redo of registry mutations incl. journal (capped history).
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // AI hooks (preview intent + Teach feedback; never direct output).
    Intent proposeApply(std::string_view id) const;
    // Safest read-only-root profile for a medium (deterministic tie-breaks);
    // failed-recovery profiles are never proposed.
    Intent proposeForMedium(Medium medium) const;
    bool teach(std::string_view id, bool accepted, bool edited = false);
    TeachStats teachStats() const { return teach_; }

    // Deterministic text codec with checksum (profiles + journal); decode is
    // all-or-nothing and replaces the whole registry (history/teach cleared).
    std::string encode() const;
    bool decode(std::string_view text);

private:
    struct Snapshot {
        std::vector<Profile> profiles;
        std::vector<JournalEntry> journal;
    };
    void pushHistory();
    void pushSnapshot(Snapshot snapshot);
    bool commitEdit(std::size_t index, Profile copy); // locked-safe, validated, undoable
    Profile* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;
    void appendJournal(int day, JournalKind kind, std::string_view profileId,
                       bool ok, std::string detail);
    static std::optional<Snapshot> parseProfile(std::string_view text, bool withJournal);
    static std::string encodeSnapshot(const std::vector<Profile>& profiles,
                                      const std::vector<JournalEntry>& journal);

    std::vector<Profile> profiles_;
    std::vector<JournalEntry> journal_;
    std::vector<Snapshot> undo_;
    std::vector<Snapshot> redo_;
    TeachStats teach_;
};

} // namespace lumen::rofs
