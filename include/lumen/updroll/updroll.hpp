#pragma once
// S40.11 updroll — offline update via removable media & rollback (Pi, model only, demo).
// A/B update-slot registry, rollback policy/checks, boot-success marking model,
// presets/templates, import/export, search/filter/sort, checksummed codec.
// Deterministic demo model: NO OS, storage or removable-media calls, no
// real update is staged, applied or booted; physical output stays BLOCKED.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::updroll {

enum class Slot { None, A, B };
enum class Channel { Stable, Beta, Recovery };
enum class State { Available, Staged, Active, Previous, Failed, Quarantined };
// Provenance label only; nothing is ever read from any medium by this module.
enum class Source { Synthetic, RemovableMedia, Imported };
enum class SortKey { Registry, Name, Version, Size, Health, Updated, Channel };
enum class MergePolicy { SkipExisting, ReplaceExisting, RenameIncoming };
enum class ReportFormat { Text, Csv, Markdown };

struct Package {
    std::string id;          // slug [a-z0-9][a-z0-9-_]{0,63}
    std::string name;        // 1..80 chars, no control chars
    std::string version;     // semver-like "MAJOR.MINOR.PATCH", each 0..9999
    std::string description; // <=240 chars, no control chars
    Channel channel = Channel::Stable;
    Slot slot = Slot::None;  // slot this package occupies (None = not installed)
    State state = State::Available;
    Source source = Source::Synthetic;
    std::vector<std::string> tags; // <=16 lowercase slugs, unique
    int sizeMiB = 0;         // [1, 65536]
    int minFreeMiB = 0;      // [0, 65536] free space required to stage
    std::string checksum;    // 16 lowercase hex chars (model digest label)
    bool signatureVerified = false;
    double healthScore = 1.0; // [0,1], quantized to 0.001
    int bootAttempts = 0;    // [0, 1000]
    int bootSuccesses = 0;   // [0, 1000], <= bootAttempts
    int createdDay = 0;      // deterministic day number [0, 100000]
    int updatedDay = 0;      // [0, 100000], >= createdDay
    bool favorite = false;
    bool locked = false;     // locked packages reject mutation/removal/batch
    bool isTemplate = false;
    bool builtin = false;    // builtin implies isTemplate
    bool operator==(const Package&) const = default;
};

// Rollback / update policy (model values, applied by the checks below).
struct Policy {
    int maxBootAttempts = 3;      // failed boots before rollback is advised [1,5]
    int confirmWindowBoots = 2;   // successful boots to confirm a new active [1,10]
    bool requireSignature = true;
    bool requireChecksum = true;
    bool allowDowngrade = false;
    bool autoRollback = true;     // advise rollback automatically on excess failures
    double minHealthScore = 0.5;  // [0,1] floor for staging / rollback target
    bool operator==(const Policy&) const = default;
};
struct PolicyPreset {
    std::string id;
    std::string name;
    std::string description;
    Policy policy;
};
std::vector<PolicyPreset> policyPresets(); // conservative/balanced/fast/recovery

enum class IssueCode {
    BadId, BadName, BadVersion, BadDescription, BadTag, DuplicateTag,
    TooManyTags, BadSize, BadMinFree, BadChecksum, HealthOutOfRange,
    BootCounts, DayOutOfRange, UpdatedBeforeCreated, BuiltinNotTemplate,
    ActiveWithoutSlot, SlotStateMismatch, DuplicateId, DuplicateSlot
};
struct Issue {
    IssueCode code;
    std::string field;
    std::string message;
    bool operator==(const Issue&) const = default;
};

struct Filter {
    std::string query; // case-insensitive substring over id/name/version/desc/tags/channel/state/source/slot
    std::string tag;   // exact tag, case-insensitive
    std::optional<Channel> channel;
    std::optional<State> state;
    std::optional<Slot> slot;
    std::optional<Source> source;
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool signedOnly = false;
    double minHealth = 0.0;
    SortKey sort = SortKey::Registry;
    bool ascending = true;
};

struct BatchResult { int changed = 0; int missing = 0; int skippedLocked = 0; };
struct ImportResult {
    int added = 0; int replaced = 0; int renamed = 0;
    int skipped = 0; int invalid = 0; // invalid=1: payload rejected, untouched
};
struct Stats {
    std::size_t total = 0, templates = 0, favorites = 0, signedCount = 0;
    std::size_t staged = 0, failed = 0, quarantined = 0;
    double averageHealth = 0.0;
    std::string activeId, previousId, newestId; // empty when absent
};
struct A11yNode {
    std::string id, label, role, description;
    bool focusable = true, selected = false;
};
// Check outcome: eligible plus human-readable blocking reasons (empty if ok).
struct Check {
    bool eligible = false;
    std::string packageId;
    Slot targetSlot = Slot::None;
    std::vector<std::string> reasons;
};
// Boot-marking outcome after recording an attempt/success/failure.
struct BootOutcome {
    bool recorded = false;
    bool confirmed = false;        // confirm window reached for the active slot
    bool rollbackAdvised = false;  // failures reached policy limit (autoRollback)
    int consecutiveFailures = 0;
    std::string activeId;
};
// AI-native hook: update/rollback is only a validated, previewable intent.
struct Intent {
    bool valid = false;
    std::string packageId;
    std::string action; // "stage" / "rollback"
    double confidence = 0.0;
    std::string explanation;
    bool requiresOperatorConfirm = true;
    bool physicalOutputBlocked = true;
};
struct TeachStats { int accepted = 0, rejected = 0, edited = 0; };

std::string slotName(Slot slot);
std::optional<Slot> parseSlot(std::string_view text);
Slot otherSlot(Slot slot); // A<->B, None->None
std::string channelName(Channel channel);
std::optional<Channel> parseChannel(std::string_view text);
std::string stateName(State state);
std::optional<State> parseState(std::string_view text);
std::string sourceName(Source source);
std::optional<Source> parseSource(std::string_view text);
std::string issueCodeName(IssueCode code);
// -1/0/+1 comparing semver-like versions; nullopt when either is malformed.
std::optional<int> compareVersions(std::string_view a, std::string_view b);
bool validVersion(std::string_view text);
bool validChecksum(std::string_view text); // 16 lowercase hex
std::vector<Issue> validatePackage(const Package& package);
bool validPackage(const Package& package);
std::vector<std::pair<std::string, std::vector<Issue>>>
validateSet(const std::vector<Package>& packages); // + duplicate id/slot
std::vector<Issue> validatePolicy(const Policy& policy);
std::vector<Package> builtinTemplates(); // synthetic factory templates

class Registry {
public:
    bool add(Package package);
    bool remove(std::string_view id); // active/previous slot occupants refuse
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Package* find(std::string_view id) const;
    std::size_t size() const { return packages_.size(); }
    bool empty() const { return packages_.empty(); }
    const std::vector<Package>& packages() const { return packages_; }
    std::vector<std::string> ids() const;

    bool setFavorite(std::string_view id, bool value);
    bool setLocked(std::string_view id, bool value); // unlocking always allowed
    bool setDescription(std::string_view id, std::string description);
    bool setTags(std::string_view id, std::vector<std::string> tags);
    bool addTag(std::string_view id, std::string tag);
    bool removeTag(std::string_view id, std::string_view tag);
    bool setHealthScore(std::string_view id, double value);
    bool setSignatureVerified(std::string_view id, bool value);
    bool move(std::string_view id, std::size_t newIndex);

    // Slot model. activeSlot/previousSlot name the A/B occupants by slot;
    // the packages in those slots carry State::Active / State::Previous.
    Slot activeSlot() const { return activeSlot_; }
    Slot previousSlot() const { return previousSlot_; }
    const Package* activePackage() const;
    const Package* previousPackage() const;
    const Package* slotPackage(Slot slot) const;
    // Install a package into a free slot as the initial active (bootstrap).
    bool installInitial(std::string_view id, Slot slot, int day);

    // Policy + presets.
    const Policy& policy() const { return policy_; }
    bool setPolicy(Policy policy); // validated, undoable
    bool applyPolicyPreset(std::string_view presetId);

    // Checks (pure, no mutation): staging a package, rolling back now.
    Check checkStage(std::string_view id, int freeMiB) const;
    Check checkRollback() const;
    // Stage onto the inactive slot (model only), then activate the staged
    // package: it becomes active, the old active becomes previous.
    bool stage(std::string_view id, int freeMiB, int day);
    bool activateStaged(int day);
    // Roll back to the previous slot package; failed active is quarantined
    // when it exhausted boot attempts, else marked Failed.
    bool rollback(int day);

    // Boot-success marking model for the active package.
    BootOutcome markBootAttempt(int day);
    BootOutcome markBootSuccess(int day);
    BootOutcome markBootFailure(int day);
    int consecutiveFailures() const { return consecutiveFailures_; }
    bool activeConfirmed() const { return activeConfirmed_; }

    int loadTemplates(); // existing ids skipped
    bool instantiateTemplate(std::string_view templateId, std::string newId,
                             std::string name, std::string version, int day);

    std::vector<std::string> search(const Filter& filter) const;
    std::vector<std::pair<std::string, int>> tags() const;
    std::vector<std::pair<std::string, int>> channels() const;
    std::vector<std::pair<std::string, int>> states() const;
    Stats stats() const;
    std::vector<std::pair<std::string, std::vector<Issue>>> validateAll() const;

    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchResult batchAddTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag);
    BatchResult batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    std::string report(ReportFormat format, const Filter& filter = Filter{}) const;
    std::string exportText(const std::vector<std::string>& ids = {}) const;
    ImportResult importText(std::string_view text, MergePolicy policy);

    std::vector<A11yNode> a11yNodes() const;
    std::string announce(std::string_view id) const;

    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    Intent proposeStage(std::string_view id, int freeMiB) const;
    Intent proposeRollback() const;
    bool teach(std::string_view id, bool accepted, bool edited = false);
    TeachStats teachStats() const { return teach_; }

    // Deterministic checksummed codec; decode all-or-nothing, replaces all
    // (packages, policy, slot pointers, boot counters; history cleared).
    std::string encode() const;
    bool decode(std::string_view text);

private:
    struct Snapshot {
        std::vector<Package> packages;
        Policy policy;
        Slot activeSlot = Slot::None, previousSlot = Slot::None;
        int consecutiveFailures = 0;
        bool activeConfirmed = false;
    };
    struct Parsed {
        std::vector<Package> packages;
        Policy policy;
        Slot activeSlot = Slot::None, previousSlot = Slot::None;
        int consecutiveFailures = 0;
        bool activeConfirmed = false;
    };
    Snapshot snapshot() const;
    void restore(const Snapshot& snap);
    void pushHistory();
    bool commitEdit(std::size_t index, Package copy);
    Package* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;
    static std::optional<Parsed> parseProfile(std::string_view text);
    static std::string encodeParsed(const Parsed& parsed);

    std::vector<Package> packages_;
    Policy policy_;
    Slot activeSlot_ = Slot::None, previousSlot_ = Slot::None;
    int consecutiveFailures_ = 0;
    bool activeConfirmed_ = false;
    std::vector<Snapshot> undo_, redo_;
    TeachStats teach_;
};

} // namespace lumen::updroll
