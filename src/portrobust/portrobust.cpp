#include "lumen/portrobust/portrobust.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

namespace lumen::portrobust {
namespace {

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string escape(std::string_view value) {
    std::string result;
    for (const char ch : value) {
        switch (ch) {
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        case '=': result += "\\="; break;
        default: result += ch; break;
        }
    }
    return result;
}

std::optional<std::string> unescape(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\') {
            result += value[i];
            continue;
        }
        if (++i == value.size()) {
            return std::nullopt;
        }
        switch (value[i]) {
        case '\\': result += '\\'; break;
        case 'n': result += '\n'; break;
        case 'r': result += '\r'; break;
        case 't': result += '\t'; break;
        case '=': result += '='; break;
        default: return std::nullopt;
        }
    }
    return result;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result += static_cast<char>(std::tolower(ch));
    }
    return result;
}

void canonicalize(Profile& profile) {
    std::sort(profile.tags.begin(), profile.tags.end());
}

bool valid_platform(Platform platform) {
    switch (platform) {
    case Platform::macos:
    case Platform::linux_os:
    case Platform::raspberry_pi:
        return true;
    }
    return false;
}

} // namespace

std::string_view to_string(Platform platform) noexcept {
    switch (platform) {
    case Platform::macos: return "macos";
    case Platform::linux_os: return "linux";
    case Platform::raspberry_pi: return "raspberry_pi";
    }
    return "unknown";
}

std::optional<Platform> parse_platform(std::string_view value) noexcept {
    if (value == "macos") return Platform::macos;
    if (value == "linux") return Platform::linux_os;
    if (value == "raspberry_pi") return Platform::raspberry_pi;
    return std::nullopt;
}

std::vector<ValidationIssue> validate(const Profile& profile) {
    std::vector<ValidationIssue> issues;
    const auto add_issue = [&issues](std::string field, std::string message) {
        issues.push_back({std::move(field), std::move(message)});
    };

    const bool valid_id =
        !profile.id.empty() && profile.id.size() <= 64 &&
        std::all_of(profile.id.begin(), profile.id.end(), [](unsigned char ch) {
            return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
                   (ch >= '0' && ch <= '9') || ch == '.' || ch == '_' ||
                   ch == '-';
        });
    if (!valid_id) {
        add_issue("id", "must be 1-64 ASCII letters, digits, '.', '_' or '-'");
    }

    const bool name_has_text = std::any_of(
        profile.name.begin(), profile.name.end(), [](unsigned char ch) {
            return std::isspace(ch) == 0;
        });
    if (!name_has_text || profile.name.size() > 128) {
        add_issue("name", "must contain text and be at most 128 bytes");
    }
    if (profile.description.size() > 1024) {
        add_issue("description", "must be at most 1024 bytes");
    }
    if (!valid_platform(profile.platform)) {
        add_issue("platform", "unsupported platform value");
    }
    if (profile.tags.size() > 64) {
        add_issue("tags", "must contain at most 64 tags");
    }

    std::set<std::string> seen_tags;
    for (const auto& tag : profile.tags) {
        if (tag.empty() || tag.size() > 64) {
            add_issue("tags", "each tag must contain 1-64 bytes");
        } else if (!seen_tags.insert(tag).second) {
            add_issue("tags", "duplicate tag: " + tag);
        }
    }

    if (profile.settings.size() > 128) {
        add_issue("settings", "must contain at most 128 entries");
    }
    for (const auto& [key, value] : profile.settings) {
        if (key.empty() || key.size() > 96) {
            add_issue("settings", "each key must contain 1-96 bytes");
        }
        if (value.size() > 4096) {
            add_issue("settings", "each value must be at most 4096 bytes");
        }
    }
    return issues;
}

std::string encode_profile(const Profile& profile) {
    std::string result = "LPR1\n";
    result += "id=" + escape(profile.id) + "\n";
    result += "name=" + escape(profile.name) + "\n";
    result += "platform=" + std::string(to_string(profile.platform)) + "\n";
    result += "description=" + escape(profile.description) + "\n";
    result += std::string("enabled=") + (profile.enabled ? "true\n" : "false\n");

    auto tags = profile.tags;
    std::sort(tags.begin(), tags.end());
    for (const auto& tag : tags) {
        result += "tag=" + escape(tag) + "\n";
    }
    for (const auto& [key, value] : profile.settings) {
        result += "setting=" + escape(key) + "\t" + escape(value) + "\n";
    }
    return result;
}

std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error) {
    if (!encoded.starts_with("LPR1\n")) {
        set_error(error, "missing LPR1 header");
        return std::nullopt;
    }

    Profile profile;
    std::set<std::string> seen_fields;
    std::set<std::string> seen_settings;
    std::size_t position = 5;
    while (position < encoded.size()) {
        const auto newline = encoded.find('\n', position);
        const auto end = newline == std::string_view::npos
                             ? encoded.size()
                             : newline;
        const auto line = encoded.substr(position, end - position);
        position = newline == std::string_view::npos ? encoded.size() : end + 1;

        const auto equals = line.find('=');
        if (equals == std::string_view::npos) {
            set_error(error, "line is missing '='");
            return std::nullopt;
        }
        const auto key = line.substr(0, equals);
        const auto raw_value = line.substr(equals + 1);

        if (key == "setting") {
            const auto tab = raw_value.find('\t');
            if (tab == std::string_view::npos) {
                set_error(error, "setting line is missing key/value separator");
                return std::nullopt;
            }
            auto setting_key = unescape(raw_value.substr(0, tab));
            auto setting_value = unescape(raw_value.substr(tab + 1));
            if (!setting_key || !setting_value || setting_key->empty()) {
                set_error(error, "invalid setting escape or empty key");
                return std::nullopt;
            }
            if (!seen_settings.insert(*setting_key).second) {
                set_error(error, "duplicate setting key");
                return std::nullopt;
            }
            profile.settings.emplace(std::move(*setting_key),
                                     std::move(*setting_value));
            continue;
        }

        auto value = unescape(raw_value);
        if (!value) {
            set_error(error, "invalid escape sequence");
            return std::nullopt;
        }
        if (key == "tag") {
            profile.tags.push_back(std::move(*value));
            continue;
        }
        if (key != "id" && key != "name" && key != "platform" &&
            key != "description" && key != "enabled") {
            set_error(error, "unknown profile field");
            return std::nullopt;
        }
        if (!seen_fields.insert(std::string(key)).second) {
            set_error(error, "duplicate profile field");
            return std::nullopt;
        }

        if (key == "id") {
            profile.id = std::move(*value);
        } else if (key == "name") {
            profile.name = std::move(*value);
        } else if (key == "description") {
            profile.description = std::move(*value);
        } else if (key == "platform") {
            const auto platform = parse_platform(*value);
            if (!platform) {
                set_error(error, "unsupported platform value");
                return std::nullopt;
            }
            profile.platform = *platform;
        } else if (key == "enabled") {
            if (*value != "true" && *value != "false") {
                set_error(error, "enabled must be 'true' or 'false'");
                return std::nullopt;
            }
            profile.enabled = *value == "true";
        }
    }

    for (const auto required : {"id", "name", "platform", "description",
                                "enabled"}) {
        if (!seen_fields.contains(required)) {
            set_error(error, "missing required field: " + std::string(required));
            return std::nullopt;
        }
    }
    canonicalize(profile);
    const auto issues = validate(profile);
    if (!issues.empty()) {
        set_error(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    set_error(error, {});
    return profile;
}

std::optional<Profile> instantiate_template(std::string_view template_id,
                                            Platform platform,
                                            std::string id,
                                            std::string* error) {
    if (!valid_platform(platform)) {
        set_error(error, "unsupported platform value");
        return std::nullopt;
    }
    if (template_id != "portable-base" && template_id != "diagnostic") {
        set_error(error, "unknown template");
        return std::nullopt;
    }

    const std::string platform_name(to_string(platform));
    if (id.empty()) {
        id = platform_name + "." + std::string(template_id);
    }

    Profile profile;
    profile.id = std::move(id);
    profile.platform = platform;
    profile.name = template_id == "portable-base"
                       ? platform_name + " Portable Base"
                       : platform_name + " Diagnostics";
    profile.description = template_id == "portable-base"
                              ? "Portable demo profile"
                              : "Portable demo diagnostics profile";
    profile.tags = {"demo", "portable"};
    profile.settings = {
        {"output.physical_enabled", "false"},
        {"output.transport", "virtual"},
        {"platform.profile", platform_name},
    };
    if (template_id == "diagnostic") {
        profile.tags.push_back("diagnostic");
        profile.settings.emplace("diagnostics.enabled", "true");
        profile.settings.emplace("recovery.checks", "true");
    }

    const auto issues = validate(profile);
    if (!issues.empty()) {
        set_error(error, issues.front().field + ": " + issues.front().message);
        return std::nullopt;
    }
    canonicalize(profile);
    set_error(error, {});
    return profile;
}

std::vector<Profile> templates_for(Platform platform) {
    std::vector<Profile> result;
    for (const auto id : {"portable-base", "diagnostic"}) {
        auto profile = instantiate_template(id, platform);
        if (profile) {
            result.push_back(std::move(*profile));
        }
    }
    return result;
}

bool apply_preset(Profile& profile, Preset preset, std::string* error) {
    switch (preset) {
    case Preset::demo_safe:
        profile.settings["output.transport"] = "virtual";
        profile.settings["output.physical_enabled"] = "false";
        break;
    case Preset::recovery_ready:
        profile.settings["output.transport"] = "virtual";
        profile.settings["output.physical_enabled"] = "false";
        profile.settings["recovery.checkpoint"] = "true";
        profile.settings["recovery.on_start_check"] = "true";
        break;
    default:
        set_error(error, "unsupported preset");
        return false;
    }

    const auto issues = validate(profile);
    if (!issues.empty()) {
        set_error(error, issues.front().field + ": " + issues.front().message);
        return false;
    }
    set_error(error, {});
    return true;
}

State Registry::state() const noexcept {
    return state_;
}

const std::string& Registry::last_error() const noexcept {
    return last_error_;
}

const Profile* Registry::find(std::string_view id) const {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

bool Registry::begin_load() {
    if (state_ == State::loading) {
        return false;
    }
    state_ = State::loading;
    last_error_.clear();
    return true;
}

bool Registry::finish_load(std::vector<Profile> profiles) {
    if (state_ != State::loading) {
        return false;
    }

    std::map<std::string, Profile, std::less<>> loaded;
    for (auto& profile : profiles) {
        const auto issues = validate(profile);
        if (!issues.empty()) {
            last_error_ = issues.front().field + ": " + issues.front().message;
            state_ = State::error;
            return false;
        }
        canonicalize(profile);
        if (!loaded.emplace(profile.id, std::move(profile)).second) {
            last_error_ = "duplicate profile id";
            state_ = State::error;
            return false;
        }
    }

    profiles_ = std::move(loaded);
    state_ = profiles_.empty() ? State::empty : State::ready;
    last_error_.clear();
    return true;
}

bool Registry::cancel_load() {
    if (state_ != State::loading) {
        return false;
    }
    state_ = State::cancelled;
    last_error_.clear();
    return true;
}

bool Registry::fail_load(std::string message) {
    if (state_ != State::loading) {
        return false;
    }
    state_ = State::error;
    last_error_ = message.empty() ? "load failed" : std::move(message);
    return true;
}

bool Registry::add(Profile profile, std::string* error) {
    const auto issues = validate(profile);
    if (!issues.empty()) {
        set_error(error, issues.front().field + ": " + issues.front().message);
        return false;
    }
    canonicalize(profile);
    const auto id = profile.id;
    if (!profiles_.emplace(id, std::move(profile)).second) {
        set_error(error, "profile id already exists");
        return false;
    }
    state_ = State::ready;
    last_error_.clear();
    set_error(error, {});
    return true;
}

bool Registry::upsert(Profile profile, std::string* error) {
    const auto issues = validate(profile);
    if (!issues.empty()) {
        set_error(error, issues.front().field + ": " + issues.front().message);
        return false;
    }
    canonicalize(profile);
    profiles_.insert_or_assign(profile.id, std::move(profile));
    state_ = State::ready;
    last_error_.clear();
    set_error(error, {});
    return true;
}

bool Registry::erase(std::string_view id) {
    const auto removed = profiles_.erase(std::string(id)) != 0;
    if (removed) {
        state_ = profiles_.empty() ? State::empty : State::ready;
    }
    return removed;
}

void Registry::clear() {
    profiles_.clear();
    state_ = State::empty;
    last_error_.clear();
}

std::vector<Profile> Registry::profiles() const {
    std::vector<Profile> result;
    result.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        result.push_back(profile);
    }
    return result;
}

std::vector<Profile> Registry::search(const SearchQuery& query) const {
    std::vector<Profile> result;
    const auto needle = lower_ascii(query.text);

    for (const auto& [id, profile] : profiles_) {
        if (query.platform && profile.platform != *query.platform) {
            continue;
        }
        if (query.enabled && profile.enabled != *query.enabled) {
            continue;
        }
        if (query.required_tag &&
            std::find(profile.tags.begin(), profile.tags.end(),
                      *query.required_tag) == profile.tags.end()) {
            continue;
        }

        bool text_matches = needle.empty();
        const auto matches = [&needle](std::string_view value) {
            return lower_ascii(value).find(needle) != std::string::npos;
        };
        if (!text_matches && query.include_id) text_matches = matches(id);
        if (!text_matches && query.include_name) {
            text_matches = matches(profile.name);
        }
        if (!text_matches && query.include_description) {
            text_matches = matches(profile.description);
        }
        if (!text_matches && query.include_tags) {
            for (const auto& tag : profile.tags) {
                if (matches(tag)) {
                    text_matches = true;
                    break;
                }
            }
        }
        if (!text_matches && query.include_settings) {
            for (const auto& [key, value] : profile.settings) {
                if (matches(key) || matches(value)) {
                    text_matches = true;
                    break;
                }
            }
        }
        if (text_matches) {
            result.push_back(profile);
        }
    }

    const auto compare = [&query](const Profile& left, const Profile& right) {
        int order = 0;
        switch (query.sort_by) {
        case SortBy::id:
            order = left.id.compare(right.id);
            break;
        case SortBy::name:
            order = lower_ascii(left.name).compare(lower_ascii(right.name));
            break;
        case SortBy::platform:
            order = to_string(left.platform).compare(to_string(right.platform));
            break;
        }
        if (order == 0) {
            order = left.id.compare(right.id);
        }
        return query.ascending ? order < 0 : order > 0;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

bool Registry::import_encoded(std::string_view encoded, ImportMode mode,
                              std::string* error) {
    auto decoded = decode_profile(encoded, error);
    if (!decoded) {
        return false;
    }

    const auto existing = profiles_.find(decoded->id);
    if (mode == ImportMode::insert_only && existing != profiles_.end()) {
        set_error(error, "profile id already exists");
        return false;
    }

    if (mode == ImportMode::merge && existing != profiles_.end()) {
        Profile merged = existing->second;
        merged.name = decoded->name.empty() ? merged.name : decoded->name;
        merged.description = decoded->description.empty()
                                 ? merged.description
                                 : decoded->description;
        merged.platform = decoded->platform;
        merged.enabled = decoded->enabled;
        for (const auto& tag : decoded->tags) {
            if (std::find(merged.tags.begin(), merged.tags.end(), tag) ==
                merged.tags.end()) {
                merged.tags.push_back(tag);
            }
        }
        for (const auto& [key, value] : decoded->settings) {
            merged.settings.insert_or_assign(key, value);
        }
        const auto issues = validate(merged);
        if (!issues.empty()) {
            set_error(error, issues.front().field + ": " +
                                 issues.front().message);
            return false;
        }
        canonicalize(merged);
        profiles_.insert_or_assign(merged.id, std::move(merged));
    } else {
        canonicalize(*decoded);
        profiles_.insert_or_assign(decoded->id, std::move(*decoded));
    }

    state_ = State::ready;
    last_error_.clear();
    set_error(error, {});
    return true;
}

std::optional<std::string> Registry::export_profile(
    std::string_view id) const {
    const auto* profile = find(id);
    if (profile == nullptr) {
        return std::nullopt;
    }
    return encode_profile(*profile);
}

RecoveryReport Registry::recovery_check() const {
    RecoveryReport report;
    if (state_ == State::error || state_ == State::loading) {
        report.clean = false;
        report.issues.push_back(
            {"", "state", state_ == State::error
                              ? "registry is in error state"
                              : "load is still in progress"});
    }
    for (const auto& [id, profile] : profiles_) {
        for (const auto& issue : validate(profile)) {
            report.clean = false;
            report.recoverable = false;
            report.issues.push_back({id, issue.field, issue.message});
        }
    }
    return report;
}

bool Registry::recover() {
    const auto report = recovery_check();
    if (!report.recoverable) {
        return false;
    }
    if (state_ == State::error || state_ == State::loading ||
        state_ == State::cancelled) {
        state_ = profiles_.empty() ? State::empty : State::ready;
        last_error_.clear();
        return true;
    }
    return false;
}

} // namespace lumen::portrobust
