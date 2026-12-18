#include "lumen/kioskpi/kioskpi.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace lumen::kioskpi {
namespace {

using JsonObject = std::map<std::string, struct JsonValue, std::less<>>;

struct JsonValue {
    enum class Kind { string, number, boolean, string_array };
    Kind kind{Kind::string};
    std::string string_value;
    std::uint64_t number_value{0};
    bool bool_value{false};
    std::vector<std::string> array_value;
};

std::string_view policy_name(ExitPolicy policy) {
    switch (policy) {
        case ExitPolicy::blocked: return "blocked";
        case ExitPolicy::require_code: return "require_code";
        case ExitPolicy::allowed: return "allowed";
    }
    return {};
}

bool parse_policy(std::string_view text, ExitPolicy& policy) {
    if (text == "blocked") {
        policy = ExitPolicy::blocked;
    } else if (text == "require_code") {
        policy = ExitPolicy::require_code;
    } else if (text == "allowed") {
        policy = ExitPolicy::allowed;
    } else {
        return false;
    }
    return true;
}

std::string escape_json(std::string_view value) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() + 2);
    for (const unsigned char ch : value) {
        switch (ch) {
            case '"': result += "\\\""; break;
            case '\\': result += "\\\\"; break;
            case '\b': result += "\\b"; break;
            case '\f': result += "\\f"; break;
            case '\n': result += "\\u000a"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (ch < 0x20) {
                    result += "\\u00";
                    result += hex[(ch >> 4) & 0x0f];
                    result += hex[ch & 0x0f];
                } else {
                    result += static_cast<char>(ch);
                }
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

bool contains(std::string_view value, std::string_view needle) {
    return value.find(needle) != std::string_view::npos;
}

bool valid_id(std::string_view id) {
    if (id.empty() || id.size() > 64) {
        return false;
    }
    for (const unsigned char ch : id) {
        const bool valid = (ch >= 'a' && ch <= 'z') ||
                           (ch >= 'A' && ch <= 'Z') ||
                           (ch >= '0' && ch <= '9') ||
                           ch == '-' || ch == '_' || ch == '.';
        if (!valid) {
            return false;
        }
    }
    return true;
}

bool fields_to_profile(const JsonObject& fields, DisplayProfile& profile);

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    bool parse_object(JsonObject& fields) {
        skip_space();
        if (!consume('{')) {
            return false;
        }
        skip_space();
        if (consume('}')) {
            return true;
        }
        while (true) {
            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            skip_space();
            if (!consume(':')) {
                return false;
            }
            skip_space();
            JsonValue value;
            if (!parse_value(value) || !fields.emplace(key, std::move(value)).second) {
                return false;
            }
            skip_space();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                return false;
            }
            skip_space();
        }
    }

    bool parse_profile_array(std::vector<DisplayProfile>& profiles) {
        skip_space();
        if (!consume('[')) {
            return false;
        }
        skip_space();
        if (consume(']')) {
            return done();
        }
        while (true) {
            JsonObject fields;
            DisplayProfile profile;
            if (!parse_object(fields) || !fields_to_profile(fields, profile)) {
                return false;
            }
            profiles.push_back(std::move(profile));
            skip_space();
            if (consume(']')) {
                return done();
            }
            if (!consume(',')) {
                return false;
            }
            skip_space();
        }
    }

    bool done() {
        skip_space();
        return position_ == input_.size();
    }

private:
    bool consume(char ch) {
        if (position_ < input_.size() && input_[position_] == ch) {
            ++position_;
            return true;
        }
        return false;
    }

    void skip_space() {
        while (position_ < input_.size() &&
               std::isspace(static_cast<unsigned char>(input_[position_]))) {
            ++position_;
        }
    }

    static void append_utf8(std::string& output, std::uint32_t codepoint) {
        if (codepoint <= 0x7f) {
            output += static_cast<char>(codepoint);
        } else if (codepoint <= 0x7ff) {
            output += static_cast<char>(0xc0 | (codepoint >> 6));
            output += static_cast<char>(0x80 | (codepoint & 0x3f));
        } else if (codepoint <= 0xffff) {
            output += static_cast<char>(0xe0 | (codepoint >> 12));
            output += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
            output += static_cast<char>(0x80 | (codepoint & 0x3f));
        } else {
            output += static_cast<char>(0xf0 | (codepoint >> 18));
            output += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f));
            output += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
            output += static_cast<char>(0x80 | (codepoint & 0x3f));
        }
    }

    bool parse_hex4(std::uint32_t& value) {
        if (position_ + 4 > input_.size()) {
            return false;
        }
        value = 0;
        for (int index = 0; index < 4; ++index) {
            const char ch = input_[position_++];
            value <<= 4;
            if (ch >= '0' && ch <= '9') {
                value |= static_cast<std::uint32_t>(ch - '0');
            } else if (ch >= 'a' && ch <= 'f') {
                value |= static_cast<std::uint32_t>(ch - 'a' + 10);
            } else if (ch >= 'A' && ch <= 'F') {
                value |= static_cast<std::uint32_t>(ch - 'A' + 10);
            } else {
                return false;
            }
        }
        return true;
    }

    bool parse_string(std::string& output) {
        if (!consume('"')) {
            return false;
        }
        output.clear();
        while (position_ < input_.size()) {
            const unsigned char ch =
                static_cast<unsigned char>(input_[position_++]);
            if (ch == '"') {
                return true;
            }
            if (ch < 0x20) {
                return false;
            }
            if (ch != '\\') {
                output += static_cast<char>(ch);
                continue;
            }
            if (position_ >= input_.size()) {
                return false;
            }
            const char escaped = input_[position_++];
            switch (escaped) {
                case '"': output += '"'; break;
                case '\\': output += '\\'; break;
                case '/': output += '/'; break;
                case 'b': output += '\b'; break;
                case 'f': output += '\f'; break;
                case 'n': output += '\n'; break;
                case 'r': output += '\r'; break;
                case 't': output += '\t'; break;
                case 'u': {
                    std::uint32_t codepoint = 0;
                    if (!parse_hex4(codepoint)) {
                        return false;
                    }
                    if (codepoint >= 0xd800 && codepoint <= 0xdbff) {
                        if (position_ + 2 > input_.size() ||
                            input_[position_] != '\\' ||
                            input_[position_ + 1] != 'u') {
                            return false;
                        }
                        position_ += 2;
                        std::uint32_t low = 0;
                        if (!parse_hex4(low) || low < 0xdc00 || low > 0xdfff) {
                            return false;
                        }
                        codepoint = 0x10000 +
                                    ((codepoint - 0xd800) << 10) +
                                    (low - 0xdc00);
                    } else if (codepoint >= 0xdc00 && codepoint <= 0xdfff) {
                        return false;
                    }
                    append_utf8(output, codepoint);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    bool parse_value(JsonValue& value) {
        if (position_ >= input_.size()) {
            return false;
        }
        if (input_[position_] == '"') {
            value.kind = JsonValue::Kind::string;
            return parse_string(value.string_value);
        }
        if (input_[position_] == '[') {
            value.kind = JsonValue::Kind::string_array;
            ++position_;
            skip_space();
            if (consume(']')) {
                return true;
            }
            while (true) {
                std::string item;
                if (!parse_string(item)) {
                    return false;
                }
                value.array_value.push_back(std::move(item));
                skip_space();
                if (consume(']')) {
                    return true;
                }
                if (!consume(',')) {
                    return false;
                }
                skip_space();
            }
        }
        if (input_.substr(position_, 4) == "true") {
            position_ += 4;
            value.kind = JsonValue::Kind::boolean;
            value.bool_value = true;
            return true;
        }
        if (input_.substr(position_, 5) == "false") {
            position_ += 5;
            value.kind = JsonValue::Kind::boolean;
            value.bool_value = false;
            return true;
        }
        const std::size_t begin = position_;
        while (position_ < input_.size() &&
               input_[position_] >= '0' && input_[position_] <= '9') {
            ++position_;
        }
        if (begin == position_ ||
            (position_ - begin > 1 && input_[begin] == '0')) {
            return false;
        }
        const auto parsed = std::from_chars(
            input_.data() + begin, input_.data() + position_, value.number_value);
        if (parsed.ec != std::errc{} || parsed.ptr != input_.data() + position_) {
            return false;
        }
        value.kind = JsonValue::Kind::number;
        return true;
    }

    std::string_view input_;
    std::size_t position_{0};
};

bool get_string(const JsonObject& fields, const char* key, std::string& output) {
    const auto it = fields.find(key);
    if (it == fields.end() || it->second.kind != JsonValue::Kind::string) {
        return false;
    }
    output = it->second.string_value;
    return true;
}

bool get_number(const JsonObject& fields, const char* key, std::uint64_t& output) {
    const auto it = fields.find(key);
    if (it == fields.end() || it->second.kind != JsonValue::Kind::number) {
        return false;
    }
    output = it->second.number_value;
    return true;
}

bool get_bool(const JsonObject& fields, const char* key, bool& output) {
    const auto it = fields.find(key);
    if (it == fields.end() || it->second.kind != JsonValue::Kind::boolean) {
        return false;
    }
    output = it->second.bool_value;
    return true;
}

bool fields_to_profile(const JsonObject& fields, DisplayProfile& profile) {
    if (fields.size() != 16) {
        return false;
    }
    std::uint64_t width = 0;
    std::uint64_t height = 0;
    std::uint64_t refresh = 0;
    std::uint64_t rotation = 0;
    std::uint64_t scale = 0;
    std::uint64_t recoveries = 0;
    std::uint64_t timeout = 0;
    std::string policy;
    if (!get_string(fields, "description", profile.description) ||
        !get_string(fields, "exit_code", profile.exit_code) ||
        !get_string(fields, "exit_policy", policy) ||
        !get_bool(fields, "fullscreen", profile.fullscreen) ||
        !get_number(fields, "height", height) ||
        !get_string(fields, "id", profile.id) ||
        !get_bool(fields, "lock_on_start", profile.lock_on_start) ||
        !get_number(fields, "max_recoveries", recoveries) ||
        !get_string(fields, "name", profile.name) ||
        !get_number(fields, "refresh_hz", refresh) ||
        !get_number(fields, "rotation", rotation) ||
        !get_number(fields, "scale_percent", scale) ||
        !get_string(fields, "unlock_code", profile.unlock_code) ||
        !get_number(fields, "watchdog_timeout_ms", timeout) ||
        !get_number(fields, "width", width) ||
        !parse_policy(policy, profile.exit_policy)) {
        return false;
    }
    const auto tags = fields.find("tags");
    if (tags == fields.end() ||
        tags->second.kind != JsonValue::Kind::string_array) {
        return false;
    }
    if (width > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
        height > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
        refresh > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
        rotation > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
        scale > static_cast<std::uint64_t>(std::numeric_limits<int>::max()) ||
        recoveries > std::numeric_limits<unsigned>::max()) {
        return false;
    }
    profile.width = static_cast<int>(width);
    profile.height = static_cast<int>(height);
    profile.refresh_hz = static_cast<int>(refresh);
    profile.rotation = static_cast<int>(rotation);
    profile.scale_percent = static_cast<int>(scale);
    profile.max_recoveries = static_cast<unsigned>(recoveries);
    profile.watchdog_timeout_ms = timeout;
    profile.tags = tags->second.array_value;
    return KioskPi::valid_profile(profile);
}

std::string encode_valid_profile(const DisplayProfile& profile) {
    std::vector<std::string> tags = profile.tags;
    std::sort(tags.begin(), tags.end());
    std::string result = "{\"description\":\"" +
        escape_json(profile.description) + "\",\"exit_code\":\"" +
        escape_json(profile.exit_code) + "\",\"exit_policy\":\"" +
        std::string(policy_name(profile.exit_policy)) + "\",\"fullscreen\":" +
        (profile.fullscreen ? "true" : "false") + ",\"height\":" +
        std::to_string(profile.height) + ",\"id\":\"" +
        escape_json(profile.id) + "\",\"lock_on_start\":" +
        (profile.lock_on_start ? "true" : "false") + ",\"max_recoveries\":" +
        std::to_string(profile.max_recoveries) + ",\"name\":\"" +
        escape_json(profile.name) + "\",\"refresh_hz\":" +
        std::to_string(profile.refresh_hz) + ",\"rotation\":" +
        std::to_string(profile.rotation) + ",\"scale_percent\":" +
        std::to_string(profile.scale_percent) + ",\"tags\":[";
    for (std::size_t index = 0; index < tags.size(); ++index) {
        if (index != 0) {
            result += ',';
        }
        result += '"' + escape_json(tags[index]) + '"';
    }
    result += "],\"unlock_code\":\"" + escape_json(profile.unlock_code) +
        "\",\"watchdog_timeout_ms\":" +
        std::to_string(profile.watchdog_timeout_ms) + ",\"width\":" +
        std::to_string(profile.width) + '}';
    return result;
}

void normalize_profile(DisplayProfile& profile) {
    std::sort(profile.tags.begin(), profile.tags.end());
}

bool key_less(const DisplayProfile& left, const DisplayProfile& right,
              SortBy sort_by) {
    if (sort_by == SortBy::name) {
        const std::string left_name = lower_ascii(left.name);
        const std::string right_name = lower_ascii(right.name);
        if (left_name != right_name) {
            return left_name < right_name;
        }
    } else if (sort_by == SortBy::width) {
        if (left.width != right.width) {
            return left.width < right.width;
        }
    } else if (left.id != right.id) {
        return left.id < right.id;
    }
    return left.id < right.id;
}

}  // namespace

bool KioskPi::valid_profile(const DisplayProfile& profile) {
    if (!valid_id(profile.id) || profile.name.empty() ||
        profile.name.size() > 128 || profile.description.size() > 512 ||
        profile.width < 320 || profile.width > 16384 ||
        profile.height < 200 || profile.height > 16384 ||
        profile.refresh_hz < 1 || profile.refresh_hz > 240 ||
        (profile.rotation != 0 && profile.rotation != 90 &&
         profile.rotation != 180 && profile.rotation != 270) ||
        profile.scale_percent < 50 || profile.scale_percent > 200 ||
        profile.watchdog_timeout_ms == 0 ||
        profile.watchdog_timeout_ms > 600000 ||
        profile.max_recoveries > 20 || profile.unlock_code.size() > 128 ||
        profile.exit_code.size() > 128 || profile.tags.size() > 16) {
        return false;
    }
    if (profile.exit_policy == ExitPolicy::require_code &&
        profile.exit_code.empty()) {
        return false;
    }
    std::set<std::string> unique_tags;
    for (const std::string& tag : profile.tags) {
        if (tag.empty() || tag.size() > 32 || !unique_tags.insert(tag).second) {
            return false;
        }
    }
    return true;
}

DisplayProfile KioskPi::make_preset(Preset preset) {
    DisplayProfile profile;
    switch (preset) {
        case Preset::visitor:
            profile.id = "preset-visitor";
            profile.name = "Visitor kiosk";
            profile.description = "General information display";
            profile.width = 1280;
            profile.height = 720;
            profile.tags = {"information", "visitor"};
            break;
        case Preset::ticketing:
            profile.id = "preset-ticketing";
            profile.name = "Ticketing kiosk";
            profile.description = "Ticket purchase and check-in display";
            profile.width = 1024;
            profile.height = 768;
            profile.lock_on_start = true;
            profile.exit_policy = ExitPolicy::require_code;
            profile.exit_code = "exit";
            profile.unlock_code = "unlock";
            profile.tags = {"ticketing", "touch"};
            break;
        case Preset::information:
            profile.id = "preset-information";
            profile.name = "Information board";
            profile.description = "Large-format public information display";
            profile.width = 1920;
            profile.height = 1080;
            profile.tags = {"board", "information"};
            break;
    }
    return profile;
}

bool KioskPi::add_profile(DisplayProfile profile, bool replace) {
    if (!valid_profile(profile)) {
        return false;
    }
    normalize_profile(profile);
    const auto it = profiles_.find(profile.id);
    if (it != profiles_.end() && !replace) {
        return false;
    }
    if (it == profiles_.end()) {
        profiles_.emplace(profile.id, std::move(profile));
    } else {
        it->second = std::move(profile);
    }
    return true;
}

bool KioskPi::add_preset(Preset preset, bool replace) {
    return add_profile(make_preset(preset), replace);
}

bool KioskPi::remove_profile(std::string_view id) {
    if (active_profile_ && *active_profile_ == id) {
        return false;
    }
    return profiles_.erase(std::string(id)) != 0;
}

const DisplayProfile* KioskPi::find_profile(std::string_view id) const {
    const auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}

std::vector<DisplayProfile> KioskPi::search_profiles(
    const SearchOptions& options) const {
    std::vector<DisplayProfile> result;
    const std::string query = lower_ascii(options.query);
    for (const auto& entry : profiles_) {
        const DisplayProfile& profile = entry.second;
        if (options.fullscreen_only && !profile.fullscreen) {
            continue;
        }
        if (options.min_width && profile.width < *options.min_width) {
            continue;
        }
        if (options.max_width && profile.width > *options.max_width) {
            continue;
        }
        if (!query.empty()) {
            const bool id_match = options.search_id &&
                contains(lower_ascii(profile.id), query);
            const bool name_match = options.search_name &&
                contains(lower_ascii(profile.name), query);
            if (!id_match && !name_match) {
                continue;
            }
        }
        result.push_back(profile);
    }
    std::stable_sort(result.begin(), result.end(),
        [&options](const DisplayProfile& left, const DisplayProfile& right) {
            return options.descending
                ? key_less(right, left, options.sort_by)
                : key_less(left, right, options.sort_by);
        });
    return result;
}

std::string KioskPi::encode_profile(const DisplayProfile& profile) {
    return valid_profile(profile) ? encode_valid_profile(profile) : std::string{};
}

std::optional<DisplayProfile> KioskPi::decode_profile(std::string_view json) {
    JsonParser parser(json);
    JsonObject fields;
    DisplayProfile profile;
    if (!parser.parse_object(fields) || !parser.done() ||
        !fields_to_profile(fields, profile)) {
        return std::nullopt;
    }
    normalize_profile(profile);
    return profile;
}

std::string KioskPi::export_profiles() const {
    std::string result = "[";
    bool first = true;
    for (const auto& entry : profiles_) {
        if (!first) {
            result += ',';
        }
        first = false;
        result += encode_valid_profile(entry.second);
    }
    result += ']';
    return result;
}

bool KioskPi::import_profiles(std::string_view json, ImportMode mode) {
    JsonParser parser(json);
    std::vector<DisplayProfile> imported;
    if (!parser.parse_profile_array(imported)) {
        return false;
    }
    std::set<std::string> ids;
    for (DisplayProfile& profile : imported) {
        if (!ids.insert(profile.id).second) {
            return false;
        }
        normalize_profile(profile);
    }

    auto staged = mode == ImportMode::merge
        ? profiles_
        : std::map<std::string, DisplayProfile, std::less<>>{};
    for (DisplayProfile& profile : imported) {
        staged[profile.id] = std::move(profile);
    }
    if (active_profile_ && staged.find(*active_profile_) == staged.end()) {
        return false;
    }
    profiles_.swap(staged);
    return true;
}

std::string_view KioskPi::active_profile_id() const noexcept {
    return active_profile_ ? std::string_view(*active_profile_) : std::string_view{};
}

bool KioskPi::start(std::string_view profile_id, std::uint64_t now_ms) {
    if (state_ != SessionState::stopped && state_ != SessionState::failed) {
        return false;
    }
    const auto it = profiles_.find(profile_id);
    if (it == profiles_.end()) {
        return false;
    }
    active_profile_ = it->first;
    last_heartbeat_ms_ = now_ms;
    recovery_count_ = 0;
    state_ = it->second.lock_on_start
        ? SessionState::locked
        : SessionState::running;
    resume_state_ = state_;
    return true;
}

bool KioskPi::stop() {
    if (state_ == SessionState::stopped) {
        return false;
    }
    state_ = SessionState::stopped;
    active_profile_.reset();
    recovery_count_ = 0;
    return true;
}

bool KioskPi::lock() {
    if (state_ != SessionState::running) {
        return false;
    }
    state_ = SessionState::locked;
    return true;
}

bool KioskPi::unlock(std::string_view code) {
    if (state_ != SessionState::locked || !active_profile_) {
        return false;
    }
    const DisplayProfile* profile = find_profile(*active_profile_);
    if (profile == nullptr || profile->unlock_code != code) {
        return false;
    }
    state_ = SessionState::running;
    return true;
}

bool KioskPi::request_exit(std::string_view code) {
    if (!active_profile_ || state_ == SessionState::stopped) {
        return false;
    }
    const DisplayProfile* profile = find_profile(*active_profile_);
    if (profile == nullptr) {
        return false;
    }
    if (profile->exit_policy == ExitPolicy::blocked ||
        (profile->exit_policy == ExitPolicy::require_code &&
         profile->exit_code != code)) {
        return false;
    }
    return stop();
}

bool KioskPi::heartbeat(std::uint64_t now_ms) {
    if (state_ != SessionState::running && state_ != SessionState::locked) {
        return false;
    }
    if (now_ms < last_heartbeat_ms_) {
        return false;
    }
    last_heartbeat_ms_ = now_ms;
    recovery_count_ = 0;
    return true;
}

WatchdogResult KioskPi::watchdog_check(std::uint64_t now_ms) {
    if (state_ == SessionState::recovering) {
        return WatchdogResult::recovery_required;
    }
    if (state_ != SessionState::running && state_ != SessionState::locked) {
        return WatchdogResult::inactive;
    }
    if (now_ms < last_heartbeat_ms_) {
        return WatchdogResult::clock_regression;
    }
    const DisplayProfile* profile = find_profile(*active_profile_);
    if (profile == nullptr) {
        state_ = SessionState::failed;
        return WatchdogResult::failed;
    }
    if (now_ms - last_heartbeat_ms_ <= profile->watchdog_timeout_ms) {
        return WatchdogResult::healthy;
    }
    if (recovery_count_ >= profile->max_recoveries) {
        state_ = SessionState::failed;
        return WatchdogResult::failed;
    }
    ++recovery_count_;
    resume_state_ = state_;
    state_ = SessionState::recovering;
    return WatchdogResult::recovery_required;
}

bool KioskPi::recover(std::uint64_t now_ms) {
    if (state_ != SessionState::recovering || now_ms < last_heartbeat_ms_) {
        return false;
    }
    last_heartbeat_ms_ = now_ms;
    state_ = resume_state_;
    return true;
}

}  // namespace lumen::kioskpi
