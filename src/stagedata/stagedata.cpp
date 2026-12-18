#include "lumen/stagedata/stagedata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace lumen::stagedata {
namespace {

constexpr std::string_view kPlotHeader = "LUMEN_STAGEPLOT";
constexpr std::string_view kProfileHeader = "LUMEN_STAGEPROFILE";
constexpr std::string_view kVersion = "1";

template <typename T>
Result<T> failure(std::string message) {
    return {std::nullopt, std::move(message)};
}

template <typename T>
Result<T> success(T value) {
    return {std::move(value), {}};
}

bool finite_positive(double value) {
    return std::isfinite(value) && value > 0.0;
}

bool unique_fixture_ids(const std::vector<Fixture>& fixtures) {
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        for (std::size_t j = i + 1; j < fixtures.size(); ++j) {
            if (fixtures[i].id == fixtures[j].id) {
                return false;
            }
        }
    }
    return true;
}

std::string encode_atom(std::string_view input) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char ch : input) {
        if (ch == '%' || ch == '\t' || ch == '\n' || ch == '\r') {
            out.push_back('%');
            out.push_back(hex[ch >> 4U]);
            out.push_back(hex[ch & 0x0FU]);
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}

int hex_value(char ch) {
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

bool decode_atom(std::string_view input, std::string& output) {
    output.clear();
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] != '%') {
            output.push_back(input[i]);
            continue;
        }
        if (i + 2 >= input.size()) {
            return false;
        }
        const int high = hex_value(input[i + 1]);
        const int low = hex_value(input[i + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return true;
}

void append_record(std::string& output,
                   std::initializer_list<std::string> fields) {
    bool first = true;
    for (const auto& field : fields) {
        if (!first) {
            output.push_back('\t');
        }
        output += field;
        first = false;
    }
    output.push_back('\n');
}

std::vector<std::string_view> split_record(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (start <= line.size()) {
        const std::size_t end = line.find('\t', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

std::vector<std::string_view> split_lines(std::string_view data) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < data.size()) {
        const std::size_t end = data.find('\n', start);
        std::string_view line;
        if (end == std::string_view::npos) {
            line = data.substr(start);
            start = data.size();
        } else {
            line = data.substr(start, end - start);
            start = end + 1;
        }
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        lines.push_back(line);
    }
    return lines;
}

bool parse_double(std::string_view text, double& value) {
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value,
                        std::chars_format::general);
    return result.ec == std::errc{} &&
           result.ptr == text.data() + text.size() && std::isfinite(value);
}

template <typename T>
bool parse_integer(std::string_view text, T& value) {
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc{} &&
           result.ptr == text.data() + text.size();
}

std::string format_double(double value) {
    if (value == 0.0) {
        value = 0.0;
    }
    std::array<char, 64> buffer{};
    const auto result =
        std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                      std::chars_format::general,
                      std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(), result.ptr);
}

bool decoded_field(const std::vector<std::string_view>& fields,
                   std::size_t index, std::string& value) {
    return index < fields.size() && decode_atom(fields[index], value);
}

std::string encode_fixture_field(std::string_view value) {
    return encode_atom(value);
}

void append_fixture(std::string& output, const Fixture& fixture,
                    std::string_view record_type,
                    std::string_view owner = {}) {
    append_record(output,
                  {std::string(record_type),
                   encode_fixture_field(owner),
                   encode_fixture_field(fixture.id),
                   encode_fixture_field(fixture.name),
                   encode_fixture_field(fixture.template_id),
                   encode_fixture_field(fixture.type),
                   std::to_string(fixture.universe),
                   std::to_string(fixture.address),
                   format_double(fixture.x_mm),
                   format_double(fixture.y_mm),
                   format_double(fixture.rotation_deg),
                   encode_fixture_field(fixture.notes)});
}

bool parse_fixture(const std::vector<std::string_view>& fields,
                   std::size_t offset, Fixture& fixture) {
    return fields.size() == offset + 10 &&
           decoded_field(fields, offset, fixture.id) &&
           decoded_field(fields, offset + 1, fixture.name) &&
           decoded_field(fields, offset + 2, fixture.template_id) &&
           decoded_field(fields, offset + 3, fixture.type) &&
           parse_integer(fields[offset + 4], fixture.universe) &&
           parse_integer(fields[offset + 5], fixture.address) &&
           parse_double(fields[offset + 6], fixture.x_mm) &&
           parse_double(fields[offset + 7], fixture.y_mm) &&
           parse_double(fields[offset + 8], fixture.rotation_deg) &&
           decoded_field(fields, offset + 9, fixture.notes) && valid(fixture);
}

bool has_duplicate_template_ids(const std::vector<FixtureTemplate>& items) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            if (items[i].id == items[j].id) {
                return true;
            }
        }
    }
    return false;
}

bool has_duplicate_preset_ids(const std::vector<Preset>& items) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            if (items[i].id == items[j].id) {
                return true;
            }
        }
    }
    return false;
}

int compare_text(std::string_view left, std::string_view right) {
    const std::size_t common = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < common; ++i) {
        const auto a = static_cast<unsigned char>(left[i]);
        const auto b = static_cast<unsigned char>(right[i]);
        const auto lower_a = static_cast<unsigned char>(std::tolower(a));
        const auto lower_b = static_cast<unsigned char>(std::tolower(b));
        if (lower_a < lower_b) {
            return -1;
        }
        if (lower_a > lower_b) {
            return 1;
        }
    }
    if (left.size() < right.size()) {
        return -1;
    }
    return left.size() > right.size() ? 1 : 0;
}

bool contains_text(std::string_view value, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > value.size()) {
        return false;
    }
    for (std::size_t i = 0; i + needle.size() <= value.size(); ++i) {
        if (compare_text(value.substr(i, needle.size()), needle) == 0) {
            return true;
        }
    }
    return false;
}

int compare_double(double left, double right) {
    const bool left_nan = std::isnan(left);
    const bool right_nan = std::isnan(right);
    if (left_nan || right_nan) {
        if (left_nan == right_nan) {
            return 0;
        }
        return left_nan ? 1 : -1;
    }
    if (left < right) {
        return -1;
    }
    return left > right ? 1 : 0;
}

template <typename T>
void set_sorted_by_id(std::vector<T>& values, T value) {
    const auto it = std::find_if(values.begin(), values.end(),
                                 [&value](const T& current) {
                                     return current.id == value.id;
                                 });
    if (it == values.end()) {
        values.push_back(std::move(value));
    } else {
        *it = std::move(value);
    }
    std::sort(values.begin(), values.end(),
              [](const T& left, const T& right) {
                  return left.id < right.id;
              });
}

}  // namespace

bool valid(const FixtureTemplate& value) {
    return !value.id.empty() && !value.name.empty() && !value.type.empty() &&
           value.channels >= 1 && value.channels <= 512 &&
           finite_positive(value.width_mm) &&
           finite_positive(value.height_mm);
}

bool valid(const Fixture& value) {
    return !value.id.empty() && !value.name.empty() && !value.type.empty() &&
           value.universe >= 1 && value.universe <= 63999 &&
           value.address >= 1 && value.address <= 512 &&
           std::isfinite(value.x_mm) && std::isfinite(value.y_mm) &&
           std::isfinite(value.rotation_deg);
}

bool valid(const StagePlot& value) {
    if (value.id.empty() || value.name.empty() ||
        !finite_positive(value.width_mm) ||
        !finite_positive(value.height_mm) ||
        !unique_fixture_ids(value.fixtures)) {
        return false;
    }
    return std::all_of(value.fixtures.begin(), value.fixtures.end(),
                       [](const Fixture& fixture) {
                           return valid(fixture);
                       });
}

bool valid(const Preset& value) {
    if (value.id.empty() || value.name.empty() ||
        !unique_fixture_ids(value.fixtures)) {
        return false;
    }
    return std::all_of(value.fixtures.begin(), value.fixtures.end(),
                       [](const Fixture& fixture) {
                           return valid(fixture);
                       });
}

Result<std::string> export_plot(const StagePlot& plot) {
    if (!valid(plot)) {
        return failure<std::string>("invalid stage plot");
    }
    std::string output;
    append_record(output, {std::string(kPlotHeader), std::string(kVersion)});
    append_record(output, {"P", encode_atom(plot.id), encode_atom(plot.name),
                           format_double(plot.width_mm),
                           format_double(plot.height_mm)});
    auto fixtures = plot.fixtures;
    std::sort(fixtures.begin(), fixtures.end(),
              [](const Fixture& left, const Fixture& right) {
                  return left.id < right.id;
              });
    for (const auto& fixture : fixtures) {
        append_record(output,
                      {"F", encode_atom(fixture.id), encode_atom(fixture.name),
                       encode_atom(fixture.template_id),
                       encode_atom(fixture.type),
                       std::to_string(fixture.universe),
                       std::to_string(fixture.address),
                       format_double(fixture.x_mm),
                       format_double(fixture.y_mm),
                       format_double(fixture.rotation_deg),
                       encode_atom(fixture.notes)});
    }
    return success(std::move(output));
}

Result<StagePlot> import_plot(std::string_view data) {
    const auto lines = split_lines(data);
    if (lines.empty()) {
        return failure<StagePlot>("empty stage plot");
    }
    const auto header = split_record(lines.front());
    if (header.size() != 2 || header[0] != kPlotHeader ||
        header[1] != kVersion) {
        return failure<StagePlot>("unsupported stage plot format");
    }

    StagePlot plot;
    bool has_plot = false;
    for (std::size_t line_index = 1; line_index < lines.size(); ++line_index) {
        const auto fields = split_record(lines[line_index]);
        if (fields.empty()) {
            return failure<StagePlot>("invalid record");
        }
        if (fields[0] == "P") {
            if (has_plot || fields.size() != 5 ||
                !decoded_field(fields, 1, plot.id) ||
                !decoded_field(fields, 2, plot.name) ||
                !parse_double(fields[3], plot.width_mm) ||
                !parse_double(fields[4], plot.height_mm)) {
                return failure<StagePlot>("invalid plot record");
            }
            has_plot = true;
        } else if (fields[0] == "F") {
            if (!has_plot || fields.size() != 11) {
                return failure<StagePlot>("invalid fixture record");
            }
            Fixture fixture;
            if (!decoded_field(fields, 1, fixture.id) ||
                !decoded_field(fields, 2, fixture.name) ||
                !decoded_field(fields, 3, fixture.template_id) ||
                !decoded_field(fields, 4, fixture.type) ||
                !parse_integer(fields[5], fixture.universe) ||
                !parse_integer(fields[6], fixture.address) ||
                !parse_double(fields[7], fixture.x_mm) ||
                !parse_double(fields[8], fixture.y_mm) ||
                !parse_double(fields[9], fixture.rotation_deg) ||
                !decoded_field(fields, 10, fixture.notes) ||
                !valid(fixture)) {
                return failure<StagePlot>("invalid fixture data");
            }
            plot.fixtures.push_back(std::move(fixture));
        } else {
            return failure<StagePlot>("unknown stage plot record");
        }
    }
    if (!has_plot || !valid(plot)) {
        return failure<StagePlot>("incomplete or invalid stage plot");
    }
    return success(std::move(plot));
}

Result<std::string> encode_profile(const Profile& profile) {
    if (has_duplicate_template_ids(profile.templates) ||
        has_duplicate_preset_ids(profile.presets) ||
        !std::all_of(profile.templates.begin(), profile.templates.end(),
                     [](const FixtureTemplate& item) { return valid(item); }) ||
        !std::all_of(profile.presets.begin(), profile.presets.end(),
                     [](const Preset& item) { return valid(item); })) {
        return failure<std::string>("invalid profile");
    }

    auto templates = profile.templates;
    auto presets = profile.presets;
    std::sort(templates.begin(), templates.end(),
              [](const FixtureTemplate& left, const FixtureTemplate& right) {
                  return left.id < right.id;
              });
    std::sort(presets.begin(), presets.end(),
              [](const Preset& left, const Preset& right) {
                  return left.id < right.id;
              });

    std::string output;
    append_record(output,
                  {std::string(kProfileHeader), std::string(kVersion)});
    for (const auto& item : templates) {
        append_record(output,
                      {"T", encode_atom(item.id), encode_atom(item.name),
                       encode_atom(item.type), std::to_string(item.channels),
                       format_double(item.width_mm),
                       format_double(item.height_mm)});
    }
    for (const auto& preset : presets) {
        append_record(output,
                      {"S", encode_atom(preset.id), encode_atom(preset.name)});
        auto fixtures = preset.fixtures;
        std::sort(fixtures.begin(), fixtures.end(),
                  [](const Fixture& left, const Fixture& right) {
                      return left.id < right.id;
                  });
        for (const auto& fixture : fixtures) {
            append_fixture(output, fixture, "G", preset.id);
        }
    }
    return success(std::move(output));
}

Result<Profile> decode_profile(std::string_view data) {
    const auto lines = split_lines(data);
    if (lines.empty()) {
        return failure<Profile>("empty profile");
    }
    const auto header = split_record(lines.front());
    if (header.size() != 2 || header[0] != kProfileHeader ||
        header[1] != kVersion) {
        return failure<Profile>("unsupported profile format");
    }

    Profile profile;
    for (std::size_t line_index = 1; line_index < lines.size(); ++line_index) {
        const auto fields = split_record(lines[line_index]);
        if (fields.empty()) {
            return failure<Profile>("invalid record");
        }
        if (fields[0] == "T") {
            if (fields.size() != 7) {
                return failure<Profile>("invalid template record");
            }
            FixtureTemplate item;
            if (!decoded_field(fields, 1, item.id) ||
                !decoded_field(fields, 2, item.name) ||
                !decoded_field(fields, 3, item.type) ||
                !parse_integer(fields[4], item.channels) ||
                !parse_double(fields[5], item.width_mm) ||
                !parse_double(fields[6], item.height_mm) || !valid(item)) {
                return failure<Profile>("invalid template data");
            }
            profile.templates.push_back(std::move(item));
        } else if (fields[0] == "S") {
            if (fields.size() != 3) {
                return failure<Profile>("invalid preset record");
            }
            Preset preset;
            if (!decoded_field(fields, 1, preset.id) ||
                !decoded_field(fields, 2, preset.name) || !valid(preset)) {
                return failure<Profile>("invalid preset data");
            }
            profile.presets.push_back(std::move(preset));
        } else if (fields[0] == "G") {
            if (fields.size() != 12) {
                return failure<Profile>("invalid preset fixture record");
            }
            std::string owner;
            Fixture fixture;
            if (!decoded_field(fields, 1, owner) ||
                !parse_fixture(fields, 2, fixture)) {
                return failure<Profile>("invalid preset fixture data");
            }
            const auto preset =
                std::find_if(profile.presets.begin(), profile.presets.end(),
                             [&owner](const Preset& item) {
                                 return item.id == owner;
                             });
            if (preset == profile.presets.end()) {
                return failure<Profile>("fixture references unknown preset");
            }
            preset->fixtures.push_back(std::move(fixture));
        } else {
            return failure<Profile>("unknown profile record");
        }
    }

    if (has_duplicate_template_ids(profile.templates) ||
        has_duplicate_preset_ids(profile.presets) ||
        !std::all_of(profile.presets.begin(), profile.presets.end(),
                     [](const Preset& item) { return valid(item); })) {
        return failure<Profile>("duplicate or invalid profile data");
    }
    return success(std::move(profile));
}

std::vector<Fixture> search(const StagePlot& plot,
                            const FixtureFilter& filter) {
    std::vector<Fixture> matches;
    for (const auto& fixture : plot.fixtures) {
        if (!contains_text(fixture.id, filter.text) &&
            !contains_text(fixture.name, filter.text) &&
            !contains_text(fixture.type, filter.text) &&
            !contains_text(fixture.notes, filter.text)) {
            continue;
        }
        if (!filter.type.empty() &&
            compare_text(fixture.type, filter.type) != 0) {
            continue;
        }
        if (filter.universe && fixture.universe != *filter.universe) {
            continue;
        }
        if (filter.min_address &&
            fixture.address < *filter.min_address) {
            continue;
        }
        if (filter.max_address &&
            fixture.address > *filter.max_address) {
            continue;
        }
        matches.push_back(fixture);
    }

    std::stable_sort(matches.begin(), matches.end(),
                     [&filter](const Fixture& left, const Fixture& right) {
        int order = 0;
        switch (filter.sort) {
            case SortField::Id:
                order = compare_text(left.id, right.id);
                break;
            case SortField::Name:
                order = compare_text(left.name, right.name);
                break;
            case SortField::Type:
                order = compare_text(left.type, right.type);
                break;
            case SortField::Universe:
                order = left.universe < right.universe
                            ? -1
                            : (left.universe > right.universe ? 1 : 0);
                break;
            case SortField::Address:
                order = left.address < right.address
                            ? -1
                            : (left.address > right.address ? 1 : 0);
                break;
            case SortField::X:
                order = compare_double(left.x_mm, right.x_mm);
                break;
            case SortField::Y:
                order = compare_double(left.y_mm, right.y_mm);
                break;
        }
        if (filter.descending) {
            order = -order;
        }
        if (order != 0) {
            return order < 0;
        }
        return left.id < right.id;
    });
    return matches;
}

bool StagePlotRegistry::set_template(FixtureTemplate value) {
    if (!valid(value)) {
        return false;
    }
    set_sorted_by_id(templates_, std::move(value));
    return true;
}

bool StagePlotRegistry::set_preset(Preset value) {
    if (!valid(value)) {
        return false;
    }
    set_sorted_by_id(presets_, std::move(value));
    return true;
}

bool StagePlotRegistry::set_plot(StagePlot value) {
    if (!valid(value)) {
        return false;
    }
    set_sorted_by_id(plots_, std::move(value));
    return true;
}

bool StagePlotRegistry::erase_plot(std::string_view id) {
    const auto old_size = plots_.size();
    plots_.erase(std::remove_if(plots_.begin(), plots_.end(),
                                [id](const StagePlot& plot) {
                                    return plot.id == id;
                                }),
                 plots_.end());
    return plots_.size() != old_size;
}

const FixtureTemplate* StagePlotRegistry::find_template(
    std::string_view id) const {
    const auto it = std::find_if(
        templates_.begin(), templates_.end(),
        [id](const FixtureTemplate& item) { return item.id == id; });
    return it == templates_.end() ? nullptr : &*it;
}

const Preset* StagePlotRegistry::find_preset(std::string_view id) const {
    const auto it = std::find_if(
        presets_.begin(), presets_.end(),
        [id](const Preset& item) { return item.id == id; });
    return it == presets_.end() ? nullptr : &*it;
}

const StagePlot* StagePlotRegistry::find_plot(std::string_view id) const {
    const auto it = std::find_if(
        plots_.begin(), plots_.end(),
        [id](const StagePlot& item) { return item.id == id; });
    return it == plots_.end() ? nullptr : &*it;
}

const std::vector<FixtureTemplate>&
StagePlotRegistry::templates() const noexcept {
    return templates_;
}

const std::vector<Preset>& StagePlotRegistry::presets() const noexcept {
    return presets_;
}

const std::vector<StagePlot>& StagePlotRegistry::plots() const noexcept {
    return plots_;
}

bool StagePlotRegistry::apply_preset(std::string_view plot_id,
                                     std::string_view preset_id) {
    const auto plot_it = std::find_if(
        plots_.begin(), plots_.end(),
        [plot_id](const StagePlot& item) { return item.id == plot_id; });
    const auto preset_it = std::find_if(
        presets_.begin(), presets_.end(),
        [preset_id](const Preset& item) { return item.id == preset_id; });
    if (plot_it == plots_.end() || preset_it == presets_.end()) {
        return false;
    }
    StagePlot updated = *plot_it;
    updated.fixtures = preset_it->fixtures;
    if (!valid(updated)) {
        return false;
    }
    *plot_it = std::move(updated);
    return true;
}

Profile StagePlotRegistry::profile() const {
    return {templates_, presets_};
}

}  // namespace lumen::stagedata
