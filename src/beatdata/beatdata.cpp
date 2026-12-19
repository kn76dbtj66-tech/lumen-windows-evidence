#include "lumen/beatdata/beatdata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>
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
    if (filter.favorites_only && !profile.favorite) return false;
    if (filter.locked_only && !profile.locked) return false;
    if (!filter.tags_any.empty()) {
        const bool any = std::any_of(
            filter.tags_any.begin(), filter.tags_any.end(),
            [&](const std::string& wanted) {
                return std::any_of(profile.tags.begin(), profile.tags.end(),
                    [&](const std::string& tag) {
                        return compare_text(tag, wanted) == 0; }); });
        if (!any) return false;
    }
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
    const auto existing = profiles_.find(id);
    if (existing != profiles_.end() && existing->second.locked &&
        !(existing->second == profile)) {
        set_error(error, "profile is locked");
        return false;
    }
    if (existing == profiles_.end()) order_.push_back(id);
    profiles_.insert_or_assign(id, std::move(profile));
    set_error(error, {});
    return true;
}

bool Catalog::erase_profile(std::string_view id) {
    const auto found = profiles_.find(id);
    if (found == profiles_.end() || found->second.locked) return false;
    profiles_.erase(found);
    order_.erase(std::remove(order_.begin(), order_.end(),
                             std::string(id)), order_.end());
    return true;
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
    preset_order_.push_back(id);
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
    if (profile_it->second.locked) {
        set_error(error, "profile is locked");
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
    for (const auto& id : preset_order_) {
        const auto found = presets_.find(id);
        if (found != presets_.end()) result.push_back(found->second);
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

    std::unordered_map<std::string, std::size_t> registry_index;
    for (std::size_t i = 0; i < order_.size(); ++i)
        registry_index[order_[i]] = i;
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
            case SortBy::registry: {
                const std::size_t li = registry_index.count(left.id)
                    ? registry_index[left.id] : order_.size();
                const std::size_t ri = registry_index.count(right.id)
                    ? registry_index[right.id] : order_.size();
                if (li != ri) order = li < ri ? -1 : 1;
                break;
            }
            case SortBy::favorite:
                if (left.favorite != right.favorite)
                    order = left.favorite ? -1 : 1;
                break;
        }
        if (order == 0) {
            return compare_text(left.id, right.id) < 0;
        }
        return descending ? order > 0 : order < 0;
    });
    return result;
}


// ---- Depth (S22.91) -------------------------------------------------
namespace {
bool valid_preset_values(const BeatGridPreset& preset, std::string* error) {
    if (preset.id.empty() || preset.name.empty()) {
        set_error(error, "preset id and name must not be empty");
        return false;
    }
    if (!valid_grid_values(preset.bpm, preset.beats_per_bar,
                           preset.confidence)) {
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
    return true;
}
std::string csv_cell(std::string_view v) {
    std::string out = "\"";
    for (char c : v) { if (c == '"') out += "\"\""; else out.push_back(c); }
    return out + "\"";
}
std::string join_tags(const std::vector<std::string>& tags,
                      std::string_view sep) {
    std::string out;
    for (const auto& t : tags) {
        if (!out.empty()) out += sep;
        out += t;
    }
    return out;
}
bool move_in_order(std::vector<std::string>& order, std::string_view id,
                   std::size_t new_index, std::string* error) {
    const auto it = std::find(order.begin(), order.end(), std::string(id));
    if (it == order.end()) { set_error(error, "not found"); return false; }
    if (new_index >= order.size()) {
        set_error(error, "registry index out of range"); return false;
    }
    std::string value = *it;
    order.erase(it);
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(new_index),
                 std::move(value));
    set_error(error, {});
    return true;
}
}  // namespace

std::vector<Profile> Catalog::profiles() const {
    std::vector<Profile> out;
    out.reserve(order_.size());
    for (const auto& id : order_) {
        const auto f = profiles_.find(id);
        if (f != profiles_.end()) out.push_back(f->second);
    }
    return out;
}
const BeatGridPreset* Catalog::find_preset(std::string_view id) const {
    const auto f = presets_.find(id);
    return f == presets_.end() ? nullptr : &f->second;
}
std::vector<std::string> Catalog::registry_order() const { return order_; }
std::vector<std::string> Catalog::preset_order() const {
    return preset_order_;
}

bool Catalog::set_locked(std::string_view id, bool value,
                         std::string* error) {
    auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    f->second.locked = value;
    set_error(error, {});
    return true;
}
bool Catalog::set_favorite(std::string_view id, bool value,
                           std::string* error) {
    auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (f->second.locked) { set_error(error, "profile is locked"); return false; }
    f->second.favorite = value;
    set_error(error, {});
    return true;
}
bool Catalog::set_note(std::string_view id, std::string note,
                       std::string* error) {
    auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (f->second.locked) { set_error(error, "profile is locked"); return false; }
    f->second.notes = std::move(note);
    set_error(error, {});
    return true;
}
bool Catalog::set_tags(std::string_view id, std::vector<std::string> tags,
                       std::string* error) {
    auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (f->second.locked) { set_error(error, "profile is locked"); return false; }
    Profile candidate = f->second;
    candidate.tags = std::move(tags);
    if (!validate(candidate, error)) return false;
    f->second = std::move(candidate);
    set_error(error, {});
    return true;
}
bool Catalog::move_profile(std::string_view id, std::size_t new_index,
                           std::string* error) {
    const auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (f->second.locked) { set_error(error, "profile is locked"); return false; }
    return move_in_order(order_, id, new_index, error);
}
bool Catalog::rename_profile(std::string_view id, std::string new_id,
                             std::string* error) {
    auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (f->second.locked) { set_error(error, "profile is locked"); return false; }
    if (new_id.empty()) { set_error(error, "profile id must not be empty"); return false; }
    if (new_id != id && profiles_.count(new_id)) {
        set_error(error, "profile id already exists"); return false;
    }
    Profile moved = f->second;
    moved.id = new_id;
    profiles_.erase(f);
    for (auto& entry : order_) if (entry == id) entry = new_id;
    profiles_.emplace(new_id, std::move(moved));
    set_error(error, {});
    return true;
}
bool Catalog::duplicate_profile(std::string_view id, std::string new_id,
                                std::string* error) {
    const auto f = profiles_.find(id);
    if (f == profiles_.end()) { set_error(error, "profile not found"); return false; }
    if (f->second.locked) { set_error(error, "profile is locked"); return false; }
    if (new_id.empty() || profiles_.count(new_id)) {
        set_error(error, "duplicate profile id must be new and non-empty");
        return false;
    }
    Profile copy = f->second;
    copy.id = new_id;
    copy.locked = false;  // copy is editable
    if (!validate(copy, error)) return false;
    const auto at = std::find(order_.begin(), order_.end(), std::string(id));
    order_.insert(at + 1, new_id);
    profiles_.emplace(new_id, std::move(copy));
    set_error(error, {});
    return true;
}
bool Catalog::upsert_preset(BeatGridPreset preset, std::string* error) {
    if (!valid_preset_values(preset, error)) return false;
    const auto f = presets_.find(preset.id);
    if (f != presets_.end() && f->second.locked && !(f->second == preset)) {
        set_error(error, "preset is locked"); return false;
    }
    if (f == presets_.end()) preset_order_.push_back(preset.id);
    presets_.insert_or_assign(preset.id, std::move(preset));
    set_error(error, {});
    return true;
}
bool Catalog::erase_preset(std::string_view id, std::string* error) {
    const auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (f->second.locked) { set_error(error, "preset is locked"); return false; }
    presets_.erase(f);
    preset_order_.erase(std::remove(preset_order_.begin(),
        preset_order_.end(), std::string(id)), preset_order_.end());
    set_error(error, {});
    return true;
}
bool Catalog::set_preset_locked(std::string_view id, bool value,
                                std::string* error) {
    auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    f->second.locked = value;
    set_error(error, {});
    return true;
}
bool Catalog::set_preset_favorite(std::string_view id, bool value,
                                  std::string* error) {
    auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (f->second.locked) { set_error(error, "preset is locked"); return false; }
    f->second.favorite = value;
    set_error(error, {});
    return true;
}
bool Catalog::set_preset_note(std::string_view id, std::string note,
                              std::string* error) {
    auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (f->second.locked) { set_error(error, "preset is locked"); return false; }
    f->second.note = std::move(note);
    set_error(error, {});
    return true;
}
bool Catalog::move_preset(std::string_view id, std::size_t new_index,
                          std::string* error) {
    const auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (f->second.locked) { set_error(error, "preset is locked"); return false; }
    return move_in_order(preset_order_, id, new_index, error);
}
bool Catalog::rename_preset(std::string_view id, std::string new_name,
                            std::string* error) {
    auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (f->second.locked) { set_error(error, "preset is locked"); return false; }
    if (new_name.empty()) { set_error(error, "preset name must not be empty"); return false; }
    f->second.name = std::move(new_name);
    set_error(error, {});
    return true;
}
bool Catalog::duplicate_preset(std::string_view id, std::string new_id,
                               std::string* error) {
    const auto f = presets_.find(id);
    if (f == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (f->second.locked) { set_error(error, "preset is locked"); return false; }
    if (new_id.empty() || presets_.count(new_id)) {
        set_error(error, "duplicate preset id must be new and non-empty");
        return false;
    }
    BeatGridPreset copy = f->second;
    copy.id = new_id;
    copy.locked = false;
    const auto at = std::find(preset_order_.begin(), preset_order_.end(),
                              std::string(id));
    preset_order_.insert(at + 1, new_id);
    presets_.emplace(new_id, std::move(copy));
    set_error(error, {});
    return true;
}
bool Catalog::add_preset_from_grid(std::string preset_id, std::string name,
                                   std::string_view profile_id,
                                   std::string_view grid_id,
                                   std::string* error) {
    const Profile* profile = find_profile(profile_id);
    if (profile == nullptr) { set_error(error, "profile not found"); return false; }
    for (const auto& grid : profile->grids) {
        if (grid.id == grid_id) {
            BeatGridPreset preset;
            preset.id = std::move(preset_id);
            preset.name = std::move(name);
            preset.bpm = grid.bpm;
            preset.beats_per_bar = grid.beats_per_bar;
            preset.offset_ms = grid.offset_ms;
            preset.confidence = grid.confidence;
            preset.tags = profile->tags;
            return add_preset(std::move(preset), error);
        }
    }
    set_error(error, "grid not found");
    return false;
}

BatchResult Catalog::batch_profiles(const std::vector<std::string>& ids,
                                    std::string_view op,
                                    std::string_view value_text,
                                    int value_int, std::string* error) {
    BatchResult result;
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-title" || op == "favorite" ||
        op == "lock" || op == "shift-offset-ms";
    if (!known) { set_error(error, "unknown batch op"); return result; }
    if ((op == "add-tag" || op == "remove-tag" ||
         op == "prefix-title") && value_text.empty()) {
        set_error(error, "batch value must not be empty"); return result;
    }
    result.valid = true;
    std::set<std::string> seen;
    for (const auto& id : ids) {
        if (!seen.insert(id).second) { ++result.skipped; continue; }
        auto f = profiles_.find(id);
        if (f == profiles_.end()) { ++result.missing; continue; }
        Profile& profile = f->second;
        if (op == "lock") {
            if (profile.locked) { ++result.skipped; continue; }
            profile.locked = true; ++result.changed; continue;
        }
        if (profile.locked) { ++result.locked; continue; }
        if (op == "delete") {
            profiles_.erase(f);
            order_.erase(std::remove(order_.begin(), order_.end(), id),
                         order_.end());
            ++result.changed;
        } else if (op == "add-tag") {
            if (std::find(profile.tags.begin(), profile.tags.end(),
                          value_text) != profile.tags.end()) {
                ++result.skipped;
            } else {
                profile.tags.emplace_back(value_text);
                ++result.changed;
            }
        } else if (op == "remove-tag") {
            const auto at = std::find(profile.tags.begin(),
                                      profile.tags.end(), value_text);
            if (at == profile.tags.end()) ++result.skipped;
            else { profile.tags.erase(at); ++result.changed; }
        } else if (op == "prefix-title") {
            profile.title = std::string(value_text) + profile.title;
            ++result.changed;
        } else if (op == "favorite") {
            if (profile.favorite) ++result.skipped;
            else { profile.favorite = true; ++result.changed; }
        } else if (op == "shift-offset-ms") {
            if (profile.grids.empty()) { ++result.skipped; continue; }
            bool overflow = false;
            for (const auto& grid : profile.grids) {
                const auto next = grid.offset_ms +
                    static_cast<std::int64_t>(value_int);
                if ((value_int > 0 && next < grid.offset_ms) ||
                    (value_int < 0 && next > grid.offset_ms))
                    overflow = true;
            }
            if (overflow) { ++result.skipped; continue; }
            for (auto& grid : profile.grids)
                grid.offset_ms += static_cast<std::int64_t>(value_int);
            ++result.changed;
        }
    }
    set_error(error, {});
    return result;
}

BeatStats Catalog::stats() const {
    BeatStats out;
    out.profiles = profiles_.size();
    out.presets = presets_.size();
    std::map<std::string, std::size_t> title_artist;
    for (const auto& id : order_) {
        const Profile& p = profiles_.at(id);
        title_artist[lowercase_ascii(p.title) + "|" +
                     lowercase_ascii(p.artist)]++;
    }
    for (const auto& id : order_) {
        const Profile& p = profiles_.at(id);
        out.grids += p.grids.size();
        if (p.locked) ++out.locked;
        if (p.favorite) ++out.favorites;
        if (p.tags.empty())
            out.diagnostics.push_back(p.id + ": untagged");
        if (p.grids.empty())
            out.diagnostics.push_back(p.id + ": no-grid");
        if (title_artist[lowercase_ascii(p.title) + "|" +
                         lowercase_ascii(p.artist)] > 1)
            out.diagnostics.push_back(p.id + ": duplicate-title-artist");
        for (const auto& grid : p.grids) {
            if (grid.confidence < 0.5)
                out.diagnostics.push_back(p.id + "/" + grid.id +
                                          ": low-confidence");
            if (grid.beat_markers_ms.empty())
                out.diagnostics.push_back(p.id + "/" + grid.id +
                                          ": no-markers");
        }
    }
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t Catalog::favorite_tag_hits(
        const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        if (!profile.favorite) continue;
        const bool any = std::any_of(tags.begin(), tags.end(),
            [&](const std::string& wanted) {
                return std::any_of(profile.tags.begin(), profile.tags.end(),
                    [&](const std::string& tag) {
                        return compare_text(tag, wanted) == 0; }); });
        if (any) ++hits;
    }
    return hits;
}
std::optional<std::string> Catalog::report(int format,
                                           std::string* error) const {
    if (format < 0 || format > 2) {
        set_error(error, "report format out of range");
        return std::nullopt;
    }
    const BeatStats st = stats();
    std::string out;
    if (format == 1) {
        out = "id,title,artist,duration_ms,grids,bpm_min,tags,locked,"
              "favorite,notes\n";
        for (const auto& p : profiles()) {
            out += csv_cell(p.id) + "," + csv_cell(p.title) + "," +
                   csv_cell(p.artist) + "," +
                   std::to_string(p.duration_ms) + "," +
                   std::to_string(p.grids.size()) + "," +
                   number_to_string(minimum_bpm(p)) + "," +
                   csv_cell(join_tags(p.tags, ";")) + "," +
                   (p.locked ? "1" : "0") + "," +
                   (p.favorite ? "1" : "0") + "," + csv_cell(p.notes) +
                   "\n";
        }
    } else if (format == 2) {
        out = "# Beatdata report (registry data only, no audio device, "
              "TX OFF)\n\nProfiles " + std::to_string(st.profiles) +
              " · grids " + std::to_string(st.grids) + " · presets " +
              std::to_string(st.presets) + " · locked " +
              std::to_string(st.locked) + " · favorites " +
              std::to_string(st.favorites) + " · issues " +
              std::to_string(st.issue_count) + "\n\n"
              "| id | title | artist | duration_ms | grids | bpm_min | "
              "tags |\n|---|---|---|---|---|---|---|\n";
        for (const auto& p : profiles()) {
            out += "| " + p.id + " | " + p.title + " | " + p.artist +
                   " | " + std::to_string(p.duration_ms) + " | " +
                   std::to_string(p.grids.size()) + " | " +
                   number_to_string(minimum_bpm(p)) + " | " +
                   join_tags(p.tags, ", ") + " |\n";
        }
    } else {
        out = "Beatdata report (registry data only, no audio device, "
              "no playback, TX OFF)\nprofiles=" +
              std::to_string(st.profiles) + " grids=" +
              std::to_string(st.grids) + " presets=" +
              std::to_string(st.presets) + " locked=" +
              std::to_string(st.locked) + " favorites=" +
              std::to_string(st.favorites) + " issues=" +
              std::to_string(st.issue_count) + "\n";
        for (const auto& p : profiles()) {
            out += p.id + " | " + p.title + " | " + p.artist + " | " +
                   std::to_string(p.duration_ms) + "ms | grids " +
                   std::to_string(p.grids.size()) + " | bpm_min " +
                   number_to_string(minimum_bpm(p)) + " | tags " +
                   join_tags(p.tags, ",") +
                   (p.locked ? " | locked" : "") +
                   (p.favorite ? " | favorite" : "") + "\n";
        }
        for (const auto& d : st.diagnostics) out += "issue: " + d + "\n";
    }
    set_error(error, {});
    return out;
}

std::string Catalog::export_catalog() const {
    std::string out = "LUMEN_BEATDATA/2\nS|noAudioDevice=1|txOff=1\n";
    for (const auto& p : profiles()) {
        out += "P|" + escape_text(p.id) + "|" + escape_text(p.title) +
               "|" + escape_text(p.artist) + "|" +
               std::to_string(p.duration_ms) + "|" +
               escape_text(p.notes) + "|" + (p.locked ? "1" : "0") +
               "|" + (p.favorite ? "1" : "0") + "\n";
        for (const auto& g : p.grids) {
            out += "G|" + escape_text(p.id) + "|" + escape_text(g.id) +
                   "|" + number_to_string(g.bpm) + "|" +
                   std::to_string(g.beats_per_bar) + "|" +
                   std::to_string(g.offset_ms) + "|" +
                   number_to_string(g.confidence) + "|";
            for (std::size_t i = 0; i < g.beat_markers_ms.size(); ++i) {
                if (i) out.push_back(',');
                out += std::to_string(g.beat_markers_ms[i]);
            }
            out += "\n";
        }
        for (const auto& tag : p.tags)
            out += "T|" + escape_text(p.id) + "|" + escape_text(tag) + "\n";
    }
    for (const auto& preset : presets()) {
        out += "R|" + escape_text(preset.id) + "|" +
               escape_text(preset.name) + "|" +
               number_to_string(preset.bpm) + "|" +
               std::to_string(preset.beats_per_bar) + "|" +
               std::to_string(preset.offset_ms) + "|" +
               number_to_string(preset.confidence) + "|" +
               (preset.locked ? "1" : "0") + "|" +
               (preset.favorite ? "1" : "0") + "|" +
               escape_text(preset.note) + "\n";
        for (const auto& tag : preset.tags)
            out += "RT|" + escape_text(preset.id) + "|" +
                   escape_text(tag) + "\n";
    }
    for (const auto& id : order_) out += "O|" + escape_text(id) + "\n";
    for (const auto& id : preset_order_)
        out += "OP|" + escape_text(id) + "\n";
    return out;
}

namespace {
bool parse_catalog_v2(std::string_view text, Catalog& output,
                      std::string* error) {
    Catalog candidate;
    std::vector<std::string> order;
    std::vector<std::string> preset_order;
    std::map<std::string, Profile, std::less<>> parsed_profiles;
    std::vector<std::string> parsed_profile_order;
    std::map<std::string, BeatGridPreset, std::less<>> parsed_presets;
    std::vector<std::string> parsed_preset_order;
    bool header = false;
    bool safety = false;
    std::size_t pos = 0;
    auto fail = [&](std::string_view message) {
        set_error(error, message);
        return false;
    };
    while (pos < text.size()) {
        const std::size_t end = text.find('\n', pos);
        const std::string_view line = end == std::string_view::npos
            ? text.substr(pos) : text.substr(pos, end - pos);
        pos = end == std::string_view::npos ? text.size() : end + 1;
        if (!header) {
            if (line != "LUMEN_BEATDATA/2")
                return fail("unsupported beatdata catalog header");
            header = true;
            continue;
        }
        if (!safety) {
            if (line != "S|noAudioDevice=1|txOff=1")
                return fail("beatdata safety row refused: "
                            "noAudioDevice/txOff must be true");
            safety = true;
            continue;
        }
        if (line.empty()) return fail("empty beatdata catalog record");
        const auto f = split(line, '|');
        if (f[0] == "P") {
            if (f.size() != 8) return fail("invalid profile record");
            Profile p;
            if (!unescape_text(f[1], p.id) ||
                !unescape_text(f[2], p.title) ||
                !unescape_text(f[3], p.artist) ||
                !parse_integer(f[4], p.duration_ms) ||
                !unescape_text(f[5], p.notes) ||
                (f[6] != "0" && f[6] != "1") ||
                (f[7] != "0" && f[7] != "1"))
                return fail("invalid profile field");
            p.locked = f[6] == "1";
            p.favorite = f[7] == "1";
            if (parsed_profiles.count(p.id))
                return fail("duplicate profile id in catalog");
            parsed_profile_order.push_back(p.id);
            parsed_profiles.emplace(p.id, std::move(p));
        } else if (f[0] == "G") {
            if (f.size() != 8) return fail("invalid grid record");
            std::string profile_id;
            BeatGrid grid;
            if (!unescape_text(f[1], profile_id) ||
                !unescape_text(f[2], grid.id) ||
                !parse_double(f[3], grid.bpm) ||
                !parse_integer(f[4], grid.beats_per_bar) ||
                !parse_integer(f[5], grid.offset_ms) ||
                !parse_double(f[6], grid.confidence) ||
                !parse_markers(f[7], grid.beat_markers_ms))
                return fail("invalid grid field");
            const auto existing = parsed_profiles.find(profile_id);
            if (existing == parsed_profiles.end())
                return fail("grid for missing profile");
            existing->second.grids.push_back(std::move(grid));
        } else if (f[0] == "T") {
            if (f.size() != 3) return fail("invalid tag record");
            std::string profile_id, tag;
            if (!unescape_text(f[1], profile_id) ||
                !unescape_text(f[2], tag))
                return fail("invalid tag field");
            const auto existing = parsed_profiles.find(profile_id);
            if (existing == parsed_profiles.end())
                return fail("tag for missing profile");
            existing->second.tags.push_back(std::move(tag));
        } else if (f[0] == "R") {
            if (f.size() != 10) return fail("invalid preset record");
            BeatGridPreset preset;
            if (!unescape_text(f[1], preset.id) ||
                !unescape_text(f[2], preset.name) ||
                !parse_double(f[3], preset.bpm) ||
                !parse_integer(f[4], preset.beats_per_bar) ||
                !parse_integer(f[5], preset.offset_ms) ||
                !parse_double(f[6], preset.confidence) ||
                (f[7] != "0" && f[7] != "1") ||
                (f[8] != "0" && f[8] != "1") ||
                !unescape_text(f[9], preset.note))
                return fail("invalid preset field");
            preset.locked = f[7] == "1";
            preset.favorite = f[8] == "1";
            if (parsed_presets.count(preset.id))
                return fail("duplicate preset id in catalog");
            parsed_preset_order.push_back(preset.id);
            parsed_presets.emplace(preset.id, std::move(preset));
        } else if (f[0] == "RT") {
            if (f.size() != 3) return fail("invalid preset tag record");
            std::string preset_id, tag;
            if (!unescape_text(f[1], preset_id) ||
                !unescape_text(f[2], tag))
                return fail("invalid preset tag field");
            const auto existing = parsed_presets.find(preset_id);
            if (existing == parsed_presets.end())
                return fail("tag for missing preset");
            existing->second.tags.push_back(std::move(tag));
        } else if (f[0] == "O" || f[0] == "OP") {
            if (f.size() != 2) return fail("invalid order record");
            std::string id;
            if (!unescape_text(f[1], id)) return fail("invalid order id");
            (f[0] == "O" ? order : preset_order).push_back(std::move(id));
        } else {
            return fail("unknown beatdata catalog record");
        }
    }
    if (!header || !safety)
        return fail("beatdata catalog header/safety required");
    auto apply_order = [&](const std::vector<std::string>& wanted,
                           bool presets_flag) {
        if (wanted.empty()) return true;
        const std::vector<std::string> current = presets_flag
            ? candidate.preset_order() : candidate.registry_order();
        if (wanted == current) return true;
        if (wanted.size() != current.size()) return false;
        std::set<std::string> a(wanted.begin(), wanted.end());
        std::set<std::string> b(current.begin(), current.end());
        if (a != b || a.size() != wanted.size()) return false;
        // Reorder via moves (locked entries: temporarily unlock).
        for (std::size_t i = 0; i < wanted.size(); ++i) {
            const bool locked = presets_flag
                ? candidate.find_preset(wanted[i])->locked
                : candidate.find_profile(wanted[i])->locked;
            if (locked) {
                if (presets_flag)
                    candidate.set_preset_locked(wanted[i], false);
                else
                    candidate.set_locked(wanted[i], false);
            }
            const bool ok = presets_flag
                ? candidate.move_preset(wanted[i], i)
                : candidate.move_profile(wanted[i], i);
            if (locked) {
                if (presets_flag)
                    candidate.set_preset_locked(wanted[i], true);
                else
                    candidate.set_locked(wanted[i], true);
            }
            if (!ok) return false;
        }
        return true;
    };
    for (const auto& id : parsed_profile_order) {
        Profile profile = parsed_profiles.at(id);
        const bool locked = profile.locked;
        profile.locked = false;
        if (!candidate.upsert_profile(profile, error)) return false;
        if (locked) candidate.set_locked(id, true);
    }
    for (const auto& id : parsed_preset_order) {
        BeatGridPreset preset = parsed_presets.at(id);
        const bool locked = preset.locked;
        preset.locked = false;
        if (!candidate.add_preset(preset, error)) return false;
        if (locked) candidate.set_preset_locked(id, true);
    }
    if (!apply_order(order, false) || !apply_order(preset_order, true))
        return fail("beatdata catalog order is not a permutation");
    output = std::move(candidate);
    set_error(error, {});
    return true;
}
}  // namespace

bool Catalog::import_catalog(std::string_view text, std::string* error) {
    Catalog candidate;
    if (!parse_catalog_v2(text, candidate, error)) return false;
    *this = std::move(candidate);
    set_error(error, {});
    return true;
}

bool Catalog::import_policy(std::string_view text, ImportPolicy policy,
                            ImportResult* result, std::string* error) {
    ImportResult out;
    Catalog incoming;
    if (text.rfind("LUMEN_BEATDATA/2", 0) == 0) {
        if (!parse_catalog_v2(text, incoming, error)) {
            if (result) *result = out;
            return false;
        }
    } else {
        Profile profile;
        if (!decode_profile(text, profile, error)) {
            if (result) *result = out;
            return false;
        }
        if (!incoming.upsert_profile(std::move(profile), error)) {
            if (result) *result = out;
            return false;
        }
    }
    Catalog candidate = *this;
    auto free_id = [&](const std::string& base, bool preset_flag) {
        std::string id = base + "-copy";
        for (int n = 2;
             preset_flag ? candidate.find_preset(id) != nullptr
                         : candidate.find_profile(id) != nullptr;
             ++n)
            id = base + "-copy" + std::to_string(n);
        return id;
    };
    for (const auto& profile : incoming.profiles()) {
        const Profile* existing = candidate.find_profile(profile.id);
        if (!existing) {
            Profile next = profile;
            const bool locked = next.locked;
            next.locked = false;
            if (!candidate.upsert_profile(next, error)) {
                if (result) *result = out;
                return false;
            }
            if (locked) candidate.set_locked(profile.id, true);
            ++out.added;
        } else if (policy == ImportPolicy::Reject) {
            set_error(error, "import conflict: profile id exists: " +
                             profile.id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (*existing == profile || existing->locked) {
                ++out.skipped; continue;
            }
            Profile next = profile;
            const bool locked = next.locked;
            next.locked = false;
            if (!candidate.upsert_profile(next, error)) {
                if (result) *result = out;
                return false;
            }
            if (locked) candidate.set_locked(profile.id, true);
            ++out.replaced;
        } else {  // RenameIncoming
            Profile next = profile;
            next.id = free_id(profile.id, false);
            const bool locked = next.locked;
            next.locked = false;
            const std::string new_id = next.id;
            if (!candidate.upsert_profile(next, error)) {
                if (result) *result = out;
                return false;
            }
            if (locked) candidate.set_locked(new_id, true);
            ++out.renamed;
        }
    }
    for (const auto& preset : incoming.presets()) {
        const BeatGridPreset* existing = candidate.find_preset(preset.id);
        if (!existing) {
            BeatGridPreset next = preset;
            const bool locked = next.locked;
            next.locked = false;
            if (!candidate.add_preset(next, error)) {
                if (result) *result = out;
                return false;
            }
            if (locked) candidate.set_preset_locked(preset.id, true);
            ++out.added;
        } else if (policy == ImportPolicy::Reject) {
            set_error(error, "import conflict: preset id exists: " +
                             preset.id);
            if (result) *result = out;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (*existing == preset || existing->locked) {
                ++out.skipped; continue;
            }
            BeatGridPreset next = preset;
            const bool locked = next.locked;
            next.locked = false;
            if (!candidate.upsert_preset(next, error)) {
                if (result) *result = out;
                return false;
            }
            if (locked) candidate.set_preset_locked(preset.id, true);
            ++out.replaced;
        } else {
            BeatGridPreset next = preset;
            next.id = free_id(preset.id, true);
            const bool locked = next.locked;
            next.locked = false;
            const std::string new_id = next.id;
            if (!candidate.add_preset(next, error)) {
                if (result) *result = out;
                return false;
            }
            if (locked) candidate.set_preset_locked(new_id, true);
            ++out.renamed;
        }
    }
    *this = std::move(candidate);
    out.valid = true;
    if (result) *result = out;
    set_error(error, {});
    return true;
}

// ---- AI hooks (deterministic, registry data only) -------------------
std::string profile_signature(const Profile& profile) {
    std::vector<std::string> tags = profile.tags;
    std::sort(tags.begin(), tags.end());
    return lowercase_ascii(profile.title) + "|" +
           lowercase_ascii(profile.artist) + "|" +
           number_to_string(minimum_bpm(profile)) + "|" +
           join_tags(tags, ",");
}
namespace {
void fill_markers(Profile& profile) {
    if (profile.grids.empty()) return;
    BeatGrid& grid = profile.grids.front();
    grid.beat_markers_ms.clear();
    const double interval = 60000.0 / grid.bpm;
    for (int i = 0; i < 8; ++i) {
        const auto marker = static_cast<std::int64_t>(
            std::llround(interval * i)) + grid.offset_ms;
        if (marker < 0 ||
            (profile.duration_ms != 0 &&
             static_cast<std::uint64_t>(marker) > profile.duration_ms))
            break;
        if (!grid.beat_markers_ms.empty() &&
            marker <= grid.beat_markers_ms.back())
            continue;
        grid.beat_markers_ms.push_back(marker);
    }
}
}  // namespace
ProfileProposal propose_profile(const Catalog& catalog,
                                const ProfileRequest& request,
                                const TeachFeedback& teach) {
    struct Purpose { const char* key; const char* title; double bpm;
                     std::uint32_t beats; double confidence;
                     std::uint64_t duration; };
    static constexpr Purpose purposes[] = {
        {"warmup", "Warmup Grid (AI)", 100.0, 4, 0.80, 240000},
        {"opening", "Opening Grid (AI)", 120.0, 4, 0.85, 210000},
        {"peak", "Peak Grid (AI)", 140.0, 4, 0.90, 180000},
        {"break", "Break Grid (AI)", 90.0, 4, 0.80, 200000},
        {"finale", "Finale Grid (AI)", 128.0, 4, 0.90, 220000},
        {"encore", "Encore Grid (AI)", 132.0, 4, 0.88, 190000},
        {"custom", "Custom Grid (AI)", 120.0, 4, 0.75, 200000},
    };
    const std::string wanted = lowercase_ascii(request.purpose);
    const Purpose* chosen = &purposes[6];
    bool recognized = false;
    for (const auto& purpose : purposes) {
        if (wanted == purpose.key) {
            chosen = &purpose;
            recognized = true;
            break;
        }
    }
    ProfileProposal proposal;
    Profile& profile = proposal.profile;
    profile.title = chosen->title;
    profile.artist = "AI proposal (registry data)";
    profile.duration_ms = chosen->duration;
    profile.favorite = request.favorite;
    profile.notes = "AI proposal: no audio analysed, no playback";
    profile.tags.push_back(chosen->key);
    for (const auto& tag : request.tags) {
        if (!tag.empty() &&
            std::find(profile.tags.begin(), profile.tags.end(), tag) ==
                profile.tags.end())
            profile.tags.push_back(tag);
    }
    BeatGrid grid;
    grid.id = "grid-ai";
    grid.bpm = chosen->bpm;
    grid.beats_per_bar = chosen->beats;
    grid.offset_ms = 0;
    grid.confidence = chosen->confidence;
    profile.grids.push_back(grid);
    fill_markers(profile);
    // Teach: rejected signature excluded, variant shifts +2 BPM.
    int shifts = 0;
    while (std::find(teach.rejected_signatures.begin(),
                     teach.rejected_signatures.end(),
                     profile_signature(profile)) !=
               teach.rejected_signatures.end() && shifts < 10) {
        profile.grids.front().bpm += 2.0;
        fill_markers(profile);
        ++shifts;
    }
    std::string id = std::string("ai-") + chosen->key;
    if (catalog.find_profile(id)) {
        for (int n = 2;; ++n) {
            const std::string next = id + "-" + std::to_string(n);
            if (!catalog.find_profile(next)) { id = next; break; }
        }
    }
    profile.id = id;
    const int purpose_score = recognized
        ? (std::string(chosen->key) == "custom" ? 35 : 50) : 25;
    const std::size_t fav_hits = catalog.favorite_tag_hits(request.tags);
    const int tag_score = static_cast<int>(
        std::min<std::size_t>(fav_hits * 10, 30));
    double nearest = 1e9;
    for (const auto& existing : catalog.profiles())
        for (const auto& g : existing.grids)
            nearest = std::min(nearest,
                std::fabs(g.bpm - profile.grids.front().bpm));
    const int slot_score = nearest > 5.0 ? 20 : (nearest > 2.0 ? 10 : 0);
    proposal.score = std::min(100, purpose_score + tag_score + slot_score);
    proposal.valid = validate(profile);
    proposal.rationale =
        std::string("purpose ") + chosen->key + " -> " +
        number_to_string(profile.grids.front().bpm) + " BPM " +
        std::to_string(chosen->beats) + "/bar" +
        (shifts ? " (teach-rejected signature excluded, +" +
                  std::to_string(shifts * 2) + " BPM variant)" : "");
    proposal.explain =
        "inputs purpose=" + request.purpose + " tags=" +
        join_tags(request.tags, ",") + " favorite=" +
        (request.favorite ? "1" : "0") + "; score=" +
        std::to_string(proposal.score) + " (purpose " +
        std::to_string(purpose_score) + " + favorite-tag " +
        std::to_string(tag_score) + " + free-bpm-slot " +
        std::to_string(slot_score) + "); teach accepted=" +
        std::to_string(teach.accepted) + " rejected=" +
        std::to_string(teach.rejected) + " edited=" +
        std::to_string(teach.edited) +
        "; envelope: registry data only, no audio device/file read, "
        "no playback, output blocked, TX OFF";
    return proposal;
}
std::string preview_profile(const Catalog& catalog,
                            const Profile& profile) {
    std::string error;
    if (!validate(profile, &error))
        return "preview: invalid profile (" + error +
               "); output blocked, TX OFF";
    if (const Profile* existing = catalog.find_profile(profile.id)) {
        return std::string("preview: duplicate profile id ") + profile.id +
               (existing->locked ? " (existing is locked)" : "") +
               "; apply would be refused; output blocked, TX OFF";
    }
    for (const auto& existing : catalog.profiles()) {
        if (compare_text(existing.title, profile.title) == 0 &&
            compare_text(existing.artist, profile.artist) == 0)
            return "preview: same title/artist as " + existing.id +
                   "; apply inserts a distinct registry profile; "
                   "output blocked, TX OFF";
    }
    return "preview: ok, validated insert of " + profile.id + " (" +
           number_to_string(minimum_bpm(profile)) +
           " BPM); registry data only, no audio device, output "
           "blocked, TX OFF";
}

}  // namespace lumen::beatdata
