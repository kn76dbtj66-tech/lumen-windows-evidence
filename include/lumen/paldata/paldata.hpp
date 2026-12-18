#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::paldata {

enum class Interpolation : std::uint8_t { Linear = 0, Step = 1 };
enum class ColorSpace : std::uint8_t { SRgb = 0, Linear = 1 };

struct Profile {
    Interpolation interpolation{Interpolation::Linear};
    ColorSpace color_space{ColorSpace::SRgb};
    bool cyclic{false};

    bool operator==(const Profile&) const = default;
};

struct Stop {
    std::uint16_t position{0}; // 0..10000 inclusive
    std::uint32_t rgba{0};      // 0xRRGGBBAA

    bool operator==(const Stop&) const = default;
};

struct Palette {
    std::string id;
    std::string name;
    std::vector<std::string> tags;
    std::vector<Stop> stops;
    Profile profile;
    // Depth (S11.91): locked palettes refuse edit/remove/move/
    // rename/batch/import-replace, favorites filter/sort, note is
    // operator annotation. Model only: a palette never drives
    // fixtures or physical output, TX OFF.
    bool locked{};
    bool favorite{};
    std::string note{};

    bool operator==(const Palette&) const = default;
};

struct Preset {
    std::string key;
    std::string title;
    Palette palette;
};

// User template: a named prototype palette (id is a slug key).
struct Template {
    std::string name;
    Palette palette;
};

enum class SortBy : std::uint8_t { Id, Name, StopCount, Registry, Favorite };

struct Filter {
    std::string text;
    std::vector<std::string> tags; // All requested tags must match.
    SortBy sort_by{SortBy::Name};
    bool descending{false};
    bool favorites_only{false};
    bool locked_only{false};
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };

struct ImportResult {
    std::size_t added{};
    std::size_t replaced{};
    std::size_t renamed{};
    std::size_t skipped{};
    bool valid{};
};

struct BatchResult {
    std::size_t changed{};
    std::size_t locked{};
    std::size_t missing{};
    std::size_t skipped{};
    bool valid{};
};

struct PaletteStats {
    std::size_t palettes{};
    std::size_t stops{};
    std::size_t locked{};
    std::size_t favorites{};
    std::size_t cyclic{};
    std::size_t step{};
    std::size_t issue_count{};
    std::vector<std::string> diagnostics;
};

bool validate(const Palette& palette, std::string* error = nullptr);
std::optional<std::string> encode_profile(Profile profile);
std::optional<Profile> decode_profile(std::string_view encoded);

std::vector<Preset> built_in_presets();
std::optional<Palette> instantiate_preset(std::string_view key,
                                          std::string id);

// Codec LUMEN-PALDATA/2 (meta locked/favorite/note + registry
// order); /1 payloads still decode with default meta.
std::optional<std::string> export_palette(const Palette& palette,
                                          std::string* error = nullptr);
std::optional<Palette> import_palette(std::string_view data,
                                      std::string* error = nullptr);
std::optional<std::string> export_palettes(
    const std::vector<Palette>& palettes, std::string* error = nullptr);
std::optional<std::vector<Palette>> import_palettes(
    std::string_view data, std::string* error = nullptr);

class Registry {
public:
    bool insert(Palette palette, std::string* error = nullptr);
    bool replace(Palette palette, std::string* error = nullptr);
    bool erase(std::string_view id, std::string* error = nullptr);
    std::optional<Palette> get(std::string_view id) const;
    std::size_t size() const noexcept { return items_.size(); }

    std::vector<Palette> all() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<Palette> search(const Filter& filter = {}) const;

    bool import_data(std::string_view data, std::string* error = nullptr);
    bool import_data_policy(std::string_view data, ImportPolicy policy,
                            ImportResult* result = nullptr,
                            std::string* error = nullptr);
    std::optional<std::string> export_data(std::string* error = nullptr) const;

    // Depth operations (all locked-safe, atomic where staged).
    bool set_locked(std::string_view id, bool value,
                    std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value,
                      std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note,
                  std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index,
              std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id,
                   std::string* error = nullptr);
    std::optional<Palette> duplicate(std::string_view id,
                                     std::string new_id,
                                     std::string* error = nullptr) const;
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock
    // (value_int = on/off for favorite/lock). Locked/missing counted;
    // explicit batch unlock (lock,0) reaches locked palettes.
    BatchResult batch(const std::vector<std::string>& ids,
                      std::string_view op, std::string_view value_text,
                      int value_int, std::string* error = nullptr);
    PaletteStats stats() const;
    // AI read hook without copying palettes (perf).
    std::size_t favorite_tag_hits(
        const std::vector<std::string>& tags) const;
    // format: 0 text, 1 CSV, 2 Markdown. Print/report surface.
    std::optional<std::string> report(int format,
                                      std::string* error = nullptr) const;

private:
    std::map<std::string, Palette, std::less<>> items_;
    std::vector<std::string> order_;  // registry (drag) order of ids
};

class TemplateRegistry {
public:
    bool add(Template value, std::string* error = nullptr);
    const Template* find(std::string_view name) const noexcept;
    std::vector<Template> templates() const;
    std::optional<Palette> instantiate(std::string_view name,
                                       std::string id,
                                       std::string* error = nullptr) const;
    bool erase(std::string_view name, std::string* error = nullptr);
    bool rename(std::string_view name, std::string new_name,
                std::string* error = nullptr);
    std::size_t size() const noexcept { return templates_.size(); }

private:
    std::map<std::string, Template, std::less<>> templates_;
};

// --- AI hooks (read/suggest/preview/apply/teach/explain) --------
// Suggest: deterministic gradient from a mood keyword (warm/ocean/
// forest/neon/mono/default) scored by mood recognition, tag overlap
// with favorites and stop-count fit; teach-rejected signatures are
// excluded and the variant shifts. Preview validates without
// mutating. Apply is Registry::insert (validated, undoable at the
// bridge); palettes never drive fixtures, output blocked, TX OFF.
struct PaletteRequest {
    std::string mood;
    std::vector<std::string> tags;
    int stop_count{5};  // 2..8
    bool cyclic{false};
    Interpolation interpolation{Interpolation::Linear};
};

struct PaletteProposal {
    bool valid{};
    Palette palette;
    int score{};
    std::string rationale;
    std::string explain;
};

struct TeachFeedback {
    std::size_t accepted{};
    std::size_t rejected{};
    std::size_t edited{};
    std::vector<std::string> rejected_signatures;
};

std::string palette_signature(const Palette& palette);
PaletteProposal propose_palette(const Registry& registry,
                                const PaletteRequest& request,
                                const TeachFeedback& teach = {});
std::string preview_palette(const Registry& registry,
                            const Palette& palette);

} // namespace lumen::paldata
