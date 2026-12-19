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
        contains_ascii_ci(macro.description, text) ||
        contains_ascii_ci(macro.note, text)) {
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
    if (criteria.favorites_only && !macro.favorite) return false;
    if (criteria.locked_only && !macro.locked) return false;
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

    Profile canonical = profile;  // macro order = registry order (/2)
    for (auto& macro : canonical.macros) {
        std::sort(macro.tags.begin(), macro.tags.end());
        std::sort(macro.triggers.begin(), macro.triggers.end(),
                  [](const Trigger& lhs, const Trigger& rhs) {
                      return lhs.id < rhs.id;
                  });
    }

    std::string output;
    output += "LUMEN-MACRO-PROFILE\t2\n";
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
        output += macro.enabled ? "1" : "0";
        output += '\t';
        output += macro.locked ? "1" : "0";
        output += '\t';
        output += macro.favorite ? "1" : "0";
        output += '\t';
        output += escape_field(macro.note);
        output += '\n';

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
    int version = 0;
    bool saw_profile = false;
    std::map<std::string, std::size_t, std::less<>> macro_positions;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const auto fields = split_fields(line);

        if (!saw_header) {
            if (fields.size() != 2 ||
                fields[0] != "LUMEN-MACRO-PROFILE" ||
                (fields[1] != "1" && fields[1] != "2")) {
                return failure("invalid profile header");
            }
            version = fields[1] == "2" ? 2 : 1;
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
            if (fields.size() != (version == 2 ? 8U : 5U)) {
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
            if (version == 2) {
                if (!parse_flag(values[4], macro.locked) ||
                    !parse_flag(values[5], macro.favorite)) {
                    return failure("invalid macro meta flag");
                }
                macro.note = std::move(values[6]);
            }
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
    macros_.emplace(key, std::move(macro));
    order_.push_back(std::move(key));
    return true;
}

bool Registry::replace(Macro macro, std::string* error) {
    clear_error(error);
    if (!validate_macro(macro, error)) return false;
    auto found = macros_.find(macro.id);
    if (found == macros_.end()) {
        set_error(error, "macro not found: " + macro.id);
        return false;
    }
    if (found->second.locked) {
        set_error(error, "macro is locked: " + macro.id);
        return false;
    }
    // Meta survives a content replace unless explicitly changed via
    // set_locked/set_favorite/set_note intents.
    macro.locked = found->second.locked;
    macro.favorite = found->second.favorite;
    macro.note = found->second.note;
    found->second = std::move(macro);
    return true;
}

bool Registry::erase(std::string_view id) {
    std::string error;
    return erase(id, &error);
}

bool Registry::erase(std::string_view id, std::string* error) {
    clear_error(error);
    auto found = macros_.find(id);
    if (found == macros_.end()) {
        set_error(error, "macro not found: " + std::string(id));
        return false;
    }
    if (found->second.locked) {
        set_error(error, "macro is locked: " + std::string(id));
        return false;
    }
    macros_.erase(found);
    order_.erase(std::remove(order_.begin(), order_.end(),
                             std::string(id)),
                 order_.end());
    return true;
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
    result.reserve(order_.size());
    for (const auto& id : order_) {
        const auto found = macros_.find(id);
        if (found != macros_.end()) result.push_back(found->second);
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
    for (const auto& id : order_) {
        const auto found = macros_.find(id);
        if (found != macros_.end() && matches(found->second, criteria)) {
            result.push_back(found->second);
        }
    }
    return result;
}

std::vector<Macro> Registry::query(const Query& criteria) const {
    // Pointer pass first: only matching macros are copied (perf).
    std::vector<const Macro*> hits;
    hits.reserve(order_.size());
    for (const auto& id : order_) {
        const auto found = macros_.find(id);
        if (found != macros_.end() && matches(found->second, criteria)) {
            hits.push_back(&found->second);
        }
    }
    if (criteria.sort_by == SortField::registry) {
        if (!criteria.ascending) {
            std::reverse(hits.begin(), hits.end());
        }
    } else {
        std::sort(hits.begin(), hits.end(),
                  [&criteria](const Macro* lhs, const Macro* rhs) {
                      int comparison = 0;
                      switch (criteria.sort_by) {
                      case SortField::id:
                          comparison = lhs->id.compare(rhs->id);
                          break;
                      case SortField::name:
                          comparison = compare_ascii_ci(lhs->name, rhs->name);
                          break;
                      case SortField::trigger_count:
                          if (lhs->triggers.size() < rhs->triggers.size())
                              comparison = -1;
                          else if (lhs->triggers.size() > rhs->triggers.size())
                              comparison = 1;
                          break;
                      case SortField::favorite:
                          if (lhs->favorite != rhs->favorite)
                              comparison = lhs->favorite ? -1 : 1;
                          break;
                      case SortField::registry:
                          break;
                      }
                      if (comparison == 0 &&
                          criteria.sort_by != SortField::id) {
                          comparison = lhs->id.compare(rhs->id);
                      }
                      if (comparison == 0) return false;
                      return criteria.ascending ? comparison < 0
                                                : comparison > 0;
                  });
    }
    std::vector<Macro> result;
    result.reserve(hits.size());
    for (const Macro* hit : hits) result.push_back(*hit);
    return result;
}

void Registry::sort(std::vector<Macro>& macros,
                    SortField field,
                    bool ascending) {
    std::stable_sort(macros.begin(), macros.end(),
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
                  case SortField::favorite:
                      if (lhs.favorite != rhs.favorite)
                          comparison = lhs.favorite ? -1 : 1;
                      break;
                  case SortField::registry:
                      comparison = 0;  // stable: keep input order
                      break;
                  }

                  if (field == SortField::registry) return false;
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
    instance.locked = false;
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

    if (replace) {
        for (const auto& [id, existing] : macros_) {
            if (!existing.locked) continue;
            const auto incoming = std::find_if(
                profile.macros.begin(), profile.macros.end(),
                [&id](const Macro& m) { return m.id == id; });
            if (incoming == profile.macros.end() ||
                !(*incoming == existing)) {
                set_error(error, "macro is locked: " + id);
                return false;
            }
        }
    }
    std::map<std::string, Macro, std::less<>> candidate;
    std::vector<std::string> candidate_order;
    if (!replace) {
        candidate = macros_;
        candidate_order = order_;
    }
    for (const auto& macro : profile.macros) {
        if (!candidate.emplace(macro.id, macro).second) {
            set_error(error, "macro id conflicts with registry");
            return false;
        }
        candidate_order.push_back(macro.id);
    }
    macros_.swap(candidate);
    order_.swap(candidate_order);
    return true;
}


// --- Depth (S26.91) -------------------------------------------------
namespace {
Macro* mutable_macro(std::map<std::string, Macro, std::less<>>& macros,
                     std::string_view id, std::string* error,
                     bool allow_locked = false) {
    auto found = macros.find(id);
    if (found == macros.end()) {
        set_error(error, "macro not found: " + std::string(id));
        return nullptr;
    }
    if (found->second.locked && !allow_locked) {
        set_error(error, "macro is locked: " + std::string(id));
        return nullptr;
    }
    return &found->second;
}
std::string csv_cell(std::string_view v) {
    std::string out = "\"";
    for (char c : v) { if (c == '"') out += "\"\""; else out += c; }
    return out + "\"";
}
std::string md_cell(std::string_view v) {
    std::string out;
    for (char c : v) {
        if (c == '|') out += "\\|";
        else if (c == '\n' || c == '\r') out += ' ';
        else out += c;
    }
    return out;
}
std::string join_csv(const std::vector<std::string>& items,
                     std::string_view sep) {
    std::string out;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) out += sep;
        out += items[i];
    }
    return out;
}
std::string trigger_summary(const Macro& m) {
    std::string out;
    for (std::size_t i = 0; i < m.triggers.size(); ++i) {
        if (i) out += "; ";
        out += m.triggers[i].type + ":" + m.triggers[i].value +
               (m.triggers[i].enabled ? "" : " (off)");
    }
    return out;
}
std::string lower_ascii(std::string_view v) {
    std::string out;
    for (char c : v)
        out += static_cast<char>(fold_ascii(static_cast<unsigned char>(c)));
    return out;
}
}  // namespace

bool Registry::set_locked(std::string_view id, bool value,
                          std::string* error) {
    clear_error(error);
    Macro* m = mutable_macro(macros_, id, error, true);
    if (!m) return false;
    m->locked = value;
    return true;
}
bool Registry::set_favorite(std::string_view id, bool value,
                            std::string* error) {
    clear_error(error);
    Macro* m = mutable_macro(macros_, id, error);
    if (!m) return false;
    m->favorite = value;
    return true;
}
bool Registry::set_note(std::string_view id, std::string note,
                        std::string* error) {
    clear_error(error);
    Macro* m = mutable_macro(macros_, id, error);
    if (!m) return false;
    m->note = std::move(note);
    return true;
}
bool Registry::set_enabled(std::string_view id, bool value,
                           std::string* error) {
    clear_error(error);
    Macro* m = mutable_macro(macros_, id, error);
    if (!m) return false;
    m->enabled = value;
    return true;
}
bool Registry::move(std::string_view id, std::size_t new_index,
                    std::string* error) {
    clear_error(error);
    if (!mutable_macro(macros_, id, error)) return false;
    auto at = std::find(order_.begin(), order_.end(), std::string(id));
    if (at == order_.end()) {
        set_error(error, "macro not in registry order: " + std::string(id));
        return false;
    }
    if (new_index >= order_.size()) {
        set_error(error, "move index out of range");
        return false;
    }
    std::string key = *at;
    order_.erase(at);
    order_.insert(order_.begin() + static_cast<std::ptrdiff_t>(new_index),
                  std::move(key));
    return true;
}
bool Registry::rename_id(std::string_view id, std::string new_id,
                         std::string* error) {
    clear_error(error);
    if (new_id.empty()) { set_error(error, "new macro id must not be empty"); return false; }
    Macro* m = mutable_macro(macros_, id, error);
    if (!m) return false;
    if (macros_.find(new_id) != macros_.end()) {
        set_error(error, "macro id already exists: " + new_id);
        return false;
    }
    Macro copy = *m;
    copy.id = new_id;
    macros_.erase(std::string(id));
    macros_.emplace(new_id, std::move(copy));
    for (auto& key : order_) if (key == id) key = new_id;
    return true;
}
std::optional<Macro> Registry::duplicate(std::string_view id,
                                         std::string new_id,
                                         std::string* error) {
    clear_error(error);
    const Macro* src = find(id);
    if (!src) { set_error(error, "macro not found: " + std::string(id)); return std::nullopt; }
    if (new_id.empty()) { set_error(error, "new macro id must not be empty"); return std::nullopt; }
    Macro copy = *src;
    copy.id = new_id;
    copy.locked = false;  // duplicate is an unlocked working copy
    if (!add(copy, error)) return std::nullopt;
    return copy;
}
bool Registry::add_template_from_macro(std::string template_id,
                                       std::string name,
                                       std::string_view macro_id,
                                       std::string* error) {
    clear_error(error);
    const Macro* src = find(macro_id);
    if (!src) { set_error(error, "macro not found: " + std::string(macro_id)); return false; }
    Macro proto = *src;
    proto.locked = false;
    return add_template({std::move(template_id), std::move(name),
                         std::move(proto)}, error);
}
bool Registry::erase_template(std::string_view template_id,
                              std::string* error) {
    clear_error(error);
    if (templates_.erase(std::string(template_id)) == 0) {
        set_error(error, "template not found: " + std::string(template_id));
        return false;
    }
    return true;
}
bool Registry::rename_template(std::string_view template_id,
                               std::string new_name, std::string* error) {
    clear_error(error);
    if (new_name.empty()) { set_error(error, "template name must not be empty"); return false; }
    auto found = templates_.find(template_id);
    if (found == templates_.end()) {
        set_error(error, "template not found: " + std::string(template_id));
        return false;
    }
    found->second.name = std::move(new_name);
    return true;
}
bool Registry::import_profile_policy(const Profile& profile,
                                     ImportPolicy policy,
                                     ImportResult* result,
                                     std::string* error) {
    clear_error(error);
    ImportResult out;
    if (!validate_profile(profile, error)) {
        if (result) *result = out;
        return false;
    }
    if (policy == ImportPolicy::Reject) {
        for (const auto& m : profile.macros) {
            if (macros_.find(m.id) != macros_.end()) {
                set_error(error, "macro id conflicts with registry: " + m.id);
                if (result) *result = out;
                return false;
            }
        }
    }
    // Stage on copies: atomic, locked macros never replaced.
    auto candidate = macros_;
    auto candidate_order = order_;
    for (const auto& incoming : profile.macros) {
        auto existing = candidate.find(incoming.id);
        if (existing == candidate.end()) {
            candidate.emplace(incoming.id, incoming);
            candidate_order.push_back(incoming.id);
            ++out.added;
            continue;
        }
        switch (policy) {
        case ImportPolicy::Reject:
            ++out.skipped;  // unreachable: pre-checked above
            break;
        case ImportPolicy::SkipExisting:
            ++out.skipped;
            break;
        case ImportPolicy::ReplaceUnlocked:
            if (existing->second.locked) { ++out.skipped; break; }
            existing->second = incoming;
            ++out.replaced;
            break;
        case ImportPolicy::RenameIncoming: {
            std::string renamed = incoming.id + "-2";
            for (int n = 3; candidate.find(renamed) != candidate.end(); ++n)
                renamed = incoming.id + "-" + std::to_string(n);
            Macro copy = incoming;
            copy.id = renamed;
            copy.locked = false;
            candidate.emplace(renamed, std::move(copy));
            candidate_order.push_back(renamed);
            ++out.renamed;
            break;
        }
        }
    }
    macros_.swap(candidate);
    order_.swap(candidate_order);
    out.valid = true;
    if (result) *result = out;
    return true;
}
BatchResult Registry::batch(const std::vector<std::string>& ids,
                            std::string_view op, std::string_view value_text,
                            int value_int, std::string* error) {
    clear_error(error);
    BatchResult out;
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-name" || op == "favorite" ||
        op == "lock" || op == "enable";
    if (!known) { set_error(error, "unknown batch op: " + std::string(op)); return out; }
    if ((op == "add-tag" || op == "remove-tag" || op == "prefix-name") &&
        value_text.empty()) {
        set_error(error, "batch value must not be empty");
        return out;
    }
    std::set<std::string, std::less<>> seen;
    std::vector<std::string> unique;
    for (const auto& id : ids) if (seen.insert(id).second) unique.push_back(id);
    for (const auto& id : unique) {
        auto found = macros_.find(id);
        if (found == macros_.end()) { ++out.missing; continue; }
        Macro& m = found->second;
        const bool unlock = op == "lock" && value_int == 0;
        if (m.locked && !unlock) { ++out.locked; continue; }
        bool changed = false;
        if (op == "delete") {
            macros_.erase(found);
            order_.erase(std::remove(order_.begin(), order_.end(), id),
                         order_.end());
            changed = true;
        } else if (op == "add-tag") {
            if (std::find(m.tags.begin(), m.tags.end(), value_text) ==
                m.tags.end()) { m.tags.emplace_back(value_text); changed = true; }
        } else if (op == "remove-tag") {
            auto before = m.tags.size();
            m.tags.erase(std::remove(m.tags.begin(), m.tags.end(),
                                     std::string(value_text)), m.tags.end());
            changed = m.tags.size() != before;
        } else if (op == "prefix-name") {
            m.name = std::string(value_text) + m.name;
            changed = true;
        } else if (op == "favorite") {
            changed = m.favorite != (value_int != 0);
            m.favorite = value_int != 0;
        } else if (op == "lock") {
            changed = m.locked != (value_int != 0);
            m.locked = value_int != 0;
        } else if (op == "enable") {
            changed = m.enabled != (value_int != 0);
            m.enabled = value_int != 0;
        }
        if (changed) ++out.changed; else ++out.skipped;
    }
    out.valid = true;
    return out;
}
MacroStats Registry::stats() const {
    MacroStats out;
    out.macros = macros_.size();
    std::map<std::string, std::size_t, std::less<>> names;
    for (const auto& id : order_) {
        auto found = macros_.find(id);
        if (found == macros_.end()) continue;
        const Macro& m = found->second;
        out.triggers += m.triggers.size();
        if (m.enabled) ++out.enabled;
        if (m.locked) ++out.locked;
        if (m.favorite) ++out.favorites;
        ++names[lower_ascii(m.name)];
        if (m.tags.empty())
            out.diagnostics.push_back(m.id + ": untagged");
        if (m.triggers.empty())
            out.diagnostics.push_back(m.id + ": no trigger (virtual only)");
        for (const auto& t : m.triggers)
            if (!t.enabled)
                out.diagnostics.push_back(m.id + "/" + t.id +
                                          ": trigger disabled");
            else if (t.value.empty())
                out.diagnostics.push_back(m.id + "/" + t.id +
                                          ": trigger value empty");
    }
    for (const auto& [name, count] : names)
        if (count > 1)
            out.diagnostics.push_back("duplicate macro name: " + name);
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t Registry::favorite_tag_hits(
    const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& [id, m] : macros_) {
        (void)id;
        if (!m.favorite) continue;
        for (const auto& tag : tags)
            for (const auto& own : m.tags)
                if (compare_ascii_ci(own, tag) == 0) ++hits;
    }
    return hits;
}
std::optional<std::string> Registry::report(int format,
                                            std::string* error) const {
    clear_error(error);
    if (format < 0 || format > 2) {
        set_error(error, "report format out of range");
        return std::nullopt;
    }
    const auto macros = all();
    std::string out;
    if (format == 0) {
        out += "LUMEN macro registry report (virtual macros, TX OFF)\n";
        out += "macros " + std::to_string(macros.size()) + "\n";
        for (const auto& m : macros) {
            out += m.id + " | " + m.name + " | " +
                   (m.enabled ? "enabled" : "disabled") +
                   (m.locked ? " locked" : "") +
                   (m.favorite ? " favorite" : "") + " | tags " +
                   join_csv(m.tags, ",") + " | triggers " +
                   trigger_summary(m) + " | note " + m.note + "\n";
        }
    } else if (format == 1) {
        out += "id,name,description,enabled,locked,favorite,tags,triggers,note\n";
        for (const auto& m : macros) {
            out += csv_cell(m.id) + "," + csv_cell(m.name) + "," +
                   csv_cell(m.description) + "," +
                   (m.enabled ? "1" : "0") + "," + (m.locked ? "1" : "0") +
                   "," + (m.favorite ? "1" : "0") + "," +
                   csv_cell(join_csv(m.tags, ";")) + "," +
                   csv_cell(trigger_summary(m)) + "," + csv_cell(m.note) +
                   "\n";
        }
    } else {
        out += "# LUMEN macro registry (virtual macros, TX OFF)\n\n";
        out += "| id | name | enabled | locked | favorite | tags | triggers | note |\n";
        out += "|---|---|---|---|---|---|---|---|\n";
        for (const auto& m : macros) {
            out += "| " + md_cell(m.id) + " | " + md_cell(m.name) + " | " +
                   (m.enabled ? "yes" : "no") + " | " +
                   (m.locked ? "yes" : "no") + " | " +
                   (m.favorite ? "yes" : "no") + " | " +
                   md_cell(join_csv(m.tags, ", ")) + " | " +
                   md_cell(trigger_summary(m)) + " | " + md_cell(m.note) +
                   " |\n";
        }
    }
    return out;
}

// --- AI hooks -------------------------------------------------------
std::string macro_signature(const Macro& macro) {
    std::string sig = lower_ascii(macro.name) + "|";
    auto tags = macro.tags;
    std::sort(tags.begin(), tags.end());
    sig += join_csv(tags, ",") + "|";
    for (const auto& t : macro.triggers)
        sig += lower_ascii(t.type) + ":" + lower_ascii(t.value) + ";";
    return sig;
}
MacroProposal propose_macro(const Registry& registry,
                            const MacroRequest& request,
                            const TeachFeedback& teach) {
    MacroProposal out;
    if (request.trigger_count < 0 || request.trigger_count > 4) {
        out.rationale = "trigger_count out of range 0..4";
        out.explain = out.rationale;
        return out;
    }
    const std::string purpose = lower_ascii(request.purpose);
    struct Spec { const char* key; const char* name; const char* tag;
                  const char* trig_type; const char* trig_value; };
    static const Spec specs[] = {
        {"blackout", "Blackout Safe", "safety", "button", "blackout"},
        {"house", "House Half", "house", "key", "h"},
        {"flash", "Flash Hit", "fx", "button", "flash"},
        {"strobe", "Strobe Hit", "strobe", "beat", "bar"},
        {"fade", "Fade Cue", "fade", "time", "2s"},
        {"chase", "Chase Step", "chase", "beat", "beat"},
    };
    const Spec* spec = nullptr;
    for (const auto& candidate : specs)
        if (purpose.find(candidate.key) != std::string::npos) {
            spec = &candidate;
            break;
        }
    const bool recognized = spec != nullptr;
    static const Spec fallback{"custom", "Custom Macro", "custom",
                               "button", "go"};
    if (!spec) spec = &fallback;
    // Variant shifts past teach-rejected signatures (bounded).
    for (int variant = 0; variant < 8; ++variant) {
        Macro macro;
        macro.id = "ai-" + std::string(spec->key) +
                   (variant ? "-" + std::to_string(variant + 1) : "");
        macro.name = std::string(spec->name) +
                     (variant ? " " + std::to_string(variant + 1) : "");
        macro.description =
            "AI proposed virtual macro (data only, never executed)";
        macro.tags = request.tags;
        if (std::find(macro.tags.begin(), macro.tags.end(), spec->tag) ==
            macro.tags.end())
            macro.tags.emplace_back(spec->tag);
        macro.enabled = request.enabled;
        static const char* extra_types[] = {"midi", "key", "beat"};
        for (int i = 0; i < request.trigger_count; ++i) {
            Trigger trigger;
            trigger.id = "t" + std::to_string(i + 1);
            trigger.type = i == 0 ? spec->trig_type : extra_types[i - 1];
            trigger.value = i == 0
                ? std::string(spec->trig_value) +
                      (variant ? "-" + std::to_string(variant + 1) : "")
                : std::string(spec->key) + "-" + std::to_string(i + 1);
            trigger.enabled = true;
            macro.triggers.push_back(std::move(trigger));
        }
        const std::string sig = macro_signature(macro);
        if (std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(), sig) !=
            teach.rejected_signatures.end())
            continue;
        const std::size_t fav_hits = registry.favorite_tag_hits(macro.tags);
        out.valid = true;
        out.macro = macro;
        out.score = (recognized ? 50 : 20) +
                    static_cast<int>(std::min<std::size_t>(fav_hits, 5)) * 6 +
                    (request.trigger_count == 2 ? 20 : 12);
        out.rationale = std::string("purpose ") +
            (recognized ? spec->key : "custom (fallback)") + ", " +
            std::to_string(request.trigger_count) +
            " virtual trigger(s), favorite tag hits " +
            std::to_string(fav_hits);
        out.explain = "inputs purpose=" + request.purpose + " tags=" +
            join_csv(request.tags, ",") + " triggers=" +
            std::to_string(request.trigger_count) + "; teach accepted " +
            std::to_string(teach.accepted) + " rejected " +
            std::to_string(teach.rejected) + " edited " +
            std::to_string(teach.edited) + "; score " +
            std::to_string(out.score) +
            "; envelope: validated undoable intent only, macro never "
            "executed, physical output blocked, TX OFF";
        return out;
    }
    out.rationale = "all variants teach-rejected";
    out.explain = out.rationale + "; TX OFF";
    return out;
}
std::string preview_macro(const Registry& registry, const Macro& macro) {
    std::string error;
    if (!validate_macro(macro, &error))
        return "preview: invalid macro (" + error + "), TX OFF";
    if (registry.find(macro.id) != nullptr)
        return "preview: id already exists (" + macro.id +
               "), apply would be refused, TX OFF";
    return "preview: " + macro.id + " valid, " +
           std::to_string(macro.triggers.size()) +
           " virtual trigger(s), apply is a validated undoable intent, "
           "macro never executed, output blocked, TX OFF";
}

} // namespace lumen::macrodata
