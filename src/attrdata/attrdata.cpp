#include "lumen/attrdata/attrdata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::attrdata {
namespace {

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
}

unsigned char fold_ascii(char value) {
    const auto byte = static_cast<unsigned char>(value);
    if (byte >= static_cast<unsigned char>('A') &&
        byte <= static_cast<unsigned char>('Z')) {
        return static_cast<unsigned char>(byte + ('a' - 'A'));
    }
    return byte;
}

bool contains_ci(std::string_view text, std::string_view term) {
    if (term.empty()) {
        return true;
    }
    if (term.size() > text.size()) {
        return false;
    }
    for (std::size_t start = 0; start <= text.size() - term.size(); ++start) {
        std::size_t offset = 0;
        while (offset < term.size() &&
               fold_ascii(text[start + offset]) == fold_ascii(term[offset])) {
            ++offset;
        }
        if (offset == term.size()) {
            return true;
        }
    }
    return false;
}

int compare_text(std::string_view left, std::string_view right) {
    if (left < right) {
        return -1;
    }
    if (right < left) {
        return 1;
    }
    return 0;
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(delimiter, start);
        if (end == std::string_view::npos) {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

char hex_digit(unsigned int value) {
    return "0123456789ABCDEF"[value & 0x0FU];
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

std::string escape_field(std::string_view value) {
    std::string escaped;
    for (char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 0x20U || byte == 0x7FU || character == '%') {
            escaped.push_back('%');
            escaped.push_back(hex_digit(byte >> 4U));
            escaped.push_back(hex_digit(byte));
        } else {
            escaped.push_back(character);
        }
    }
    return escaped;
}

bool unescape_field(std::string_view value, std::string& output) {
    std::string decoded;
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '%') {
            decoded.push_back(value[index]);
            continue;
        }
        if (index + 2 >= value.size()) {
            return false;
        }
        const int high = hex_value(value[index + 1]);
        const int low = hex_value(value[index + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    output = std::move(decoded);
    return true;
}

bool parse_double(std::string_view text, double& output) {
    if (text.empty()) {
        return false;
    }
    double parsed{};
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), parsed, std::chars_format::general);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        !std::isfinite(parsed)) {
        return false;
    }
    output = parsed;
    return true;
}

bool append_double(std::string& output, double value) {
    char buffer[64]{};
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), value, std::chars_format::general,
        17);
    if (result.ec != std::errc{}) {
        return false;
    }
    output.append(buffer, static_cast<std::size_t>(result.ptr - buffer));
    return true;
}

bool append_double_list(std::string& output,
                        std::initializer_list<double> values) {
    bool first = true;
    for (double value : values) {
        if (!first) {
            output.push_back(',');
        }
        if (!append_double(output, value)) {
            return false;
        }
        first = false;
    }
    return true;
}

template <std::size_t Size>
bool parse_double_list(std::string_view text, std::array<double, Size>& output) {
    const auto parts = split(text, ',');
    if (parts.size() != Size) {
        return false;
    }
    for (std::size_t index = 0; index < Size; ++index) {
        if (!parse_double(parts[index], output[index])) {
            return false;
        }
    }
    return true;
}

bool parse_uint(std::string_view text, unsigned int& output) {
    if (text.empty()) {
        return false;
    }
    unsigned int parsed{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(),
                                        parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    output = parsed;
    return true;
}

bool encode_value(const Value& value, std::string& output) {
    if (const auto* scalar = std::get_if<double>(&value)) {
        return append_double(output, *scalar);
    }
    if (const auto* color = std::get_if<Color>(&value)) {
        output = std::to_string(static_cast<unsigned int>(color->r)) + "," +
                 std::to_string(static_cast<unsigned int>(color->g)) + "," +
                 std::to_string(static_cast<unsigned int>(color->b)) + "," +
                 std::to_string(static_cast<unsigned int>(color->w));
        return true;
    }
    if (const auto* beam = std::get_if<Beam>(&value)) {
        return append_double_list(output, {beam->pan, beam->tilt, beam->zoom,
                                           beam->focus, beam->iris,
                                           beam->shutter});
    }
    if (const auto* depth = std::get_if<Depth>(&value)) {
        return append_double_list(output, {depth->near_mm, depth->far_mm,
                                           depth->focus_mm});
    }
    return false;
}

bool decode_value(Kind kind, std::string_view text, Value& output) {
    switch (kind) {
    case Kind::Scalar: {
        double value{};
        if (!parse_double(text, value)) {
            return false;
        }
        output = value;
        return true;
    }
    case Kind::Color: {
        const auto parts = split(text, ',');
        if (parts.size() != 4) {
            return false;
        }
        std::array<unsigned int, 4> values{};
        for (std::size_t index = 0; index < values.size(); ++index) {
            if (!parse_uint(parts[index], values[index]) || values[index] > 255U) {
                return false;
            }
        }
        output = Color{static_cast<std::uint8_t>(values[0]),
                       static_cast<std::uint8_t>(values[1]),
                       static_cast<std::uint8_t>(values[2]),
                       static_cast<std::uint8_t>(values[3])};
        return true;
    }
    case Kind::Beam: {
        std::array<double, 6> values{};
        if (!parse_double_list(text, values)) {
            return false;
        }
        output = Beam{values[0], values[1], values[2],
                      values[3], values[4], values[5]};
        return true;
    }
    case Kind::Depth: {
        std::array<double, 3> values{};
        if (!parse_double_list(text, values)) {
            return false;
        }
        output = Depth{values[0], values[1], values[2]};
        return true;
    }
    }
    return false;
}

bool valid_preset(const Preset& preset, std::string* error) {
    if (preset.id.empty() || preset.name.empty()) {
        set_error(error, "preset id and name must be non-empty");
        return false;
    }
    std::set<std::string> ids;
    for (const auto& attribute : preset.attributes) {
        if (!valid(attribute, error)) {
            return false;
        }
        if (!ids.insert(attribute.id).second) {
            set_error(error, "duplicate attribute id in preset");
            return false;
        }
    }
    return true;
}

} // namespace

Kind kind_of(const Value& value) noexcept {
    if (std::holds_alternative<Color>(value)) {
        return Kind::Color;
    }
    if (std::holds_alternative<Beam>(value)) {
        return Kind::Beam;
    }
    if (std::holds_alternative<Depth>(value)) {
        return Kind::Depth;
    }
    return Kind::Scalar;
}

std::string_view kind_name(Kind kind) noexcept {
    switch (kind) {
    case Kind::Scalar:
        return "scalar";
    case Kind::Color:
        return "color";
    case Kind::Beam:
        return "beam";
    case Kind::Depth:
        return "depth";
    }
    return {};
}

std::optional<Kind> parse_kind(std::string_view text) noexcept {
    if (text == "scalar") {
        return Kind::Scalar;
    }
    if (text == "color") {
        return Kind::Color;
    }
    if (text == "beam") {
        return Kind::Beam;
    }
    if (text == "depth") {
        return Kind::Depth;
    }
    return std::nullopt;
}

bool valid(const Attribute& attribute, std::string* error) {
    if (attribute.id.empty()) {
        set_error(error, "attribute id must be non-empty");
        return false;
    }
    if (const auto* scalar = std::get_if<double>(&attribute.value)) {
        if (!std::isfinite(*scalar)) {
            set_error(error, "scalar must be finite");
            return false;
        }
    } else if (const auto* beam = std::get_if<Beam>(&attribute.value)) {
        const std::array<double, 6> values{
            beam->pan, beam->tilt, beam->zoom,
            beam->focus, beam->iris, beam->shutter};
        if (!std::all_of(values.begin(), values.end(),
                         [](double value) { return std::isfinite(value); })) {
            set_error(error, "beam values must be finite");
            return false;
        }
    } else if (const auto* depth = std::get_if<Depth>(&attribute.value)) {
        if (!std::isfinite(depth->near_mm) || !std::isfinite(depth->far_mm) ||
            !std::isfinite(depth->focus_mm) || depth->near_mm < 0.0 ||
            depth->far_mm < depth->near_mm ||
            depth->focus_mm < depth->near_mm ||
            depth->focus_mm > depth->far_mm) {
            set_error(error, "depth requires 0 <= near <= focus <= far");
            return false;
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Registry::set(Attribute attribute, std::string* error) {
    if (!valid(attribute, error)) {
        return false;
    }
    std::string key = attribute.id;
    entries_.insert_or_assign(std::move(key), std::move(attribute));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Registry::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0;
}

const Attribute* Registry::find(std::string_view id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::size_t Registry::size() const noexcept {
    return entries_.size();
}

std::vector<Attribute> Registry::all() const {
    std::vector<Attribute> result;
    result.reserve(entries_.size());
    for (const auto& [id, attribute] : entries_) {
        (void)id;
        result.push_back(attribute);
    }
    return result;
}

std::vector<Attribute> Registry::search(const SearchQuery& query) const {
    std::vector<Attribute> result;
    for (const auto& [id, attribute] : entries_) {
        (void)id;
        if (query.kind.has_value() && kind_of(attribute.value) != *query.kind) {
            continue;
        }
        if (!contains_ci(attribute.id, query.text) &&
            !contains_ci(attribute.label, query.text) &&
            !contains_ci(attribute.unit, query.text)) {
            continue;
        }
        result.push_back(attribute);
    }

    const auto compare = [&query](const Attribute& left,
                                  const Attribute& right) {
        int order = 0;
        if (query.sort == SortKey::Id) {
            order = compare_text(left.id, right.id);
        } else if (query.sort == SortKey::Label) {
            order = compare_text(left.label, right.label);
        } else {
            const auto left_kind = static_cast<unsigned int>(kind_of(left.value));
            const auto right_kind = static_cast<unsigned int>(kind_of(right.value));
            order = left_kind < right_kind ? -1 : (left_kind > right_kind ? 1 : 0);
        }
        if (order == 0 && query.sort != SortKey::Id) {
            order = compare_text(left.id, right.id);
        }
        return query.descending ? order > 0 : order < 0;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

bool Registry::replace(const std::vector<Attribute>& attributes,
                       std::string* error) {
    std::map<std::string, Attribute, std::less<>> replacement;
    for (const auto& attribute : attributes) {
        if (!valid(attribute, error)) {
            return false;
        }
        if (!replacement.emplace(attribute.id, attribute).second) {
            set_error(error, "duplicate attribute id");
            return false;
        }
    }
    entries_ = std::move(replacement);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ColorRegistry::add(std::string name, Color color, std::string* error) {
    if (name.empty()) {
        set_error(error, "color name must be non-empty");
        return false;
    }
    if (entries_.find(name) != entries_.end()) {
        set_error(error, "color name already exists");
        return false;
    }
    entries_.emplace(std::move(name), color);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool ColorRegistry::erase(std::string_view name) {
    return entries_.erase(std::string(name)) != 0;
}

const Color* ColorRegistry::find(std::string_view name) const {
    const auto found = entries_.find(name);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<NamedColor> ColorRegistry::search(std::string_view text,
                                              bool descending) const {
    std::vector<NamedColor> result;
    for (const auto& [name, color] : entries_) {
        if (contains_ci(name, text)) {
            result.push_back(NamedColor{name, color});
        }
    }
    if (descending) {
        std::reverse(result.begin(), result.end());
    }
    return result;
}

bool Catalog::save(Preset preset, std::string* error) {
    if (!valid_preset(preset, error)) {
        return false;
    }
    std::string key = preset.id;
    entries_.insert_or_assign(std::move(key), std::move(preset));
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool Catalog::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0;
}

const Preset* Catalog::find(std::string_view id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<Preset> Catalog::all() const {
    std::vector<Preset> result;
    result.reserve(entries_.size());
    for (const auto& [id, preset] : entries_) {
        (void)id;
        result.push_back(preset);
    }
    return result;
}

std::vector<Preset> Catalog::search(std::string_view text,
                                    bool descending) const {
    std::vector<Preset> result;
    for (const auto& [id, preset] : entries_) {
        if (contains_ci(id, text) || contains_ci(preset.name, text)) {
            result.push_back(preset);
        }
    }
    std::sort(result.begin(), result.end(),
              [descending](const Preset& left, const Preset& right) {
                  int order = compare_text(left.name, right.name);
                  if (order == 0) {
                      order = compare_text(left.id, right.id);
                  }
                  return descending ? order > 0 : order < 0;
              });
    return result;
}

bool Catalog::apply(std::string_view id, Registry& registry,
                    std::string* error) const {
    const Preset* preset = find(id);
    if (preset == nullptr) {
        set_error(error, "preset not found");
        return false;
    }
    Registry replacement = registry;
    for (const auto& attribute : preset->attributes) {
        if (!replacement.set(attribute, error)) {
            return false;
        }
    }
    registry = std::move(replacement);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool encode_profile(const Profile& profile, std::string& output,
                    std::string* error) {
    std::vector<Attribute> attributes = profile.attributes;
    std::sort(attributes.begin(), attributes.end(),
              [](const Attribute& left, const Attribute& right) {
                  return left.id < right.id;
              });

    std::set<std::string> ids;
    std::string encoded;
    encoded += "LUMEN-ATTRDATA/1\nP\t";
    encoded += escape_field(profile.name);
    encoded.push_back('\n');

    for (const auto& attribute : attributes) {
        if (!valid(attribute, error)) {
            return false;
        }
        if (!ids.insert(attribute.id).second) {
            set_error(error, "duplicate attribute id in profile");
            return false;
        }

        std::string payload;
        if (!encode_value(attribute.value, payload)) {
            set_error(error, "could not encode attribute value");
            return false;
        }
        encoded += "A\t";
        encoded += escape_field(attribute.id);
        encoded.push_back('\t');
        encoded += escape_field(attribute.label);
        encoded.push_back('\t');
        encoded += escape_field(attribute.unit);
        encoded.push_back('\t');
        encoded += kind_name(kind_of(attribute.value));
        encoded.push_back('\t');
        encoded += payload;
        encoded.push_back('\n');
    }

    output = std::move(encoded);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool decode_profile(std::string_view text, Profile& output,
                    std::string* error) {
    Profile decoded;
    std::set<std::string> ids;
    std::size_t position = 0;
    unsigned int stage = 0;

    while (position < text.size()) {
        const std::size_t end = text.find('\n', position);
        std::string_view line = end == std::string_view::npos
                                    ? text.substr(position)
                                    : text.substr(position, end - position);
        position = end == std::string_view::npos ? text.size() : end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            set_error(error, "blank lines are not allowed");
            return false;
        }

        if (stage == 0) {
            if (line != "LUMEN-ATTRDATA/1") {
                set_error(error, "unsupported profile header");
                return false;
            }
            stage = 1;
            continue;
        }

        if (stage == 1) {
            const auto fields = split(line, '\t');
            if (fields.size() != 2 || fields[0] != "P" ||
                !unescape_field(fields[1], decoded.name)) {
                set_error(error, "invalid profile name record");
                return false;
            }
            stage = 2;
            continue;
        }

        const auto fields = split(line, '\t');
        if (fields.size() != 6 || fields[0] != "A") {
            set_error(error, "invalid attribute record");
            return false;
        }

        Attribute attribute;
        if (!unescape_field(fields[1], attribute.id) ||
            !unescape_field(fields[2], attribute.label) ||
            !unescape_field(fields[3], attribute.unit)) {
            set_error(error, "invalid escaped field");
            return false;
        }

        const auto kind = parse_kind(fields[4]);
        if (!kind.has_value() ||
            !decode_value(*kind, fields[5], attribute.value)) {
            set_error(error, "invalid attribute kind or value");
            return false;
        }
        if (!valid(attribute, error)) {
            return false;
        }
        if (!ids.insert(attribute.id).second) {
            set_error(error, "duplicate attribute id in profile");
            return false;
        }
        decoded.attributes.push_back(std::move(attribute));
    }

    if (stage != 2) {
        set_error(error, "incomplete profile");
        return false;
    }
    std::sort(decoded.attributes.begin(), decoded.attributes.end(),
              [](const Attribute& left, const Attribute& right) {
                  return left.id < right.id;
              });
    output = std::move(decoded);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

bool export_profile(const Registry& registry, std::string_view name,
                    std::string& output, std::string* error) {
    return encode_profile(Profile{std::string(name), registry.all()}, output,
                          error);
}

bool import_profile(std::string_view text, Registry& registry,
                    std::string* error) {
    Profile profile;
    if (!decode_profile(text, profile, error)) {
        return false;
    }
    return registry.replace(profile.attributes, error);
}

} // namespace lumen::attrdata
