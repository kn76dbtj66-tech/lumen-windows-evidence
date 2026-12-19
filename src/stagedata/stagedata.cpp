#include "lumen/stagedata/stagedata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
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

bool valid_meta(const std::vector<std::string>& tags,
                const std::string& note) {
    if (tags.size() > 16 || note.size() > 500) return false;
    std::set<std::string> seen;
    for (const auto& tag : tags) {
        if (tag.empty() || tag.size() > 32 || !seen.insert(tag).second)
            return false;
        for (char ch : tag) {
            const bool ok = (ch >= 'a' && ch <= 'z') ||
                            (ch >= '0' && ch <= '9') || ch == '-';
            if (!ok) return false;
        }
    }
    return true;
}

}  // namespace

bool valid(const FixtureTemplate& value) {
    return !value.id.empty() && !value.name.empty() && !value.type.empty() &&
           value.channels >= 1 && value.channels <= 512 &&
           finite_positive(value.width_mm) &&
           finite_positive(value.height_mm) &&
           valid_meta(value.tags, value.note);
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
        !valid_meta(value.tags, value.note) ||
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
        !valid_meta(value.tags, value.note) ||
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
    const auto* existing = find_template(value.id);
    if (existing && existing->locked && !(*existing == value)) return false;
    set_sorted_by_id(templates_, std::move(value));
    return true;
}

bool StagePlotRegistry::set_preset(Preset value) {
    if (!valid(value)) {
        return false;
    }
    const auto* existing = find_preset(value.id);
    if (existing && existing->locked && !(*existing == value)) return false;
    set_sorted_by_id(presets_, std::move(value));
    return true;
}

bool StagePlotRegistry::set_plot(StagePlot value) {
    if (!valid(value)) {
        return false;
    }
    const auto* existing = find_plot(value.id);
    if (existing && existing->locked && !(*existing == value)) return false;
    set_sorted_by_id(plots_, std::move(value));
    return true;
}

bool StagePlotRegistry::erase_plot(std::string_view id) {
    const auto* existing = find_plot(id);
    if (existing && existing->locked) return false;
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
    if (plot_it == plots_.end() || preset_it == presets_.end() ||
        plot_it->locked) {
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

bool StagePlotRegistry::erase_template(std::string_view id) {
    const auto* existing = find_template(id);
    if (!existing || existing->locked) return false;
    templates_.erase(std::remove_if(templates_.begin(), templates_.end(),
        [id](const FixtureTemplate& v) { return v.id == id; }),
        templates_.end());
    return true;
}

bool StagePlotRegistry::erase_preset(std::string_view id) {
    const auto* existing = find_preset(id);
    if (!existing || existing->locked) return false;
    presets_.erase(std::remove_if(presets_.begin(), presets_.end(),
        [id](const Preset& v) { return v.id == id; }), presets_.end());
    return true;
}

const std::vector<std::string>& StagePlotRegistry::order() const noexcept {
    return order_;
}

void StagePlotRegistry::set_order(std::vector<std::string> order) {
    order_ = std::move(order);
}

// ---- Depth (S16.91) ----------------------------------------
struct DepthAccess {
    static std::vector<FixtureTemplate>& templates(StagePlotRegistry& r) { return r.templates_; }
    static std::vector<Preset>& presets(StagePlotRegistry& r) { return r.presets_; }
    static std::vector<StagePlot>& plots(StagePlotRegistry& r) { return r.plots_; }
    static std::vector<std::string>& order(StagePlotRegistry& r) { return r.order_; }
};

namespace {

std::string kind_name(EntryKind kind) {
    switch (kind) {
        case EntryKind::Plot: return "plot";
        case EntryKind::Preset: return "preset";
        case EntryKind::Template: return "template";
    }
    return "plot";
}

bool parse_key(std::string_view key, EntryKind& kind, std::string& id) {
    const auto pos = key.find(':');
    if (pos == std::string_view::npos || pos + 1 >= key.size()) return false;
    const auto k = key.substr(0, pos);
    if (k == "plot") kind = EntryKind::Plot;
    else if (k == "preset") kind = EntryKind::Preset;
    else if (k == "template") kind = EntryKind::Template;
    else return false;
    id = std::string(key.substr(pos + 1));
    return true;
}

struct MetaRef {
    std::vector<std::string>* tags{};
    std::string* note{};
    bool* locked{};
    bool* favorite{};
};

template <typename T>
MetaRef meta_of(T& v) { return {&v.tags, &v.note, &v.locked, &v.favorite}; }

template <typename T>
T* find_in(std::vector<T>& values, std::string_view id) {
    for (auto& v : values) if (v.id == id) return &v;
    return nullptr;
}
template <typename T>
const T* find_in(const std::vector<T>& values, std::string_view id) {
    for (const auto& v : values) if (v.id == id) return &v;
    return nullptr;
}

MetaRef meta_ref(StagePlotRegistry& r, EntryKind kind, std::string_view id) {
    switch (kind) {
        case EntryKind::Plot:
            if (auto* v = find_in(DepthAccess::plots(r), id)) return meta_of(*v);
            break;
        case EntryKind::Preset:
            if (auto* v = find_in(DepthAccess::presets(r), id)) return meta_of(*v);
            break;
        case EntryKind::Template:
            if (auto* v = find_in(DepthAccess::templates(r), id)) return meta_of(*v);
            break;
    }
    throw std::out_of_range("stagedata entry not found: " +
                            entry_key(kind, id));
}

bool entry_exists(const StagePlotRegistry& r, EntryKind kind,
                  std::string_view id) {
    switch (kind) {
        case EntryKind::Plot: return r.find_plot(id) != nullptr;
        case EntryKind::Preset: return r.find_preset(id) != nullptr;
        case EntryKind::Template: return r.find_template(id) != nullptr;
    }
    return false;
}

bool entry_locked(const StagePlotRegistry& r, EntryKind kind,
                  std::string_view id) {
    switch (kind) {
        case EntryKind::Plot: { const auto* v = r.find_plot(id); return v && v->locked; }
        case EntryKind::Preset: { const auto* v = r.find_preset(id); return v && v->locked; }
        case EntryKind::Template: { const auto* v = r.find_template(id); return v && v->locked; }
    }
    return false;
}

void require_unlocked(StagePlotRegistry& r, EntryKind kind,
                      std::string_view id) {
    if (*meta_ref(r, kind, id).locked)
        throw std::invalid_argument("stagedata entry locked: " +
                                    entry_key(kind, id));
}

void require_new_id(const StagePlotRegistry& r, EntryKind kind,
                    std::string_view id) {
    if (id.empty() || id.size() > 64)
        throw std::invalid_argument("stagedata invalid id");
    for (char ch : id) {
        const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                        (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
                        ch == '.';
        if (!ok) throw std::invalid_argument("stagedata invalid id: " +
                                             std::string(id));
    }
    if (entry_exists(r, kind, id))
        throw std::invalid_argument("stagedata duplicate id: " +
                                    entry_key(kind, id));
}

std::string join_csv(const std::vector<std::string>& values) {
    std::string out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) out.push_back(',');
        out += values[i];
    }
    return out;
}

std::vector<std::string> split_csv(std::string_view text) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto pos = text.find(',', start);
        const auto part = text.substr(start, pos == std::string_view::npos
                                                 ? std::string_view::npos
                                                 : pos - start);
        if (!part.empty()) out.emplace_back(part);
        if (pos == std::string_view::npos) break;
        start = pos + 1;
    }
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

SearchEntry make_entry(EntryKind kind, const std::string& id,
                       const std::string& name, std::string detail,
                       const std::vector<std::string>& tags,
                       const std::string& note, bool locked, bool favorite) {
    return {kind, id, name, std::move(detail), tags, note, locked, favorite};
}

std::vector<SearchEntry> all_entries(const StagePlotRegistry& r) {
    std::vector<SearchEntry> out;
    for (const auto& v : r.plots())
        out.push_back(make_entry(EntryKind::Plot, v.id, v.name,
            format_double(v.width_mm) + ";" + format_double(v.height_mm) +
                ";" + std::to_string(v.fixtures.size()),
            v.tags, v.note, v.locked, v.favorite));
    for (const auto& v : r.presets())
        out.push_back(make_entry(EntryKind::Preset, v.id, v.name,
            std::to_string(v.fixtures.size()), v.tags, v.note, v.locked,
            v.favorite));
    for (const auto& v : r.templates())
        out.push_back(make_entry(EntryKind::Template, v.id, v.name,
            v.type + ";" + std::to_string(v.channels) + ";" +
                format_double(v.width_mm) + ";" + format_double(v.height_mm),
            v.tags, v.note, v.locked, v.favorite));
    return out;
}

void append_meta(std::string& out, const char* rec, const std::string& id,
                 const std::string& name, const std::string& extra1,
                 const std::string& extra2, const std::string& extra3,
                 const std::string& extra4, bool locked, bool favorite,
                 const std::string& note,
                 const std::vector<std::string>& tags) {
    append_record(out, {rec, encode_atom(id), encode_atom(name),
                        encode_atom(extra1), encode_atom(extra2),
                        encode_atom(extra3), encode_atom(extra4),
                        locked ? "1" : "0", favorite ? "1" : "0",
                        encode_atom(note), encode_atom(join_csv(tags))});
}

bool parse_meta(const std::vector<std::string_view>& f, std::string& id,
                std::string& name, std::string& e1, std::string& e2,
                std::string& e3, std::string& e4, bool& locked,
                bool& favorite, std::string& note,
                std::vector<std::string>& tags) {
    if (f.size() != 11) return false;
    std::string tags_csv;
    if (!decoded_field(f, 1, id) || !decoded_field(f, 2, name) ||
        !decoded_field(f, 3, e1) || !decoded_field(f, 4, e2) ||
        !decoded_field(f, 5, e3) || !decoded_field(f, 6, e4) ||
        !decoded_field(f, 9, note) || !decoded_field(f, 10, tags_csv))
        return false;
    if ((f[7] != "0" && f[7] != "1") || (f[8] != "0" && f[8] != "1"))
        return false;
    locked = f[7] == "1";
    favorite = f[8] == "1";
    try { tags = normalize_tags(split_csv(tags_csv)); }
    catch (...) { return false; }
    return true;
}

}  // namespace

std::string entry_key(EntryKind kind, std::string_view id) {
    return kind_name(kind) + ":" + std::string(id);
}

std::vector<std::string> normalize_tags(
    const std::vector<std::string>& tags) {
    std::vector<std::string> out;
    for (const auto& raw : tags) {
        std::string tag;
        for (char ch : raw) {
            if (ch == ' ' || ch == '\t') continue;
            tag.push_back(static_cast<char>(
                std::tolower(static_cast<unsigned char>(ch))));
        }
        if (tag.empty()) continue;
        if (tag.size() > 32)
            throw std::invalid_argument("stagedata tag too long: " + tag);
        for (char ch : tag) {
            const bool ok = (ch >= 'a' && ch <= 'z') ||
                            (ch >= '0' && ch <= '9') || ch == '-';
            if (!ok)
                throw std::invalid_argument("stagedata invalid tag: " + raw);
        }
        if (std::find(out.begin(), out.end(), tag) == out.end())
            out.push_back(tag);
    }
    if (out.size() > 16)
        throw std::invalid_argument("stagedata too many tags");
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> registry_order(const StagePlotRegistry& r) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    for (const auto& key : r.order()) {
        EntryKind kind; std::string id;
        if (parse_key(key, kind, id) && entry_exists(r, kind, id) &&
            seen.insert(key).second)
            out.push_back(key);
    }
    for (const auto& e : all_entries(r)) {
        const auto key = entry_key(e.kind, e.name);
        if (seen.insert(key).second) out.push_back(key);
    }
    return out;
}

std::vector<SearchEntry> search_entries_ex(const StagePlotRegistry& r,
                                           const SearchQuery& query) {
    const auto tags_any = normalize_tags(query.tags_any);
    std::vector<SearchEntry> out;
    for (auto& e : all_entries(r)) {
        if (query.kind && e.kind != *query.kind) continue;
        if (query.favorites_only && !e.favorite) continue;
        if (query.locked_only && !e.locked) continue;
        if (!tags_any.empty() &&
            std::none_of(tags_any.begin(), tags_any.end(),
                         [&](const std::string& t) {
                             return std::find(e.tags.begin(), e.tags.end(),
                                              t) != e.tags.end();
                         }))
            continue;
        if (!query.text.empty()) {
            const auto hay = lower(e.name + " " + e.description + " " +
                                   e.detail + " " + e.note + " " +
                                   join_csv(e.tags) + " " + kind_name(e.kind));
            if (hay.find(lower(query.text)) == std::string::npos) continue;
        }
        out.push_back(std::move(e));
    }
    const auto order = registry_order(r);
    std::map<std::string, std::size_t, std::less<>> pos;
    for (std::size_t i = 0; i < order.size(); ++i) pos[order[i]] = i;
    std::stable_sort(out.begin(), out.end(),
                     [&](const SearchEntry& a, const SearchEntry& b) {
        switch (query.order) {
            case SortOrder::NameAscending: return lower(a.name) < lower(b.name);
            case SortOrder::NameDescending: return lower(a.name) > lower(b.name);
            case SortOrder::KindThenName:
                if (a.kind != b.kind) return a.kind < b.kind;
                return lower(a.name) < lower(b.name);
            case SortOrder::Registry:
                return pos[entry_key(a.kind, a.name)] <
                       pos[entry_key(b.kind, b.name)];
            case SortOrder::Favorite:
                if (a.favorite != b.favorite) return a.favorite > b.favorite;
                return lower(a.name) < lower(b.name);
        }
        return false;
    });
    return out;
}

void set_locked(StagePlotRegistry& r, EntryKind kind, std::string_view id,
                bool value) {
    *meta_ref(r, kind, id).locked = value;
}
void set_favorite(StagePlotRegistry& r, EntryKind kind, std::string_view id,
                  bool value) {
    require_unlocked(r, kind, id);
    *meta_ref(r, kind, id).favorite = value;
}
void set_note(StagePlotRegistry& r, EntryKind kind, std::string_view id,
              std::string note) {
    require_unlocked(r, kind, id);
    if (note.size() > 500)
        throw std::invalid_argument("stagedata note too long");
    *meta_ref(r, kind, id).note = std::move(note);
}
void set_tags(StagePlotRegistry& r, EntryKind kind, std::string_view id,
              std::vector<std::string> tags) {
    require_unlocked(r, kind, id);
    *meta_ref(r, kind, id).tags = normalize_tags(tags);
}

void move_entry(StagePlotRegistry& r, EntryKind kind, std::string_view id,
                std::size_t new_index) {
    require_unlocked(r, kind, id);
    auto order = registry_order(r);
    const auto key = entry_key(kind, id);
    const auto it = std::find(order.begin(), order.end(), key);
    if (it == order.end()) throw std::out_of_range("stagedata entry missing");
    order.erase(it);
    if (new_index > order.size())
        throw std::out_of_range("stagedata move index out of range");
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(new_index), key);
    DepthAccess::order(r) = std::move(order);
}

void rename_entry(StagePlotRegistry& r, EntryKind kind, std::string_view id,
                  std::string new_id) {
    require_unlocked(r, kind, id);
    require_new_id(r, kind, new_id);
    if (kind == EntryKind::Template) {
        for (const auto& plot : r.plots())
            if (plot.locked &&
                std::any_of(plot.fixtures.begin(), plot.fixtures.end(),
                            [&](const Fixture& f) {
                                return f.template_id == id;
                            }))
                throw std::invalid_argument(
                    "stagedata locked plot holds template: " + plot.id);
        for (const auto& preset : r.presets())
            if (preset.locked &&
                std::any_of(preset.fixtures.begin(), preset.fixtures.end(),
                            [&](const Fixture& f) {
                                return f.template_id == id;
                            }))
                throw std::invalid_argument(
                    "stagedata locked preset holds template: " + preset.id);
        for (auto& plot : DepthAccess::plots(r))
            for (auto& f : plot.fixtures)
                if (f.template_id == id) f.template_id = new_id;
        for (auto& preset : DepthAccess::presets(r))
            for (auto& f : preset.fixtures)
                if (f.template_id == id) f.template_id = new_id;
    }
    switch (kind) {
        case EntryKind::Plot: find_in(DepthAccess::plots(r), id)->id = new_id; break;
        case EntryKind::Preset: find_in(DepthAccess::presets(r), id)->id = new_id; break;
        case EntryKind::Template: find_in(DepthAccess::templates(r), id)->id = new_id; break;
    }
    auto& order = DepthAccess::order(r);
    for (auto& key : order)
        if (key == entry_key(kind, id)) key = entry_key(kind, new_id);
}

void duplicate_entry(StagePlotRegistry& r, EntryKind kind,
                     std::string_view id, std::string new_id) {
    require_new_id(r, kind, new_id);
    switch (kind) {
        case EntryKind::Plot: {
            const auto* v = r.find_plot(id);
            if (!v) throw std::out_of_range("stagedata plot not found");
            StagePlot copy = *v; copy.id = new_id; copy.locked = false;
            DepthAccess::plots(r).push_back(std::move(copy));
            break;
        }
        case EntryKind::Preset: {
            const auto* v = r.find_preset(id);
            if (!v) throw std::out_of_range("stagedata preset not found");
            Preset copy = *v; copy.id = new_id; copy.locked = false;
            DepthAccess::presets(r).push_back(std::move(copy));
            break;
        }
        case EntryKind::Template: {
            const auto* v = r.find_template(id);
            if (!v) throw std::out_of_range("stagedata template not found");
            FixtureTemplate copy = *v; copy.id = new_id; copy.locked = false;
            DepthAccess::templates(r).push_back(std::move(copy));
            break;
        }
    }
}

void remove_entry(StagePlotRegistry& r, EntryKind kind, std::string_view id) {
    require_unlocked(r, kind, id);
    const bool ok = kind == EntryKind::Plot ? r.erase_plot(id)
                    : kind == EntryKind::Preset ? r.erase_preset(id)
                                                : r.erase_template(id);
    if (!ok) throw std::out_of_range("stagedata entry not found");
    auto& order = DepthAccess::order(r);
    order.erase(std::remove(order.begin(), order.end(),
                            entry_key(kind, id)), order.end());
}

void add_preset_from_plot(StagePlotRegistry& r, std::string_view plot_id,
                          std::string id) {
    const auto* plot = r.find_plot(plot_id);
    if (!plot) throw std::out_of_range("stagedata plot not found");
    require_new_id(r, EntryKind::Preset, id);
    Preset preset;
    preset.id = std::move(id);
    preset.name = plot->name + " preset";
    preset.fixtures = plot->fixtures;
    preset.tags = plot->tags;
    preset.note = "captured from plot " + plot->id;
    if (!r.set_preset(std::move(preset)))
        throw std::invalid_argument("stagedata preset capture invalid");
}

void add_template_from_fixture(StagePlotRegistry& r,
                               std::string_view plot_id,
                               std::string_view fixture_id, std::string id) {
    const auto* plot = r.find_plot(plot_id);
    if (!plot) throw std::out_of_range("stagedata plot not found");
    const Fixture* fixture = nullptr;
    for (const auto& f : plot->fixtures)
        if (f.id == fixture_id) fixture = &f;
    if (!fixture) throw std::out_of_range("stagedata fixture not found");
    require_new_id(r, EntryKind::Template, id);
    FixtureTemplate tpl;
    tpl.id = std::move(id);
    tpl.name = fixture->name;
    tpl.type = fixture->type;
    tpl.channels = 16;
    if (const auto* src = r.find_template(fixture->template_id)) {
        tpl.channels = src->channels;
        tpl.width_mm = src->width_mm;
        tpl.height_mm = src->height_mm;
    }
    tpl.note = "captured from fixture " + fixture->id;
    if (!r.set_template(std::move(tpl)))
        throw std::invalid_argument("stagedata template capture invalid");
}

void instantiate_preset(StagePlotRegistry& r, std::string_view plot_id,
                        std::string_view preset_id) {
    if (!r.find_plot(plot_id))
        throw std::out_of_range("stagedata plot not found");
    if (!r.find_preset(preset_id))
        throw std::out_of_range("stagedata preset not found");
    require_unlocked(r, EntryKind::Plot, plot_id);
    if (!r.apply_preset(plot_id, preset_id))
        throw std::invalid_argument("stagedata preset apply invalid");
}

BatchResult batch_entries(StagePlotRegistry& r,
                          const std::vector<std::string>& ids,
                          std::string_view op, std::string_view value_text,
                          int value_int) {
    static const std::set<std::string> kOps = {
        "delete", "add-tag", "remove-tag", "favorite", "lock",
        "prefix-note"};
    if (!kOps.count(std::string(op)))
        throw std::invalid_argument("stagedata unknown batch op: " +
                                    std::string(op));
    std::vector<std::string> tags;
    if (op == "add-tag" || op == "remove-tag") {
        tags = normalize_tags({std::string(value_text)});
        if (tags.empty())
            throw std::invalid_argument("stagedata batch tag empty");
    }
    BatchResult result;
    result.valid = true;
    std::set<std::string> seen;
    for (const auto& key : ids) {
        if (!seen.insert(key).second) { ++result.skipped; continue; }
        EntryKind kind; std::string id;
        if (!parse_key(key, kind, id) || !entry_exists(r, kind, id)) {
            ++result.missing; continue;
        }
        const bool locked = entry_locked(r, kind, id);
        if (locked && !(op == "lock" && value_int == 0)) {
            ++result.locked; continue;
        }
        try {
            if (op == "delete") remove_entry(r, kind, id);
            else if (op == "lock") set_locked(r, kind, id, value_int != 0);
            else if (op == "favorite")
                set_favorite(r, kind, id, value_int != 0);
            else if (op == "prefix-note") {
                auto* note = meta_ref(r, kind, id).note;
                std::string next = std::string(value_text);
                if (!note->empty()) next += " " + *note;
                if (next.size() > 500) { ++result.skipped; continue; }
                *note = std::move(next);
            } else {
                auto* entry_tags = meta_ref(r, kind, id).tags;
                auto next = *entry_tags;
                if (op == "add-tag") {
                    if (std::find(next.begin(), next.end(), tags[0]) !=
                        next.end()) { ++result.skipped; continue; }
                    next.push_back(tags[0]);
                } else {
                    const auto it = std::find(next.begin(), next.end(), tags[0]);
                    if (it == next.end()) { ++result.skipped; continue; }
                    next.erase(it);
                }
                *entry_tags = normalize_tags(next);
            }
            ++result.changed;
        } catch (const std::invalid_argument&) {
            ++result.skipped;
        }
    }
    return result;
}

StageStats stats(const StagePlotRegistry& r) {
    StageStats out;
    out.plots = r.plots().size();
    out.presets = r.presets().size();
    out.templates = r.templates().size();
    auto diag = [&](std::string msg) {
        ++out.issue_count;
        if (out.diagnostics.size() < 64) out.diagnostics.push_back(std::move(msg));
    };
    std::set<std::string> used_templates;
    for (const auto& e : all_entries(r)) {
        if (e.locked) ++out.locked;
        if (e.favorite) ++out.favorites;
        if (e.tags.empty())
            diag("untagged " + entry_key(e.kind, e.name));
    }
    auto check_fixtures = [&](const std::string& owner,
                              const std::vector<Fixture>& fixtures,
                              double width, double height, bool bounded) {
        std::map<std::string, std::string, std::less<>> names;
        for (const auto& f : fixtures) {
            used_templates.insert(f.template_id);
            if (!f.template_id.empty() && !r.find_template(f.template_id))
                diag(owner + " fixture " + f.id + " missing template " +
                     f.template_id);
            if (bounded && (f.x_mm < 0 || f.x_mm > width || f.y_mm < 0 ||
                            f.y_mm > height))
                diag(owner + " fixture " + f.id + " outside stage bounds");
            const auto it = names.find(lower(f.name));
            if (it != names.end() && it->second != f.type)
                diag(owner + " duplicate fixture name " + f.name +
                     " different type");
            names[lower(f.name)] = f.type;
        }
        for (std::size_t i = 0; i < fixtures.size(); ++i)
            for (std::size_t j = i + 1; j < fixtures.size(); ++j) {
                const auto& a = fixtures[i];
                const auto& b = fixtures[j];
                if (a.universe != b.universe) continue;
                auto footprint = [&](const Fixture& f) {
                    const auto* t = r.find_template(f.template_id);
                    return t ? static_cast<int>(t->channels) : 1;
                };
                const int a_end = a.address + footprint(a) - 1;
                const int b_end = b.address + footprint(b) - 1;
                if (a.address <= b_end && b.address <= a_end)
                    diag(owner + " address overlap " + a.id + "/" + b.id +
                         " universe " + std::to_string(a.universe));
                if (a_end > 512)
                    diag(owner + " fixture " + a.id +
                         " address footprint beyond 512");
            }
    };
    for (const auto& plot : r.plots()) {
        out.fixtures += plot.fixtures.size();
        if (plot.fixtures.empty()) diag("empty plot " + plot.id);
        check_fixtures("plot " + plot.id, plot.fixtures, plot.width_mm,
                       plot.height_mm, true);
    }
    for (const auto& preset : r.presets()) {
        if (preset.fixtures.empty()) diag("empty preset " + preset.id);
        check_fixtures("preset " + preset.id, preset.fixtures, 0, 0, false);
    }
    for (const auto& tpl : r.templates())
        if (!used_templates.count(tpl.id))
            diag("unused template " + tpl.id);
    return out;
}

std::size_t favorite_tag_hits(const StagePlotRegistry& r,
                              const std::vector<std::string>& tags) {
    const auto wanted = normalize_tags(tags);
    std::size_t hits = 0;
    for (const auto& e : all_entries(r))
        if (e.favorite &&
            std::any_of(wanted.begin(), wanted.end(),
                        [&](const std::string& t) {
                            return std::find(e.tags.begin(), e.tags.end(),
                                             t) != e.tags.end();
                        }))
            ++hits;
    return hits;
}

std::string report(const StagePlotRegistry& r, int format) {
    if (format < 0 || format > 2)
        throw std::invalid_argument("stagedata report format invalid");
    const auto st = stats(r);
    std::string out;
    if (format == 1) {
        out = "kind,id,name,detail,tags,locked,favorite,note\n";
        for (const auto& e : all_entries(r)) {
            auto csv = [](std::string v) {
                std::string esc;
                for (char ch : v) {
                    if (ch == '"') esc += "\"\"";
                    else if (ch == '\n') esc.push_back(' ');
                    else esc.push_back(ch);
                }
                return "\"" + esc + "\"";
            };
            out += kind_name(e.kind) + "," + csv(e.name) + "," +
                   csv(e.description) + "," + csv(e.detail) + "," +
                   csv(join_csv(e.tags)) + "," + (e.locked ? "1" : "0") +
                   "," + (e.favorite ? "1" : "0") + "," + csv(e.note) +
                   "\n";
        }
        return out;
    }
    const bool md = format == 2;
    out += md ? "# LUMEN stagedata report\n\n" : "LUMEN stagedata report\n";
    out += "plots " + std::to_string(st.plots) + " presets " +
           std::to_string(st.presets) + " templates " +
           std::to_string(st.templates) + " fixtures " +
           std::to_string(st.fixtures) + " locked " +
           std::to_string(st.locked) + " favorites " +
           std::to_string(st.favorites) + " issues " +
           std::to_string(st.issue_count) +
           " - model only, no rigging load calculation, output blocked, "
           "TX OFF\n";
    if (md) out += "\n| kind | id | name | detail | tags |\n|---|---|---|---|---|\n";
    for (const auto& e : all_entries(r)) {
        if (md)
            out += "| " + kind_name(e.kind) + " | " + e.name + " | " +
                   e.description + " | " + e.detail + " | " +
                   join_csv(e.tags) + " |\n";
        else
            out += kind_name(e.kind) + " " + e.name + " " + e.description +
                   " " + e.detail + " tags=" + join_csv(e.tags) +
                   (e.locked ? " locked" : "") +
                   (e.favorite ? " favorite" : "") + "\n";
    }
    for (const auto& d : st.diagnostics) out += "issue: " + d + "\n";
    return out;
}

Result<std::string> encode_registry(const StagePlotRegistry& r) {
    for (const auto& v : r.templates()) if (!valid(v)) return failure<std::string>("invalid template");
    for (const auto& v : r.presets()) if (!valid(v)) return failure<std::string>("invalid preset");
    for (const auto& v : r.plots()) if (!valid(v)) return failure<std::string>("invalid plot");
    std::string out = "LUMEN-STAGEDATA 2\nsafety noOutput=1 txOff=1\n";
    for (const auto& v : r.templates())
        append_meta(out, "T", v.id, v.name, v.type,
                    std::to_string(v.channels), format_double(v.width_mm),
                    format_double(v.height_mm), v.locked, v.favorite,
                    v.note, v.tags);
    for (const auto& v : r.presets()) {
        append_meta(out, "S", v.id, v.name, "", "", "", "", v.locked,
                    v.favorite, v.note, v.tags);
        for (const auto& f : v.fixtures) append_fixture(out, f, "G", v.id);
    }
    for (const auto& v : r.plots()) {
        append_meta(out, "P", v.id, v.name, format_double(v.width_mm),
                    format_double(v.height_mm), "", "", v.locked, v.favorite,
                    v.note, v.tags);
        for (const auto& f : v.fixtures) append_fixture(out, f, "F", v.id);
    }
    for (const auto& key : registry_order(r))
        append_record(out, {"O", encode_atom(key)});
    out += "END\n";
    return success(std::move(out));
}

Result<StagePlotRegistry> decode_registry(std::string_view data) {
    if (data.rfind("LUMEN_STAGEPROFILE", 0) == 0) {
        auto profile = decode_profile(data);
        if (!profile) return failure<StagePlotRegistry>(profile.error);
        StagePlotRegistry r;
        for (auto& v : profile.value->templates) r.set_template(std::move(v));
        for (auto& v : profile.value->presets) r.set_preset(std::move(v));
        return success(std::move(r));
    }
    if (data.rfind("LUMEN_STAGEPLOT", 0) == 0) {
        auto plot = import_plot(data);
        if (!plot) return failure<StagePlotRegistry>(plot.error);
        StagePlotRegistry r;
        r.set_plot(std::move(*plot.value));
        return success(std::move(r));
    }
    const auto lines = split_lines(data);
    if (lines.size() < 3 || lines[0] != "LUMEN-STAGEDATA 2")
        return failure<StagePlotRegistry>("unsupported stagedata catalog");
    if (lines[1] != "safety noOutput=1 txOff=1")
        return failure<StagePlotRegistry>(
            "stagedata safety row refused (noOutput/txOff must hold)");
    StagePlotRegistry r;
    std::vector<std::string> order;
    bool ended = false;
    for (std::size_t i = 2; i < lines.size(); ++i) {
        if (lines[i] == "END") { ended = true; break; }
        const auto f = split_record(lines[i]);
        if (f.empty()) return failure<StagePlotRegistry>("invalid record");
        std::string id, name, e1, e2, e3, e4, note;
        std::vector<std::string> tags;
        bool locked = false, favorite = false;
        if (f[0] == "T" || f[0] == "S" || f[0] == "P") {
            if (!parse_meta(f, id, name, e1, e2, e3, e4, locked, favorite,
                            note, tags))
                return failure<StagePlotRegistry>("invalid meta record");
            if (f[0] == "T") {
                FixtureTemplate v;
                v.id = id; v.name = name; v.type = e1;
                if (!parse_integer(e2, v.channels) ||
                    !parse_double(e3, v.width_mm) ||
                    !parse_double(e4, v.height_mm))
                    return failure<StagePlotRegistry>("invalid template");
                v.tags = tags; v.note = note; v.locked = locked;
                v.favorite = favorite;
                if (r.find_template(id) || !valid(v))
                    return failure<StagePlotRegistry>("duplicate/invalid template");
                DepthAccess::templates(r).push_back(std::move(v));
            } else if (f[0] == "S") {
                Preset v;
                v.id = id; v.name = name; v.tags = tags; v.note = note;
                v.locked = locked; v.favorite = favorite;
                if (r.find_preset(id) || !valid(v))
                    return failure<StagePlotRegistry>("duplicate/invalid preset");
                DepthAccess::presets(r).push_back(std::move(v));
            } else {
                StagePlot v;
                v.id = id; v.name = name;
                if (!parse_double(e1, v.width_mm) ||
                    !parse_double(e2, v.height_mm))
                    return failure<StagePlotRegistry>("invalid plot size");
                v.tags = tags; v.note = note; v.locked = locked;
                v.favorite = favorite;
                if (r.find_plot(id) || !valid(v))
                    return failure<StagePlotRegistry>("duplicate/invalid plot");
                DepthAccess::plots(r).push_back(std::move(v));
            }
        } else if (f[0] == "G" || f[0] == "F") {
            if (f.size() != 12)
                return failure<StagePlotRegistry>("invalid fixture record");
            std::string owner;
            Fixture fixture;
            if (!decoded_field(f, 1, owner) ||
                !parse_fixture(f, 2, fixture))
                return failure<StagePlotRegistry>("invalid fixture data");
            std::vector<Fixture>* target = nullptr;
            if (f[0] == "G") {
                if (auto* v = find_in(DepthAccess::presets(r), owner))
                    target = &v->fixtures;
            } else {
                if (auto* v = find_in(DepthAccess::plots(r), owner))
                    target = &v->fixtures;
            }
            if (!target)
                return failure<StagePlotRegistry>("fixture owner unknown");
            target->push_back(std::move(fixture));
        } else if (f[0] == "O") {
            std::string key;
            if (f.size() != 2 || !decoded_field(f, 1, key))
                return failure<StagePlotRegistry>("invalid order record");
            EntryKind kind; std::string oid;
            if (!parse_key(key, kind, oid) || !entry_exists(r, kind, oid))
                return failure<StagePlotRegistry>("order key unknown");
            order.push_back(key);
        } else {
            return failure<StagePlotRegistry>("unknown stagedata record");
        }
    }
    if (!ended) return failure<StagePlotRegistry>("catalog truncated");
    for (const auto& v : r.plots()) if (!valid(v)) return failure<StagePlotRegistry>("invalid plot fixtures");
    for (const auto& v : r.presets()) if (!valid(v)) return failure<StagePlotRegistry>("invalid preset fixtures");
    DepthAccess::order(r) = std::move(order);
    return success(std::move(r));
}

ImportResult import_policy(StagePlotRegistry& r, std::string_view text,
                           ImportPolicy policy) {
    auto incoming = decode_registry(text);
    if (!incoming)
        throw std::invalid_argument("stagedata import invalid: " +
                                    incoming.error);
    ImportResult result;
    result.valid = true;
    auto merge = [&](EntryKind kind, const std::string& id, auto insert,
                     auto replace) {
        if (!entry_exists(r, kind, id)) { insert(); ++result.added; return; }
        switch (policy) {
            case ImportPolicy::Reject:
                throw std::invalid_argument(
                    "stagedata import conflict: " + entry_key(kind, id));
            case ImportPolicy::SkipExisting: ++result.skipped; return;
            case ImportPolicy::ReplaceUnlocked:
                if (entry_locked(r, kind, id)) { ++result.skipped; return; }
                replace(); ++result.replaced; return;
            case ImportPolicy::RenameIncoming: {
                std::string base = id + "-import";
                std::string candidate = base;
                int n = 2;
                while (entry_exists(r, kind, candidate))
                    candidate = base + std::to_string(n++);
                insert(candidate); ++result.renamed; return;
            }
        }
    };
    // Atomicity: Reject pre-checks every conflict before mutating.
    if (policy == ImportPolicy::Reject) {
        for (const auto& e : all_entries(*incoming.value))
            if (entry_exists(r, e.kind, e.name))
                throw std::invalid_argument(
                    "stagedata import conflict: " + entry_key(e.kind, e.name));
    }
    for (auto v : incoming.value->templates())
        merge(EntryKind::Template, v.id,
              [&](const std::string& nid = "") {
                  if (!nid.empty()) v.id = nid;
                  DepthAccess::templates(r).push_back(v);
              },
              [&] { *find_in(DepthAccess::templates(r), v.id) = v; });
    for (auto v : incoming.value->presets())
        merge(EntryKind::Preset, v.id,
              [&](const std::string& nid = "") {
                  if (!nid.empty()) v.id = nid;
                  DepthAccess::presets(r).push_back(v);
              },
              [&] { *find_in(DepthAccess::presets(r), v.id) = v; });
    for (auto v : incoming.value->plots())
        merge(EntryKind::Plot, v.id,
              [&](const std::string& nid = "") {
                  if (!nid.empty()) v.id = nid;
                  DepthAccess::plots(r).push_back(v);
              },
              [&] { *find_in(DepthAccess::plots(r), v.id) = v; });
    return result;
}

std::string plot_signature(const StagePlot& plot) {
    std::string sig = std::to_string(static_cast<long long>(plot.width_mm)) +
                      "x" +
                      std::to_string(static_cast<long long>(plot.height_mm));
    for (const auto& f : plot.fixtures)
        sig += "|" + f.type + "@" +
               std::to_string(static_cast<long long>(f.x_mm)) + "," +
               std::to_string(static_cast<long long>(f.y_mm)) + "u" +
               std::to_string(f.universe) + "a" + std::to_string(f.address);
    return sig;
}

PlotProposal propose_plot(const StagePlotRegistry& r,
                          const PlotRequest& request,
                          const TeachFeedback& teach) {
    struct Recipe { const char* key; const char* label; double width;
                    double height; int wash; int beam; int spot; };
    static const Recipe kRecipes[] = {
        {"concert", "Concert", 16000, 10000, 8, 8, 4},
        {"theatre", "Theatre", 14000, 9000, 6, 0, 8},
        {"teatro", "Teatro", 14000, 9000, 6, 0, 8},
        {"worship", "Worship", 12000, 8000, 8, 0, 4},
        {"corporate", "Corporate", 10000, 6000, 6, 0, 4},
        {"festival", "Festival", 20000, 12000, 12, 12, 6},
        {"club", "Club", 8000, 6000, 4, 8, 0},
    };
    const auto purpose = lower(request.purpose);
    const Recipe* recipe = nullptr;
    for (const auto& cand : kRecipes)
        if (purpose.find(cand.key) != std::string::npos) { recipe = &cand; break; }
    const bool recognized = recipe != nullptr;
    if (!recipe) recipe = &kRecipes[0];
    const auto wanted_tags = normalize_tags(request.tags);
    for (int variant = 0; variant < 8; ++variant) {
        PlotProposal out;
        StagePlot& plot = out.plot;
        plot.id = "ai-" + std::string(recipe->key) + "-plot" +
                  (variant ? "-v" + std::to_string(variant + 1) : "");
        plot.name = std::string(recipe->label) + " AI plot";
        plot.width_mm = recipe->width + variant * 1000.0;
        plot.height_mm = recipe->height;
        plot.tags = wanted_tags;
        if (plot.tags.empty()) plot.tags = {recipe->key};
        plot.favorite = request.favorite;
        plot.note = "AI proposal (model only, patch plan, TX OFF)";
        int address = 1;
        int index = 0;
        auto add_row = [&](const char* type, int count, int channels,
                           double y) {
            for (int i = 0; i < count; ++i) {
                Fixture f;
                f.id = "ai-" + std::to_string(++index);
                f.name = std::string(type) + " " + std::to_string(i + 1);
                f.type = type;
                f.universe = 1;
                f.address = static_cast<std::uint16_t>(address);
                address += channels;
                f.x_mm = plot.width_mm * (i + 1) / (count + 1);
                f.y_mm = y;
                f.notes = "ai-proposal";
                plot.fixtures.push_back(std::move(f));
            }
        };
        const int extra = variant;  // teach variant changes the layout
        add_row("wash", recipe->wash + extra, 16, plot.height_mm * 0.25);
        add_row("beam", recipe->beam, 14, plot.height_mm * 0.55);
        add_row("spot", recipe->spot, 18, plot.height_mm * 0.85);
        if (r.find_plot(plot.id)) continue;
        const auto sig = plot_signature(plot);
        if (std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(), sig) !=
            teach.rejected_signatures.end())
            continue;
        out.valid = valid(plot);
        out.score = (recognized ? 60 : 35) +
                    static_cast<int>(std::min<std::size_t>(
                        favorite_tag_hits(r, wanted_tags) * 10, 30)) +
                    (request.favorite ? 5 : 0);
        out.rationale = std::string("purpose ") +
                        (recognized ? recipe->key : "generic concert") +
                        " recipe, " +
                        std::to_string(plot.fixtures.size()) +
                        " fixtures, favorite/tag overlap scored";
        out.explain = out.rationale + "; inputs purpose=" + request.purpose +
                      " tags=" + join_csv(wanted_tags) +
                      "; stage " + format_double(plot.width_mm) + "x" +
                      format_double(plot.height_mm) +
                      "mm; addresses are a patch plan only, "
                      "physicalOutputBlocked=true, output blocked, TX OFF";
        return out;
    }
    PlotProposal out;
    out.valid = false;
    out.explain = "no variant left (teach-rejected or duplicate), "
                  "output blocked, TX OFF";
    return out;
}

std::string preview_plot(const StagePlotRegistry& r, const StagePlot& plot) {
    std::string out = "plot " + plot.id + " " + plot.name + " " +
                      format_double(plot.width_mm) + "x" +
                      format_double(plot.height_mm) + "mm fixtures " +
                      std::to_string(plot.fixtures.size());
    out += valid(plot) ? " valid" : " INVALID";
    if (r.find_plot(plot.id)) out += " duplicate-id";
    StagePlotRegistry probe = r;
    DepthAccess::plots(probe).push_back(plot);
    const auto st = stats(probe);
    out += " issues " + std::to_string(st.issue_count) +
           " physicalOutputBlocked=true TX OFF";
    return out;
}

}  // namespace lumen::stagedata
