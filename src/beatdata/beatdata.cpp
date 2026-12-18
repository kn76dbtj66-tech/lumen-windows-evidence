#include "lumen/beatdata/beatdata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>

namespace lumen::beatdata {
namespace {

constexpr std::string_view kHeader = "LUMEN_BEATDATA/1";

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
}

bool safe_byte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

char hex_digit(unsigned int value) {
    constexpr char digits[] = "0123456789ABCDEF";
    return digits[value & 0x0FU];
}

int from_hex(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

std::string escape_text(std::string_view input) {
    std::string output;
    for (const char raw : input) {
        const auto c = static_cast<unsigned char>(raw);
        if (safe_byte(c)) {
            output.push_back(raw);
        } else {
            output.push_back('~');
            output.push_back(hex_digit(c >> 4U));
            output.push_back(hex_digit(c));
        }
    }
    return output;
}

bool unescape_text(std::string_view input, std::string& output) {
    std::string decoded;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char c = input[i];
        if (c == '~') {
            if (i + 2 >= input.size()) {
                return false;
            }
            const int high = from_hex(input[i + 1]);
            const int low = from_hex(input[i + 2]);
            if (high < 0 || low < 0) {
                return false;
            }
            decoded.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        } else {
            if (!safe_byte(static_cast<unsigned char>(c))) {
                return false;
            }
            decoded.push_back(c);
        }
    }
    output = std::move(decoded);
    return true;
}

std::vector<std::string_view> split(
    std::string_view input,
    char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = input.find(delimiter, start);
        if (end == std::string_view::npos) {
            fields.push_back(input.substr(start));
            break;
        }
        fields.push_back(input.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

template <typename T>
bool parse_integer(std::string_view input, T& value) {
    if (input.empty()) {
        return false;
    }
    T parsed{};
    const auto result = std::from_chars(
        input.data(), input.data() + input.size(), parsed);
    if (result.ec != std::errc{} ||
        result.ptr != input.data() + input.size()) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_double(std::string_view input, double& value) {
    if (input.empty()) {
        return false;
    }
    double parsed{};
    const auto result = std::from_chars(
        input.data(),
        input.data() + input.size(),
        parsed,
        std::chars_format::general);
    if (result.ec != std::errc{} ||
        result.ptr != input.data() + input.size()) {
        return false;
    }
    value = parsed;
    return true;
}

template <typename T>
std::string number_to_string(T value) {
    char buffer[64]{};
    std::to_chars_result result{};
    if constexpr (std::is_floating_point_v<T>) {
        result = std::to_chars(
            buffer,
            buffer + sizeof(buffer),
            value,
            std::chars_format::general,
            std::numeric_limits<T>::max_digits10);
    } else {
        result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    }
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer, result.ptr);
}

bool valid_grid_values(
    double bpm,
    std::uint32_t beats_per_bar,
    double confidence) {
    return std::isfinite(bpm) && bpm > 0.0 && bpm <= 1000.0 &&
           beats_per_bar >= 1U && beats_per_bar <= 32U &&
           std::isfinite(confidence) && confidence >= 0.0 &&
           confidence <= 1.0;
}

int compare_text(std::string_view left, std::string_view right) {
    const std::size_t common = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < common; ++i) {
        const auto a = static_cast<unsigned char>(left[i]);
        const auto b = static_cast<unsigned char>(right[i]);
        const auto lower_a =
            (a >= 'A' && a <= 'Z') ? static_cast<unsigned char>(a + 32U) : a;
        const auto lower_b =
            (b >= 'A' && b <= 'Z') ? static_cast<unsigned char>(b + 32U) : b;
        if (lower_a != lower_b) {
            return lower_a < lower_b ? -1 : 1;
        }
        if (a != b) {
            return a < b ? -1 : 1;
        }
    }
    if (left.size() == right.size()) {
        return 0;
    }
    return left.size() < right.size() ? -1 : 1;
}

std::string lowercase_ascii(std::string_view input) {
    std::string output(input);
    for (char& raw : output) {
        const auto c = static_cast<unsigned char>(raw);
        if (c >= 'A' && c <= 'Z') {
            raw = static_cast<char>(c + 32U);
        }
    }
    return output;
}

bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    return lowercase_ascii(haystack).find(lowercase_ascii(needle)) !=
           std::string::npos;
}

bool parse_markers(
    std::string_view input,
    std::vector<std::int64_t>& markers) {
    std::vector<std::int64_t> parsed;
    if (input.empty()) {
        markers.clear();
        return true;
    }
    for (const auto field : split(input, ',')) {
        std::int64_t marker{};
        if (!parse_integer(field, marker)) {
            return false;
        }
        parsed.push_back(marker);
    }
    markers = std::move(parsed);
    return true;
}

double minimum_bpm(const Profile& profile) {
    if (profile.grids.empty()) {
        return 0.0;
    }
    double result = profile.grids.front().bpm;
    for (const auto& grid : profile.grids) {
        result = std::min(result, grid.bpm);
    }
    return result;
}

bool matches(const Profile& profile, const Filter& filter) {
    if (!filter.text.empty() &&
        !contains_ci(profile.id, filter.text) &&
        !contains_ci(profile.title, filter.text) &&
        !contains_ci(profile.artist, filter.text) &&
        !contains_ci(profile.notes, filter.text)) {
        bool tag_match = false;
        for (const auto& tag : profile.tags) {
            if (contains_ci(tag, filter.text)) {
                tag_match = true;
                break;
            }
        }
        if (!tag_match) {
            return false;
        }
    }

    if (filter.tag.has_value()) {
        const bool found = std::any_of(
            profile.tags.begin(),
            profile.tags.end(),
            [&](const std::string& tag) {
                return compare_text(tag, *filter.tag) == 0;
            });
        if (!found) {
            return false;
        }
    }

    if (filter.min_duration_ms.has_value() &&
        profile.duration_ms < *filter.min_duration_ms) {
        return false;
    }
    if (filter.max_duration_ms.has_value() &&
        profile.duration_ms > *filter.max_duration_ms) {
        return false;
    }

    if (filter.min_bpm.has_value() || filter.max_bpm.has_value()) {
        const bool grid_match = std::any_of(
            profile.grids.begin(),
            profile.grids.end(),
            [&](const BeatGrid& grid) {
                return (!filter.min_bpm.has_value() ||
                        grid.bpm >= *filter.min_bpm) &&
                       (!filter.max_bpm.has_value() ||
                        grid.bpm <= *filter.max_bpm);
            });
        if (!grid_match) {
            return false;
        }
    }
    return true;
}

}  // namespace

bool validate(const BeatGrid& grid, std::string* error) {
    if (grid.id.empty()) {
        set_error(error, "grid id must not be empty");
        return false;
    }
    if (!valid_grid_values(grid.bpm, grid.beats_per_bar, grid.confidence)) {
        set_error(error, "grid values are outside supported ranges");
        return false;
    }
    std::int64_t previous = -1;
    for (const std::int64_t marker : grid.beat_markers_ms) {
        if (marker < 0 || marker <= previous) {
            set_error(error, "beat markers must be nonnegative and increasing");
            return false;
        }
        previous = marker;
    }
    set_error(error, {});
    return true;
}

bool validate(const Profile& profile, std::string* error) {
    if (profile.id.empty()) {
        set_error(error, "profile id must not be empty");
        return false;
    }
    for (std::size_t i = 0; i < profile.grids.size(); ++i) {
        const auto& grid = profile.grids[i];
        if (!validate(grid, error)) {
            return false;
        }
        if (profile.duration_ms != 0U &&
            !grid.beat_markers_ms.empty() &&
            grid.beat_markers_ms.back() > 0 &&
            static_cast<std::uint64_t>(grid.beat_markers_ms.back()) >
                profile.duration_ms) {
            set_error(error, "beat marker exceeds profile duration");
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (profile.grids[j].id == grid.id) {
                set_error(error, "grid ids must be unique within a profile");
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < profile.tags.size(); ++i) {
        if (profile.tags[i].empty()) {
            set_error(error, "tags must not be empty");
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (profile.tags[j] == profile.tags[i]) {
                set_error(error, "tags must be unique");
                return false;
            }
        }
    }
    set_error(error, {});
    return true;
}

bool encode_profile(
    const Profile& profile,
    std::string& output,
    std::string* error) {
    output.clear();
    if (!validate(profile, error)) {
        return false;
    }

    std::string encoded(kHeader);
    encoded.push_back('\n');

    encoded += "P|";
    encoded += escape_text(profile.id);
    encoded.push_back('|');
    encoded += escape_text(profile.title);
    encoded.push_back('|');
    encoded += escape_text(profile.artist);
    encoded.push_back('|');
    encoded += number_to_string(profile.duration_ms);
    encoded.push_back('|');
    encoded += escape_text(profile.notes);
    encoded.push_back('\n');

    std::vector<const BeatGrid*> grids;
    grids.reserve(profile.grids.size());
    for (const auto& grid : profile.grids) {
        grids.push_back(&grid);
    }
    std::sort(grids.begin(), grids.end(), [](const BeatGrid* left,
                                              const BeatGrid* right) {
        return left->id < right->id;
    });

    for (const BeatGrid* grid : grids) {
        encoded += "G|";
        encoded += escape_text(grid->id);
        encoded.push_back('|');
        encoded += number_to_string(grid->bpm);
        encoded.push_back('|');
        encoded += number_to_string(grid->beats_per_bar);
        encoded.push_back('|');
        encoded += number_to_string(grid->offset_ms);
        encoded.push_back('|');
        encoded += number_to_string(grid->confidence);
        encoded.push_back('|');
        for (std::size_t i = 0; i < grid->beat_markers_ms.size(); ++i) {
            if (i != 0U) {
                encoded.push_back(',');
            }
            encoded += number_to_string(grid->beat_markers_ms[i]);
        }
        encoded.push_back('\n');
    }

    std::vector<std::string> tags = profile.tags;
    std::sort(tags.begin(), tags.end());
    for (const auto& tag : tags) {
        encoded += "T|";
        encoded += escape_text(tag);
        encoded.push_back('\n');
    }

    output = std::move(encoded);
    set_error(error, {});
    return true;
}

bool decode_profile(
    std::string_view input,
    Profile& output,
    std::string* error) {
    Profile parsed;
    bool have_profile = false;
    bool tags_started = false;
    bool first_line = true;
    std::size_t position = 0;

    while (position < input.size()) {
        const std::size_t end = input.find('\n', position);
        const std::string_view line =
            end == std::string_view::npos
                ? input.substr(position)
                : input.substr(position, end - position);

        if (first_line) {
            if (line != kHeader) {
                set_error(error, "unsupported beatdata header");
                return false;
            }
            first_line = false;
        } else {
            const auto fields = split(line, '|');
            if (fields.empty()) {
                set_error(error, "empty record");
                return false;
            }

            if (fields[0] == "P") {
                if (have_profile || fields.size() != 6U) {
                    set_error(error, "invalid profile record");
                    return false;
                }
                if (!unescape_text(fields[1], parsed.id) ||
                    !unescape_text(fields[2], parsed.title) ||
                    !unescape_text(fields[3], parsed.artist) ||
                    !parse_integer(fields[4], parsed.duration_ms) ||
                    !unescape_text(fields[5], parsed.notes)) {
                    set_error(error, "invalid profile field");
                    return false;
                }
                have_profile = true;
            } else if (fields[0] == "G") {
                if (!have_profile || tags_started || fields.size() != 7U) {
                    set_error(error, "invalid grid record order or shape");
                    return false;
                }
                BeatGrid grid;
                if (!unescape_text(fields[1], grid.id) ||
                    !parse_double(fields[2], grid.bpm) ||
                    !parse_integer(fields[3], grid.beats_per_bar) ||
                    !parse_integer(fields[4], grid.offset_ms) ||
                    !parse_double(fields[5], grid.confidence) ||
                    !parse_markers(fields[6], grid.beat_markers_ms)) {
                    set_error(error, "invalid grid field");
                    return false;
                }
                parsed.grids.push_back(std::move(grid));
            } else if (fields[0] == "T") {
                if (!have_profile || fields.size() != 2U) {
                    set_error(error, "invalid tag record");
                    return false;
                }
                tags_started = true;
                std::string tag;
                if (!unescape_text(fields[1], tag)) {
                    set_error(error, "invalid tag field");
                    return false;
                }
                parsed.tags.push_back(std::move(tag));
            } else {
                set_error(error, "unknown beatdata record");
                return false;
            }
        }

        if (end == std::string_view::npos) {
            break;
        }
        position = end + 1;
    }

    if (first_line || !have_profile) {
        set_error(error, "profile record is required");
        return false;
    }
    if (!validate(parsed, error)) {
        return false;
    }

    output = std::move(parsed);
    set_error(error, {});
    return true;
}

bool GridRegistry::add(BeatGrid grid, std::string* error) {
    if (!validate(grid, error)) {
        return false;
    }
    const std::string id = grid.id;
    const auto [unused, inserted] = grids_.emplace(id, std::move(grid));
    (void)unused;
    if (!inserted) {
        set_error(error, "grid id already exists in registry");
        return false;
    }
    set_error(error, {});
    return true;
}

bool GridRegistry::erase(std::string_view id) {
    return grids_.erase(std::string(id)) != 0U;
}

const BeatGrid* GridRegistry::find(std::string_view id) const {
    const auto found = grids_.find(id);
    return found == grids_.end() ? nullptr : &found->second;
}

std::vector<BeatGrid> GridRegistry::all() const {
    std::vector<BeatGrid> result;
    result.reserve(grids_.size());
    for (const auto& [id, grid] : grids_) {
        (void)id;
        result.push_back(grid);
    }
    return result;
}

std::size_t GridRegistry::size() const noexcept {
    return grids_.size();
}

bool Catalog::upsert_profile(Profile profile, std::string* error) {
    if (!validate(profile, error)) {
        return false;
    }
    const std::string id = profile.id;
    profiles_.insert_or_assign(id, std::move(profile));
    set_error(error, {});
    return true;
}

bool Catalog::erase_profile(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0U;
}

const Profile* Catalog::find_profile(std::string_view id) const {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::size_t Catalog::profile_count() const noexcept {
    return profiles_.size();
}

bool Catalog::add_preset(BeatGridPreset preset, std::string* error) {
    if (preset.id.empty() || preset.name.empty()) {
        set_error(error, "preset id and name must not be empty");
        return false;
    }
    if (!valid_grid_values(
            preset.bpm, preset.beats_per_bar, preset.confidence)) {
        set_error(error, "preset grid values are outside supported ranges");
        return false;
    }
    for (std::size_t i = 0; i < preset.tags.size(); ++i) {
        if (preset.tags[i].empty()) {
            set_error(error, "preset tags must not be empty");
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (preset.tags[j] == preset.tags[i]) {
                set_error(error, "preset tags must be unique");
                return false;
            }
        }
    }

    const std::string id = preset.id;
    const auto [unused, inserted] =
        presets_.emplace(id, std::move(preset));
    (void)unused;
    if (!inserted) {
        set_error(error, "preset id already exists");
        return false;
    }
    set_error(error, {});
    return true;
}

bool Catalog::apply_preset(
    std::string_view profile_id,
    std::string_view preset_id,
    std::string_view grid_id,
    std::string* error) {
    const auto profile_it = profiles_.find(profile_id);
    if (profile_it == profiles_.end()) {
        set_error(error, "profile not found");
        return false;
    }
    const auto preset_it = presets_.find(preset_id);
    if (preset_it == presets_.end()) {
        set_error(error, "preset not found");
        return false;
    }
    if (grid_id.empty()) {
        set_error(error, "grid id must not be empty");
        return false;
    }

    Profile candidate = profile_it->second;
    const auto& preset = preset_it->second;
    BeatGrid grid{
        std::string(grid_id),
        preset.bpm,
        preset.beats_per_bar,
        preset.offset_ms,
        preset.confidence,
        {}};
    candidate.grids.push_back(std::move(grid));

    for (const auto& tag : preset.tags) {
        if (std::find(candidate.tags.begin(), candidate.tags.end(), tag) ==
            candidate.tags.end()) {
            candidate.tags.push_back(tag);
        }
    }

    if (!validate(candidate, error)) {
        return false;
    }
    profile_it->second = std::move(candidate);
    set_error(error, {});
    return true;
}

std::vector<BeatGridPreset> Catalog::presets() const {
    std::vector<BeatGridPreset> result;
    result.reserve(presets_.size());
    for (const auto& [id, preset] : presets_) {
        (void)id;
        result.push_back(preset);
    }
    return result;
}

bool Catalog::import_profile(std::string_view input, std::string* error) {
    Profile profile;
    if (!decode_profile(input, profile, error)) {
        return false;
    }
    return upsert_profile(std::move(profile), error);
}

bool Catalog::export_profile(
    std::string_view id,
    std::string& output,
    std::string* error) const {
    const Profile* profile = find_profile(id);
    if (profile == nullptr) {
        output.clear();
        set_error(error, "profile not found");
        return false;
    }
    return encode_profile(*profile, output, error);
}

std::vector<Profile> Catalog::search(
    const Filter& filter,
    SortBy sort_by,
    bool descending) const {
    std::vector<Profile> result;
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        if (matches(profile, filter)) {
            result.push_back(profile);
        }
    }

    std::sort(result.begin(), result.end(), [&](const Profile& left,
                                                const Profile& right) {
        int order = 0;
        switch (sort_by) {
            case SortBy::id:
                order = compare_text(left.id, right.id);
                break;
            case SortBy::title:
                order = compare_text(left.title, right.title);
                break;
            case SortBy::artist:
                order = compare_text(left.artist, right.artist);
                break;
            case SortBy::duration:
                if (left.duration_ms != right.duration_ms) {
                    order = left.duration_ms < right.duration_ms ? -1 : 1;
                }
                break;
            case SortBy::bpm: {
                const double left_bpm = minimum_bpm(left);
                const double right_bpm = minimum_bpm(right);
                if (left_bpm != right_bpm) {
                    order = left_bpm < right_bpm ? -1 : 1;
                }
                break;
            }
        }
        if (order == 0) {
            return compare_text(left.id, right.id) < 0;
        }
        return descending ? order > 0 : order < 0;
    });
    return result;
}

}  // namespace lumen::beatdata
