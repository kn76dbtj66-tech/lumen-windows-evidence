#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::videodata {

enum class Codec : std::uint8_t { raw = 0, rle = 1 };
enum class PixelFormat : std::uint8_t { gray8 = 0, rgb8 = 1, rgba8 = 2 };

struct Profile {
    Codec codec = Codec::raw;
    PixelFormat pixel_format = PixelFormat::rgba8;
    std::uint32_t width = 1920;
    std::uint32_t height = 1080;
    std::uint32_t fps_numerator = 30;
    std::uint32_t fps_denominator = 1;

    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    [[nodiscard]] std::uint64_t frame_bytes() const noexcept;
    friend bool operator==(const Profile&, const Profile&) = default;
};

struct BlobResult {
    bool ok = false;
    std::vector<std::uint8_t> data;
    std::string error;

    explicit operator bool() const noexcept { return ok; }
};

[[nodiscard]] BlobResult encode(
    const Profile& profile, std::span<const std::uint8_t> bytes);
[[nodiscard]] BlobResult decode(
    const Profile& profile, std::span<const std::uint8_t> packet);

struct VideoLayer {
    std::string id;
    std::string name;
    std::string source;
    std::uint64_t first_frame = 0;
    std::uint64_t last_frame = 0;
    std::uint32_t stack_order = 0;
    bool visible = true;
    bool locked = false;
    std::uint16_t opacity_milli = 1000;
    // Depth (S20.91): tags drive search/batch/AI, note is the
    // operator annotation, favorite filters/sorts. Locked
    // layers refuse edit/remove/move/rename/batch (except
    // explicit unlock) and import-replace. Metadata only:
    // no decoder, capture or display/LED output, TX OFF.
    std::vector<std::string> tags;
    std::string note;
    bool favorite = false;

    friend bool operator==(const VideoLayer&, const VideoLayer&) = default;
};

[[nodiscard]] bool validate_layer(
    const VideoLayer& layer, std::string* error = nullptr);

enum class LayerSort { stack_order, name, source, first_frame, id };

struct LayerFilter {
    std::string text;
    std::optional<bool> visible;
    std::optional<bool> locked;
    std::optional<std::string> source;
    std::optional<std::uint64_t> first_frame;
    std::optional<std::uint64_t> last_frame;
};

class VideoLayerRegistry {
public:
    [[nodiscard]] bool insert(VideoLayer layer);
    [[nodiscard]] bool update(VideoLayer layer);
    // Depth rename: rekey keeping the layer (locked-safe
    // checks live in rename_entry on the document).
    [[nodiscard]] bool rename(std::string_view id, std::string new_id);
    [[nodiscard]] bool erase(std::string_view id);
    [[nodiscard]] const VideoLayer* find(std::string_view id) const;
    [[nodiscard]] bool contains(std::string_view id) const;
    [[nodiscard]] std::vector<VideoLayer> list() const;
    [[nodiscard]] std::vector<VideoLayer> query(
        const LayerFilter& filter,
        LayerSort sort = LayerSort::stack_order,
        bool ascending = true) const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::map<std::string, VideoLayer, std::less<>> layers_;
};

struct Preset {
    std::string name;
    Profile profile;
    std::vector<std::string> tags;
    std::string note;
    bool locked = false;
    bool favorite = false;
    friend bool operator==(const Preset&, const Preset&) = default;
};

class PresetCatalog {
public:
    [[nodiscard]] bool insert(Preset preset);
    [[nodiscard]] bool update(Preset preset);
    [[nodiscard]] bool rename(std::string_view name, std::string new_name);
    [[nodiscard]] bool erase(std::string_view name);
    [[nodiscard]] const Preset* find(std::string_view name) const;
    [[nodiscard]] std::vector<Preset> list() const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::map<std::string, Preset, std::less<>> presets_;
};

struct VideoTemplate {
    std::string name;
    Profile profile;
    std::vector<VideoLayer> layers;
    std::vector<std::string> tags;
    std::string note;
    bool locked = false;
    bool favorite = false;
    friend bool operator==(const VideoTemplate&, const VideoTemplate&) = default;
};

class TemplateCatalog {
public:
    [[nodiscard]] bool insert(VideoTemplate video_template);
    [[nodiscard]] bool update(VideoTemplate video_template);
    [[nodiscard]] bool rename(std::string_view name, std::string new_name);
    [[nodiscard]] bool erase(std::string_view name);
    [[nodiscard]] const VideoTemplate* find(std::string_view name) const;
    [[nodiscard]] std::vector<VideoTemplate> list() const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::map<std::string, VideoTemplate, std::less<>> templates_;
};

struct VideoDocument {
    std::string title;
    Profile profile;
    VideoLayerRegistry layers;
    PresetCatalog presets;
    TemplateCatalog templates;
    // Registry order keys "kind:name" (layer id / preset /
    // template name); partial allowed, missing entries append
    // in kind/name order (registry_order repairs).
    std::vector<std::string> order;
};

// ---- Depth (S20.91) ----------------------------------------
enum class EntryKind { Layer, Preset, Template };
enum class SortOrder { NameAscending, NameDescending,
                       KindThenName, Registry, Favorite };
struct SearchEntry {
    EntryKind kind;
    std::string name;        // layer id / preset / template
    std::string description; // layer display name / profile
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
struct VideoStats { std::size_t layers{}; std::size_t presets{};
    std::size_t templates{}; std::size_t locked{};
    std::size_t favorites{}; std::size_t issue_count{};
    std::vector<std::string> diagnostics; };

std::string entry_key(EntryKind kind, std::string_view name);
std::vector<std::string> normalize_tags(
    const std::vector<std::string>& tags);
std::vector<std::string> registry_order(const VideoDocument& doc);
std::vector<SearchEntry> search_entries_ex(
    const VideoDocument& doc, const SearchQuery& query);
// Depth operations (locked-safe; explicit unlock reaches
// locked entries). Throw std::invalid_argument /
// std::out_of_range on refusal; atomic where noted.
void set_locked(VideoDocument& doc, EntryKind kind,
                std::string_view name, bool value);
void set_favorite(VideoDocument& doc, EntryKind kind,
                  std::string_view name, bool value);
void set_note(VideoDocument& doc, EntryKind kind,
              std::string_view name, std::string note);
void set_tags(VideoDocument& doc, EntryKind kind,
              std::string_view name, std::vector<std::string> tags);
void move_entry(VideoDocument& doc, EntryKind kind,
                std::string_view name, std::size_t new_index);
// Renaming a layer rewrites template layer copies with the
// same id; a locked template holding it refuses the rename.
void rename_entry(VideoDocument& doc, EntryKind kind,
                  std::string_view name, std::string new_name);
void duplicate_entry(VideoDocument& doc, EntryKind kind,
                     std::string_view name, std::string new_name);
void remove_entry(VideoDocument& doc, EntryKind kind,
                  std::string_view name);
// User templates: preset captured from the document profile,
// template captured from current layers, instantiate adds
// template layers (id conflicts suffixed, copies unlocked).
void add_preset_from_document(VideoDocument& doc, std::string name);
void add_template_from_layers(VideoDocument& doc, std::string name);
std::size_t instantiate_template(VideoDocument& doc,
                                 std::string_view name,
                                 std::string_view id_prefix);
// ids are "kind:name" keys, deduped. op: delete|add-tag|
// remove-tag|favorite|lock|prefix-note|visible.
BatchResult batch_entries(VideoDocument& doc,
                          const std::vector<std::string>& ids,
                          std::string_view op,
                          std::string_view value_text,
                          int value_int);
VideoStats stats(const VideoDocument& doc);
std::size_t favorite_tag_hits(
    const VideoDocument& doc,
    const std::vector<std::string>& tags);
// format: 0 text, 1 CSV, 2 Markdown.
std::string report(const VideoDocument& doc, int format);
// Catalog codec v2 (meta+order+safety noOutput/txOff) is
// export_document; v1 still decodes in import_document.
// txOff false in v2 is refused.
ImportResult import_policy(VideoDocument& doc,
                           std::string_view text,
                           ImportPolicy policy);

// AI hooks: deterministic layer proposal from a purpose
// keyword, scored purpose recognition + favorite/tag overlap;
// teach-rejected signatures excluded, variant changes the
// layer parameters. Metadata only (source ai-proposal:*,
// no file/decoder/device); apply = validated undoable
// insert at the bridge, output blocked, TX OFF.
struct LayerRequest { std::string purpose;
    std::vector<std::string> tags; bool favorite = false; };
struct LayerProposal { bool valid = false; VideoLayer layer;
    int score = 0; std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{};
    std::vector<std::string> rejected_signatures; };
std::string layer_signature(const VideoLayer& layer);
LayerProposal propose_layer(const VideoDocument& doc,
                            const LayerRequest& request,
                            const TeachFeedback& teach = {});
std::string preview_layer(const VideoDocument& doc,
                          const VideoLayer& layer);

[[nodiscard]] bool validate(
    const VideoDocument& document, std::string* error = nullptr);
[[nodiscard]] std::string export_document(
    const VideoDocument& document, std::string* error = nullptr);
[[nodiscard]] bool import_document(
    std::string_view data,
    VideoDocument& output,
    std::string* error = nullptr);

} // namespace lumen::videodata
