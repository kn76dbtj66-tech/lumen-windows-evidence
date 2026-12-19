#pragma once
// S16.91 stagedata — Stage Designer 2D & paperwork data depth.
// Plot/preset/fixture-template registry (locked/favorite/note/
// tag/order/batch/report/import-policy/user templates/AI plot
// proposal), catalog codec v2 with safety noOutput/txOff (v1
// plot/profile still decode). Model only: no rigging load
// calculation, no DMX/network output, TX OFF.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::stagedata {

template <typename T>
struct Result {
    std::optional<T> value;
    std::string error;

    explicit operator bool() const noexcept { return value.has_value(); }
};

struct FixtureTemplate {
    std::string id;
    std::string name;
    std::string type;
    std::uint16_t channels{1};
    double width_mm{100.0};
    double height_mm{100.0};
    // Depth meta (S16.91): tags drive search/batch/AI, note is
    // the operator annotation, favorite filters/sorts. Locked
    // entries refuse edit/remove/move/rename/batch (except
    // explicit unlock) and import-replace.
    std::vector<std::string> tags;
    std::string note;
    bool locked{false};
    bool favorite{false};

    bool operator==(const FixtureTemplate&) const = default;
};

struct Fixture {
    std::string id;
    std::string name;
    std::string template_id;
    std::string type;
    std::uint16_t universe{1};
    std::uint16_t address{1};
    double x_mm{0.0};
    double y_mm{0.0};
    double rotation_deg{0.0};
    std::string notes;

    bool operator==(const Fixture&) const = default;
};

struct StagePlot {
    std::string id;
    std::string name;
    double width_mm{10000.0};
    double height_mm{6000.0};
    std::vector<Fixture> fixtures;
    // Depth meta (S16.91): tags drive search/batch/AI, note is
    // the operator annotation, favorite filters/sorts. Locked
    // entries refuse edit/remove/move/rename/batch (except
    // explicit unlock) and import-replace.
    std::vector<std::string> tags;
    std::string note;
    bool locked{false};
    bool favorite{false};

    bool operator==(const StagePlot&) const = default;
};

struct Preset {
    std::string id;
    std::string name;
    std::vector<Fixture> fixtures;
    // Depth meta (S16.91): tags drive search/batch/AI, note is
    // the operator annotation, favorite filters/sorts. Locked
    // entries refuse edit/remove/move/rename/batch (except
    // explicit unlock) and import-replace.
    std::vector<std::string> tags;
    std::string note;
    bool locked{false};
    bool favorite{false};

    bool operator==(const Preset&) const = default;
};

struct Profile {
    std::vector<FixtureTemplate> templates;
    std::vector<Preset> presets;

    bool operator==(const Profile&) const = default;
};

enum class SortField {
    Id,
    Name,
    Type,
    Universe,
    Address,
    X,
    Y
};

struct FixtureFilter {
    std::string text;
    std::string type;
    std::optional<std::uint16_t> universe;
    std::optional<std::uint16_t> min_address;
    std::optional<std::uint16_t> max_address;
    SortField sort{SortField::Name};
    bool descending{false};
};

bool valid(const FixtureTemplate& value);
bool valid(const Fixture& value);
bool valid(const StagePlot& value);
bool valid(const Preset& value);

Result<std::string> export_plot(const StagePlot& plot);
Result<StagePlot> import_plot(std::string_view data);

Result<std::string> encode_profile(const Profile& profile);
Result<Profile> decode_profile(std::string_view data);

std::vector<Fixture> search(const StagePlot& plot,
                            const FixtureFilter& filter = {});

class StagePlotRegistry {
public:
    bool set_template(FixtureTemplate value);
    bool set_preset(Preset value);
    bool set_plot(StagePlot value);
    bool erase_plot(std::string_view id);
    bool erase_template(std::string_view id);
    bool erase_preset(std::string_view id);

    const FixtureTemplate* find_template(std::string_view id) const;
    const Preset* find_preset(std::string_view id) const;
    const StagePlot* find_plot(std::string_view id) const;

    const std::vector<FixtureTemplate>& templates() const noexcept;
    const std::vector<Preset>& presets() const noexcept;
    const std::vector<StagePlot>& plots() const noexcept;

    bool apply_preset(std::string_view plot_id, std::string_view preset_id);
    Profile profile() const;
    // Registry order keys "kind:id" (plot/preset/template);
    // partial allowed, registry_order() repairs missing keys.
    const std::vector<std::string>& order() const noexcept;
    void set_order(std::vector<std::string> order);

private:
    std::vector<FixtureTemplate> templates_;
    std::vector<Preset> presets_;
    std::vector<StagePlot> plots_;
    std::vector<std::string> order_;
    friend struct DepthAccess;
};

// ---- Depth (S16.91) ----------------------------------------
enum class EntryKind { Plot, Preset, Template };
enum class SortOrder { NameAscending, NameDescending,
                       KindThenName, Registry, Favorite };
struct SearchEntry {
    EntryKind kind;
    std::string name;        // entry id
    std::string description; // display name
    std::string detail;      // editor body (see C ABI)
    std::vector<std::string> tags;
    std::string note;
    bool locked = false;
    bool favorite = false;
};
struct SearchQuery {
    std::string text;
    std::optional<EntryKind> kind;
    SortOrder order{SortOrder::KindThenName};
    std::vector<std::string> tags_any;
    bool favorites_only = false;
    bool locked_only = false;
};
enum class ImportPolicy { Reject, SkipExisting,
                          ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct StageStats { std::size_t plots{}; std::size_t presets{};
    std::size_t templates{}; std::size_t fixtures{};
    std::size_t locked{}; std::size_t favorites{};
    std::size_t issue_count{};
    std::vector<std::string> diagnostics; };

std::string entry_key(EntryKind kind, std::string_view id);
std::vector<std::string> normalize_tags(
    const std::vector<std::string>& tags);
std::vector<std::string> registry_order(
    const StagePlotRegistry& registry);
std::vector<SearchEntry> search_entries_ex(
    const StagePlotRegistry& registry, const SearchQuery& query);
// Depth operations (locked-safe; explicit unlock reaches
// locked entries). Throw std::invalid_argument /
// std::out_of_range on refusal; atomic where noted.
void set_locked(StagePlotRegistry& registry, EntryKind kind,
                std::string_view id, bool value);
void set_favorite(StagePlotRegistry& registry, EntryKind kind,
                  std::string_view id, bool value);
void set_note(StagePlotRegistry& registry, EntryKind kind,
              std::string_view id, std::string note);
void set_tags(StagePlotRegistry& registry, EntryKind kind,
              std::string_view id, std::vector<std::string> tags);
void move_entry(StagePlotRegistry& registry, EntryKind kind,
                std::string_view id, std::size_t new_index);
// Renaming a fixture template rewrites template_id references
// in plots/presets; a locked holder refuses the rename.
void rename_entry(StagePlotRegistry& registry, EntryKind kind,
                  std::string_view id, std::string new_id);
void duplicate_entry(StagePlotRegistry& registry, EntryKind kind,
                     std::string_view id, std::string new_id);
void remove_entry(StagePlotRegistry& registry, EntryKind kind,
                  std::string_view id);
// User templates: preset captured from a plot's fixtures,
// fixture template captured from a plot fixture, instantiate
// applies a preset to a plot (locked plot refused).
void add_preset_from_plot(StagePlotRegistry& registry,
                          std::string_view plot_id, std::string id);
void add_template_from_fixture(StagePlotRegistry& registry,
                               std::string_view plot_id,
                               std::string_view fixture_id,
                               std::string id);
void instantiate_preset(StagePlotRegistry& registry,
                        std::string_view plot_id,
                        std::string_view preset_id);
// ids are "kind:id" keys, deduped. op: delete|add-tag|
// remove-tag|favorite|lock|prefix-note.
BatchResult batch_entries(StagePlotRegistry& registry,
                          const std::vector<std::string>& ids,
                          std::string_view op,
                          std::string_view value_text,
                          int value_int);
StageStats stats(const StagePlotRegistry& registry);
std::size_t favorite_tag_hits(
    const StagePlotRegistry& registry,
    const std::vector<std::string>& tags);
// format: 0 text, 1 CSV, 2 Markdown.
std::string report(const StagePlotRegistry& registry, int format);
// Catalog codec v2 (meta+order+safety noOutput/txOff);
// v1 plot/profile codecs still decode. txOff false refused.
Result<std::string> encode_registry(
    const StagePlotRegistry& registry);
Result<StagePlotRegistry> decode_registry(std::string_view data);
ImportResult import_policy(StagePlotRegistry& registry,
                           std::string_view text,
                           ImportPolicy policy);

// AI hooks: deterministic plot proposal from a purpose
// keyword (concert/theatre/worship/corporate/festival/club),
// scored purpose recognition + favorite/tag overlap;
// teach-rejected signatures excluded, variant changes the
// layout. Model only (fixture metadata, addresses are a
// patch plan, never transmitted); apply = validated undoable
// insert at the bridge, output blocked, TX OFF.
struct PlotRequest { std::string purpose;
    std::vector<std::string> tags; bool favorite = false; };
struct PlotProposal { bool valid = false; StagePlot plot;
    int score = 0; std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{};
    std::vector<std::string> rejected_signatures; };
std::string plot_signature(const StagePlot& plot);
PlotProposal propose_plot(const StagePlotRegistry& registry,
                          const PlotRequest& request,
                          const TeachFeedback& teach = {});
std::string preview_plot(const StagePlotRegistry& registry,
                         const StagePlot& plot);

}  // namespace lumen::stagedata
