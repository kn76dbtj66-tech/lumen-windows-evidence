#include "lumen/macrodata/macrodata.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::macrodata {
namespace {

Result failure(std::string message) {
    return {false, std::move(message)};
}

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

bool validate_macro(const Macro& macro, std::string* error) {
    if (macro.id.empty()) {
        set_error(error, "macro id must not be empty");
        return false;
    }
    if (macro.name.empty()) {
        set_error(error, "macro name must not be empty");
        return false;
    }

    std::set<std::string, std::less<>> tag_ids;
    for (const auto& tag : macro.tags) {
        if (tag.empty()) {
            set_error(error, "macro tags must not be empty");
            return false;
        }
        if (!tag_ids.insert(tag).second) {
            set_error(error, "duplicate macro tag");
            return false;
        }
    }

    std::set<std::string, std::less<>> trigger_ids;
    for (const auto& trigger : macro.triggers) {
        if (trigger.id.empty() || trigger.type.empty()) {
            set_error(error, "trigger id and type must not be empty");
            return false;
        }
        if (!trigger_ids.insert(trigger.id).second) {
            set_error(error, "duplicate trigger id");
            return false;
        }
    }
    return true;
}

bool validate_profile(const Profile& profile, std::string* error) {
    if (profile.id.empty() || profile.name.empty()) {
        set_error(error, "profile id and name must not be empty");
        return false;
    }

    std::set<std::string, std::less<>> macro_ids;
    for (const auto& macro : profile.macros) {
        if (!validate_macro(macro, error)) {
            return false;
        }
        if (!macro_ids.insert(macro.id).second) {
            set_error(error, "duplicate macro id in profile");
            return false;
        }
    }
    return true;
}

unsigned char fold_ascii(unsigned char value) {
    if (value >= static_cast<unsigned char>('A') &&
        value <= static_cast<unsigned char>('Z')) {
        return static_cast<unsigned char>(
            value + static_cast<unsigned char>('a' - 'A'));
    }
    return value;
}

int compare_ascii_ci(std::string_view lhs, std::string_view rhs) {
    const std::size_t common = std::min(lhs.size(), rhs.size());
    for (std::size_t index = 0; index < common; ++index) {
        const auto left =
            fold_ascii(static_cast<unsigned char>(lhs[index]));
        const auto right =
            fold_ascii(static_cast<unsigned char>(rhs[index]));
        if (left < right) {
            return -1;
        }
        if (left > right) {
            return 1;
        }
    }
    if (lhs.size() < rhs.size()) {
        return -1;
    }
    if (lhs.size() > rhs.size()) {
        return 1;
    }
    return 0;
}

bool contains_ascii_ci(std::string_view value, std::string_view needle) {
    if (needle.empty()) {
        return true;
    }
    if (needle.size() > value.size()) {
        return false;
    }

    for (std::size_t start = 0; start <= value.size() - needle.size(); ++start) {
        bool matches = true;
        for (std::size_t offset = 0; offset < needle.size(); ++offset) {
            if (fold_ascii(static_cast<unsigned char>(value[start + offset])) !=
                fold_ascii(static_cast<unsigned char>(needle[offset]))) {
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

bool matches_text(const Macro& macro, std::string_view text) {
    if (text.empty()) {
        return true;
    }
    if (contains_ascii_ci(macro.id, text) ||
        contains_ascii_ci(macro.name, text) ||
        contains_ascii_ci(macro.description, text)) {
        return true;
    }
    for (const auto& tag : macro.tags) {
        if (contains_ascii_ci(tag, text)) {
            return true;
        }
    }
    for (const auto& trigger : macro.triggers) {
        if (contains_ascii_ci(trigger.id, text) ||
            contains_ascii_ci(trigger.type, text) ||
            contains_ascii_ci(trigger.value, text)) {
            return true;
        }
    }
    return false;
}

bool matches(const Macro& macro, const Query& criteria) {
    if (criteria.enabled.has_value() &&
        macro.enabled != criteria.enabled.value()) {
        return false;
    }
    if (!criteria.tag.empty()) {
        const bool has_tag = std::any_of(
            macro.tags.begin(), macro.tags.end(),
            [&criteria](const std::string& tag) {
                return compare_ascii_ci(tag, criteria.tag) == 0;
            });
        if (!has_tag) {
            return false;
        }
    }
    return matches_text(macro, criteria.text);
}

std::string escape_field(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string escaped;
    for (char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        if (byte == static_cast<unsigned char>('%') ||
            byte < 0x20U || byte == 0x7FU) {
            escaped.push_back('%');
            escaped.push_back(hex[byte >> 4U]);
            escaped.push_back(hex[byte & 0x0FU]);
        } else {
            escaped.push_back(raw);
        }
    }
    return escaped;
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

bool unescape_field(std::string_view value, std::string& decoded) {
    decoded.clear();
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
        const auto byte = static_cast<unsigned char>((high << 4) | low);
        decoded.push_back(static_cast<char>(byte));
        index += 2;
    }
    return true;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return fields;
}

bool decode_fields(const std::vector<std::string_view>& fields,
                   std::size_t start,
                   std::vector<std::string>& decoded) {
    decoded.clear();
    for (std::size_t index = start; index < fields.size(); ++index) {
        std::string value;
        if (!unescape_field(fields[index], value)) {
            return false;
        }
        decoded.push_back(std::move(value));
    }
    return true;
}

bool parse_flag(std::string_view value, bool& flag) {
    if (value == "0") {
        flag = false;
        return true;
    }
    if (value == "1") {
        flag = true;
        return true;
    }
    return false;
}

} // namespace

Result encode_profile(const Profile& profile, std::string& encoded) {
    std::string error;
    if (!validate_profile(profile, &error)) {
        return failure(std::move(error));
    }

    Profile canonical = profile;
    std::sort(canonical.macros.begin(), canonical.macros.end(),
              [](const Macro& lhs, const Macro& rhs) {
                  return lhs.id < rhs.id;
              });
    for (auto& macro : canonical.macros) {
        std::sort(macro.tags.begin(), macro.tags.end());
        std::sort(macro.triggers.begin(), macro.triggers.end(),
                  [](const Trigger& lhs, const Trigger& rhs) {
                      return lhs.id < rhs.id;
                  });
    }

    std::string output;
    output += "LUMEN-MACRO-PROFILE\t1\n";
    output += "P\t";
    output += escape_field(canonical.id);
    output += '\t';
    output += escape_field(canonical.name);
    output += '\n';

    for (const auto& macro : canonical.macros) {
        output += "M\t";
        output += escape_field(macro.id);
        output += '\t';
        output += escape_field(macro.name);
        output += '\t';
        output += escape_field(macro.description);
        output += '\t';
        output += macro.enabled ? "1\n" : "0\n";

        for (const auto& tag : macro.tags) {
            output += "G\t";
            output += escape_field(macro.id);
            output += '\t';
            output += escape_field(tag);
            output += '\n';
        }
        for (const auto& trigger : macro.triggers) {
            output += "T\t";
            output += escape_field(macro.id);
            output += '\t';
            output += escape_field(trigger.id);
            output += '\t';
            output += escape_field(trigger.type);
            output += '\t';
            output += escape_field(trigger.value);
            output += '\t';
            output += trigger.enabled ? "1\n" : "0\n";
        }
    }

    encoded = std::move(output);
    return {true, {}};
}

Result decode_profile(std::string_view encoded, Profile& profile) {
    std::istringstream input{std::string(encoded)};
    std::string line;
    Profile decoded;
    bool saw_header = false;
    bool saw_profile = false;
    std::map<std::string, std::size_t, std::less<>> macro_positions;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto fields = split_fields(line);

        if (!saw_header) {
            if (fields.size() != 2 ||
                fields[0] != "LUMEN-MACRO-PROFILE" || fields[1] != "1") {
                return failure("invalid profile header");
            }
            saw_header = true;
            continue;
        }

        if (!saw_profile) {
            if (fields.size() != 3 || fields[0] != "P") {
                return failure("profile metadata record is missing");
            }
            std::vector<std::string> values;
            if (!decode_fields(fields, 1, values)) {
                return failure("invalid escape in profile metadata");
            }
            decoded.id = std::move(values[0]);
            decoded.name = std::move(values[1]);
            saw_profile = true;
            continue;
        }

        if (fields.empty()) {
            return failure("empty record");
        }

        if (fields[0] == "M") {
            if (fields.size() != 5) {
                return failure("invalid macro record");
            }
            std::vector<std::string> values;
            if (!decode_fields(fields, 1, values)) {
                return failure("invalid escape in macro record");
            }
            bool enabled = false;
            if (!parse_flag(values[3], enabled)) {
                return failure("invalid macro enabled flag");
            }
            if (macro_positions.find(values[0]) != macro_positions.end()) {
                return failure("duplicate macro id");
            }

            Macro macro;
            macro.id = std::move(values[0]);
            macro.name = std::move(values[1]);
            macro.description = std::move(values[2]);
            macro.enabled = enabled;
            macro_positions.emplace(macro.id, decoded.macros.size());
            decoded.macros.push_back(std::move(macro));
            continue;
        }

        if (fields[0] == "G") {
            if (fields.size() != 3) {
                return failure("invalid tag record");
            }
            std::vector<std::string> values;
            if (!decode_fields(fields, 1, values)) {
                return failure("invalid escape in tag record");
            }
            const auto macro = macro_positions.find(values[0]);
            if (macro == macro_positions.end()) {
                return failure("tag references an unknown macro");
            }
            decoded.macros[macro->second].tags.push_back(std::move(values[1]));
            continue;
        }

        if (fields[0] == "T") {
            if (fields.size() != 6) {
                return failure("invalid trigger record");
            }
            std::vector<std::string> values;
            if (!decode_fields(fields, 1, values)) {
                return failure("invalid escape in trigger record");
            }
            const auto macro = macro_positions.find(values[0]);
            if (macro == macro_positions.end()) {
                return failure("trigger references an unknown macro");
            }
            bool enabled = false;
            if (!parse_flag(values[4], enabled)) {
                return failure("invalid trigger enabled flag");
            }
            Trigger trigger;
            trigger.id = std::move(values[1]);
            trigger.type = std::move(values[2]);
            trigger.value = std::move(values[3]);
            trigger.enabled = enabled;
            decoded.macros[macro->second].triggers.push_back(std::move(trigger));
            continue;
        }

        return failure("unknown profile record");
    }

    if (!saw_header || !saw_profile) {
        return failure("profile header or metadata is missing");
    }

    std::string error;
    if (!validate_profile(decoded, &error)) {
        return failure(std::move(error));
    }
    profile = std::move(decoded);
    return {true, {}};
}

bool Registry::add(Macro macro, std::string* error) {
    clear_error(error);
    if (!validate_macro(macro, error)) {
        return false;
    }
    if (macros_.find(macro.id) != macros_.end()) {
        set_error(error, "macro id already exists");
        return false;
    }
    std::string key = macro.id;
    macros_.emplace(std::move(key), std::move(macro));
    return true;
}

bool Registry::erase(std::string_view id) {
    return macros_.erase(std::string(id)) != 0;
}

const Macro* Registry::find(std::string_view id) const {
    const auto found = macros_.find(id);
    return found == macros_.end() ? nullptr : &found->second;
}

Macro* Registry::find(std::string_view id) {
    const auto found = macros_.find(id);
    return found == macros_.end() ? nullptr : &found->second;
}

std::size_t Registry::size() const noexcept {
    return macros_.size();
}

std::vector<Macro> Registry::all() const {
    std::vector<Macro> result;
    result.reserve(macros_.size());
    for (const auto& item : macros_) {
        result.push_back(item.second);
    }
    return result;
}

std::vector<Macro> Registry::search(std::string_view text) const {
    Query criteria;
    criteria.text = std::string(text);
    return query(criteria);
}

std::vector<Macro> Registry::filter(const Query& criteria) const {
    std::vector<Macro> result;
    for (const auto& item : macros_) {
        if (matches(item.second, criteria)) {
            result.push_back(item.second);
        }
    }
    return result;
}

std::vector<Macro> Registry::query(const Query& criteria) const {
    std::vector<Macro> result = filter(criteria);
    sort(result, criteria.sort_by, criteria.ascending);
    return result;
}

void Registry::sort(std::vector<Macro>& macros,
                    SortField field,
                    bool ascending) {
    std::sort(macros.begin(), macros.end(),
              [field, ascending](const Macro& lhs, const Macro& rhs) {
                  int comparison = 0;
                  switch (field) {
                  case SortField::id:
                      comparison = lhs.id.compare(rhs.id);
                      break;
                  case SortField::name:
                      comparison = compare_ascii_ci(lhs.name, rhs.name);
                      break;
                  case SortField::trigger_count:
                      if (lhs.triggers.size() < rhs.triggers.size()) {
                          comparison = -1;
                      } else if (lhs.triggers.size() > rhs.triggers.size()) {
                          comparison = 1;
                      }
                      break;
                  }

                  if (comparison == 0 && field != SortField::id) {
                      comparison = lhs.id.compare(rhs.id);
                  }
                  if (comparison == 0) {
                      return false;
                  }
                  return ascending ? comparison < 0 : comparison > 0;
              });
}

bool Registry::add_template(MacroTemplate macro_template,
                            std::string* error) {
    clear_error(error);
    if (macro_template.id.empty() || macro_template.name.empty()) {
        set_error(error, "template id and name must not be empty");
        return false;
    }
    if (!validate_macro(macro_template.macro, error)) {
        return false;
    }
    if (templates_.find(macro_template.id) != templates_.end()) {
        set_error(error, "template id already exists");
        return false;
    }
    std::string key = macro_template.id;
    templates_.emplace(std::move(key), std::move(macro_template));
    return true;
}

bool Registry::instantiate_template(std::string_view template_id,
                                    std::string macro_id,
                                    Macro* created,
                                    std::string* error) {
    clear_error(error);
    const auto found = templates_.find(template_id);
    if (found == templates_.end()) {
        set_error(error, "template id was not found");
        return false;
    }
    if (macro_id.empty()) {
        set_error(error, "new macro id must not be empty");
        return false;
    }

    Macro instance = found->second.macro;
    instance.id = std::move(macro_id);
    if (!add(instance, error)) {
        return false;
    }
    if (created != nullptr) {
        *created = std::move(instance);
    }
    return true;
}

std::vector<MacroTemplate> Registry::templates() const {
    std::vector<MacroTemplate> result;
    result.reserve(templates_.size());
    for (const auto& item : templates_) {
        result.push_back(item.second);
    }
    return result;
}

bool Registry::add_preset(Preset preset, std::string* error) {
    clear_error(error);
    if (preset.id.empty() || preset.name.empty()) {
        set_error(error, "preset id and name must not be empty");
        return false;
    }
    if (!validate_profile(preset.profile, error)) {
        return false;
    }
    if (presets_.find(preset.id) != presets_.end()) {
        set_error(error, "preset id already exists");
        return false;
    }
    std::string key = preset.id;
    presets_.emplace(std::move(key), std::move(preset));
    return true;
}

bool Registry::apply_preset(std::string_view preset_id,
                            bool replace,
                            std::string* error) {
    clear_error(error);
    const auto found = presets_.find(preset_id);
    if (found == presets_.end()) {
        set_error(error, "preset id was not found");
        return false;
    }
    return import_profile(found->second.profile, replace, error);
}

std::vector<Preset> Registry::presets() const {
    std::vector<Preset> result;
    result.reserve(presets_.size());
    for (const auto& item : presets_) {
        result.push_back(item.second);
    }
    return result;
}

Profile Registry::export_profile(std::string id, std::string name) const {
    Profile profile;
    profile.id = std::move(id);
    profile.name = std::move(name);
    profile.macros = all();
    return profile;
}

bool Registry::import_profile(const Profile& profile,
                              bool replace,
                              std::string* error) {
    clear_error(error);
    if (!validate_profile(profile, error)) {
        return false;
    }

    std::map<std::string, Macro, std::less<>> candidate;
    if (!replace) {
        candidate = macros_;
    }
    for (const auto& macro : profile.macros) {
        if (!candidate.emplace(macro.id, macro).second) {
            set_error(error, "macro id conflicts with registry");
            return false;
        }
    }
    macros_.swap(candidate);
    return true;
}

} // namespace lumen::macrodata
