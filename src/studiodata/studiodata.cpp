#include "lumen/studiodata/studiodata.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <limits>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::studiodata {
namespace {

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const auto end = text.find(delimiter, start);
        if (end == std::string_view::npos) {
            parts.push_back(text.substr(start));
            break;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

char hex_digit(unsigned value) {
    constexpr char digits[] = "0123456789abcdef";
    return digits[value & 0x0fU];
}

std::string to_hex(std::string_view text) {
    std::string result;
    result.reserve(text.size() * 2);
    for (const unsigned char byte : text) {
        result.push_back(hex_digit(byte >> 4U));
        result.push_back(hex_digit(byte));
    }
    return result;
}

std::string values_to_hex(const std::vector<std::uint8_t>& values) {
    std::string result;
    result.reserve(values.size() * 2);
    for (const auto value : values) {
        result.push_back(hex_digit(value >> 4U));
        result.push_back(hex_digit(value));
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool from_hex(std::string_view text, std::string& output) {
    if (text.size() % 2 != 0) {
        return false;
    }
    output.clear();
    output.reserve(text.size() / 2);
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int high = hex_value(text[i]);
        const int low = hex_value(text[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

bool values_from_hex(std::string_view text,
                     std::vector<std::uint8_t>& output) {
    std::string bytes;
    if (!from_hex(text, bytes)) {
        return false;
    }
    output.clear();
    output.reserve(bytes.size());
    for (const unsigned char byte : bytes) {
        output.push_back(byte);
    }
    return true;
}

bool parse_unsigned(std::string_view text, std::uint32_t& output) {
    if (text.empty()) {
        return false;
    }
    std::uint32_t value = 0;
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    output = value;
    return true;
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char c : text) {
        result.push_back(static_cast<char>(std::tolower(c)));
    }
    return result;
}

bool contains_folded(std::string_view text, std::string_view query) {
    return lower_ascii(text).find(lower_ascii(query)) != std::string::npos;
}

bool decode_text(std::string_view encoded,
                 std::string& output,
                 std::string* error) {
    if (!from_hex(encoded, output)) {
        return fail(error, "invalid hexadecimal text field");
    }
    return true;
}

bool read_document(
    std::string_view text,
    std::string_view expected_magic,
    std::vector<std::vector<std::string_view>>& records,
    std::string* error) {
    records.clear();
    bool header_seen = false;
    std::size_t start = 0;

    while (start <= text.size()) {
        const auto end = text.find('\n', start);
        auto line = text.substr(
            start, end == std::string_view::npos ? text.size() - start
                                                 : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }

        if (!line.empty()) {
            const auto fields = split(line, '|');
            if (!header_seen) {
                if (fields.size() != 2 || fields[0] != expected_magic ||
                    fields[1] != "1") {
                    return fail(error, "invalid document header or version");
                }
                header_seen = true;
            } else {
                records.push_back(fields);
            }
        }

        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }

    if (!header_seen) {
        return fail(error, "document is empty");
    }
    return true;
}

void append_definition(std::string& output,
                       const FixtureDefinition& definition) {
    output += "D|" + to_hex(definition.id) + "|" +
              to_hex(definition.manufacturer) + "|" +
              to_hex(definition.model) + "|" + to_hex(definition.mode) + "|" +
              std::to_string(definition.channels.size());
    for (const auto& channel : definition.channels) {
        output += "|" + to_hex(channel.name) + "|" +
                  std::to_string(channel.default_value);
    }
    output.push_back('\n');
}

void append_fixture(std::string& output, const Fixture& fixture) {
    output += "F|" + to_hex(fixture.id) + "|" +
              to_hex(fixture.definition_id) + "|" + to_hex(fixture.name) +
              "|" + std::to_string(fixture.universe) + "|" +
              std::to_string(fixture.address) + "|" +
              values_to_hex(fixture.values) + "\n";
}

void append_value_set(std::string& output,
                      char record_type,
                      const ValueSet& value_set) {
    output.push_back(record_type);
    output += "|" + to_hex(value_set.id) + "|" + to_hex(value_set.name) +
              "|" + to_hex(value_set.definition_id) + "|" +
              values_to_hex(value_set.values) + "\n";
}

bool parse_definition(const std::vector<std::string_view>& fields,
                      StudioData& data,
                      std::string* error) {
    if (fields.size() < 6 || fields[0] != "D") {
        return fail(error, "invalid fixture definition record");
    }

    std::uint32_t count = 0;
    if (!parse_unsigned(fields[5], count) || count == 0 || count > 512 ||
        fields.size() != 6 + static_cast<std::size_t>(count) * 2) {
        return fail(error, "invalid fixture definition channel count");
    }

    FixtureDefinition definition;
    if (!decode_text(fields[1], definition.id, error) ||
        !decode_text(fields[2], definition.manufacturer, error) ||
        !decode_text(fields[3], definition.model, error) ||
        !decode_text(fields[4], definition.mode, error)) {
        return false;
    }

    definition.channels.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        Channel channel;
        if (!decode_text(fields[6 + i * 2], channel.name, error)) {
            return false;
        }
        std::uint32_t default_value = 0;
        if (!parse_unsigned(fields[7 + i * 2], default_value) ||
            default_value > 255) {
            return fail(error, "invalid channel default value");
        }
        channel.default_value = static_cast<std::uint8_t>(default_value);
        definition.channels.push_back(std::move(channel));
    }

    return data.add_definition(std::move(definition), error);
}

bool parse_fixture(const std::vector<std::string_view>& fields,
                   StudioData& data,
                   std::string* error) {
    if (fields.size() != 7 || fields[0] != "F") {
        return fail(error, "invalid fixture record");
    }

    Fixture fixture;
    if (!decode_text(fields[1], fixture.id, error) ||
        !decode_text(fields[2], fixture.definition_id, error) ||
        !decode_text(fields[3], fixture.name, error) ||
        !values_from_hex(fields[6], fixture.values)) {
        if (error != nullptr && error->empty()) {
            *error = "invalid fixture values";
        }
        return false;
    }

    std::uint32_t universe = 0;
    std::uint32_t address = 0;
    if (!parse_unsigned(fields[4], universe) ||
        !parse_unsigned(fields[5], address) ||
        universe > std::numeric_limits<std::uint16_t>::max() ||
        address > std::numeric_limits<std::uint16_t>::max()) {
        return fail(error, "invalid fixture location");
    }

    fixture.universe = static_cast<std::uint16_t>(universe);
    fixture.address = static_cast<std::uint16_t>(address);
    return data.add_fixture(std::move(fixture), error);
}

bool parse_value_set(const std::vector<std::string_view>& fields,
                     char expected_type,
                     StudioData& data,
                     std::string* error) {
    if (fields.size() != 5 || fields[0].size() != 1 ||
        fields[0][0] != expected_type) {
        return fail(error, "invalid preset or template record");
    }

    ValueSet value_set;
    if (!decode_text(fields[1], value_set.id, error) ||
        !decode_text(fields[2], value_set.name, error) ||
        !decode_text(fields[3], value_set.definition_id, error) ||
        !values_from_hex(fields[4], value_set.values)) {
        if (error != nullptr && error->empty()) {
            *error = "invalid preset or template values";
        }
        return false;
    }

    return expected_type == 'P'
               ? data.add_preset(std::move(value_set), error)
               : data.add_template(std::move(value_set), error);
}

bool values_match_definition(const FixtureDefinition& definition,
                             std::vector<std::uint8_t>& values) {
    if (values.empty()) {
        values.reserve(definition.channels.size());
        for (const auto& channel : definition.channels) {
            values.push_back(channel.default_value);
        }
    }
    return values.size() == definition.channels.size();
}

}  // namespace

bool StudioData::add_definition(FixtureDefinition definition,
                               std::string* error) {
    clear_error(error);
    if (definition.id.empty() || definition.manufacturer.empty() ||
        definition.model.empty() || definition.mode.empty() ||
        definition.channels.empty() || definition.channels.size() > 512) {
        return fail(error, "definition fields and channels must be present");
    }

    std::set<std::string> channel_names;
    for (const auto& channel : definition.channels) {
        if (channel.name.empty() || !channel_names.insert(channel.name).second) {
            return fail(error, "channel names must be non-empty and unique");
        }
    }

    if (definitions_.contains(definition.id)) {
        return fail(error, "fixture definition ID already exists");
    }
    definitions_.emplace(definition.id, std::move(definition));
    return true;
}

bool StudioData::add_fixture(Fixture fixture, std::string* error) {
    clear_error(error);
    if (fixture.id.empty() || fixture.name.empty()) {
        return fail(error, "fixture ID and name must be present");
    }
    if (fixtures_.contains(fixture.id)) {
        return fail(error, "fixture ID already exists");
    }

    const auto* definition = find_definition(fixture.definition_id);
    if (definition == nullptr) {
        return fail(error, "fixture definition was not found");
    }
    if (fixture.universe == 0 || fixture.universe > 63999 ||
        fixture.address == 0 || fixture.address > 512 ||
        static_cast<std::size_t>(fixture.address) +
                definition->channels.size() - 1 >
            512) {
        return fail(error, "fixture universe or address is out of range");
    }
    if (!values_match_definition(*definition, fixture.values)) {
        return fail(error, "fixture value count does not match its definition");
    }

    const std::uint32_t start = fixture.address;
    const std::uint32_t end =
        start + static_cast<std::uint32_t>(definition->channels.size()) - 1;
    for (const auto& [id, other] : fixtures_) {
        (void)id;
        if (other.universe != fixture.universe) {
            continue;
        }
        const auto* other_definition = find_definition(other.definition_id);
        if (other_definition == nullptr) {
            continue;
        }
        const std::uint32_t other_start = other.address;
        const std::uint32_t other_end =
            other_start +
            static_cast<std::uint32_t>(other_definition->channels.size()) - 1;
        if (start <= other_end && other_start <= end) {
            return fail(error, "fixture address overlaps another fixture");
        }
    }

    fixtures_.emplace(fixture.id, std::move(fixture));
    return true;
}

bool StudioData::add_preset(ValueSet preset, std::string* error) {
    clear_error(error);
    if (preset.id.empty() || preset.name.empty()) {
        return fail(error, "preset ID and name must be present");
    }
    if (presets_.contains(preset.id)) {
        return fail(error, "preset ID already exists");
    }
    const auto* definition = find_definition(preset.definition_id);
    if (definition == nullptr) {
        return fail(error, "preset definition was not found");
    }
    if (!values_match_definition(*definition, preset.values)) {
        return fail(error, "preset value count does not match its definition");
    }
    presets_.emplace(preset.id, std::move(preset));
    return true;
}

bool StudioData::add_template(ValueSet fixture_template,
                              std::string* error) {
    clear_error(error);
    if (fixture_template.id.empty() || fixture_template.name.empty()) {
        return fail(error, "template ID and name must be present");
    }
    if (templates_.contains(fixture_template.id)) {
        return fail(error, "template ID already exists");
    }
    const auto* definition = find_definition(fixture_template.definition_id);
    if (definition == nullptr) {
        return fail(error, "template definition was not found");
    }
    if (!values_match_definition(*definition, fixture_template.values)) {
        return fail(error, "template value count does not match its definition");
    }
    templates_.emplace(fixture_template.id, std::move(fixture_template));
    return true;
}

bool StudioData::instantiate_template(std::string_view template_id,
                                     std::string fixture_id,
                                     std::string fixture_name,
                                     std::uint16_t universe,
                                     std::uint16_t address,
                                     std::string* error) {
    clear_error(error);
    const auto* fixture_template = find_template(template_id);
    if (fixture_template == nullptr) {
        return fail(error, "fixture template was not found");
    }
    Fixture fixture;
    fixture.id = std::move(fixture_id);
    fixture.definition_id = fixture_template->definition_id;
    fixture.name = std::move(fixture_name);
    fixture.universe = universe;
    fixture.address = address;
    fixture.values = fixture_template->values;
    return add_fixture(std::move(fixture), error);
}

bool StudioData::apply_preset(std::string_view fixture_id,
                              std::string_view preset_id,
                              std::string* error) {
    clear_error(error);
    const auto fixture_it = fixtures_.find(fixture_id);
    if (fixture_it == fixtures_.end()) {
        return fail(error, "fixture was not found");
    }
    const auto preset_it = presets_.find(preset_id);
    if (preset_it == presets_.end()) {
        return fail(error, "preset was not found");
    }
    if (fixture_it->second.definition_id != preset_it->second.definition_id) {
        return fail(error, "preset definition does not match the fixture");
    }
    fixture_it->second.values = preset_it->second.values;
    return true;
}

const DefinitionRegistry& StudioData::definitions() const noexcept {
    return definitions_;
}

const FixtureRegistry& StudioData::fixtures() const noexcept {
    return fixtures_;
}

const ValueSetRegistry& StudioData::presets() const noexcept {
    return presets_;
}

const ValueSetRegistry& StudioData::templates() const noexcept {
    return templates_;
}

const FixtureDefinition* StudioData::find_definition(
    std::string_view id) const {
    const auto it = definitions_.find(id);
    return it == definitions_.end() ? nullptr : &it->second;
}

const Fixture* StudioData::find_fixture(std::string_view id) const {
    const auto it = fixtures_.find(id);
    return it == fixtures_.end() ? nullptr : &it->second;
}

const ValueSet* StudioData::find_preset(std::string_view id) const {
    const auto it = presets_.find(id);
    return it == presets_.end() ? nullptr : &it->second;
}

const ValueSet* StudioData::find_template(std::string_view id) const {
    const auto it = templates_.find(id);
    return it == templates_.end() ? nullptr : &it->second;
}

std::vector<Fixture> StudioData::search_fixtures(
    const FixtureFilter& filter) const {
    const auto query = lower_ascii(filter.query);
    const auto manufacturer = lower_ascii(filter.manufacturer);
    const auto definition_id = lower_ascii(filter.definition_id);
    const auto mode = lower_ascii(filter.mode);

    std::vector<Fixture> results;
    for (const auto& [id, fixture] : fixtures_) {
        const auto* definition = find_definition(fixture.definition_id);
        if (definition == nullptr) {
            continue;
        }
        if (filter.universe && fixture.universe != *filter.universe) {
            continue;
        }
        if (!manufacturer.empty() &&
            lower_ascii(definition->manufacturer) != manufacturer) {
            continue;
        }
        if (!definition_id.empty() &&
            lower_ascii(definition->id) != definition_id) {
            continue;
        }
        if (!mode.empty() && lower_ascii(definition->mode) != mode) {
            continue;
        }

        if (!query.empty() &&
            lower_ascii(id).find(query) == std::string::npos &&
            !contains_folded(fixture.name, filter.query) &&
            !contains_folded(definition->id, filter.query) &&
            !contains_folded(definition->manufacturer, filter.query) &&
            !contains_folded(definition->model, filter.query) &&
            !contains_folded(definition->mode, filter.query)) {
            continue;
        }
        results.push_back(fixture);
    }

    const auto compare_string = [](std::string_view left,
                                   std::string_view right) {
        const auto a = lower_ascii(left);
        const auto b = lower_ascii(right);
        if (a < b) {
            return -1;
        }
        if (a > b) {
            return 1;
        }
        return 0;
    };

    std::sort(results.begin(), results.end(),
              [&](const Fixture& left, const Fixture& right) {
                  int order = 0;
                  const auto* left_definition =
                      find_definition(left.definition_id);
                  const auto* right_definition =
                      find_definition(right.definition_id);
                  switch (filter.sort) {
                      case SortField::Id:
                          order = compare_string(left.id, right.id);
                          break;
                      case SortField::Name:
                          order = compare_string(left.name, right.name);
                          break;
                      case SortField::Manufacturer:
                          order = compare_string(left_definition->manufacturer,
                                                 right_definition->manufacturer);
                          break;
                      case SortField::Model:
                          order = compare_string(left_definition->model,
                                                 right_definition->model);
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
                  }
                  if (order == 0) {
                      order = compare_string(left.id, right.id);
                  }
                  return filter.ascending ? order < 0 : order > 0;
              });
    return results;
}

std::string export_fixtures(const StudioData& data) {
    std::string output = "LSF|1\n";
    for (const auto& [id, fixture] : data.fixtures()) {
        (void)id;
        append_fixture(output, fixture);
    }
    return output;
}

bool import_fixtures(std::string_view text,
                     StudioData& data,
                     std::string* error) {
    clear_error(error);
    std::vector<std::vector<std::string_view>> records;
    if (!read_document(text, "LSF", records, error)) {
        return false;
    }

    StudioData candidate = data;
    for (const auto& fields : records) {
        if (fields.empty() || fields[0] != "F" ||
            !parse_fixture(fields, candidate, error)) {
            if (error != nullptr && error->empty()) {
                *error = "fixture import accepts only fixture records";
            }
            return false;
        }
    }
    data = std::move(candidate);
    return true;
}

std::string encode_profile(const StudioData& data) {
    std::string output = "LSP|1\n";
    for (const auto& [id, definition] : data.definitions()) {
        (void)id;
        append_definition(output, definition);
    }
    for (const auto& [id, fixture_template] : data.templates()) {
        (void)id;
        append_value_set(output, 'T', fixture_template);
    }
    for (const auto& [id, preset] : data.presets()) {
        (void)id;
        append_value_set(output, 'P', preset);
    }
    for (const auto& [id, fixture] : data.fixtures()) {
        (void)id;
        append_fixture(output, fixture);
    }
    return output;
}

bool decode_profile(std::string_view text,
                    StudioData& data,
                    std::string* error) {
    clear_error(error);
    std::vector<std::vector<std::string_view>> records;
    if (!read_document(text, "LSP", records, error)) {
        return false;
    }

    StudioData candidate;
    for (const auto& fields : records) {
        if (!fields.empty() && fields[0] == "D" &&
            !parse_definition(fields, candidate, error)) {
            return false;
        }
    }
    for (const auto& fields : records) {
        if (fields.empty()) {
            return fail(error, "empty profile record");
        }
        if (fields[0] == "D") {
            continue;
        }
        if (fields[0] == "T") {
            if (!parse_value_set(fields, 'T', candidate, error)) {
                return false;
            }
        } else if (fields[0] == "P") {
            if (!parse_value_set(fields, 'P', candidate, error)) {
                return false;
            }
        } else if (fields[0] == "F") {
            if (!parse_fixture(fields, candidate, error)) {
                return false;
            }
        } else {
            return fail(error, "unknown profile record type");
        }
    }

    data = std::move(candidate);
    return true;
}

}  // namespace lumen::studiodata
