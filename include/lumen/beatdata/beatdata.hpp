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

struct Profile {
    std::string id;
    std::string title;
    std::string artist;
    std::uint64_t duration_ms{};
    std::vector<BeatGrid> grids;
    std::vector<std::string> tags;
    std::string notes;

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

    bool operator==(const BeatGridPreset&) const = default;
};

struct Filter {
    std::string text;
    std::optional<std::string> tag;
    std::optional<std::uint64_t> min_duration_ms;
    std::optional<std::uint64_t> max_duration_ms;
    std::optional<double> min_bpm;
    std::optional<double> max_bpm;
};

enum class SortBy {
    id,
    title,
    artist,
    duration,
    bpm
};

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

private:
    std::map<std::string, Profile, std::less<>> profiles_;
    std::map<std::string, BeatGridPreset, std::less<>> presets_;
};

}  // namespace lumen::beatdata
