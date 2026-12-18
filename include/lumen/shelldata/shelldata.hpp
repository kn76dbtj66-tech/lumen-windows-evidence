#pragma once
// S02.91 shelldata — App Shell & UX Framework (Photon) data depth (model only, demo).
// Workspace/layout/theme preset registry: import/export, presets/templates,
// search/filter/sort, print/report, checksummed profile codec.
// Deterministic C++20, no dependencies, no physical output of any kind.
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::shelldata {

enum class Kind { Workspace, Layout, Theme };
enum class SortKey { Registry, Name, Kind, Updated, Usage, Panels };
enum class MergePolicy { SkipExisting, ReplaceExisting, RenameIncoming };
enum class ReportFormat { Text, Csv, Markdown };

struct Preset {
    std::string id;          // slug [a-z0-9][a-z0-9-_]{0,63}
    std::string name;        // 1..80 chars, no control chars
    std::string group;       // 1..48 chars, no control chars
    std::string description; // <=240 chars, no control chars
    Kind kind = Kind::Workspace;
    std::vector<std::string> tags;   // <=16 lowercase slugs, unique
    // Workspace/layout geometry (theme presets keep the defaults).
    std::vector<std::string> panels; // ordered panel ids; empty only for Theme
    int columns = 2;                 // [1, 12]
    int rows = 2;                    // [1, 8]
    int monitors = 1;                // [1, 8]
    double scale = 1.0;              // [0.5, 3.0], quantized to 0.001
    // Photon theme tokens (meaningful for Theme, carried by every preset).
    std::string accent = "#22d3ee";     // #RRGGBB
    std::string background = "#111318"; // #RRGGBB (Photon graphite)
    int radius = 4;                     // [0, 16] px, Photon sharp = 4
    int fontSize = 13;                  // [9, 24] px
    bool favorite = false;
    bool locked = false;    // locked presets reject mutation/removal/batch
    bool isTemplate = false;
    bool builtin = false;
    int updatedDay = 0;     // deterministic day number [0, 100000]
    int usageCount = 0;     // [0, 1000000]
};

struct Filter {
    std::string query; // case-insensitive substring: id/name/group/description/tags/colors
    std::string tag;   // exact tag, case-insensitive
    std::string group; // exact group, case-insensitive
    std::optional<Kind> kind;
    bool favoritesOnly = false;
    bool templatesOnly = false;
    bool builtinOnly = false;
    int minPanels = 0;
    int minMonitors = 0;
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
    std::size_t workspaces = 0;
    std::size_t layouts = 0;
    std::size_t themes = 0;
    std::size_t favorites = 0;
    std::size_t templates = 0;
    std::size_t totalPanels = 0;
    double averageScale = 0.0;
    std::string mostUsedId; // empty when registry is empty
};

struct A11yNode {
    std::string id;
    std::string label;
    std::string role;
    std::string description;
    bool focusable = true;
    bool selected = false;
};

// AI-native hook: applying a shell preset is only ever a validated,
// previewable intent. Physical output stays BLOCKED in demo mode.
struct Intent {
    bool valid = false;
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

std::string kindName(Kind kind);
std::optional<Kind> parseKind(std::string_view text);
bool validPreset(const Preset& preset);
bool validColor(std::string_view text); // #RRGGBB
// Photon v2 factory templates (graphite #111318, cyan #22d3ee, radius 4).
std::vector<Preset> builtinTemplates();

class Registry {
public:
    // Preset registry CRUD (undoable). Locked presets reject mutation.
    bool add(Preset preset);
    bool remove(std::string_view id);
    bool rename(std::string_view id, std::string name);
    bool duplicate(std::string_view id, std::string newId);
    const Preset* find(std::string_view id) const;
    std::size_t size() const { return presets_.size(); }
    bool empty() const { return presets_.empty(); }
    const std::vector<Preset>& presets() const { return presets_; }
    std::vector<std::string> ids() const;

    // Single-preset edits (undoable, locked-safe, validated).
    bool setFavorite(std::string_view id, bool value);
    bool setLocked(std::string_view id, bool value); // unlocking always allowed
    bool setTemplate(std::string_view id, bool value);
    bool setGroup(std::string_view id, std::string group);
    bool setTags(std::string_view id, std::vector<std::string> tags);
    bool addTag(std::string_view id, std::string tag);
    bool removeTag(std::string_view id, std::string_view tag);
    bool setScale(std::string_view id, double scale);
    bool setAccent(std::string_view id, std::string accent);
    bool setPanels(std::string_view id, std::vector<std::string> panels);
    bool movePanel(std::string_view id, std::size_t from, std::size_t to);
    bool recordUse(std::string_view id, int day); // usageCount+1, updatedDay=day
    bool move(std::string_view id, std::size_t newIndex); // registry reorder

    // Templates: load Photon factory set (existing ids skipped), then
    // instantiate a template as an editable user preset.
    int loadTemplates();
    bool instantiateTemplate(std::string_view templateId, std::string newId,
                             std::string name, int day);

    // Search / filter / sort.
    std::vector<std::string> search(const Filter& filter) const;
    std::vector<std::pair<std::string, int>> groups() const; // name-sorted counts
    std::vector<std::pair<std::string, int>> tags() const;   // name-sorted counts
    Stats stats() const;

    // Batch operations over explicit ids; locked presets are skipped.
    BatchResult batchSetFavorite(const std::vector<std::string>& ids, bool value);
    BatchResult batchAddTag(const std::vector<std::string>& ids, std::string tag);
    BatchResult batchRemoveTag(const std::vector<std::string>& ids, std::string_view tag);
    BatchResult batchMoveGroup(const std::vector<std::string>& ids, std::string group);
    BatchResult batchPrefixName(const std::vector<std::string>& ids, std::string_view prefix);
    BatchResult batchDelete(const std::vector<std::string>& ids);

    // Print/report model: deterministic text, CSV or Markdown table.
    std::string report(ReportFormat format, const Filter& filter = Filter{}) const;

    // Import/export: same checksummed text profile as the codec.
    // exportText with empty ids exports everything; unknown ids are skipped.
    std::string exportText(const std::vector<std::string>& ids = {}) const;
    // Parse is all-or-nothing; merging then follows the policy per preset.
    ImportResult importText(std::string_view text, MergePolicy policy);

    // Accessibility hooks.
    std::vector<A11yNode> a11yNodes() const;
    std::string announce(std::string_view id) const;

    // Undo / redo of registry mutations (capped history).
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    // AI hooks (preview intent + Teach feedback; never direct mutation).
    Intent proposeApply(std::string_view id) const;
    void teach(bool accepted, bool edited = false);
    TeachStats teachStats() const { return teach_; }

    // Deterministic text codec with checksum; decode is all-or-nothing
    // and replaces the whole registry (history cleared).
    std::string encode() const;
    bool decode(std::string_view text);

private:
    void pushHistory();
    bool commitEdit(std::size_t index, Preset copy); // locked-safe, validated, undoable
    Preset* findMut(std::string_view id);
    std::optional<std::size_t> indexOf(std::string_view id) const;
    static std::optional<std::vector<Preset>> parseProfile(std::string_view text);
    static std::string encodePresets(const std::vector<Preset>& presets);

    std::vector<Preset> presets_;
    std::vector<std::vector<Preset>> undo_;
    std::vector<std::vector<Preset>> redo_;
    TeachStats teach_;
};

} // namespace lumen::shelldata
