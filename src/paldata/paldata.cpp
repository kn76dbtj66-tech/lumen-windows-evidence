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

constexpr std::string_view kHeader = "LUMEN-PALDATA/2";
constexpr std::string_view kHeaderV1 = "LUMEN-PALDATA/1";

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

char fold_char(char raw) {
    const auto c = static_cast<unsigned char>(raw);
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : raw;
}
// Allocation-free case-insensitive contains/equal/compare (perf).
bool contains_ci(std::string_view hay, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > hay.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        std::size_t j = 0;
        while (j < needle.size() &&
               fold_char(hay[i + j]) == fold_char(needle[j])) ++j;
        if (j == needle.size()) return true;
    }
    return false;
}
bool equal_ci(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (fold_char(a[i]) != fold_char(b[i])) return false;
    return true;
}
int compare_ci(std::string_view a, std::string_view b) {
    const std::size_t n = std::min(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i) {
        const auto ca = static_cast<unsigned char>(fold_char(a[i]));
        const auto cb = static_cast<unsigned char>(fold_char(b[i]));
        if (ca != cb) return ca < cb ? -1 : 1;
    }
    if (a.size() == b.size()) return 0;
    return a.size() < b.size() ? -1 : 1;
}
int compare_palette(const Palette& a, const Palette& b, SortBy sort_by) {
    int result = 0;
    switch (sort_by) {
    case SortBy::Id: result = compare(a.id, b.id); break;
    case SortBy::Name: result = compare_ci(a.name, b.name); break;
    case SortBy::StopCount:
        result = a.stops.size() < b.stops.size() ? -1
                 : a.stops.size() > b.stops.size() ? 1 : 0;
        break;
    case SortBy::Registry: result = 0; break;  // order applied by caller
    case SortBy::Favorite:
        result = (a.favorite == b.favorite) ? compare_ci(a.name, b.name)
                 : (a.favorite ? -1 : 1);
        break;
    }
    if (result == 0 && sort_by != SortBy::Registry)
        result = compare(a.id, b.id);
    return result;
}
std::string csv_field(std::string_view v) {
    if (v.find_first_of(",\"\n") == std::string_view::npos)
        return std::string(v);
    std::string out = "\"";
    for (char c : v) { if (c == '"') out += "\"\""; else out += c; }
    return out + "\"";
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
    if (palette.note.size() > 256 ||
        (!palette.note.empty() && !valid_text(palette.note, 256))) {
        set_error(error, "invalid note");
        return false;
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

namespace {
std::optional<std::string> export_ordered(
    const std::vector<Palette>& palettes, bool sort_by_id,
    std::string* error) {
    clear_error(error);
    std::vector<Palette> sorted = palettes;
    for (Palette& palette : sorted) {
        canonicalize(palette);
        if (!validate(palette, error)) {
            return std::nullopt;
        }
    }
    if (sort_by_id)
        std::sort(sorted.begin(), sorted.end(),
                  [](const Palette& a, const Palette& b) {
                      return byte_less(a.id, b.id);
                  });
    {
        std::set<std::string> seen;
        for (const Palette& palette : sorted)
            if (!seen.insert(palette.id).second) {
                set_error(error, "duplicate palette id");
                return std::nullopt;
            }
    }

    std::string result(kHeader);
    result.reserve(sorted.size() * 160 + 32);
    result.push_back('\n');
    for (const Palette& palette : sorted) {
        const auto profile = encode_profile(palette.profile);
        if (!profile.has_value()) {
            set_error(error, "invalid profile");
            return std::nullopt;
        }
        result += "P\t" + percent_encode(palette.id) + "\t" +
                  percent_encode(palette.name) + "\t" + *profile + "\n";
        result += "M\t" + std::string(palette.locked ? "1" : "0") +
                  "\t" + (palette.favorite ? "1" : "0") + "\t" +
                  percent_encode(palette.note) + "\n";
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
} // namespace

std::optional<std::string> export_palettes(
    const std::vector<Palette>& palettes, std::string* error) {
    return export_ordered(palettes, true, error);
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
    if (header != kHeader && header != kHeaderV1) {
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
        } else if (fields[0] == "M") {
            if (!current.has_value() || fields.size() != 4 || seen_stop ||
                (fields[1] != "0" && fields[1] != "1") ||
                (fields[2] != "0" && fields[2] != "1")) {
                set_error(error, "invalid meta record");
                return std::nullopt;
            }
            const auto note = percent_decode(fields[3]);
            if (!note.has_value()) {
                set_error(error, "invalid encoded note");
                return std::nullopt;
            }
            current->locked = fields[1] == "1";
            current->favorite = fields[2] == "1";
            current->note = *note;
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
    return result;  // file order = registry order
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
    if (!validate(palette, error)) return false;
    const std::string id = palette.id;
    if (!items_.emplace(id, std::move(palette)).second) {
        set_error(error, "palette id already exists");
        return false;
    }
    order_.push_back(id);
    return true;
}

bool Registry::replace(Palette palette, std::string* error) {
    clear_error(error);
    canonicalize(palette);
    if (!validate(palette, error)) return false;
    const auto found = items_.find(palette.id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "palette locked: edit refused (" + palette.id + ")");
        return false;
    }
    // Editor replace carries no meta: preserve favorite/note.
    palette.favorite = found->second.favorite;
    if (palette.note.empty()) palette.note = found->second.note;
    found->second = std::move(palette);
    return true;
}

bool Registry::erase(std::string_view id, std::string* error) {
    clear_error(error);
    const auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "palette locked: remove refused (" +
                             std::string(id) + ")");
        return false;
    }
    items_.erase(found);
    order_.erase(std::remove(order_.begin(), order_.end(),
                             std::string(id)), order_.end());
    return true;
}

std::optional<Palette> Registry::get(std::string_view id) const {
    const auto found = items_.find(id);
    if (found == items_.end()) return std::nullopt;
    return found->second;
}

std::vector<Palette> Registry::all() const {
    std::vector<Palette> result;
    result.reserve(order_.size());
    for (const std::string& id : order_) {
        const auto found = items_.find(id);
        if (found != items_.end()) result.push_back(found->second);
    }
    return result;
}

std::vector<Palette> Registry::search(const Filter& filter) const {
    std::vector<Palette> result;
    result.reserve(order_.size());
    for (const std::string& id : order_) {
        const auto found_it = items_.find(id);
        if (found_it == items_.end()) continue;
        const Palette& palette = found_it->second;
        if (filter.favorites_only && !palette.favorite) continue;
        if (filter.locked_only && !palette.locked) continue;
        bool matches = filter.text.empty() ||
            contains_ci(palette.id, filter.text) ||
            contains_ci(palette.name, filter.text) ||
            contains_ci(palette.note, filter.text);
        if (!matches) {
            for (const std::string& tag : palette.tags)
                if (contains_ci(tag, filter.text)) { matches = true; break; }
        }
        if (!matches) continue;
        for (const std::string& wanted : filter.tags) {
            const bool found = std::any_of(
                palette.tags.begin(), palette.tags.end(),
                [&wanted](const std::string& tag) {
                    return equal_ci(tag, wanted);
                });
            if (!found) { matches = false; break; }
        }
        if (matches) result.push_back(palette);
    }
    if (filter.sort_by == SortBy::Registry) {
        if (filter.descending)
            std::reverse(result.begin(), result.end());
        return result;
    }
    std::stable_sort(result.begin(), result.end(),
              [&filter](const Palette& a, const Palette& b) {
                  const int order = compare_palette(a, b, filter.sort_by);
                  return filter.descending ? order > 0 : order < 0;
              });
    return result;
}

bool Registry::import_data(std::string_view data, std::string* error) {
    return import_data_policy(data, ImportPolicy::Reject, nullptr, error);
}

bool Registry::import_data_policy(std::string_view data,
                                  ImportPolicy policy,
                                  ImportResult* result,
                                  std::string* error) {
    clear_error(error);
    ImportResult counts{};
    auto palettes = import_palettes(data, error);
    if (!palettes.has_value()) {
        if (result) *result = counts;
        return false;
    }
    // Stage on a copy: any refusal leaves the registry untouched.
    Registry staged = *this;
    for (Palette& palette : *palettes) {
        const auto existing = staged.items_.find(palette.id);
        if (existing == staged.items_.end()) {
            std::string err;
            if (!staged.insert(palette, &err)) {
                set_error(error, err);
                if (result) *result = counts;
                return false;
            }
            ++counts.added;
            continue;
        }
        switch (policy) {
        case ImportPolicy::Reject:
            set_error(error, "palette id already exists: " + palette.id);
            if (result) *result = counts;
            return false;
        case ImportPolicy::SkipExisting:
            ++counts.skipped;
            break;
        case ImportPolicy::ReplaceUnlocked:
            if (existing->second.locked) { ++counts.skipped; break; }
            existing->second = palette;
            ++counts.replaced;
            break;
        case ImportPolicy::RenameIncoming: {
            std::string base = palette.id;
            int suffix = 2;
            do {
                palette.id = base + "-" + std::to_string(suffix++);
            } while (staged.items_.count(palette.id) &&
                     palette.id.size() <= 64);
            std::string err;
            if (!staged.insert(palette, &err)) {
                set_error(error, err);
                if (result) *result = counts;
                return false;
            }
            ++counts.added;
            ++counts.renamed;
            break;
        }
        }
    }
    counts.valid = true;
    *this = std::move(staged);
    if (result) *result = counts;
    return true;
}

std::optional<std::string> Registry::export_data(std::string* error) const {
    return export_ordered(all(), false, error);
}

bool Registry::set_locked(std::string_view id, bool value,
                          std::string* error) {
    clear_error(error);
    auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    found->second.locked = value;
    return true;
}

bool Registry::set_favorite(std::string_view id, bool value,
                            std::string* error) {
    clear_error(error);
    auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    found->second.favorite = value;
    return true;
}

bool Registry::set_note(std::string_view id, std::string note,
                        std::string* error) {
    clear_error(error);
    auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "palette locked: note refused (" +
                             std::string(id) + ")");
        return false;
    }
    Palette candidate = found->second;
    candidate.note = std::move(note);
    if (!validate(candidate, error)) return false;
    found->second = std::move(candidate);
    return true;
}

bool Registry::move(std::string_view id, std::size_t new_index,
                    std::string* error) {
    clear_error(error);
    const auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "palette locked: move refused (" +
                             std::string(id) + ")");
        return false;
    }
    const auto at = std::find(order_.begin(), order_.end(), std::string(id));
    if (at == order_.end()) {
        set_error(error, "palette not in registry order");
        return false;
    }
    const std::string value = *at;
    order_.erase(at);
    new_index = std::min(new_index, order_.size());
    order_.insert(order_.begin() +
                      static_cast<std::ptrdiff_t>(new_index), value);
    return true;
}

bool Registry::rename_id(std::string_view id, std::string new_id,
                         std::string* error) {
    clear_error(error);
    auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "palette locked: rename refused (" +
                             std::string(id) + ")");
        return false;
    }
    if (items_.count(new_id)) {
        set_error(error, "palette id already exists: " + new_id);
        return false;
    }
    Palette palette = found->second;
    palette.id = new_id;
    if (!validate(palette, error)) return false;
    items_.erase(found);
    items_.emplace(new_id, palette);
    for (std::string& entry : order_)
        if (entry == id) entry = new_id;
    return true;
}

std::optional<Palette> Registry::duplicate(std::string_view id,
                                           std::string new_id,
                                           std::string* error) const {
    clear_error(error);
    const auto found = items_.find(id);
    if (found == items_.end()) {
        set_error(error, "palette id does not exist");
        return std::nullopt;
    }
    if (items_.count(new_id)) {
        set_error(error, "palette id already exists: " + new_id);
        return std::nullopt;
    }
    Palette copy = found->second;
    copy.id = std::move(new_id);
    copy.locked = false;  // copy is editable even from a locked source
    if (copy.name.size() <= 120) copy.name += " (copy)";
    if (!validate(copy, error)) return std::nullopt;
    return copy;
}

BatchResult Registry::batch(const std::vector<std::string>& ids,
                            std::string_view op,
                            std::string_view value_text, int value_int,
                            std::string* error) {
    clear_error(error);
    BatchResult result{};
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-name" ||
        op == "favorite" || op == "lock";
    if (!known) {
        set_error(error, "batch op sconosciuta: " + std::string(op));
        return result;
    }
    if ((op == "add-tag" || op == "remove-tag" ||
         op == "prefix-name") && value_text.empty()) {
        set_error(error, "batch value vuoto per " + std::string(op));
        return result;
    }
    result.valid = true;
    for (const std::string& id : ids) {
        auto found = items_.find(id);
        if (found == items_.end()) { ++result.missing; continue; }
        Palette& palette = found->second;
        const bool unlock = op == "lock" && value_int == 0;
        if (palette.locked && !unlock) { ++result.locked; continue; }
        if (op == "delete") {
            items_.erase(found);
            order_.erase(std::remove(order_.begin(), order_.end(), id),
                         order_.end());
            ++result.changed;
        } else if (op == "add-tag") {
            const bool has = std::any_of(
                palette.tags.begin(), palette.tags.end(),
                [&](const std::string& t) { return equal_ci(t, value_text); });
            if (has || palette.tags.size() >= 32) { ++result.skipped; continue; }
            palette.tags.emplace_back(value_text);
            canonicalize(palette);
            if (!validate(palette)) {
                palette.tags.erase(std::remove_if(
                    palette.tags.begin(), palette.tags.end(),
                    [&](const std::string& t) {
                        return equal_ci(t, value_text);
                    }), palette.tags.end());
                ++result.skipped;
                continue;
            }
            ++result.changed;
        } else if (op == "remove-tag") {
            const std::size_t before = palette.tags.size();
            palette.tags.erase(std::remove_if(
                palette.tags.begin(), palette.tags.end(),
                [&](const std::string& t) { return equal_ci(t, value_text); }),
                palette.tags.end());
            if (palette.tags.size() == before) ++result.skipped;
            else ++result.changed;
        } else if (op == "prefix-name") {
            Palette candidate = palette;
            candidate.name = std::string(value_text) + candidate.name;
            if (!validate(candidate)) { ++result.skipped; continue; }
            palette = std::move(candidate);
            ++result.changed;
        } else if (op == "favorite") {
            palette.favorite = value_int != 0;
            ++result.changed;
        } else if (op == "lock") {
            palette.locked = value_int != 0;
            ++result.changed;
        }
    }
    return result;
}

std::size_t Registry::favorite_tag_hits(
    const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& [id, palette] : items_) {
        (void)id;
        if (!palette.favorite) continue;
        for (const std::string& tag : tags)
            for (const std::string& have : palette.tags)
                if (equal_ci(tag, have)) ++hits;
    }
    return hits;
}

PaletteStats Registry::stats() const {
    PaletteStats stats{};
    stats.palettes = items_.size();
    std::map<std::string, std::size_t> names;
    for (const Palette& palette : all()) {
        stats.stops += palette.stops.size();
        if (palette.locked) ++stats.locked;
        if (palette.favorite) ++stats.favorites;
        if (palette.profile.cyclic) ++stats.cyclic;
        if (palette.profile.interpolation == Interpolation::Step)
            ++stats.step;
        ++names[ascii_fold(palette.name)];
        if (palette.tags.empty())
            stats.diagnostics.push_back(palette.id + ": nessun tag");
        bool translucent = false;
        for (const Stop& stop : palette.stops)
            if ((stop.rgba & 0xFFu) != 0xFFu) translucent = true;
        if (translucent)
            stats.diagnostics.push_back(palette.id +
                                        ": stop con alpha < FF");
        if (palette.profile.cyclic &&
            palette.stops.front().rgba != palette.stops.back().rgba)
            stats.diagnostics.push_back(
                palette.id + ": ciclica ma primo/ultimo stop diversi");
    }
    for (const auto& [name, count] : names)
        if (count > 1)
            stats.diagnostics.push_back("nome duplicato: " + name + " x" +
                                        std::to_string(count));
    if (stats.palettes > 0 && stats.favorites == 0)
        stats.diagnostics.push_back("nessuna palette preferita");
    stats.issue_count = stats.diagnostics.size();
    return stats;
}

std::optional<std::string> Registry::report(int format,
                                            std::string* error) const {
    clear_error(error);
    if (format < 0 || format > 2) {
        set_error(error, "report format non valido (0 testo, 1 CSV, 2 Markdown)");
        return std::nullopt;
    }
    const PaletteStats stats = this->stats();
    std::string out;
    auto stops_text = [](const Palette& p) {
        std::string text;
        for (std::size_t i = 0; i < p.stops.size(); ++i) {
            if (i) text += " ";
            text += std::to_string(p.stops[i].position) + ":#" +
                    hex_fixed(p.stops[i].rgba, 8);
        }
        return text;
    };
    auto tags_text = [](const Palette& p) {
        std::string text;
        for (std::size_t i = 0; i < p.tags.size(); ++i) {
            if (i) text += ";";
            text += p.tags[i];
        }
        return text;
    };
    if (format == 1) {
        out = "id,name,tags,stops,interpolation,colorSpace,cyclic,"
              "locked,favorite,note\n";
        for (const Palette& p : all()) {
            out += csv_field(p.id) + "," + csv_field(p.name) + "," +
                   csv_field(tags_text(p)) + "," +
                   csv_field(stops_text(p)) + "," +
                   (p.profile.interpolation == Interpolation::Step
                        ? "step" : "linear") + "," +
                   (p.profile.color_space == ColorSpace::Linear
                        ? "linear" : "sRGB") + "," +
                   (p.profile.cyclic ? "1" : "0") + "," +
                   (p.locked ? "1" : "0") + "," +
                   (p.favorite ? "1" : "0") + "," +
                   csv_field(p.note) + "\n";
        }
        return out;
    }
    if (format == 2) {
        out = "# Palette report (model only, TX OFF)\n\n"
              "| id | name | stops | tags | locked | favorite |\n"
              "|---|---|---:|---|---|---|\n";
        for (const Palette& p : all())
            out += "| " + p.id + " | " + p.name + " | " +
                   std::to_string(p.stops.size()) + " | " +
                   tags_text(p) + " | " + (p.locked ? "yes" : "no") +
                   " | " + (p.favorite ? "yes" : "no") + " |\n";
        out += "\nPalettes " + std::to_string(stats.palettes) +
               " · stops " + std::to_string(stats.stops) +
               " · issues " + std::to_string(stats.issue_count) + "\n";
        return out;
    }
    out = "Palette report (model only, palettes never drive fixtures, "
          "TX OFF)\n";
    for (const Palette& p : all()) {
        out += p.id + " · " + p.name + " · " +
               std::to_string(p.stops.size()) + " stops [" +
               stops_text(p) + "] tags [" + tags_text(p) + "]" +
               (p.locked ? " locked" : "") +
               (p.favorite ? " favorite" : "") +
               (p.note.empty() ? "" : " note: " + p.note) + "\n";
    }
    out += "Total " + std::to_string(stats.palettes) + " palettes, " +
           std::to_string(stats.stops) + " stops, " +
           std::to_string(stats.issue_count) + " issues\n";
    for (const std::string& issue : stats.diagnostics)
        out += "issue: " + issue + "\n";
    return out;
}

// --- TemplateRegistry ---------------------------------------------
bool TemplateRegistry::add(Template value, std::string* error) {
    clear_error(error);
    if (!valid_text(value.name, 64)) {
        set_error(error, "invalid template name");
        return false;
    }
    value.palette.locked = false;
    canonicalize(value.palette);
    if (!validate(value.palette, error)) return false;
    if (!templates_.emplace(value.name, std::move(value)).second) {
        set_error(error, "template already exists");
        return false;
    }
    return true;
}

const Template* TemplateRegistry::find(std::string_view name) const noexcept {
    const auto found = templates_.find(name);
    return found == templates_.end() ? nullptr : &found->second;
}

std::vector<Template> TemplateRegistry::templates() const {
    std::vector<Template> result;
    for (const auto& [name, value] : templates_) result.push_back(value);
    return result;
}

std::optional<Palette> TemplateRegistry::instantiate(
    std::string_view name, std::string id, std::string* error) const {
    clear_error(error);
    const Template* found = find(name);
    if (found == nullptr) {
        set_error(error, "template non trovato: " + std::string(name));
        return std::nullopt;
    }
    Palette palette = found->palette;
    palette.id = std::move(id);
    palette.locked = false;
    if (!validate(palette, error)) return std::nullopt;
    return palette;
}

bool TemplateRegistry::erase(std::string_view name, std::string* error) {
    clear_error(error);
    if (templates_.erase(std::string(name)) == 0) {
        set_error(error, "template non trovato: " + std::string(name));
        return false;
    }
    return true;
}

bool TemplateRegistry::rename(std::string_view name, std::string new_name,
                              std::string* error) {
    clear_error(error);
    auto found = templates_.find(name);
    if (found == templates_.end()) {
        set_error(error, "template non trovato: " + std::string(name));
        return false;
    }
    if (!valid_text(new_name, 64) || templates_.count(new_name)) {
        set_error(error, "nuovo nome template non valido o esistente");
        return false;
    }
    Template value = found->second;
    value.name = new_name;
    templates_.erase(found);
    templates_.emplace(new_name, std::move(value));
    return true;
}

// --- AI hooks -------------------------------------------------------
std::string palette_signature(const Palette& palette) {
    std::string signature;
    for (const Stop& stop : palette.stops)
        signature += hex_fixed(stop.rgba, 8) + ";";
    return signature;
}

namespace {
struct Anchor { std::uint32_t rgb; };
std::uint32_t lerp_rgb(std::uint32_t a, std::uint32_t b, double t) {
    std::uint32_t out = 0xFFu;
    for (int shift = 24; shift >= 8; shift -= 8) {
        const double ca = static_cast<double>((a >> shift) & 0xFFu);
        const double cb = static_cast<double>((b >> shift) & 0xFFu);
        const auto value = static_cast<std::uint32_t>(
            ca + (cb - ca) * t + 0.5);
        out |= (value & 0xFFu) << shift;
    }
    return out;
}
std::uint32_t rotate_rgb(std::uint32_t rgba, int variant) {
    if (variant % 3 == 0) return rgba;
    const std::uint32_t r = (rgba >> 24) & 0xFFu;
    const std::uint32_t g = (rgba >> 16) & 0xFFu;
    const std::uint32_t b = (rgba >> 8) & 0xFFu;
    if (variant % 3 == 1)
        return (g << 24) | (b << 16) | (r << 8) | 0xFFu;
    return (b << 24) | (r << 16) | (g << 8) | 0xFFu;
}
} // namespace

PaletteProposal propose_palette(const Registry& registry,
                                const PaletteRequest& request,
                                const TeachFeedback& teach) {
    PaletteProposal proposal{};
    const int stop_count = std::clamp(request.stop_count, 2, 8);
    const std::string mood = ascii_fold(request.mood);
    struct MoodDef {
        const char* key;
        std::vector<std::uint32_t> anchors;
    };
    const std::vector<MoodDef> moods = {
        {"warm", {0x1A0B2EFFu, 0xD95242FFu, 0xFFD36BFFu}},
        {"sunset", {0x241020FFu, 0xE54444FFu, 0xFFE080FFu}},
        {"ocean", {0x061B3AFFu, 0x087EACFFu, 0x9AE8D2FFu}},
        {"cool", {0x0B1026FFu, 0x2563EBFFu, 0x22D3EEFFu}},
        {"forest", {0x0A1F14FFu, 0x1F7A4DFFu, 0xCDE86BFFu}},
        {"neon", {0x12002EFFu, 0xFF2E88FFu, 0x22D3EEFFu}},
        {"mono", {0x111318FFu, 0x6B7280FFu, 0xF9FAFBFFu}},
    };
    const MoodDef* chosen = nullptr;
    for (const MoodDef& def : moods)
        if (mood.find(def.key) != std::string::npos) { chosen = &def; break; }
    const std::vector<std::uint32_t> fallback = {
        0x111318FFu, 0x6366F1FFu, 0x22D3EEFFu};
    const std::vector<std::uint32_t>& anchors =
        chosen ? chosen->anchors : fallback;
    const std::string mood_name = chosen ? chosen->key : "photon";

    // Variant shifts after teach rejects so a rejected gradient is
    // never re-proposed identically (signature excluded below).
    for (int variant = 0; variant < 6; ++variant) {
        Palette palette;
        palette.id = "ai-" + mood_name;
        palette.name = "AI " + mood_name;
        palette.tags = request.tags;
        if (palette.tags.empty()) palette.tags = {mood_name, "ai"};
        palette.profile = Profile{request.interpolation,
                                  ColorSpace::SRgb, request.cyclic};
        for (int i = 0; i < stop_count; ++i) {
            const double t = stop_count == 1 ? 0.0
                : static_cast<double>(i) / (stop_count - 1);
            const double scaled = t * static_cast<double>(anchors.size() - 1);
            const std::size_t seg = std::min<std::size_t>(
                static_cast<std::size_t>(scaled), anchors.size() - 2);
            const double local = scaled - static_cast<double>(seg);
            std::uint32_t rgba = lerp_rgb(anchors[seg], anchors[seg + 1],
                                          local);
            rgba = rotate_rgb(rgba, variant +
                static_cast<int>(teach.rejected));
            const auto pos = static_cast<std::uint16_t>(
                i * 10000 / (stop_count - 1));
            palette.stops.push_back(Stop{pos, rgba});
        }
        if (request.cyclic && palette.stops.size() > 1)
            palette.stops.back().rgba = palette.stops.front().rgba;
        canonicalize(palette);
        std::string error;
        if (!validate(palette, &error)) continue;
        const std::string signature = palette_signature(palette);
        if (std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(), signature) !=
            teach.rejected_signatures.end())
            continue;
        int score = chosen ? 60 : 35;
        const std::size_t tag_hits =
            registry.favorite_tag_hits(palette.tags);
        score += static_cast<int>(std::min<std::size_t>(tag_hits, 4)) * 5;
        score += stop_count >= 3 && stop_count <= 6 ? 10 : 0;
        score = std::min(score, 100);
        proposal.valid = true;
        proposal.palette = palette;
        proposal.score = score;
        proposal.rationale =
            "mood '" + (request.mood.empty() ? mood_name : request.mood) +
            "' -> gradiente " + mood_name + " " +
            std::to_string(stop_count) + " stop, score " +
            std::to_string(score);
        proposal.explain =
            "input mood=" + (request.mood.empty() ? std::string("(vuoto)")
                                                 : request.mood) +
            " tag=" + std::to_string(palette.tags.size()) +
            " stop=" + std::to_string(stop_count) +
            " ciclica=" + (request.cyclic ? "si" : "no") +
            "; verdetto: palette modello valida, score " +
            std::to_string(score) + " (mood " +
            (chosen ? "riconosciuto" : "fallback photon") +
            ", tag preferiti +" + std::to_string(tag_hits) +
            "); teach accept=" + std::to_string(teach.accepted) +
            " reject=" + std::to_string(teach.rejected) +
            " edit=" + std::to_string(teach.edited) +
            "; envelope: apply = insert core validato e annullabile, "
            "palette modello non pilota fixture, uscita fisica "
            "bloccata, TX OFF";
        return proposal;
    }
    proposal.rationale = "nessuna proposta: varianti rifiutate dal teach";
    proposal.explain = proposal.rationale +
        "; envelope: nessuna mutazione, uscita bloccata, TX OFF";
    return proposal;
}

std::string preview_palette(const Registry& registry,
                            const Palette& palette) {
    std::string error;
    if (!validate(palette, &error))
        return "preview: palette non valida (" + error +
               "), nessuna mutazione, TX OFF";
    if (registry.get(palette.id).has_value())
        return "preview: id gia presente (" + palette.id +
               "), apply rifiutato, nessuna mutazione, TX OFF";
    return "preview: palette " + palette.id + " valida (" +
           std::to_string(palette.stops.size()) +
           " stop), apply = insert annullabile, nessuna fixture "
           "pilotata, uscita bloccata, TX OFF";
}

} // namespace lumen::paldata
