#include "lumen/paldata/paldata.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::paldata {
namespace {

constexpr std::string_view kHeader = "LUMEN-PALDATA/1";

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
}

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool safe_encoded_char(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
           c == '~';
}

char hex_digit(unsigned int value) {
    constexpr char digits[] = "0123456789ABCDEF";
    return digits[value & 0x0Fu];
}

int hex_value(char c) {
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

std::optional<std::uint32_t> parse_hex(std::string_view value) {
    if (value.empty() || value.size() > 8) {
        return std::nullopt;
    }
    std::uint32_t result = 0;
    for (const char c : value) {
        const int digit = hex_value(c);
        if (digit < 0) {
            return std::nullopt;
        }
        result = (result << 4u) | static_cast<std::uint32_t>(digit);
    }
    return result;
}

std::string hex_fixed(std::uint32_t value, unsigned int digits) {
    std::string result(digits, '0');
    for (unsigned int i = 0; i < digits; ++i) {
        const unsigned int shift = (digits - 1u - i) * 4u;
        result[i] = hex_digit(value >> shift);
    }
    return result;
}

std::uint32_t profile_checksum(std::uint8_t payload) {
    std::uint32_t hash = 2166136261u;
    constexpr std::string_view prefix = "LPF1";
    for (const char raw : prefix) {
        const auto byte = static_cast<std::uint8_t>(
            static_cast<unsigned char>(raw));
        hash = (hash ^ byte) * 16777619u;
    }
    hash = (hash ^ payload) * 16777619u;
    return hash;
}

bool valid_profile(Profile profile) {
    const bool valid_interpolation =
        profile.interpolation == Interpolation::Linear ||
        profile.interpolation == Interpolation::Step;
    const bool valid_space = profile.color_space == ColorSpace::SRgb ||
                             profile.color_space == ColorSpace::Linear;
    return valid_interpolation && valid_space;
}

bool valid_id(std::string_view value) {
    if (value.empty() || value.size() > 64) {
        return false;
    }
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        const bool allowed = (c >= 'A' && c <= 'Z') ||
                             (c >= 'a' && c <= 'z') ||
                             (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                             c == '.';
        if (!allowed) {
            return false;
        }
    }
    return true;
}

bool valid_text(std::string_view value, std::size_t max_size) {
    if (value.empty() || value.size() > max_size) {
        return false;
    }
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        if (c < 0x20u || c == 0x7Fu) {
            return false;
        }
    }
    return true;
}

std::string ascii_fold(std::string_view value) {
    std::string result(value);
    for (char& raw : result) {
        const auto c = static_cast<unsigned char>(raw);
        if (c >= 'A' && c <= 'Z') {
            raw = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

bool byte_less(std::string_view left, std::string_view right) {
    return std::lexicographical_compare(
        left.begin(), left.end(), right.begin(), right.end(),
        [](char a, char b) {
            return static_cast<unsigned char>(a) <
                   static_cast<unsigned char>(b);
        });
}

void canonicalize(Palette& palette) {
    std::sort(palette.tags.begin(), palette.tags.end(),
              [](const std::string& a, const std::string& b) {
                  const std::string folded_a = ascii_fold(a);
                  const std::string folded_b = ascii_fold(b);
                  if (folded_a != folded_b) {
                      return byte_less(folded_a, folded_b);
                  }
                  return byte_less(a, b);
              });
}

std::string percent_encode(std::string_view value) {
    std::string result;
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        if (safe_encoded_char(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex_digit(static_cast<unsigned int>(c >> 4u)));
            result.push_back(hex_digit(static_cast<unsigned int>(c)));
        }
    }
    return result;
}

std::optional<std::string> percent_decode(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == '%') {
            if (i + 2 >= value.size()) {
                return std::nullopt;
            }
            const int high = hex_value(value[i + 1]);
            const int low = hex_value(value[i + 2]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            const auto decoded = static_cast<unsigned char>((high << 4) | low);
            result.push_back(static_cast<char>(decoded));
            i += 2;
        } else {
            const auto byte = static_cast<unsigned char>(c);
            if (!safe_encoded_char(byte)) {
                return std::nullopt;
            }
            result.push_back(c);
        }
    }
    return result;
}

std::vector<std::string_view> split(std::string_view value, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = value.find(delimiter, start);
        if (end == std::string_view::npos) {
            fields.push_back(value.substr(start));
            break;
        }
        fields.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

std::optional<std::uint32_t> parse_decimal(std::string_view value) {
    if (value.empty()) {
        return std::nullopt;
    }
    std::uint32_t result = 0;
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto parsed = std::from_chars(begin, end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        return std::nullopt;
    }
    return result;
}

int compare(std::string_view a, std::string_view b) {
    if (a == b) {
        return 0;
    }
    return byte_less(a, b) ? -1 : 1;
}

int compare_palette(const Palette& a, const Palette& b, SortBy sort_by) {
    int result = 0;
    switch (sort_by) {
    case SortBy::Id:
        result = compare(a.id, b.id);
        break;
    case SortBy::Name: {
        const std::string folded_a = ascii_fold(a.name);
        const std::string folded_b = ascii_fold(b.name);
        result = compare(folded_a, folded_b);
        break;
    }
    case SortBy::StopCount:
        if (a.stops.size() < b.stops.size()) {
            result = -1;
        } else if (a.stops.size() > b.stops.size()) {
            result = 1;
        }
        break;
    }
    if (result == 0) {
        result = compare(a.id, b.id);
    }
    return result;
}

} // namespace

bool validate(const Palette& palette, std::string* error) {
    clear_error(error);
    if (!valid_id(palette.id)) {
        set_error(error, "invalid palette id");
        return false;
    }
    if (!valid_text(palette.name, 128)) {
        set_error(error, "invalid palette name");
        return false;
    }
    if (!valid_profile(palette.profile)) {
        set_error(error, "invalid profile");
        return false;
    }
    if (palette.tags.size() > 32) {
        set_error(error, "too many tags");
        return false;
    }
    std::set<std::string> unique_tags;
    for (const std::string& tag : palette.tags) {
        if (!valid_text(tag, 32)) {
            set_error(error, "invalid tag");
            return false;
        }
        if (!unique_tags.insert(ascii_fold(tag)).second) {
            set_error(error, "duplicate tag");
            return false;
        }
    }
    if (palette.stops.size() < 2 || palette.stops.size() > 256) {
        set_error(error, "palette must have 2..256 stops");
        return false;
    }
    if (palette.stops.front().position != 0 ||
        palette.stops.back().position != 10000) {
        set_error(error, "stops must include positions 0 and 10000");
        return false;
    }
    for (std::size_t i = 1; i < palette.stops.size(); ++i) {
        if (palette.stops[i - 1].position >= palette.stops[i].position) {
            set_error(error, "stop positions must increase strictly");
            return false;
        }
    }
    return true;
}

std::optional<std::string> encode_profile(Profile profile) {
    if (!valid_profile(profile)) {
        return std::nullopt;
    }
    std::uint8_t payload =
        static_cast<std::uint8_t>(profile.interpolation) |
        static_cast<std::uint8_t>(
            static_cast<std::uint8_t>(profile.color_space) << 1u);
    if (profile.cyclic) {
        payload = static_cast<std::uint8_t>(payload | 0x04u);
    }
    std::string result = "LPF1-";
    result += hex_fixed(payload, 2);
    result.push_back('-');
    result += hex_fixed(profile_checksum(payload), 8);
    return result;
}

std::optional<Profile> decode_profile(std::string_view encoded) {
    if (encoded.size() != 16 || encoded.substr(0, 5) != "LPF1-" ||
        encoded[7] != '-') {
        return std::nullopt;
    }
    const auto payload_value = parse_hex(encoded.substr(5, 2));
    const auto checksum = parse_hex(encoded.substr(8, 8));
    if (!payload_value.has_value() || !checksum.has_value() ||
        *payload_value > 0xFFu) {
        return std::nullopt;
    }
    const auto payload = static_cast<std::uint8_t>(*payload_value);
    if ((payload & 0xF8u) != 0u || *checksum != profile_checksum(payload)) {
        return std::nullopt;
    }
    Profile profile;
    profile.interpolation =
        static_cast<Interpolation>(static_cast<std::uint8_t>(payload & 0x01u));
    profile.color_space = static_cast<ColorSpace>(
        static_cast<std::uint8_t>((payload >> 1u) & 0x01u));
    profile.cyclic = (payload & 0x04u) != 0u;
    return profile;
}

std::vector<Preset> built_in_presets() {
    const Profile linear{Interpolation::Linear, ColorSpace::SRgb, false};
    const Profile step{Interpolation::Step, ColorSpace::SRgb, false};
    std::vector<Preset> result;
    result.push_back(Preset{
        "ember",
        "Ember",
        Palette{"preset-ember",
                "Ember",
                {"fire", "warm"},
                {{0, 0x18091CFFu}, {4200, 0xD64132FFu}, {10000, 0xFFD36BFFu},
                 },
                linear}});
    result.push_back(Preset{
        "ocean",
        "Ocean",
        Palette{"preset-ocean",
                "Ocean",
                {"blue", "cool"},
                {{0, 0x061B3AFFu}, {5000, 0x087EACFFu}, {10000, 0x9AE8D2FFu},
                 },
                linear}});
    result.push_back(Preset{
        "signal",
        "Signal",
        Palette{"preset-signal",
                "Signal",
                {"graphic", "step"},
                {{0, 0x202020FFu}, {5000, 0xF2D12CFFu}, {10000, 0xE54444FFu},
                 },
                step}});
    return result;
}

std::optional<Palette> instantiate_preset(std::string_view key,
                                          std::string id) {
    const std::vector<Preset> presets = built_in_presets();
    const auto found = std::find_if(
        presets.begin(), presets.end(),
        [key](const Preset& preset) { return preset.key == key; });
    if (found == presets.end()) {
        return std::nullopt;
    }
    Palette result = found->palette;
    result.id = std::move(id);
    if (!validate(result)) {
        return std::nullopt;
    }
    canonicalize(result);
    return result;
}

std::optional<std::string> export_palettes(
    const std::vector<Palette>& palettes, std::string* error) {
    clear_error(error);
    std::vector<Palette> sorted = palettes;
    for (Palette& palette : sorted) {
        canonicalize(palette);
        if (!validate(palette, error)) {
            return std::nullopt;
        }
    }
    std::sort(sorted.begin(), sorted.end(),
              [](const Palette& a, const Palette& b) {
                  return byte_less(a.id, b.id);
              });
    for (std::size_t i = 1; i < sorted.size(); ++i) {
        if (sorted[i - 1].id == sorted[i].id) {
            set_error(error, "duplicate palette id");
            return std::nullopt;
        }
    }

    std::string result(kHeader);
    result.push_back('\n');
    for (const Palette& palette : sorted) {
        const auto profile = encode_profile(palette.profile);
        if (!profile.has_value()) {
            set_error(error, "invalid profile");
            return std::nullopt;
        }
        result += "P\t" + percent_encode(palette.id) + "\t" +
                  percent_encode(palette.name) + "\t" + *profile + "\n";
        for (const std::string& tag : palette.tags) {
            result += "T\t" + percent_encode(tag) + "\n";
        }
        for (const Stop& stop : palette.stops) {
            result += "S\t" + std::to_string(stop.position) + "\t" +
                      hex_fixed(stop.rgba, 8) + "\n";
        }
        result += "E\n";
    }
    return result;
}

std::optional<std::string> export_palette(const Palette& palette,
                                          std::string* error) {
    return export_palettes(std::vector<Palette>{palette}, error);
}

std::optional<std::vector<Palette>> import_palettes(std::string_view data,
                                                    std::string* error) {
    clear_error(error);
    const std::size_t first_end = data.find('\n');
    const std::string_view header =
        first_end == std::string_view::npos ? data : data.substr(0, first_end);
    if (header != kHeader) {
        set_error(error, "invalid palette data header");
        return std::nullopt;
    }

    std::vector<Palette> result;
    std::set<std::string> ids;
    std::optional<Palette> current;
    bool seen_stop = false;
    std::size_t position = first_end == std::string_view::npos
                               ? data.size()
                               : first_end + 1;
    while (position < data.size()) {
        const std::size_t end = data.find('\n', position);
        const std::string_view line =
            end == std::string_view::npos
                ? data.substr(position)
                : data.substr(position, end - position);
        position = end == std::string_view::npos ? data.size() : end + 1;
        const std::vector<std::string_view> fields = split(line, '\t');
        if (fields.empty() || fields[0].empty()) {
            set_error(error, "empty record");
            return std::nullopt;
        }

        if (fields[0] == "P") {
            if (current.has_value() || fields.size() != 4) {
                set_error(error, "invalid palette record");
                return std::nullopt;
            }
            const auto id = percent_decode(fields[1]);
            const auto name = percent_decode(fields[2]);
            const auto profile = decode_profile(fields[3]);
            if (!id.has_value() || !name.has_value() || !profile.has_value()) {
                set_error(error, "invalid palette field");
                return std::nullopt;
            }
            current = Palette{*id, *name, {}, {}, *profile};
            seen_stop = false;
        } else if (fields[0] == "T") {
            if (!current.has_value() || fields.size() != 2 || seen_stop) {
                set_error(error, "invalid tag record");
                return std::nullopt;
            }
            const auto tag = percent_decode(fields[1]);
            if (!tag.has_value()) {
                set_error(error, "invalid encoded tag");
                return std::nullopt;
            }
            current->tags.push_back(*tag);
        } else if (fields[0] == "S") {
            if (!current.has_value() || fields.size() != 3) {
                set_error(error, "invalid stop record");
                return std::nullopt;
            }
            const auto position_value = parse_decimal(fields[1]);
            const auto rgba = parse_hex(fields[2]);
            if (!position_value.has_value() || *position_value > 10000u ||
                fields[2].size() != 8 || !rgba.has_value()) {
                set_error(error, "invalid stop value");
                return std::nullopt;
            }
            current->stops.push_back(Stop{
                static_cast<std::uint16_t>(*position_value), *rgba});
            seen_stop = true;
        } else if (fields[0] == "E") {
            if (!current.has_value() || fields.size() != 1) {
                set_error(error, "invalid end record");
                return std::nullopt;
            }
            canonicalize(*current);
            if (!validate(*current, error)) {
                return std::nullopt;
            }
            if (!ids.insert(current->id).second) {
                set_error(error, "duplicate palette id");
                return std::nullopt;
            }
            result.push_back(std::move(*current));
            current.reset();
        } else {
            set_error(error, "unknown record");
            return std::nullopt;
        }
    }
    if (current.has_value()) {
        set_error(error, "unterminated palette");
        return std::nullopt;
    }
    std::sort(result.begin(), result.end(),
              [](const Palette& a, const Palette& b) {
                  return byte_less(a.id, b.id);
              });
    return result;
}

std::optional<Palette> import_palette(std::string_view data,
                                      std::string* error) {
    auto palettes = import_palettes(data, error);
    if (!palettes.has_value()) {
        return std::nullopt;
    }
    if (palettes->size() != 1) {
        set_error(error, "expected exactly one palette");
        return std::nullopt;
    }
    clear_error(error);
    return std::move(palettes->front());
}

bool Registry::insert(Palette palette, std::string* error) {
    clear_error(error);
    canonicalize(palette);
    if (!validate(palette, error)) {
        return false;
    }
    const auto inserted =
        items_.emplace(palette.id, std::move(palette)).second;
    if (!inserted) {
        set_error(error, "palette id already exists");
    }
    return inserted;
}

bool Registry::replace(Palette palette, std::string* error) {
    clear_error(error);
    canonicalize(palette);
    if (!validate(palette, error)) {
        return false;
    }
    const auto found = items_.find(palette.id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    found->second = std::move(palette);
    return true;
}

bool Registry::erase(std::string_view id, std::string* error) {
    clear_error(error);
    const auto found = items_.find(std::string(id));
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    items_.erase(found);
    return true;
}

std::optional<Palette> Registry::get(std::string_view id) const {
    const auto found = items_.find(std::string(id));
    if (found == items_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<Palette> Registry::all() const {
    std::vector<Palette> result;
    result.reserve(items_.size());
    for (const auto& entry : items_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<Palette> Registry::search(const Filter& filter) const {
    const std::string query = ascii_fold(filter.text);
    const std::vector<std::string> wanted_tags = [&filter] {
        std::vector<std::string> values;
        values.reserve(filter.tags.size());
        for (const std::string& tag : filter.tags) {
            values.push_back(ascii_fold(tag));
        }
        return values;
    }();

    std::vector<Palette> result;
    for (const auto& entry : items_) {
        const Palette& palette = entry.second;
        bool matches = query.empty() ||
                       ascii_fold(palette.id).find(query) != std::string::npos ||
                       ascii_fold(palette.name).find(query) != std::string::npos;
        if (matches && !query.empty()) {
            for (const std::string& tag : palette.tags) {
                if (ascii_fold(tag).find(query) != std::string::npos) {
                    matches = true;
                    break;
                }
            }
            if (!matches) {
                continue;
            }
        }
        for (const std::string& wanted : wanted_tags) {
            const bool found = std::any_of(
                palette.tags.begin(), palette.tags.end(),
                [&wanted](const std::string& tag) {
                    return ascii_fold(tag) == wanted;
                });
            if (!found) {
                matches = false;
                break;
            }
        }
        if (matches) {
            result.push_back(palette);
        }
    }

    std::sort(result.begin(), result.end(),
              [&filter](const Palette& a, const Palette& b) {
                  const int order = compare_palette(a, b, filter.sort_by);
                  return filter.descending ? order > 0 : order < 0;
              });
    return result;
}

bool Registry::import_data(std::string_view data, std::string* error) {
    clear_error(error);
    auto palettes = import_palettes(data, error);
    if (!palettes.has_value()) {
        return false;
    }
    auto candidate = items_;
    for (Palette& palette : *palettes) {
        const auto inserted =
            candidate.emplace(palette.id, std::move(palette)).second;
        if (!inserted) {
            set_error(error, "palette id already exists");
            return false;
        }
    }
    items_.swap(candidate);
    return true;
}

std::optional<std::string> Registry::export_data(std::string* error) const {
    return export_palettes(all(), error);
}

} // namespace lumen::paldata
