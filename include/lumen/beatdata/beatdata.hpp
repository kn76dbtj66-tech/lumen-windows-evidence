#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::beatdata {

struct BeatGrid {
    std::string id;
    double bpm{};
    std::uint32_t beats_per_bar{4};
    std::int64_t offset_ms{};
    double confidence{};
    std::vector<std::int64_t> beat_markers_ms;

    bool operator==(const BeatGrid&) const = default;
};

// Data only: no audio device/file is read or analysed, no
// playback, no output path exists. Depth (S22.91): locked
// profiles/presets refuse edit/remove/move/rename/batch
// (except explicit unlock)/import-replace; favorite
// filters/sorts; notes is the operator annotation; tags
// drive search/batch/AI.
struct Profile {
    std::string id;
    std::string title;
    std::string artist;
    std::uint64_t duration_ms{};
    std::vector<BeatGrid> grids;
    std::vector<std::string> tags;
    std::string notes;
    bool locked{};
    bool favorite{};

    bool operator==(const Profile&) const = default;
};

bool validate(const BeatGrid& grid, std::string* error = nullptr);
bool validate(const Profile& profile, std::string* error = nullptr);

bool encode_profile(
    const Profile& profile,
    std::string& output,
    std::string* error = nullptr);

bool decode_profile(
    std::string_view input,
    Profile& output,
    std::string* error = nullptr);

class GridRegistry {
public:
    bool add(BeatGrid grid, std::string* error = nullptr);
    bool erase(std::string_view id);
    const BeatGrid* find(std::string_view id) const;
    std::vector<BeatGrid> all() const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, BeatGrid, std::less<>> grids_;
};

struct BeatGridPreset {
    std::string id;
    std::string name;
    double bpm{};
    std::uint32_t beats_per_bar{4};
    std::int64_t offset_ms{};
    double confidence{};
    std::vector<std::string> tags;
    bool locked{};
    bool favorite{};
    std::string note{};

    bool operator==(const BeatGridPreset&) const = default;
};

struct Filter {
    std::string text;
    std::optional<std::string> tag;
    std::optional<std::uint64_t> min_duration_ms;
    std::optional<std::uint64_t> max_duration_ms;
    std::optional<double> min_bpm;
    std::optional<double> max_bpm;
    std::vector<std::string> tags_any;
    bool favorites_only{};
    bool locked_only{};
};

// Values 0..4 are the original C ABI sort indices; depth
// sorts are appended, never renumbered.
enum class SortBy {
    id,
    title,
    artist,
    duration,
    bpm,
    registry,
    favorite
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked,
                          RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct BeatStats { std::size_t profiles{}; std::size_t grids{};
    std::size_t presets{}; std::size_t locked{};
    std::size_t favorites{}; std::size_t issue_count{};
    std::vector<std::string> diagnostics; };

class Catalog {
public:
    bool upsert_profile(Profile profile, std::string* error = nullptr);
    bool erase_profile(std::string_view id);
    const Profile* find_profile(std::string_view id) const;
    std::size_t profile_count() const noexcept;

    bool add_preset(BeatGridPreset preset, std::string* error = nullptr);
    bool apply_preset(
        std::string_view profile_id,
        std::string_view preset_id,
        std::string_view grid_id,
        std::string* error = nullptr);
    std::vector<BeatGridPreset> presets() const;

    bool import_profile(std::string_view input, std::string* error = nullptr);
    bool export_profile(
        std::string_view id,
        std::string& output,
        std::string* error = nullptr) const;

    std::vector<Profile> search(
        const Filter& filter = {},
        SortBy sort_by = SortBy::title,
        bool descending = false) const;

    // Depth operations (locked-safe; explicit unlock reaches locked).
    std::vector<Profile> profiles() const;
    const BeatGridPreset* find_preset(std::string_view id) const;
    std::vector<std::string> registry_order() const;
    std::vector<std::string> preset_order() const;
    bool set_locked(std::string_view id, bool value,
                    std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value,
                      std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note,
                  std::string* error = nullptr);
    bool set_tags(std::string_view id, std::vector<std::string> tags,
                  std::string* error = nullptr);
    bool move_profile(std::string_view id, std::size_t new_index,
                      std::string* error = nullptr);
    bool rename_profile(std::string_view id, std::string new_id,
                        std::string* error = nullptr);
    bool duplicate_profile(std::string_view id, std::string new_id,
                           std::string* error = nullptr);
    bool upsert_preset(BeatGridPreset preset,
                       std::string* error = nullptr);
    bool erase_preset(std::string_view id,
                      std::string* error = nullptr);
    bool set_preset_locked(std::string_view id, bool value,
                           std::string* error = nullptr);
    bool set_preset_favorite(std::string_view id, bool value,
                             std::string* error = nullptr);
    bool set_preset_note(std::string_view id, std::string note,
                         std::string* error = nullptr);
    bool move_preset(std::string_view id, std::size_t new_index,
                     std::string* error = nullptr);
    bool rename_preset(std::string_view id, std::string new_name,
                       std::string* error = nullptr);
    bool duplicate_preset(std::string_view id, std::string new_id,
                          std::string* error = nullptr);
    // User template = grid preset captured from a profile grid.
    bool add_preset_from_grid(std::string preset_id, std::string name,
                              std::string_view profile_id,
                              std::string_view grid_id,
                              std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-title|favorite|lock|
    //     shift-offset-ms (value_int = ms added to every grid offset)
    BatchResult batch_profiles(const std::vector<std::string>& ids,
                               std::string_view op,
                               std::string_view value_text,
                               int value_int,
                               std::string* error = nullptr);
    BeatStats stats() const;
    std::size_t favorite_tag_hits(
        const std::vector<std::string>& tags) const;
    std::optional<std::string> report(
        int format, std::string* error = nullptr) const;
    // Catalog codec v2 (meta+order+presets+safety row
    // noAudioDevice/txOff true); v1 single-profile codec above
    // still decodes via decode_profile/import_profile.
    std::string export_catalog() const;
    bool import_catalog(std::string_view text,
                        std::string* error = nullptr);
    bool import_policy(std::string_view text, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);

private:
    std::map<std::string, Profile, std::less<>> profiles_;
    std::map<std::string, BeatGridPreset, std::less<>> presets_;
    std::vector<std::string> order_;
    std::vector<std::string> preset_order_;
};

// AI hooks: deterministic profile proposal from a purpose
// keyword (warmup/opening/peak/break/finale/encore/custom),
// scored purpose recognition + favorite-tag overlap + free
// bpm-slot fit; teach-rejected signatures excluded, variant
// shifts +2 BPM. Apply = validated undoable insert at the
// bridge; registry data only, no audio device/file read, no
// playback, output blocked, TX OFF.
struct ProfileRequest { std::string purpose;
    std::vector<std::string> tags; bool favorite{}; };
struct ProfileProposal { bool valid{}; Profile profile; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string profile_signature(const Profile& profile);
ProfileProposal propose_profile(const Catalog& catalog,
                                const ProfileRequest& request,
                                const TeachFeedback& teach = {});
std::string preview_profile(const Catalog& catalog,
                            const Profile& profile);

}  // namespace lumen::beatdata
