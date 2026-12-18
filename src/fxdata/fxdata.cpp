#include "lumen/fxdata/fxdata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace lumen::fxdata {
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

std::string lower(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(static_cast<char>(
            ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch));
    }
    return result;
}

bool contains(std::string_view value, std::string_view query) {
    return lower(value).find(lower(query)) != std::string::npos;
}

bool finite(double value) {
    return std::isfinite(value);
}

bool valid_definition(const EffectDefinition& definition, std::string* error) {
    if (definition.id.empty() || definition.name.empty() ||
        definition.category.empty()) {
        return fail(error, "effect id, name, and category are required");
    }

    std::map<std::string, bool, std::less<>> keys;
    for (const auto& spec : definition.parameters) {
        if (spec.key.empty() || keys.contains(spec.key)) {
            return fail(error, "parameter keys must be nonempty and unique");
        }
        if (!finite(spec.minimum) || !finite(spec.maximum) ||
            !finite(spec.default_value) || spec.minimum > spec.maximum ||
            spec.default_value < spec.minimum ||
            spec.default_value > spec.maximum) {
            return fail(error, "invalid parameter range or default");
        }
        if (spec.integer &&
            std::trunc(spec.default_value) != spec.default_value) {
            return fail(error, "integer parameter has a fractional default");
        }
        keys.emplace(spec.key, true);
    }
    return true;
}

const ParameterSpec* find_spec(
    const EffectDefinition& definition,
    std::string_view key) {
    const auto found = std::find_if(
        definition.parameters.begin(),
        definition.parameters.end(),
        [key](const ParameterSpec& spec) { return spec.key == key; });
    return found == definition.parameters.end() ? nullptr : &*found;
}

bool valid_value(const ParameterSpec& spec, double value) {
    return finite(value) && value >= spec.minimum && value <= spec.maximum &&
           (!spec.integer || std::trunc(value) == value);
}

bool validate_template_values(
    const EffectTemplate& item,
    std::string* error) {
    if (item.id.empty() || item.effect_id.empty()) {
        return fail(error, "template id and effect id are required");
    }
    for (const auto& [key, value] : item.values) {
        if (key.empty() || !finite(value)) {
            return fail(error, "template keys must be nonempty and values finite");
        }
    }
    return true;
}

bool unreserved(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
           ch == '.' || ch == '~';
}

std::string encode_field(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : value) {
        if (unreserved(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(hex[ch >> 4]);
            result.push_back(hex[ch & 0x0F]);
        }
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

std::optional<std::string> decode_field(
    std::string_view value,
    std::string* error) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%') {
            if (i + 2 >= value.size()) {
                fail(error, "incomplete percent escape");
                return std::nullopt;
            }
            const int high = hex_value(value[i + 1]);
            const int low_digit = hex_value(value[i + 2]);
            if (high < 0 || low_digit < 0) {
                fail(error, "invalid percent escape");
                return std::nullopt;
            }
            result.push_back(static_cast<char>((high << 4) | low_digit));
            i += 2;
        } else if (unreserved(static_cast<unsigned char>(value[i]))) {
            result.push_back(value[i]);
        } else {
            fail(error, "unescaped character in encoded field");
            return std::nullopt;
        }
    }
    return result;
}

std::optional<std::string> number_text(double value) {
    char buffer[64]{};
    const auto result = std::to_chars(
        buffer,
        buffer + sizeof(buffer),
        value,
        std::chars_format::general,
        std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return std::nullopt;
    }
    return std::string(buffer, result.ptr);
}

std::optional<double> parse_number(std::string_view text) {
    if (text.empty()) return std::nullopt;
    double value{};
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), value,
        std::chars_format::general);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        !finite(value)) {
        return std::nullopt;
    }
    return value;
}

std::vector<std::string_view> fields(std::string_view line) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (true) {
        const auto tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            result.push_back(line.substr(start));
            return result;
        }
        result.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

std::vector<std::string_view> lines(std::string_view text) {
    std::vector<std::string_view> result;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto end = text.find('\n', start);
        auto line = end == std::string_view::npos
                        ? text.substr(start)
                        : text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        result.push_back(line);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return result;
}

}  // namespace

bool Registry::add(EffectDefinition definition, std::string* error) {
    clear_error(error);
    if (!valid_definition(definition, error)) return false;
    if (definitions_.contains(definition.id)) {
        return fail(error, "effect id already exists");
    }
    definitions_.emplace(definition.id, std::move(definition));
    return true;
}

const EffectDefinition* Registry::find(std::string_view id) const {
    const auto found = definitions_.find(id);
    return found == definitions_.end() ? nullptr : &found->second;
}

std::vector<EffectDefinition> Registry::all() const {
    std::vector<EffectDefinition> result;
    result.reserve(definitions_.size());
    for (const auto& [id, definition] : definitions_) {
        static_cast<void>(id);
        result.push_back(definition);
    }
    return result;
}

std::vector<EffectDefinition> Registry::search(
    std::string_view query,
    std::string_view category) const {
    std::vector<EffectDefinition> result;
    for (const auto& [id, definition] : definitions_) {
        if ((!category.empty() && lower(category) != lower(definition.category)) ||
            (!query.empty() && !contains(id, query) &&
             !contains(definition.name, query) &&
             !contains(definition.category, query))) {
            continue;
        }
        result.push_back(definition);
    }
    return result;
}

bool TemplateLibrary::add(EffectTemplate item, std::string* error) {
    clear_error(error);
    if (!validate_template_values(item, error)) return false;
    if (templates_.contains(item.id)) {
        return fail(error, "template id already exists");
    }
    templates_.emplace(item.id, std::move(item));
    return true;
}

const EffectTemplate* TemplateLibrary::find(std::string_view id) const {
    const auto found = templates_.find(id);
    return found == templates_.end() ? nullptr : &found->second;
}

std::vector<EffectTemplate> TemplateLibrary::all() const {
    std::vector<EffectTemplate> result;
    result.reserve(templates_.size());
    for (const auto& [id, item] : templates_) {
        static_cast<void>(id);
        result.push_back(item);
    }
    return result;
}

std::vector<EffectTemplate> TemplateLibrary::search(
    std::string_view query,
    std::string_view effect_id) const {
    std::vector<EffectTemplate> result;
    for (const auto& [id, item] : templates_) {
        if ((!effect_id.empty() && lower(effect_id) != lower(item.effect_id)) ||
            (!query.empty() && !contains(id, query) &&
             !contains(item.name, query) &&
             !contains(item.effect_id, query))) {
            continue;
        }
        result.push_back(item);
    }
    return result;
}

std::vector<EffectDefinition> sort_effects(
    std::vector<EffectDefinition> items,
    EffectSort field,
    bool ascending) {
    const auto key = [field](const EffectDefinition& item) {
        switch (field) {
            case EffectSort::Name: return lower(item.name);
            case EffectSort::Category: return lower(item.category);
            case EffectSort::Id: return lower(item.id);
        }
        return lower(item.id);
    };
    std::stable_sort(items.begin(), items.end(), [&](const auto& left,
                                                     const auto& right) {
        const auto left_key = key(left);
        const auto right_key = key(right);
        const auto left_tie = lower(left.id);
        const auto right_tie = lower(right.id);
        const bool less = left_key == right_key
                              ? left_tie < right_tie
                              : left_key < right_key;
        const bool greater = left_key == right_key
                                 ? left_tie > right_tie
                                 : left_key > right_key;
        return ascending ? less : greater;
    });
    return items;
}

std::vector<EffectTemplate> sort_templates(
    std::vector<EffectTemplate> items,
    TemplateSort field,
    bool ascending) {
    const auto key = [field](const EffectTemplate& item) {
        switch (field) {
            case TemplateSort::Name: return lower(item.name);
            case TemplateSort::EffectId: return lower(item.effect_id);
            case TemplateSort::Id: return lower(item.id);
        }
        return lower(item.id);
    };
    std::stable_sort(items.begin(), items.end(), [&](const auto& left,
                                                     const auto& right) {
        const auto left_key = key(left);
        const auto right_key = key(right);
        const auto left_tie = lower(left.id);
        const auto right_tie = lower(right.id);
        const bool less = left_key == right_key
                              ? left_tie < right_tie
                              : left_key < right_key;
        const bool greater = left_key == right_key
                                 ? left_tie > right_tie
                                 : left_key > right_key;
        return ascending ? less : greater;
    });
    return items;
}

Registry make_builtin_registry() {
    Registry registry;
    EffectDefinition phaser{
        "phaser",
        "Phaser",
        "modulation",
        {
            {"rate_hz", 0.01, 8.0, 0.25, false},
            {"depth", 0.0, 1.0, 0.75, false},
            {"stages", 2.0, 12.0, 4.0, true},
            {"feedback", -0.95, 0.95, 0.25, false},
            {"mix", 0.0, 1.0, 0.5, false},
            {"center_hz", 80.0, 4000.0, 800.0, false},
            {"stereo_phase_deg", 0.0, 180.0, 90.0, false},
        }};
    registry.add(std::move(phaser));
    return registry;
}

TemplateLibrary make_builtin_templates() {
    TemplateLibrary library;
    library.add({"classic-sweep", "Classic Sweep", "phaser",
                 {{"rate_hz", 0.24}, {"depth", 0.72}, {"stages", 4.0},
                  {"feedback", 0.2}, {"mix", 0.52}, {"center_hz", 900.0},
                  {"stereo_phase_deg", 90.0}}});
    library.add({"wide-sweep", "Wide Sweep", "phaser",
                 {{"rate_hz", 0.35}, {"depth", 1.0}, {"stages", 8.0},
                  {"feedback", 0.45}, {"mix", 0.65}, {"center_hz", 1100.0},
                  {"stereo_phase_deg", 135.0}}});
    library.add({"subtle-motion", "Subtle Motion", "phaser",
                 {{"rate_hz", 0.12}, {"depth", 0.28}, {"stages", 4.0},
                  {"feedback", 0.12}, {"mix", 0.35}, {"center_hz", 650.0},
                  {"stereo_phase_deg", 90.0}}});
    return library;
}

std::optional<Effect> make_effect(
    const Registry& registry,
    std::string_view effect_id,
    std::string name,
    std::string* error) {
    clear_error(error);
    const auto* definition = registry.find(effect_id);
    if (definition == nullptr) {
        fail(error, "unknown effect id");
        return std::nullopt;
    }
    if (name.empty()) name = definition->name;
    Effect result{definition->id, std::move(name), {}};
    for (const auto& spec : definition->parameters) {
        result.parameters.emplace(spec.key, spec.default_value);
    }
    return result;
}

bool validate_effect(
    const Effect& effect,
    const Registry& registry,
    std::string* error) {
    clear_error(error);
    const auto* definition = registry.find(effect.id);
    if (definition == nullptr) return fail(error, "unknown effect id");

    for (const auto& spec : definition->parameters) {
        const auto value = effect.parameters.find(spec.key);
        if (value == effect.parameters.end()) {
            return fail(error, "effect is missing parameter: " + spec.key);
        }
        if (!valid_value(spec, value->second)) {
            return fail(error, "effect has invalid parameter: " + spec.key);
        }
    }
    for (const auto& [key, value] : effect.parameters) {
        static_cast<void>(value);
        if (find_spec(*definition, key) == nullptr) {
            return fail(error, "effect has unknown parameter: " + key);
        }
    }
    return true;
}

bool set_parameter(
    Effect& effect,
    const Registry& registry,
    std::string_view key,
    double value,
    std::string* error) {
    clear_error(error);
    const auto* definition = registry.find(effect.id);
    if (definition == nullptr) return fail(error, "unknown effect id");
    const auto* spec = find_spec(*definition, key);
    if (spec == nullptr) return fail(error, "unknown parameter key");
    if (!valid_value(*spec, value)) return fail(error, "parameter value out of range");
    const auto found = effect.parameters.find(key);
    if (found == effect.parameters.end()) {
        return fail(error, "effect is missing parameter: " + std::string(key));
    }
    found->second = value;
    return true;
}

bool apply_template(
    Effect& effect,
    const EffectTemplate& item,
    const Registry& registry,
    std::string* error) {
    clear_error(error);
    if (effect.id != item.effect_id) {
        return fail(error, "template effect id does not match");
    }
    if (!validate_effect(effect, registry, error)) return false;
    Effect candidate = effect;
    for (const auto& [key, value] : item.values) {
        if (!set_parameter(candidate, registry, key, value, error)) return false;
    }
    effect = std::move(candidate);
    return true;
}

std::optional<std::string> encode_profile(
    const Profile& profile,
    const Registry& registry,
    std::string* error) {
    clear_error(error);
    for (const auto& effect : profile.effects) {
        if (!validate_effect(effect, registry, error)) return std::nullopt;
    }

    std::string result = "LFXD\t1\nP\t" + encode_field(profile.name) + "\n";
    for (const auto& effect : profile.effects) {
        result += "E\t" + encode_field(effect.id) + "\t" +
                  encode_field(effect.name) + "\n";
        for (const auto& [key, value] : effect.parameters) {
            const auto text = number_text(value);
            if (!text) {
                fail(error, "could not encode parameter value");
                return std::nullopt;
            }
            result += "V\t" + encode_field(key) + "\t" + *text + "\n";
        }
        result += "X\n";
    }
    result += "Z\n";
    return result;
}

std::optional<Profile> decode_profile(
    std::string_view encoded,
    const Registry& registry,
    std::string* error) {
    clear_error(error);
    const auto input_lines = lines(encoded);
    if (input_lines.size() < 3 || input_lines[0] != "LFXD\t1") {
        fail(error, "invalid profile header");
        return std::nullopt;
    }

    const auto profile_fields = fields(input_lines[1]);
    if (profile_fields.size() != 2 || profile_fields[0] != "P") {
        fail(error, "missing profile name record");
        return std::nullopt;
    }
    auto profile_name = decode_field(profile_fields[1], error);
    if (!profile_name) return std::nullopt;
    Profile profile{std::move(*profile_name), {}};
    bool open_effect = false;
    bool ended = false;

    for (std::size_t index = 2; index < input_lines.size(); ++index) {
        const auto record = fields(input_lines[index]);
        if (record[0] == "E") {
            if (open_effect || record.size() != 3) {
                fail(error, "invalid effect record");
                return std::nullopt;
            }
            auto id = decode_field(record[1], error);
            auto name = decode_field(record[2], error);
            if (!id || !name) return std::nullopt;
            if (registry.find(*id) == nullptr) {
                fail(error, "profile references unknown effect id");
                return std::nullopt;
            }
            profile.effects.push_back({std::move(*id), std::move(*name), {}});
            open_effect = true;
        } else if (record[0] == "V") {
            if (!open_effect || record.size() != 3) {
                fail(error, "invalid parameter record");
                return std::nullopt;
            }
            auto key = decode_field(record[1], error);
            const auto value = parse_number(record[2]);
            if (!key || !value) {
                if (error != nullptr && error->empty()) {
                    *error = "invalid numeric parameter value";
                }
                return std::nullopt;
            }
            auto& values = profile.effects.back().parameters;
            if (!values.emplace(std::move(*key), *value).second) {
                fail(error, "duplicate parameter record");
                return std::nullopt;
            }
        } else if (record[0] == "X") {
            if (!open_effect || record.size() != 1 ||
                !validate_effect(profile.effects.back(), registry, error)) {
                if (error != nullptr && error->empty()) {
                    *error = "invalid effect terminator";
                }
                return std::nullopt;
            }
            open_effect = false;
        } else if (record[0] == "Z") {
            if (open_effect || record.size() != 1 ||
                index + 1 != input_lines.size()) {
                fail(error, "invalid profile terminator");
                return std::nullopt;
            }
            ended = true;
            break;
        } else {
            fail(error, "unknown profile record");
            return std::nullopt;
        }
    }

    if (!ended) {
        fail(error, "profile terminator missing");
        return std::nullopt;
    }
    return profile;
}

std::optional<std::string> export_profile(
    const Profile& profile,
    const Registry& registry,
    std::string* error) {
    return encode_profile(profile, registry, error);
}

std::optional<Profile> import_profile(
    std::string_view encoded,
    const Registry& registry,
    std::string* error) {
    return decode_profile(encoded, registry, error);
}

}  // namespace lumen::fxdata
