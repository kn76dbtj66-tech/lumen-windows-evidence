#pragma once
// M17.04 filedlg — platform file/dialog integration model (demo only).
// Native-dialog request/result model per platform (open/save/folder, filters,
// recent places), lexical path validation/normalization, presets/templates,
// import/export, search/filter/sort, checksummed codec. Deterministic C++20,
// zero dependencies. NO OS or filesystem calls: paths are strings, dialogs
// are simulated outcomes, nothing is opened, read, written or transmitted.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::filedlg {

enum class Platform { Windows, MacOs, Portable, EmbeddedPi };
enum class DialogKind { OpenFile, OpenMultiple, SaveFile, PickFolder };
enum class SortKey { Registry, Name, Kind, Platform, Updated, Usage };
enum class MergePolicy { SkipExisting, ReplaceExisting, RenameIncoming };
enum class ReportFormat { Text, Csv, Markdown };

struct FileFilter {
    std::string label;                    // 1..48 chars, no control chars
    std::vector<std::string> extensions;  // 1..16, lowercase alnum or "*"
    bool operator==(const FileFilter&) const = default;
};

// One native-dialog request preset (what the shell would be asked to show).
struct DialogPreset {
    std::string id;            // slug [a-z0-9][a-z0-9-_]{0,63}
    std::string name;          // 1..80 chars
    DialogKind kind = DialogKind::OpenFile;
    Platform platform = Platform::Windows;
    std::string title;         // dialog caption, 1..80 chars
    std::string initialDir;    // normalized absolute path or empty
    std::string defaultName;   // save only: file name, no separators
    std::vector<FileFilter> filters;  // 0..12 (folder: must be empty)
    int selectedFilter = 0;    // index into filters, 0 when empty
    bool overwritePrompt = true;   // save only
    bool showHidden = false;
    bool resolveLinks = true;
    bool favorite = false;
    bool locked = false;
    bool isTemplate = false;
    bool builtin = false;      // builtin implies isTemplate
    int updatedDay = 0;        // [0,100000]
    int usageCount = 0;        // [0,1000000]
    bool operator==(const DialogPreset&) const = default;
};

struct RecentPlace {
    std::string id;            // slug
    std::string label;         // 1..48 chars
    std::string path;          // normalized absolute directory path
    Platform platform = Platform::Windows;
    bool pinned = false;
    int lastUsedDay = 0;       // [0,100000]
    int useCount = 0;          // [0,1000000]
    bool operator==(const RecentPlace&) const = default;
};

// Simulated dialog outcome (what a native dialog would return).
struct DialogOutcome {
    bool accepted = false;                 // false = user cancelled
    std::vector<std::string> paths;        // normalized, validated
    int filterIndex = 0;
    bool operator==(const DialogOutcome&) const = default;
};

enum class IssueCode {
    BadId, BadName, BadTitle, BadInitialDir, BadDefaultName,
    DefaultNameNotSave, FiltersOnFolder, TooManyFilters, BadFilterLabel,
    BadExtension, DuplicateExtension, FilterSize, BadSelectedFilter,
    OverwriteNotSave, BuiltinNotTemplate, DayOutOfRange, UsageOutOfRange,
    DuplicateId, BadRecentLabel, BadRecentPath, DuplicateRecentPath,
    OutcomeCancelledWithPaths, OutcomeNoPaths, OutcomeTooManyPaths,
    OutcomeBadPath, OutcomeExtensionMismatch, OutcomeBadFilterIndex
};
struct Issue {
    IssueCode code;
    std::string field;
    std::string message;
    bool operator==(const Issue&) const = default;
};

struct Filter {
    std::string query;  // CI substring: id/name/title/dir/kind/platform/filters
    std::optional<DialogKind> kind;
    std::optional<Platform> platform;
    std::string extension;  // exact filter extension, CI, no dot
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool builtinOnly = false;
    bool overwriteOnly = false;
    SortKey sort = SortKey::Registry;
    bool ascending = true;
};

struct BatchResult { int changed = 0; int missing = 0; int skippedLocked = 0; };
struct ImportResult {
    int added = 0; int replaced = 0; int renamed = 0;
    int skipped = 0; int invalid = 0;  // invalid=1: payload rejected whole
};

struct Stats {
    std::size_t total = 0;
    std::size_t templates = 0;
    std::size_t favorites = 0;
    std::size_t openDialogs = 0;
    std::size_t saveDialogs = 0;
    std::size_t folderDialogs = 0;
    std::size_t platformsCovered = 0;
    std::size_t recents = 0;
    std::size_t pinnedRecents = 0;
    std::string mostUsedId;
    std::string mostRecentPlaceId;
};

struct A11yNode {
    std::string id; std::string label; std::string role;
    bool operator==(const A11yNode&) const = default;
};

// AI intent preview: suggest a dialog preset, never open anything.
struct AiProposal {
    std::string presetId;
    std::string rationale;
    double confidence = 0.0;  // [0,1]
    bool physicalOutputBlocked = true;
    bool requiresUserConfirm = true;
    bool operator==(const AiProposal&) const = default;
};

// ---- lexical path model (pure string functions, no filesystem) ----
bool isAbsolutePath(std::string_view path, Platform platform);
// Normalize: unify separators, collapse repeats, resolve "." / ".." lexically
// (escaping the root is rejected), strip trailing separator except root,
// uppercase a Windows drive letter. nullopt when invalid for the platform.
std::optional<std::string> normalizePath(std::string_view path, Platform platform);
std::string parentOf(std::string_view normalizedPath);   // "" when none
std::string fileNameOf(std::string_view normalizedPath);
std::string stemOf(std::string_view normalizedPath);
std::string extensionOf(std::string_view normalizedPath);  // lowercase, no dot
std::optional<std::string> joinPath(std::string_view dir, std::string_view name,
                                    Platform platform);
bool matchesFilter(std::string_view normalizedPath, const FileFilter& filter);
// Save dialogs: append the filter's first concrete extension when missing.
std::string ensureExtension(std::string_view normalizedPath, const FileFilter& filter);
bool isReservedName(std::string_view component);  // CON/PRN/AUX/NUL/COM1..LPT9

std::vector<Issue> validatePreset(const DialogPreset& p);
std::vector<Issue> validateRecent(const RecentPlace& r);
std::vector<Issue> validateOutcome(const DialogPreset& p, const DialogOutcome& o);
std::vector<Issue> validateSet(const std::vector<DialogPreset>& presets,
                               const std::vector<RecentPlace>& recents);

class Registry {
public:
    bool add(DialogPreset p);                 // validates, rejects dup id
    bool addRecent(RecentPlace r);            // validates, rejects dup id/path+platform
    bool remove(const std::string& id);       // locked rejected
    bool removeRecent(const std::string& id); // pinned rejected
    const DialogPreset* find(const std::string& id) const;
    const RecentPlace* findRecent(const std::string& id) const;
    std::size_t size() const { return presets_.size(); }
    std::size_t recentSize() const { return recents_.size(); }
    bool empty() const { return presets_.empty(); }
    std::vector<std::string> ids() const;
    std::vector<std::string> recentIds() const;
    const std::vector<DialogPreset>& presets() const { return presets_; }
    const std::vector<RecentPlace>& recents() const { return recents_; }

    void loadTemplates();  // 6 synthetic factory dialog presets + 3 recents
    bool instantiateTemplate(const std::string& templateId, const std::string& newId,
                             const std::string& newName, int day);
    bool recordUse(const std::string& id, int day);
    bool touchRecent(const std::string& id, int day);
    // Keep pinned + most recent unpinned up to maxTotal; returns removed count.
    int pruneRecents(std::size_t maxTotal);
    // Recent places for a platform, pinned first then most recently used.
    std::vector<RecentPlace> recentPlaces(Platform platform, std::size_t limit) const;

    // Simulate a native dialog: empty chosen = cancelled. Paths are
    // normalized/validated against the preset; save appends the selected
    // filter extension. Invalid input yields a cancelled outcome.
    DialogOutcome simulate(const std::string& presetId,
                           const std::vector<std::string>& chosen,
                           int filterIndex) const;

    std::vector<DialogPreset> search(const Filter& f) const;
    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchResult batchSetShowHidden(const std::vector<std::string>& ids, bool value);
    BatchResult batchPrefixName(const std::vector<std::string>& ids,
                                const std::string& prefix);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    ImportResult importPresets(const std::vector<DialogPreset>& incoming,
                               MergePolicy policy);
    std::vector<DialogPreset> exportPresets(bool templatesOnly) const;
    std::string report(ReportFormat format) const;
    Stats stats() const;
    std::vector<A11yNode> a11yTree() const;
    std::optional<AiProposal> proposeDialog(DialogKind kind, Platform platform) const;

    bool undo();
    bool redo();
    bool canUndo() const { return !undoStack_.empty(); }
    bool canRedo() const { return !redoStack_.empty(); }

    std::string encode() const;        // LUMEN-FILEDLG/1, FNV-1a checksum
    bool decode(std::string_view text);  // all-or-nothing

private:
    struct Snapshot {
        std::vector<DialogPreset> presets;
        std::vector<RecentPlace> recents;
    };
    void pushUndo();
    std::vector<DialogPreset> presets_;
    std::vector<RecentPlace> recents_;
    std::vector<Snapshot> undoStack_;
    std::vector<Snapshot> redoStack_;
};

std::string_view toString(Platform p);
std::string_view toString(DialogKind k);
std::optional<Platform> platformFromString(std::string_view s);
std::optional<DialogKind> kindFromString(std::string_view s);

}  // namespace lumen::filedlg
