#include "lumen/kioskhead/kioskhead.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <variant>

namespace lumen::kioskhead {
namespace {

struct Json {
    using Object = std::map<std::string, Json, std::less<>>;
    using Array = std::vector<Json>;
    std::variant<std::nullptr_t, bool, std::int64_t, std::string, Array, Object> value;
};

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        *error = std::string(message);
    }
}

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp <= 0x7fU) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ffU) {
        out.push_back(static_cast<char>(0xc0U | (cp >> 6U)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
    } else if (cp <= 0xffffU) {
        out.push_back(static_cast<char>(0xe0U | (cp >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
    } else {
        out.push_back(static_cast<char>(0xf0U | (cp >> 18U)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | (cp & 0x3fU)));
    }
}

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}

    bool parse(Json& output, std::string* error) {
        skip_space();
        if (!parse_value(output)) {
            set_error(error, "invalid JSON");
            return false;
        }
        skip_space();
        if (position_ != input_.size()) {
            set_error(error, "trailing JSON data");
            return false;
        }
        return true;
    }

private:
    void skip_space() {
        while (position_ < input_.size()) {
            const char c = input_[position_];
            if (c != ' ' && c != '\n' && c != '\r' && c != '\t') {
                break;
            }
            ++position_;
        }
    }

    bool hex4(std::uint32_t& value) {
        if (input_.size() - position_ < 4) {
            return false;
        }
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = input_[position_++];
            value <<= 4U;
            if (c >= '0' && c <= '9') value |= static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') value |= static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') value |= static_cast<std::uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool parse_string(std::string& out) {
        if (position_ >= input_.size() || input_[position_++] != '"') return false;
        while (position_ < input_.size()) {
            const unsigned char c = static_cast<unsigned char>(input_[position_++]);
            if (c == '"') return true;
            if (c < 0x20U) return false;
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (position_ >= input_.size()) return false;
            const char escaped = input_[position_++];
            switch (escaped) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t cp{};
                    if (!hex4(cp)) return false;
                    if (cp >= 0xd800U && cp <= 0xdbffU) {
                        if (input_.size() - position_ < 6 ||
                            input_[position_] != '\\' || input_[position_ + 1] != 'u') {
                            return false;
                        }
                        position_ += 2;
                        std::uint32_t low{};
                        if (!hex4(low) || low < 0xdc00U || low > 0xdfffU) return false;
                        cp = 0x10000U + ((cp - 0xd800U) << 10U) + (low - 0xdc00U);
                    } else if (cp >= 0xdc00U && cp <= 0xdfffU) {
                        return false;
                    }
                    append_utf8(out, cp);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool parse_integer(Json& out) {
        const std::size_t start = position_;
        if (input_[position_] == '-') ++position_;
        if (position_ >= input_.size()) return false;
        if (input_[position_] == '0') {
            ++position_;
            if (position_ < input_.size() && input_[position_] >= '0' &&
                input_[position_] <= '9') return false;
        } else {
            if (input_[position_] < '1' || input_[position_] > '9') return false;
            while (position_ < input_.size() && input_[position_] >= '0' &&
                   input_[position_] <= '9') ++position_;
        }
        std::int64_t number{};
        const auto result = std::from_chars(input_.data() + start,
                                            input_.data() + position_, number);
        if (result.ec != std::errc{} || result.ptr != input_.data() + position_) return false;
        out.value = number;
        return true;
    }

    bool parse_array(Json& out) {
        ++position_;
        Json::Array array;
        skip_space();
        if (position_ < input_.size() && input_[position_] == ']') {
            ++position_;
            out.value = std::move(array);
            return true;
        }
        while (position_ < input_.size()) {
            Json item{nullptr};
            if (!parse_value(item)) return false;
            array.push_back(std::move(item));
            skip_space();
            if (position_ >= input_.size()) return false;
            if (input_[position_] == ']') {
                ++position_;
                out.value = std::move(array);
                return true;
            }
            if (input_[position_++] != ',') return false;
            skip_space();
        }
        return false;
    }

    bool parse_object(Json& out) {
        ++position_;
        Json::Object object;
        skip_space();
        if (position_ < input_.size() && input_[position_] == '}') {
            ++position_;
            out.value = std::move(object);
            return true;
        }
        while (position_ < input_.size()) {
            std::string key;
            if (!parse_string(key)) return false;
            skip_space();
            if (position_ >= input_.size() || input_[position_++] != ':') return false;
            skip_space();
            Json item{nullptr};
            if (!parse_value(item) || !object.emplace(std::move(key), std::move(item)).second) {
                return false;
            }
            skip_space();
            if (position_ >= input_.size()) return false;
            if (input_[position_] == '}') {
                ++position_;
                out.value = std::move(object);
                return true;
            }
            if (input_[position_++] != ',') return false;
            skip_space();
        }
        return false;
    }

    bool parse_value(Json& out) {
        skip_space();
        if (position_ >= input_.size()) return false;
        const char c = input_[position_];
        if (c == '"') {
            std::string value;
            if (!parse_string(value)) return false;
            out.value = std::move(value);
            return true;
        }
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_integer(out);
        if (input_.substr(position_, 4) == "true") {
            position_ += 4;
            out.value = true;
            return true;
        }
        if (input_.substr(position_, 5) == "false") {
            position_ += 5;
            out.value = false;
            return true;
        }
        if (input_.substr(position_, 4) == "null") {
            position_ += 4;
            out.value = nullptr;
            return true;
        }
        return false;
    }

    std::string_view input_;
    std::size_t position_{};
};

void append_escaped(std::string_view value, std::string& out) {
    constexpr char hex[] = "0123456789abcdef";
    out.push_back('"');
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20U) {
                    out += "\\u00";
                    out.push_back(hex[c >> 4U]);
                    out.push_back(hex[c & 0x0fU]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

void dump_json(const Json& json, std::string& out) {
    if (const auto* boolean_value = std::get_if<bool>(&json.value)) {
        out += *boolean_value ? "true" : "false";
    } else if (const auto* number_value = std::get_if<std::int64_t>(&json.value)) {
        out += std::to_string(*number_value);
    } else if (const auto* string_value = std::get_if<std::string>(&json.value)) {
        append_escaped(*string_value, out);
    } else if (const auto* array_value = std::get_if<Json::Array>(&json.value)) {
        out.push_back('[');
        bool first = true;
        for (const auto& item : *array_value) {
            if (!first) out.push_back(',');
            first = false;
            dump_json(item, out);
        }
        out.push_back(']');
    } else if (const auto* object_value = std::get_if<Json::Object>(&json.value)) {
        out.push_back('{');
        bool first = true;
        for (const auto& [key, value] : *object_value) {
            if (!first) out.push_back(',');
            first = false;
            append_escaped(key, out);
            out.push_back(':');
            dump_json(value, out);
        }
        out.push_back('}');
    } else {
        out += "null";
    }
}

Json json_string(std::string value) { return Json{std::move(value)}; }
Json json_bool(bool value) { return Json{value}; }
Json json_number(std::int64_t value) { return Json{value}; }

Json json_settings(const Settings& settings) {
    Json::Object object;
    for (const auto& [key, value] : settings) object.emplace(key, json_string(value));
    return Json{std::move(object)};
}

bool valid_settings(const Settings& settings) {
    return std::all_of(settings.begin(), settings.end(),
                       [](const auto& item) { return !item.first.empty(); });
}

bool valid_preset(const Preset& preset) {
    return !preset.id.empty() && !preset.name.empty() && valid_settings(preset.values);
}

bool valid_template(const ProfileTemplate& profile_template) {
    return !profile_template.id.empty() && !profile_template.name.empty() &&
           valid_settings(profile_template.settings);
}

bool valid_role(Role role) {
    return role == Role::Viewer || role == Role::Operator || role == Role::Admin;
}

bool valid_profile(const Profile& profile) {
    if (profile.id.empty() || profile.name.empty() ||
        profile.watchdog_timeout_ms == 0 || profile.watchdog_timeout_ms > 86400000U ||
        !valid_role(profile.access.read) || !valid_role(profile.access.control) ||
        !valid_role(profile.access.configure) || !valid_role(profile.access.recover) ||
        !valid_settings(profile.settings)) return false;
    std::map<std::string, bool, std::less<>> ids;
    for (const auto& preset : profile.presets) {
        if (!valid_preset(preset) || !ids.emplace(preset.id, true).second) return false;
    }
    return true;
}

const Json* member(const Json& value, std::string_view key) {
    const auto* object = std::get_if<Json::Object>(&value.value);
    if (object == nullptr) return nullptr;
    const auto found = object->find(key);
    return found == object->end() ? nullptr : &found->second;
}

bool read_string(const Json* value, std::string& output) {
    const auto* text = value == nullptr ? nullptr : std::get_if<std::string>(&value->value);
    if (text == nullptr) return false;
    output = *text;
    return true;
}

bool read_bool(const Json* value, bool& output) {
    const auto* boolean_value = value == nullptr ? nullptr : std::get_if<bool>(&value->value);
    if (boolean_value == nullptr) return false;
    output = *boolean_value;
    return true;
}

bool read_integer(const Json* value, std::int64_t& output) {
    const auto* number = value == nullptr ? nullptr : std::get_if<std::int64_t>(&value->value);
    if (number == nullptr) return false;
    output = *number;
    return true;
}

bool read_settings(const Json* value, Settings& output) {
    const auto* object = value == nullptr ? nullptr : std::get_if<Json::Object>(&value->value);
    if (object == nullptr) return false;
    Settings settings;
    for (const auto& [key, item] : *object) {
        std::string text;
        if (key.empty() || !read_string(&item, text)) return false;
        settings.emplace(key, std::move(text));
    }
    output = std::move(settings);
    return true;
}

bool read_preset(const Json& value, Preset& output) {
    Preset preset;
    if (!read_string(member(value, "id"), preset.id) ||
        !read_string(member(value, "name"), preset.name) ||
        !read_settings(member(value, "values"), preset.values) ||
        !valid_preset(preset)) return false;
    output = std::move(preset);
    return true;
}

Json preset_json(const Preset& preset) {
    Json::Object object;
    object.emplace("id", json_string(preset.id));
    object.emplace("name", json_string(preset.name));
    object.emplace("values", json_settings(preset.values));
    return Json{std::move(object)};
}

Json template_json(const ProfileTemplate& profile_template) {
    Json::Object object;
    object.emplace("id", json_string(profile_template.id));
    object.emplace("name", json_string(profile_template.name));
    object.emplace("settings", json_settings(profile_template.settings));
    return Json{std::move(object)};
}

Json profile_json(const Profile& profile) {
    Json::Object access;
    access.emplace("configure", json_number(static_cast<int>(profile.access.configure)));
    access.emplace("control", json_number(static_cast<int>(profile.access.control)));
    access.emplace("read", json_number(static_cast<int>(profile.access.read)));
    access.emplace("recover", json_number(static_cast<int>(profile.access.recover)));

    auto presets = profile.presets;
    std::sort(presets.begin(), presets.end(),
              [](const Preset& a, const Preset& b) { return a.id < b.id; });
    Json::Array preset_array;
    for (const auto& preset : presets) preset_array.push_back(preset_json(preset));

    Json::Object object;
    object.emplace("access", Json{std::move(access)});
    object.emplace("auto_recover", json_bool(profile.auto_recover));
    object.emplace("enabled", json_bool(profile.enabled));
    object.emplace("id", json_string(profile.id));
    object.emplace("name", json_string(profile.name));
    object.emplace("presets", Json{std::move(preset_array)});
    object.emplace("settings", json_settings(profile.settings));
    object.emplace("template_id", json_string(profile.template_id));
    object.emplace("watchdog_timeout_ms",
                   json_number(static_cast<std::int64_t>(profile.watchdog_timeout_ms)));
    return Json{std::move(object)};
}

bool read_role(const Json& access, std::string_view key, Role& output) {
    std::int64_t number{};
    if (!read_integer(member(access, key), number) || number < 0 || number > 2) return false;
    output = static_cast<Role>(number);
    return true;
}

std::string encode(const Json& json) {
    std::string output;
    dump_json(json, output);
    return output;
}

bool parse_json(std::string_view encoded, Json& json, std::string* error) {
    return Parser(encoded).parse(json, error);
}

std::string folded(std::string_view text) {
    std::string output(text);
    std::transform(output.begin(), output.end(), output.begin(),
                   [](unsigned char c) {
                       return static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
                   });
    return output;
}

bool contains_text(std::string_view value, std::string_view query) {
    return folded(value).find(folded(query)) != std::string::npos;
}

bool profile_matches_text(const Profile& profile, std::string_view query) {
    if (query.empty() || contains_text(profile.id, query) ||
        contains_text(profile.name, query) || contains_text(profile.template_id, query)) {
        return true;
    }
    for (const auto& [key, value] : profile.settings) {
        if (contains_text(key, query) || contains_text(value, query)) return true;
    }
    for (const auto& preset : profile.presets) {
        if (contains_text(preset.id, query) || contains_text(preset.name, query)) return true;
        for (const auto& [key, value] : preset.values) {
            if (contains_text(key, query) || contains_text(value, query)) return true;
        }
    }
    return false;
}

bool session_matches_text(const Session& session, std::string_view query) {
    if (query.empty() || contains_text(session.id, query) ||
        contains_text(session.label, query) || contains_text(session.profile_id, query)) {
        return true;
    }
    for (const auto& [key, value] : session.settings) {
        if (contains_text(key, query) || contains_text(value, query)) return true;
    }
    return false;
}

}  // namespace

bool AccessPolicy::allows(Role actor, Capability capability) const noexcept {
    if (!valid_role(actor)) return false;
    Role required = Role::Admin;
    switch (capability) {
        case Capability::Read: required = read; break;
        case Capability::Control: required = control; break;
        case Capability::Configure: required = configure; break;
        case Capability::Recover: required = recover; break;
    }
    return valid_role(required) && static_cast<int>(actor) >= static_cast<int>(required);
}

std::string encode_profile(const Profile& profile) {
    return valid_profile(profile) ? encode(profile_json(profile)) : std::string{};
}

bool decode_profile(std::string_view encoded, Profile& output, std::string* error) {
    Json root{nullptr};
    Profile profile;
    if (!parse_json(encoded, root, error) ||
        !read_string(member(root, "id"), profile.id) ||
        !read_string(member(root, "name"), profile.name) ||
        !read_string(member(root, "template_id"), profile.template_id) ||
        !read_bool(member(root, "enabled"), profile.enabled) ||
        !read_bool(member(root, "auto_recover"), profile.auto_recover) ||
        !read_settings(member(root, "settings"), profile.settings)) {
        set_error(error, "invalid profile fields");
        return false;
    }
    std::int64_t timeout{};
    const Json* access = member(root, "access");
    if (!read_integer(member(root, "watchdog_timeout_ms"), timeout) ||
        timeout <= 0 || timeout > 86400000 ||
        !read_role(*access, "read", profile.access.read) ||
        !read_role(*access, "control", profile.access.control) ||
        !read_role(*access, "configure", profile.access.configure) ||
        !read_role(*access, "recover", profile.access.recover)) {
        set_error(error, "invalid profile access or watchdog");
        return false;
    }
    profile.watchdog_timeout_ms = static_cast<std::uint32_t>(timeout);
    const Json* presets_value = member(root, "presets");
    const auto* presets = presets_value == nullptr
                              ? nullptr
                              : std::get_if<Json::Array>(&presets_value->value);
    if (presets == nullptr) {
        set_error(error, "invalid profile presets");
        return false;
    }
    for (const auto& item : *presets) {
        Preset preset;
        if (!read_preset(item, preset)) {
            set_error(error, "invalid profile preset");
            return false;
        }
        profile.presets.push_back(std::move(preset));
    }
    if (!valid_profile(profile)) {
        set_error(error, "profile validation failed");
        return false;
    }
    output = std::move(profile);
    if (error != nullptr) error->clear();
    return true;
}

std::string encode_preset(const Preset& preset) {
    return valid_preset(preset) ? encode(preset_json(preset)) : std::string{};
}

bool decode_preset(std::string_view encoded, Preset& output, std::string* error) {
    Json root{nullptr};
    Preset preset;
    if (!parse_json(encoded, root, error) || !read_preset(root, preset)) {
        set_error(error, "invalid preset");
        return false;
    }
    output = std::move(preset);
    if (error != nullptr) error->clear();
    return true;
}

std::string encode_template(const ProfileTemplate& profile_template) {
    return valid_template(profile_template) ? encode(template_json(profile_template))
                                            : std::string{};
}

bool decode_template(std::string_view encoded, ProfileTemplate& output,
                     std::string* error) {
    Json root{nullptr};
    ProfileTemplate profile_template;
    if (!parse_json(encoded, root, error) ||
        !read_string(member(root, "id"), profile_template.id) ||
        !read_string(member(root, "name"), profile_template.name) ||
        !read_settings(member(root, "settings"), profile_template.settings) ||
        !valid_template(profile_template)) {
        set_error(error, "invalid template");
        return false;
    }
    output = std::move(profile_template);
    if (error != nullptr) error->clear();
    return true;
}

bool ProfileLibrary::add_profile(Profile profile) {
    if (!valid_profile(profile)) return false;
    return profiles_.emplace(profile.id, std::move(profile)).second;
}

bool ProfileLibrary::add_template(ProfileTemplate profile_template) {
    if (!valid_template(profile_template)) return false;
    return templates_.emplace(profile_template.id, std::move(profile_template)).second;
}

bool ProfileLibrary::import_profile(std::string_view encoded, std::string* error) {
    Profile profile;
    if (!decode_profile(encoded, profile, error)) return false;
    if (!add_profile(std::move(profile))) {
        set_error(error, "profile id already exists");
        return false;
    }
    return true;
}

bool ProfileLibrary::import_template(std::string_view encoded, std::string* error) {
    ProfileTemplate profile_template;
    if (!decode_template(encoded, profile_template, error)) return false;
    if (!add_template(std::move(profile_template))) {
        set_error(error, "template id already exists");
        return false;
    }
    return true;
}

std::optional<std::string> ProfileLibrary::export_profile(std::string_view id) const {
    const auto* profile = find_profile(id);
    if (profile == nullptr) return std::nullopt;
    return encode_profile(*profile);
}

std::optional<std::string> ProfileLibrary::export_template(std::string_view id) const {
    const auto found = templates_.find(id);
    if (found == templates_.end()) return std::nullopt;
    return encode_template(found->second);
}

bool ProfileLibrary::add_preset(std::string_view profile_id, Preset preset) {
    auto found = profiles_.find(profile_id);
    if (found == profiles_.end() || !valid_preset(preset)) return false;
    const auto duplicate = std::find_if(
        found->second.presets.begin(), found->second.presets.end(),
        [&preset](const Preset& item) { return item.id == preset.id; });
    if (duplicate != found->second.presets.end()) return false;
    found->second.presets.push_back(std::move(preset));
    return true;
}

bool ProfileLibrary::apply_template(std::string_view profile_id,
                                   std::string_view template_id) {
    auto profile = profiles_.find(profile_id);
    const auto profile_template = templates_.find(template_id);
    if (profile == profiles_.end() || profile_template == templates_.end()) return false;
    for (const auto& [key, value] : profile_template->second.settings) {
        profile->second.settings.insert_or_assign(key, value);
    }
    profile->second.template_id = std::string(template_id);
    return true;
}

bool ProfileLibrary::apply_preset(std::string_view profile_id,
                                 std::string_view preset_id) {
    auto profile = profiles_.find(profile_id);
    if (profile == profiles_.end()) return false;
    const auto preset = std::find_if(
        profile->second.presets.begin(), profile->second.presets.end(),
        [preset_id](const Preset& item) { return item.id == preset_id; });
    if (preset == profile->second.presets.end()) return false;
    for (const auto& [key, value] : preset->values) {
        profile->second.settings.insert_or_assign(key, value);
    }
    return true;
}

const Profile* ProfileLibrary::find_profile(std::string_view id) const noexcept {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::vector<Profile> ProfileLibrary::search(const ProfileFilter& filter,
                                            ProfileSort sort,
                                            SortOrder order) const {
    std::vector<Profile> results;
    for (const auto& [id, profile] : profiles_) {
        static_cast<void>(id);
        if (!profile_matches_text(profile, filter.text) ||
            (filter.enabled && profile.enabled != *filter.enabled) ||
            (!filter.template_id.empty() && profile.template_id != filter.template_id)) {
            continue;
        }
        results.push_back(profile);
    }
    const auto less = [sort](const Profile& a, const Profile& b) {
        if (sort == ProfileSort::Id) {
            if (a.id != b.id) return a.id < b.id;
        } else if (sort == ProfileSort::WatchdogTimeout) {
            if (a.watchdog_timeout_ms != b.watchdog_timeout_ms)
                return a.watchdog_timeout_ms < b.watchdog_timeout_ms;
        } else if (a.name != b.name) {
            return a.name < b.name;
        }
        return a.id < b.id;
    };
    std::sort(results.begin(), results.end(), [less, order](const Profile& a, const Profile& b) {
        return order == SortOrder::Ascending ? less(a, b) : less(b, a);
    });
    return results;
}

bool SessionRegistry::add(Session session) {
    if (session.id.empty() || session.profile_id.empty() ||
        session.watchdog_timeout_ms == 0 || session.watchdog_timeout_ms > 86400000U ||
        !valid_settings(session.settings)) return false;
    return sessions_.emplace(session.id, std::move(session)).second;
}

bool SessionRegistry::erase(std::string_view id) {
    return sessions_.erase(std::string(id)) != 0;
}

Session* SessionRegistry::find(std::string_view id) noexcept {
    const auto found = sessions_.find(id);
    return found == sessions_.end() ? nullptr : &found->second;
}

const Session* SessionRegistry::find(std::string_view id) const noexcept {
    const auto found = sessions_.find(id);
    return found == sessions_.end() ? nullptr : &found->second;
}

bool SessionRegistry::heartbeat(std::string_view id, std::uint64_t now_ms) {
    auto* session = find(id);
    if (session == nullptr || session->state == SessionState::Stopped) return false;
    session->last_heartbeat_ms = now_ms;
    session->state = SessionState::Active;
    session->recovery_attempts = 0;
    return true;
}

std::vector<Session> SessionRegistry::all() const {
    std::vector<Session> results;
    for (const auto& [id, session] : sessions_) {
        static_cast<void>(id);
        results.push_back(session);
    }
    return results;
}

std::vector<Session> SessionRegistry::search(const SessionFilter& filter,
                                             SessionSort sort,
                                             SortOrder order) const {
    std::vector<Session> results;
    for (const auto& [id, session] : sessions_) {
        static_cast<void>(id);
        if (!session_matches_text(session, filter.text) ||
            (filter.state && session.state != *filter.state) ||
            (filter.auto_recover && session.auto_recover != *filter.auto_recover) ||
            (!filter.profile_id.empty() && session.profile_id != filter.profile_id)) {
            continue;
        }
        results.push_back(session);
    }
    const auto less = [sort](const Session& a, const Session& b) {
        if (sort == SessionSort::Label) {
            if (a.label != b.label) return a.label < b.label;
        } else if (sort == SessionSort::LastHeartbeat) {
            if (a.last_heartbeat_ms != b.last_heartbeat_ms)
                return a.last_heartbeat_ms < b.last_heartbeat_ms;
        } else if (a.id != b.id) {
            return a.id < b.id;
        }
        return a.id < b.id;
    };
    std::sort(results.begin(), results.end(), [less, order](const Session& a, const Session& b) {
        return order == SortOrder::Ascending ? less(a, b) : less(b, a);
    });
    return results;
}

Watchdog::Watchdog(std::uint32_t max_attempts) noexcept
    : max_attempts_(max_attempts == 0 ? 1 : max_attempts) {}

std::vector<RecoveryEvent> Watchdog::poll(SessionRegistry& registry,
                                          std::uint64_t now_ms) const {
    std::vector<RecoveryEvent> events;
    for (auto& [id, session] : registry.sessions_) {
        if (session.state != SessionState::Active && session.state != SessionState::Failed)
            continue;
        if (now_ms < session.last_heartbeat_ms ||
            now_ms - session.last_heartbeat_ms < session.watchdog_timeout_ms) continue;
        if (session.auto_recover && session.recovery_attempts < max_attempts_) {
            session.state = SessionState::Recovering;
            ++session.recovery_attempts;
            events.push_back({id, WatchdogAction::RecoveryRequested,
                              session.recovery_attempts});
        } else {
            session.state = SessionState::Unresponsive;
            events.push_back({id, WatchdogAction::TimedOut, session.recovery_attempts});
        }
    }
    return events;
}

bool Watchdog::complete_recovery(SessionRegistry& registry, std::string_view id,
                                 bool success, std::uint64_t now_ms) const {
    auto* session = registry.find(id);
    if (session == nullptr || session->state != SessionState::Recovering) return false;
    session->last_heartbeat_ms = now_ms;
    if (success) {
        session->state = SessionState::Active;
        session->recovery_attempts = 0;
        ++session->recoveries;
    } else {
        session->state = SessionState::Failed;
    }
    return true;
}

CommandResult RemoteController::dispatch(SessionRegistry& registry,
                                         const AccessPolicy& policy,
                                         const RemoteCommand& command) const {
    if (command.request_id.empty() || command.session_id.empty())
        return {ResultCode::Invalid, {}, false};

    Capability capability = Capability::Read;
    switch (command.type) {
        case CommandType::Inspect: capability = Capability::Read; break;
        case CommandType::SetSetting:
        case CommandType::Stop: capability = Capability::Control; break;
        case CommandType::Recover: capability = Capability::Recover; break;
        default: return {ResultCode::Invalid, {}, false};
    }
    if (!policy.allows(command.actor, capability))
        return {ResultCode::Denied, {}, false};

    auto* session = registry.find(command.session_id);
    if (session == nullptr) return {ResultCode::NotFound, {}, false};
    switch (command.type) {
        case CommandType::Inspect:
            return {ResultCode::Ok, *session, true};
        case CommandType::SetSetting:
            if (command.key.empty()) return {ResultCode::Invalid, {}, false};
            if (session->state != SessionState::Active)
                return {ResultCode::Conflict, *session, true};
            session->settings.insert_or_assign(command.key, command.value);
            return {ResultCode::Ok, *session, true};
        case CommandType::Stop:
            if (session->state == SessionState::Stopped)
                return {ResultCode::Conflict, *session, true};
            session->state = SessionState::Stopped;
            return {ResultCode::Ok, *session, true};
        case CommandType::Recover:
            session->state = SessionState::Active;
            session->last_heartbeat_ms = command.now_ms;
            session->recovery_attempts = 0;
            ++session->recoveries;
            return {ResultCode::Ok, *session, true};
        default:
            return {ResultCode::Invalid, {}, false};
    }
}

}  // namespace lumen::kioskhead
