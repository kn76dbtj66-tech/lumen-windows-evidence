#include "lumen/progview/progview.hpp"

#include <iterator>
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::progview {
namespace {

int family_rank(AttributeFamily family) noexcept {
    switch (family) {
    case AttributeFamily::Intensity: return 0;
    case AttributeFamily::Position: return 1;
    case AttributeFamily::Color: return 2;
    case AttributeFamily::Beam: return 3;
    case AttributeFamily::Control: return 4;
    case AttributeFamily::Other: return 5;
    }
    return 5;
}

int unit_rank(ValueUnit unit) noexcept {
    switch (unit) {
    case ValueUnit::Raw: return 0;
    case ValueUnit::Percent: return 1;
    case ValueUnit::Dmx: return 2;
    case ValueUnit::Degrees: return 3;
    }
    return 0;
}

std::string_view family_token(AttributeFamily family) noexcept {
    switch (family) {
    case AttributeFamily::Intensity: return "intensity";
    case AttributeFamily::Position: return "position";
    case AttributeFamily::Color: return "color";
    case AttributeFamily::Beam: return "beam";
    case AttributeFamily::Control: return "control";
    case AttributeFamily::Other: return "other";
    }
    return "other";
}

std::string_view sort_token(SortMode mode) noexcept {
    switch (mode) {
    case SortMode::FixtureId: return "fixture_id";
    case SortMode::FixtureName: return "fixture_name";
    case SortMode::AttributeFamily: return "attribute_family";
    case SortMode::AttributeName: return "attribute_name";
    case SortMode::AttributeValue: return "attribute_value";
    }
    return "fixture_id";
}

bool parse_family(std::string_view token, AttributeFamily& result) noexcept {
    if (token == "intensity") result = AttributeFamily::Intensity;
    else if (token == "position") result = AttributeFamily::Position;
    else if (token == "color") result = AttributeFamily::Color;
    else if (token == "beam") result = AttributeFamily::Beam;
    else if (token == "control") result = AttributeFamily::Control;
    else if (token == "other") result = AttributeFamily::Other;
    else return false;
    return true;
}

bool parse_sort(std::string_view token, SortMode& result) noexcept {
    if (token == "fixture_id") result = SortMode::FixtureId;
    else if (token == "fixture_name") result = SortMode::FixtureName;
    else if (token == "attribute_family") result = SortMode::AttributeFamily;
    else if (token == "attribute_name") result = SortMode::AttributeName;
    else if (token == "attribute_value") result = SortMode::AttributeValue;
    else return false;
    return true;
}

char ascii_lower(char value) noexcept {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool contains_case_insensitive(
    std::string_view text,
    std::string_view query) noexcept {
    if (query.empty()) return true;
    if (query.size() > text.size()) return false;

    for (std::size_t start = 0; start <= text.size() - query.size(); ++start) {
        std::size_t offset = 0;
        while (offset < query.size() &&
               ascii_lower(text[start + offset]) == ascii_lower(query[offset])) {
            ++offset;
        }
        if (offset == query.size()) return true;
    }
    return false;
}

bool same_column(const AttributeColumn& left, const AttributeColumn& right) {
    return left.name == right.name &&
           left.family == right.family &&
           left.unit == right.unit;
}

bool column_less(
    const AttributeColumn& left,
    const AttributeColumn& right,
    SortMode mode) {
    if (mode == SortMode::AttributeName && left.name != right.name) {
        return left.name < right.name;
    }

    const int left_family = family_rank(left.family);
    const int right_family = family_rank(right.family);
    if (left_family != right_family) return left_family < right_family;

    if (left.name != right.name) return left.name < right.name;
    return unit_rank(left.unit) < unit_rank(right.unit);
}

const AttributeState* find_attribute(
    const FixtureState& fixture,
    const AttributeColumn& column) noexcept {
    for (const auto& attribute : fixture.attributes) {
        if (attribute.name == column.name &&
            attribute.family == column.family &&
            attribute.unit == column.unit) {
            return &attribute;
        }
    }
    return nullptr;
}

std::string percent_encode(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char byte : value) {
        const bool unreserved =
            (byte >= 'a' && byte <= 'z') ||
            (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') ||
            byte == '-' || byte == '_' || byte == '.' || byte == '~';

        if (unreserved) {
            result.push_back(static_cast<char>(byte));
        } else {
            result.push_back('%');
            result.push_back(hex[byte >> 4U]);
            result.push_back(hex[byte & 0x0FU]);
        }
    }
    return result;
}

int hex_value(char value) noexcept {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
}

bool percent_decode(std::string_view value, std::string& result) {
    result.clear();
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '%') {
            result.push_back(value[index]);
            continue;
        }
        if (index + 2 >= value.size()) return false;

        const int high = hex_value(value[index + 1]);
        const int low = hex_value(value[index + 2]);
        if (high < 0 || low < 0) return false;

        result.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return true;
}

bool parse_unsigned(std::string_view text, unsigned& result) noexcept {
    unsigned parsed = 0;
    const auto conversion = std::from_chars(
        text.data(),
        text.data() + text.size(),
        parsed);
    if (conversion.ec != std::errc{} ||
        conversion.ptr != text.data() + text.size()) {
        return false;
    }
    result = parsed;
    return true;
}

std::string format_number(double value, unsigned precision) {
    if (value == 0.0) value = 0.0;
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::fixed
           << std::setprecision(static_cast<int>(precision))
           << value;
    return output.str();
}

DiffState compare_to_preset(
    double value,
    const std::optional<double>& preset_value) noexcept {
    if (!preset_value) return DiffState::NoReference;
    if (!std::isfinite(value) || !std::isfinite(*preset_value)) {
        return DiffState::Changed;
    }
    return value == *preset_value ? DiffState::Same : DiffState::Changed;
}

int compare_values(double left, double right) noexcept {
    if (left < right) return -1;
    if (left > right) return 1;
    return 0;
}

int compare_strings(std::string_view left, std::string_view right) noexcept {
    if (left < right) return -1;
    if (left > right) return 1;
    return 0;
}

} // namespace

std::string_view family_name(AttributeFamily family) noexcept {
    switch (family) {
    case AttributeFamily::Intensity: return "Intensity";
    case AttributeFamily::Position: return "Position";
    case AttributeFamily::Color: return "Color";
    case AttributeFamily::Beam: return "Beam";
    case AttributeFamily::Control: return "Control";
    case AttributeFamily::Other: return "Other";
    }
    return "Other";
}

std::string format_value(double value, ValueUnit unit, unsigned precision) {
    if (!std::isfinite(value)) return "\xE2\x80\x94";
    precision = std::min(precision, 6U);

    switch (unit) {
    case ValueUnit::Percent:
        return format_number(value, precision) + "%";
    case ValueUnit::Dmx: {
        const double bounded = std::clamp(value, 0.0, 255.0);
        return std::to_string(std::lround(bounded)) + " DMX";
    }
    case ValueUnit::Degrees:
        return format_number(value, precision) + "\xC2\xB0";
    case ValueUnit::Raw:
        return format_number(value, precision);
    }
    return format_number(value, precision);
}

std::string encode_config(const ViewConfig& config) {
    std::string encoded;
    const auto add = [&encoded](std::string_view key, std::string_view value) {
        if (!encoded.empty()) encoded.push_back('&');
        encoded.append(key);
        encoded.push_back('=');
        encoded.append(percent_encode(value));
    };

    const std::string precision = std::to_string(std::min(config.precision, 6U));
    add("v", "1");
    add("sort", sort_token(config.sort_mode));
    add("ascending", config.ascending ? "1" : "0");
    add("group", config.group_by_family ? "1" : "0");
    add("precision", precision);
    add("family", config.family_filter
        ? family_token(*config.family_filter)
        : "*");
    add("fixture_filter", config.fixture_filter);
    add("attribute_filter", config.attribute_filter);
    add("sort_attribute", config.sort_attribute);
    return encoded;
}

std::optional<ViewConfig> decode_config(
    std::string_view encoded,
    std::string* error) {
    if (error != nullptr) error->clear();

    constexpr std::array<std::string_view, 9> keys{
        "v",
        "sort",
        "ascending",
        "group",
        "precision",
        "family",
        "fixture_filter",
        "attribute_filter",
        "sort_attribute"
    };
    std::array<std::optional<std::string>, keys.size()> values{};

    const auto fail = [error](std::string_view message)
        -> std::optional<ViewConfig> {
        if (error != nullptr) error->assign(message);
        return std::nullopt;
    };

    std::size_t begin = 0;
    while (begin < encoded.size()) {
        const std::size_t end = encoded.find('&', begin);
        const std::size_t segment_end =
            end == std::string_view::npos ? encoded.size() : end;
        const std::string_view segment =
            encoded.substr(begin, segment_end - begin);
        const std::size_t equals = segment.find('=');

        if (segment.empty() ||
            equals == std::string_view::npos ||
            segment.find('=', equals + 1) != std::string_view::npos) {
            return fail("malformed field");
        }

        std::size_t key_index = keys.size();
        const std::string_view key = segment.substr(0, equals);
        for (std::size_t index = 0; index < keys.size(); ++index) {
            if (keys[index] == key) {
                key_index = index;
                break;
            }
        }
        if (key_index == keys.size()) return fail("unknown field");
        if (values[key_index]) return fail("duplicate field");

        std::string decoded_value;
        if (!percent_decode(segment.substr(equals + 1), decoded_value)) {
            return fail("invalid percent escape");
        }
        values[key_index] = std::move(decoded_value);

        if (end == std::string_view::npos) break;
        begin = end + 1;
        if (begin == encoded.size()) return fail("trailing separator");
    }

    for (const auto& value : values) {
        if (!value) return fail("missing field");
    }

    if (*values[0] != "1") return fail("unsupported version");

    ViewConfig config;
    if (!parse_sort(*values[1], config.sort_mode)) {
        return fail("invalid sort mode");
    }
    if (*values[2] == "1") config.ascending = true;
    else if (*values[2] == "0") config.ascending = false;
    else return fail("invalid ascending flag");

    if (*values[3] == "1") config.group_by_family = true;
    else if (*values[3] == "0") config.group_by_family = false;
    else return fail("invalid group flag");

    if (!parse_unsigned(*values[4], config.precision) ||
        config.precision > 6U) {
        return fail("invalid precision");
    }

    if (*values[5] != "*") {
        AttributeFamily family{};
        if (!parse_family(*values[5], family)) {
            return fail("invalid attribute family");
        }
        config.family_filter = family;
    }

    config.fixture_filter = *values[6];
    config.attribute_filter = *values[7];
    config.sort_attribute = *values[8];
    return config;
}

ViewModel build_view(const ProgrammerState& state, const ViewConfig& config) {
    ViewModel model;

    for (const auto& fixture : state.fixtures) {
        for (const auto& attribute : fixture.attributes) {
            if (config.family_filter &&
                attribute.family != *config.family_filter) {
                continue;
            }
            if (!contains_case_insensitive(
                    attribute.name,
                    config.attribute_filter)) {
                continue;
            }

            const AttributeColumn column{
                attribute.name,
                attribute.family,
                attribute.unit
            };
            const auto existing = std::find_if(
                model.columns.begin(),
                model.columns.end(),
                [&column](const AttributeColumn& candidate) {
                    return same_column(candidate, column);
                });
            if (existing == model.columns.end()) {
                model.columns.push_back(column);
            }
        }
    }

    std::sort(
        model.columns.begin(),
        model.columns.end(),
        [&config](const AttributeColumn& left, const AttributeColumn& right) {
            return column_less(left, right, config.sort_mode);
        });

    if (config.group_by_family) {
        for (std::size_t index = 0; index < model.columns.size(); ++index) {
            const AttributeFamily family = model.columns[index].family;
            auto group = std::find_if(
                model.groups.begin(),
                model.groups.end(),
                [family](const ColumnGroup& candidate) {
                    return candidate.family &&
                           *candidate.family == family;
                });
            if (group == model.groups.end()) {
                model.groups.push_back({
                    family,
                    std::string(family_name(family)),
                    {}
                });
                group = std::prev(model.groups.end());
            }
            group->column_indices.push_back(index);
        }
        std::sort(
            model.groups.begin(),
            model.groups.end(),
            [](const ColumnGroup& left, const ColumnGroup& right) {
                return family_rank(*left.family) < family_rank(*right.family);
            });
    } else if (!model.columns.empty()) {
        ColumnGroup group;
        group.label = "Attributes";
        for (std::size_t index = 0; index < model.columns.size(); ++index) {
            group.column_indices.push_back(index);
        }
        model.groups.push_back(std::move(group));
    }

    for (const auto& fixture : state.fixtures) {
        const std::string fixture_id = std::to_string(fixture.id);
        if (!contains_case_insensitive(fixture.name, config.fixture_filter) &&
            !contains_case_insensitive(fixture_id, config.fixture_filter)) {
            continue;
        }

        FixtureRow row;
        row.id = fixture.id;
        row.name = fixture.name;
        row.cells.reserve(model.columns.size());

        for (const auto& column : model.columns) {
            Cell cell;
            const AttributeState* attribute = find_attribute(fixture, column);
            if (attribute != nullptr) {
                cell.present = true;
                cell.touched = attribute->touched;
                cell.active = attribute->active;
                cell.value = attribute->value;
                cell.preset_value = attribute->preset_value;
                cell.formatted = format_value(
                    attribute->value,
                    attribute->unit,
                    config.precision);
                cell.diff = compare_to_preset(
                    attribute->value,
                    attribute->preset_value);
            }
            row.cells.push_back(std::move(cell));
        }
        model.rows.push_back(std::move(row));
    }

    std::optional<std::size_t> sort_column;
    if (config.sort_mode == SortMode::AttributeValue) {
        for (std::size_t index = 0; index < model.columns.size(); ++index) {
            if (model.columns[index].name == config.sort_attribute) {
                sort_column = index;
                break;
            }
        }
    }

    std::stable_sort(
        model.rows.begin(),
        model.rows.end(),
        [&config, sort_column](const FixtureRow& left, const FixtureRow& right) {
            int primary = 0;
            switch (config.sort_mode) {
            case SortMode::FixtureId:
                primary = left.id < right.id ? -1 : (left.id > right.id ? 1 : 0);
                break;
            case SortMode::FixtureName:
                primary = compare_strings(left.name, right.name);
                break;
            case SortMode::AttributeValue:
                if (sort_column) {
                    const Cell& left_cell = left.cells[*sort_column];
                    const Cell& right_cell = right.cells[*sort_column];
                    if (left_cell.present != right_cell.present) {
                        return left_cell.present;
                    }
                    if (left_cell.present) {
                        primary = compare_values(left_cell.value, right_cell.value);
                    }
                }
                break;
            case SortMode::AttributeFamily:
            case SortMode::AttributeName:
                break;
            }

            if (primary != 0) {
                return config.ascending ? primary < 0 : primary > 0;
            }
            if (left.id != right.id) return left.id < right.id;
            return left.name < right.name;
        });

    return model;
}

} // namespace lumen::progview
