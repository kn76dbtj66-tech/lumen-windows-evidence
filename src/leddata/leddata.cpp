#include "lumen/leddata/leddata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::leddata {
namespace {

void set_error(std::string* error, std::string_view message)
{
    if (error != nullptr) {
        error->assign(message);
    }
}

bool valid_text(std::string_view value, bool allow_empty)
{
    if (!allow_empty && value.empty()) {
        return false;
    }
    for (const char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        if (byte < 0x20U || byte == 0x7fU) {
            return false;
        }
    }
    return true;
}

bool is_unreserved(unsigned char byte)
{
    return (byte >= 'a' && byte <= 'z')
        || (byte >= 'A' && byte <= 'Z')
        || (byte >= '0' && byte <= '9')
        || byte == '-' || byte == '.' || byte == '_' || byte == '~';
}

std::string percent_encode(std::string_view value)
{
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        if (is_unreserved(byte)) {
            result.push_back(raw);
        } else {
            result.push_back('%');
            result.push_back(hex[byte >> 4U]);
            result.push_back(hex[byte & 0x0fU]);
        }
    }
    return result;
}

int hex_value(char ch)
{
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

bool percent_decode(std::string_view encoded, std::string& value)
{
    value.clear();
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] != '%') {
            const auto byte = static_cast<unsigned char>(encoded[i]);
            if (!is_unreserved(byte)) {
                return false;
            }
            value.push_back(encoded[i]);
            continue;
        }
        if (i + 2U >= encoded.size()) {
            return false;
        }
        const int high = hex_value(encoded[i + 1U]);
        const int low = hex_value(encoded[i + 2U]);
        if (high < 0 || low < 0) {
            return false;
        }
        const auto byte = static_cast<unsigned char>((high << 4) | low);
        value.push_back(static_cast<char>(byte));
        i += 2U;
    }
    return valid_text(value, true);
}

std::vector<std::string_view> split(std::string_view value, char delimiter)
{
    std::vector<std::string_view> fields;
    std::size_t start = 0U;
    while (true) {
        const std::size_t end = value.find(delimiter, start);
        if (end == std::string_view::npos) {
            fields.push_back(value.substr(start));
            break;
        }
        fields.push_back(value.substr(start, end - start));
        start = end + 1U;
    }
    return fields;
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& value)
{
    if (text.empty()) {
        return false;
    }
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

bool parse_double(std::string_view text, double& value)
{
    if (text.empty()) {
        return false;
    }
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value,
        std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == text.data() + text.size();
}

std::string format_double(double value)
{
    char buffer[64]{};
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), value, std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer, result.ptr);
}

bool decode_field(std::string_view field, std::string& value)
{
    if (!percent_decode(field, value)) {
        return false;
    }
    return true;
}

bool contains_ascii_case_insensitive(
    std::string_view haystack, std::string_view needle)
{
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > haystack.size()) {
        return false;
    }
    for (std::size_t start = 0U; start <= haystack.size() - needle.size(); ++start) {
        bool matches = true;
        for (std::size_t offset = 0U; offset < needle.size(); ++offset) {
            auto left = static_cast<unsigned char>(haystack[start + offset]);
            auto right = static_cast<unsigned char>(needle[offset]);
            if (left >= 'A' && left <= 'Z') {
                left = static_cast<unsigned char>(left + ('a' - 'A'));
            }
            if (right >= 'A' && right <= 'Z') {
                right = static_cast<unsigned char>(right + ('a' - 'A'));
            }
            if (left != right) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return true;
        }
    }
    return false;
}

int compare_text(std::string_view left, std::string_view right)
{
    if (left < right) {
        return -1;
    }
    if (right < left) {
        return 1;
    }
    return 0;
}

template <typename Value>
int compare_value(Value left, Value right)
{
    if (left < right) {
        return -1;
    }
    if (right < left) {
        return 1;
    }
    return 0;
}

int compare_walls(const Wall& left, const Wall& right, WallSort sort)
{
    switch (sort) {
    case WallSort::name:
        return compare_text(left.name, right.name);
    case WallSort::pixel_width:
        return compare_value(left.pixel_width, right.pixel_width);
    case WallSort::pixel_height:
        return compare_value(left.pixel_height, right.pixel_height);
    case WallSort::processor:
        return compare_text(left.processor, right.processor);
    case WallSort::id:
    default:
        return compare_text(left.id, right.id);
    }
}

} // namespace

bool validate(const Wall& wall, std::string* error)
{
    if (!valid_text(wall.id, false)) {
        set_error(error, "wall id must be non-empty printable text");
        return false;
    }
    if (!valid_text(wall.name, false)) {
        set_error(error, "wall name must be non-empty printable text");
        return false;
    }
    if (wall.pixel_width == 0U || wall.pixel_height == 0U) {
        set_error(error, "wall pixel dimensions must be positive");
        return false;
    }
    if (!std::isfinite(wall.width_mm) || wall.width_mm <= 0.0
        || !std::isfinite(wall.height_mm) || wall.height_mm <= 0.0) {
        set_error(error, "wall physical dimensions must be finite and positive");
        return false;
    }
    if (!valid_text(wall.processor, true)) {
        set_error(error, "wall processor must be printable text");
        return false;
    }
    set_error(error, "");
    return true;
}

bool validate(const Profile& profile, std::string* error)
{
    if (!valid_text(profile.id, false)) {
        set_error(error, "profile id must be non-empty printable text");
        return false;
    }
    if (!valid_text(profile.name, false)) {
        set_error(error, "profile name must be non-empty printable text");
        return false;
    }
    if (profile.refresh_hz == 0U || profile.refresh_hz > 1000U) {
        set_error(error, "refresh rate must be between 1 and 1000 Hz");
        return false;
    }
    if (profile.bit_depth != 8U && profile.bit_depth != 10U
        && profile.bit_depth != 12U && profile.bit_depth != 16U) {
        set_error(error, "bit depth must be 8, 10, 12, or 16");
        return false;
    }
    if (!std::isfinite(profile.brightness) || profile.brightness < 0.0
        || profile.brightness > 1.0) {
        set_error(error, "brightness must be finite and between 0 and 1");
        return false;
    }
    if (!valid_text(profile.color_space, false)) {
        set_error(error, "color space must be non-empty printable text");
        return false;
    }

    std::set<std::string, std::less<>> wall_ids;
    for (const Wall& wall : profile.walls) {
        if (!validate(wall, error)) {
            return false;
        }
        if (!wall_ids.insert(wall.id).second) {
            set_error(error, "profile contains duplicate wall ids");
            return false;
        }
    }
    set_error(error, "");
    return true;
}

std::optional<std::string> encode_profile(
    const Profile& profile, std::string* error)
{
    if (!validate(profile, error)) {
        return std::nullopt;
    }

    std::string encoded = "LUMEN_LED_PROFILE\t1\n";
    encoded += "profile\t";
    encoded += percent_encode(profile.id);
    encoded.push_back('\t');
    encoded += percent_encode(profile.name);
    encoded.push_back('\t');
    encoded += std::to_string(profile.refresh_hz);
    encoded.push_back('\t');
    encoded += std::to_string(static_cast<unsigned int>(profile.bit_depth));
    encoded.push_back('\t');
    encoded += format_double(profile.brightness);
    encoded.push_back('\t');
    encoded += percent_encode(profile.color_space);
    encoded.push_back('\n');

    std::vector<Wall> sorted_walls = profile.walls;
    std::sort(sorted_walls.begin(), sorted_walls.end(),
        [](const Wall& left, const Wall& right) {
            return left.id < right.id;
        });
    for (const Wall& wall : sorted_walls) {
        const std::string width = format_double(wall.width_mm);
        const std::string height = format_double(wall.height_mm);
        if (width.empty() || height.empty()) {
            set_error(error, "could not encode wall dimensions");
            return std::nullopt;
        }
        encoded += "wall\t";
        encoded += percent_encode(wall.id);
        encoded.push_back('\t');
        encoded += percent_encode(wall.name);
        encoded.push_back('\t');
        encoded += std::to_string(wall.pixel_width);
        encoded.push_back('\t');
        encoded += std::to_string(wall.pixel_height);
        encoded.push_back('\t');
        encoded += width;
        encoded.push_back('\t');
        encoded += height;
        encoded.push_back('\t');
        encoded += percent_encode(wall.processor);
        encoded.push_back('\n');
    }

    if (encoded.empty()) {
        set_error(error, "could not encode profile");
        return std::nullopt;
    }
    set_error(error, "");
    return encoded;
}

std::optional<Profile> decode_profile(
    std::string_view encoded, std::string* error)
{
    Profile profile;
    bool saw_header = false;
    bool saw_profile = false;
    std::size_t position = 0U;

    while (position < encoded.size()) {
        const std::size_t end = encoded.find('\n', position);
        std::string_view line = encoded.substr(
            position,
            end == std::string_view::npos ? encoded.size() - position
                                          : end - position);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1U);
        }

        if (!saw_header) {
            if (line != "LUMEN_LED_PROFILE\t1") {
                set_error(error, "invalid profile header or version");
                return std::nullopt;
            }
            saw_header = true;
        } else {
            const std::vector<std::string_view> fields = split(line, '\t');
            if (fields.empty()) {
                set_error(error, "empty profile record");
                return std::nullopt;
            }
            if (fields[0] == "profile") {
                if (saw_profile || fields.size() != 7U) {
                    set_error(error, "invalid or duplicate profile record");
                    return std::nullopt;
                }
                unsigned int bit_depth = 0U;
                if (!decode_field(fields[1], profile.id)
                    || !decode_field(fields[2], profile.name)
                    || !parse_integer(fields[3], profile.refresh_hz)
                    || !parse_integer(fields[4], bit_depth)
                    || bit_depth > 255U
                    || !parse_double(fields[5], profile.brightness)
                    || !decode_field(fields[6], profile.color_space)) {
                    set_error(error, "invalid profile field");
                    return std::nullopt;
                }
                profile.bit_depth = static_cast<std::uint8_t>(bit_depth);
                saw_profile = true;
            } else if (fields[0] == "wall") {
                if (!saw_profile || fields.size() != 8U) {
                    set_error(error, "invalid wall record");
                    return std::nullopt;
                }
                Wall wall;
                if (!decode_field(fields[1], wall.id)
                    || !decode_field(fields[2], wall.name)
                    || !parse_integer(fields[3], wall.pixel_width)
                    || !parse_integer(fields[4], wall.pixel_height)
                    || !parse_double(fields[5], wall.width_mm)
                    || !parse_double(fields[6], wall.height_mm)
                    || !decode_field(fields[7], wall.processor)) {
                    set_error(error, "invalid wall field");
                    return std::nullopt;
                }
                profile.walls.push_back(std::move(wall));
            } else {
                set_error(error, "unknown profile record");
                return std::nullopt;
            }
        }

        if (end == std::string_view::npos) {
            break;
        }
        position = end + 1U;
    }

    if (!saw_header || !saw_profile) {
        set_error(error, "profile header or profile record is missing");
        return std::nullopt;
    }
    if (!validate(profile, error)) {
        return std::nullopt;
    }
    set_error(error, "");
    return profile;
}

std::optional<std::string> export_profile(
    const Profile& profile, std::string* error)
{
    return encode_profile(profile, error);
}

std::optional<Profile> import_profile(
    std::string_view encoded, std::string* error)
{
    return decode_profile(encoded, error);
}

bool WallRegistry::upsert(const Wall& wall, std::string* error)
{
    if (!validate(wall, error)) {
        return false;
    }
    std::string key = wall.id;
    walls_.insert_or_assign(std::move(key), wall);
    set_error(error, "");
    return true;
}

bool WallRegistry::erase(std::string_view id)
{
    return walls_.erase(std::string(id)) != 0U;
}

const Wall* WallRegistry::find(std::string_view id) const
{
    const auto found = walls_.find(id);
    return found == walls_.end() ? nullptr : &found->second;
}

std::vector<Wall> WallRegistry::list() const
{
    std::vector<Wall> result;
    result.reserve(walls_.size());
    for (const auto& entry : walls_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<Wall> WallRegistry::search(
    const WallFilter& filter, WallSort sort, bool descending) const
{
    std::vector<Wall> result;
    for (const auto& entry : walls_) {
        const Wall& wall = entry.second;
        if (filter.min_pixel_width
            && wall.pixel_width < *filter.min_pixel_width) {
            continue;
        }
        if (filter.max_pixel_width
            && wall.pixel_width > *filter.max_pixel_width) {
            continue;
        }
        if (filter.min_pixel_height
            && wall.pixel_height < *filter.min_pixel_height) {
            continue;
        }
        if (filter.max_pixel_height
            && wall.pixel_height > *filter.max_pixel_height) {
            continue;
        }
        if (!contains_ascii_case_insensitive(wall.id, filter.text)
            && !contains_ascii_case_insensitive(wall.name, filter.text)
            && !contains_ascii_case_insensitive(wall.processor, filter.text)) {
            continue;
        }
        result.push_back(wall);
    }

    std::sort(result.begin(), result.end(),
        [sort, descending](const Wall& left, const Wall& right) {
            const int primary = compare_walls(left, right, sort);
            if (primary == 0) {
                return left.id < right.id;
            }
            return descending ? primary > 0 : primary < 0;
        });
    return result;
}

TemplateRegistry::TemplateRegistry()
{
    const auto add_builtin = [this](
        std::string id, std::string name, std::uint32_t refresh_hz,
        std::uint8_t bit_depth, std::string color_space) {
        ProfileTemplate item;
        item.id = std::move(id);
        item.name = std::move(name);
        item.defaults.refresh_hz = refresh_hz;
        item.defaults.bit_depth = bit_depth;
        item.defaults.color_space = std::move(color_space);
        std::string key = item.id;
        templates_.emplace(std::move(key), std::move(item));
    };

    add_builtin("indoor-sdr", "Indoor SDR", 60U, 8U, "sRGB");
    add_builtin("broadcast-hdr", "Broadcast HDR", 60U, 10U, "Rec.2020");
    add_builtin("low-latency", "Low Latency", 120U, 8U, "sRGB");
}

bool TemplateRegistry::upsert(ProfileTemplate item, std::string* error)
{
    if (!valid_text(item.id, false) || !valid_text(item.name, false)) {
        set_error(error, "template id and name must be non-empty printable text");
        return false;
    }
    Profile defaults = item.defaults;
    defaults.id = "template-check";
    defaults.name = "Template";
    if (!validate(defaults, error)) {
        return false;
    }

    std::string key = item.id;
    templates_.insert_or_assign(std::move(key), std::move(item));
    set_error(error, "");
    return true;
}

bool TemplateRegistry::erase(std::string_view id)
{
    return templates_.erase(std::string(id)) != 0U;
}

std::optional<ProfileTemplate> TemplateRegistry::find(std::string_view id) const
{
    const auto found = templates_.find(id);
    if (found == templates_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<ProfileTemplate> TemplateRegistry::list() const
{
    std::vector<ProfileTemplate> result;
    result.reserve(templates_.size());
    for (const auto& entry : templates_) {
        result.push_back(entry.second);
    }
    return result;
}

std::optional<Profile> TemplateRegistry::instantiate(
    std::string_view template_id,
    std::string_view profile_id,
    std::string_view profile_name,
    std::string* error) const
{
    const auto found = templates_.find(template_id);
    if (found == templates_.end()) {
        set_error(error, "template not found");
        return std::nullopt;
    }

    Profile profile = found->second.defaults;
    profile.id.assign(profile_id);
    profile.name.assign(profile_name);
    if (!validate(profile, error)) {
        return std::nullopt;
    }
    set_error(error, "");
    return profile;
}

} // namespace lumen::leddata
