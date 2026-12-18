#include "lumen/usbaudpi/usbaudpi.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <map>
#include <string>
#include <system_error>
#include <variant>

namespace lumen::usbaudpi {
namespace {

using Errors = std::vector<std::string>;

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        *error = message;
    }
}

bool valid_id_name(std::string_view id, std::string_view name) {
    return !id.empty() && !name.empty();
}

Errors validate_device(const Device& device) {
    Errors errors;
    if (!valid_id_name(device.id, device.name)) {
        errors.emplace_back("device id and name must be non-empty");
    }
    return errors;
}

std::string folded(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (unsigned char c : text) {
        result.push_back(static_cast<char>(std::tolower(c)));
    }
    return result;
}

bool contains_ci(std::string_view text, std::string_view query) {
    return folded(text).find(folded(query)) != std::string::npos;
}

bool has_tag_ci(const Profile& profile, std::string_view tag) {
    return std::any_of(profile.tags.begin(), profile.tags.end(),
                       [tag](const std::string& item) {
                           return folded(item) == folded(tag);
                       });
}

std::string_view format_name(SampleFormat format) {
    switch (format) {
    case SampleFormat::s16le: return "s16le";
    case SampleFormat::s24le: return "s24le";
    case SampleFormat::s32le: return "s32le";
    case SampleFormat::f32le: return "f32le";
    }
    return {};
}

bool parse_format(std::string_view text, SampleFormat& format) {
    if (text == "s16le") format = SampleFormat::s16le;
    else if (text == "s24le") format = SampleFormat::s24le;
    else if (text == "s32le") format = SampleFormat::s32le;
    else if (text == "f32le") format = SampleFormat::f32le;
    else return false;
    return true;
}

std::string_view clock_name(ClockMode mode) {
    switch (mode) {
    case ClockMode::interface_clock: return "interface";
    case ClockMode::director_clock: return "director";
    }
    return {};
}

bool parse_clock(std::string_view text, ClockMode& mode) {
    if (text == "interface") mode = ClockMode::interface_clock;
    else if (text == "director") mode = ClockMode::director_clock;
    else return false;
    return true;
}

std::string number(double value) {
    char buffer[64]{};
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value,
                                      std::chars_format::general);
    if (result.ec != std::errc{}) {
        return "0";
    }
    return std::string(buffer, result.ptr);
}

std::string escape_json(std::string_view text) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string out{"\""};
    for (unsigned char c : text) {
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
                out.push_back(hex[(c >> 4U) & 0x0fU]);
                out.push_back(hex[c & 0x0fU]);
            } else {
                out.push_back(static_cast<char>(c));
            }
        }
    }
    out.push_back('"');
    return out;
}

struct Json {
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json, std::less<>>;
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value;
};

class JsonParser {
public:
    explicit JsonParser(std::string_view input) : input_(input) {}

    bool parse(Json& result, std::string* error) {
        skip_space();
        if (!parse_value(result, 0)) {
            set_error(error, error_);
            return false;
        }
        skip_space();
        if (position_ != input_.size()) {
            fail("trailing data");
            set_error(error, error_);
            return false;
        }
        return true;
    }

private:
    bool fail(std::string_view message) {
        if (error_.empty()) error_ = message;
        return false;
    }

    void skip_space() {
        while (position_ < input_.size()) {
            const char c = input_[position_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++position_;
        }
    }

    bool consume(char c) {
        if (position_ >= input_.size() || input_[position_] != c) return false;
        ++position_;
        return true;
    }

    bool literal(std::string_view text) {
        if (input_.substr(position_, text.size()) != text) return false;
        position_ += text.size();
        return true;
    }

    bool hex4(std::uint32_t& value) {
        if (position_ + 4 > input_.size()) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = input_[position_++];
            std::uint32_t digit = 0;
            if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
            else return false;
            value = (value << 4U) | digit;
        }
        return true;
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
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

    bool parse_string(std::string& out) {
        if (!consume('"')) return fail("expected string");
        while (position_ < input_.size()) {
            const unsigned char c = static_cast<unsigned char>(input_[position_++]);
            if (c == '"') return true;
            if (c < 0x20U) return fail("control character in string");
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (position_ >= input_.size()) return fail("incomplete escape");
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
                std::uint32_t cp = 0;
                if (!hex4(cp)) return fail("invalid unicode escape");
                if (cp >= 0xd800U && cp <= 0xdbffU) {
                    if (position_ + 2 > input_.size() ||
                        input_[position_] != '\\' || input_[position_ + 1] != 'u') {
                        return fail("missing low surrogate");
                    }
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!hex4(low) || low < 0xdc00U || low > 0xdfffU) {
                        return fail("invalid low surrogate");
                    }
                    cp = 0x10000U + ((cp - 0xd800U) << 10U) + (low - 0xdc00U);
                } else if (cp >= 0xdc00U && cp <= 0xdfffU) {
                    return fail("unexpected low surrogate");
                }
                append_utf8(out, cp);
                break;
            }
            default: return fail("invalid escape");
            }
        }
        return fail("unterminated string");
    }

    bool parse_number(Json& out) {
        const std::size_t start = position_;
        consume('-');
        if (consume('0')) {
        } else {
            if (position_ >= input_.size() ||
                input_[position_] < '1' || input_[position_] > '9') {
                return fail("invalid number");
            }
            while (position_ < input_.size() &&
                   input_[position_] >= '0' && input_[position_] <= '9') {
                ++position_;
            }
        }
        if (consume('.')) {
            const std::size_t fraction = position_;
            while (position_ < input_.size() &&
                   input_[position_] >= '0' && input_[position_] <= '9') {
                ++position_;
            }
            if (fraction == position_) return fail("invalid fraction");
        }
        if (position_ < input_.size() &&
            (input_[position_] == 'e' || input_[position_] == 'E')) {
            ++position_;
            if (position_ < input_.size() &&
                (input_[position_] == '+' || input_[position_] == '-')) {
                ++position_;
            }
            const std::size_t exponent = position_;
            while (position_ < input_.size() &&
                   input_[position_] >= '0' && input_[position_] <= '9') {
                ++position_;
            }
            if (exponent == position_) return fail("invalid exponent");
        }
        double value = 0.0;
        const auto result = std::from_chars(input_.data() + start,
                                            input_.data() + position_, value,
                                            std::chars_format::general);
        if (result.ec != std::errc{} || !std::isfinite(value)) {
            return fail("number is out of range");
        }
        out.value = value;
        return true;
    }

    bool parse_value(Json& out, unsigned depth) {
        if (depth > 32U) return fail("JSON nesting limit exceeded");
        skip_space();
        if (position_ >= input_.size()) return fail("unexpected end");
        const char c = input_[position_];
        if (c == '"') {
            std::string value;
            if (!parse_string(value)) return false;
            out.value = std::move(value);
            return true;
        }
        if (c == '{') {
            ++position_;
            Json::Object object;
            skip_space();
            if (consume('}')) {
                out.value = std::move(object);
                return true;
            }
            while (true) {
                skip_space();
                std::string key;
                if (!parse_string(key)) return false;
                skip_space();
                if (!consume(':')) return fail("expected colon");
                Json value;
                if (!parse_value(value, depth + 1U)) return false;
                if (!object.emplace(std::move(key), std::move(value)).second) {
                    return fail("duplicate object key");
                }
                skip_space();
                if (consume('}')) break;
                if (!consume(',')) return fail("expected comma");
            }
            out.value = std::move(object);
            return true;
        }
        if (c == '[') {
            ++position_;
            Json::Array array;
            skip_space();
            if (consume(']')) {
                out.value = std::move(array);
                return true;
            }
            while (true) {
                Json value;
                if (!parse_value(value, depth + 1U)) return false;
                array.push_back(std::move(value));
                skip_space();
                if (consume(']')) break;
                if (!consume(',')) return fail("expected comma");
            }
            out.value = std::move(array);
            return true;
        }
        if (c == 't' && literal("true")) {
            out.value = true;
            return true;
        }
        if (c == 'f' && literal("false")) {
            out.value = false;
            return true;
        }
        if (c == 'n' && literal("null")) {
            out.value = nullptr;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(out);
        return fail("invalid JSON value");
    }

    std::string_view input_;
    std::size_t position_{0};
    std::string error_;
};

const Json* field(const Json::Object& object, std::string_view name) {
    const auto found = object.find(name);
    return found == object.end() ? nullptr : &found->second;
}

bool only_keys(const Json::Object& object,
               std::initializer_list<std::string_view> allowed) {
    for (const auto& [key, value] : object) {
        (void)value;
        if (std::find(allowed.begin(), allowed.end(), key) == allowed.end()) {
            return false;
        }
    }
    return true;
}

bool string_value(const Json::Object& object, std::string_view key,
                  std::string& out) {
    const Json* item = field(object, key);
    if (item == nullptr) return false;
    const auto* value = std::get_if<std::string>(&item->value);
    if (value == nullptr) return false;
    out = *value;
    return true;
}

bool number_value(const Json::Object& object, std::string_view key,
                  double& out) {
    const Json* item = field(object, key);
    if (item == nullptr) return false;
    const auto* value = std::get_if<double>(&item->value);
    if (value == nullptr) return false;
    out = *value;
    return true;
}

bool unsigned_value(const Json::Object& object, std::string_view key,
                    std::uint32_t maximum, std::uint32_t& out) {
    double value = 0.0;
    if (!number_value(object, key, value) || value < 0.0 ||
        value > static_cast<double>(maximum) || std::floor(value) != value) {
        return false;
    }
    out = static_cast<std::uint32_t>(value);
    return true;
}

bool object_field(const Json::Object& object, std::string_view key,
                  const Json::Object*& out) {
    const Json* item = field(object, key);
    if (item == nullptr) return false;
    out = std::get_if<Json::Object>(&item->value);
    return out != nullptr;
}

bool parse_profile_json(const Json& json, Profile& profile, std::string* error) {
    const auto* object = std::get_if<Json::Object>(&json.value);
    if (object == nullptr ||
        !only_keys(*object, {"clock", "config", "device_id", "id",
                             "level", "name", "tags"})) {
        set_error(error, "profile must be an object with known fields");
        return false;
    }

    Profile result;
    const Json::Object* clock = nullptr;
    const Json::Object* config = nullptr;
    const Json::Object* level = nullptr;
    if (!string_value(*object, "id", result.id) ||
        !string_value(*object, "name", result.name) ||
        !string_value(*object, "device_id", result.device_id) ||
        !object_field(*object, "clock", clock) ||
        !object_field(*object, "config", config) ||
        !object_field(*object, "level", level)) {
        set_error(error, "profile fields have missing or invalid types");
        return false;
    }
    if (!only_keys(*clock, {"drift_ppm", "mode"}) ||
        !only_keys(*config, {"buffer_periods", "channels", "format",
                             "period_frames", "sample_rate_hz"}) ||
        !only_keys(*level, {"gain_db", "meter_window_ms", "target_peak_dbfs"})) {
        set_error(error, "unknown nested profile field");
        return false;
    }

    std::string mode;
    std::string format;
    std::uint32_t channels = 0;
    if (!string_value(*clock, "mode", mode) ||
        !number_value(*clock, "drift_ppm", result.clock.drift_ppm) ||
        !parse_clock(mode, result.clock.mode) ||
        !string_value(*config, "format", format) ||
        !parse_format(format, result.config.format) ||
        !unsigned_value(*config, "sample_rate_hz", 192000,
                        result.config.sample_rate_hz) ||
        !unsigned_value(*config, "channels", 32, channels) ||
        channels == 0 ||
        !unsigned_value(*config, "period_frames", 8192,
                        result.config.period_frames) ||
        !unsigned_value(*config, "buffer_periods", 16,
                        result.config.buffer_periods) ||
        !number_value(*level, "gain_db", result.level.gain_db) ||
        !number_value(*level, "target_peak_dbfs", result.level.target_peak_dbfs) ||
        !unsigned_value(*level, "meter_window_ms", 1000,
                        result.level.meter_window_ms)) {
        set_error(error, "profile configuration has missing or invalid values");
        return false;
    }
    result.config.channels = static_cast<std::uint8_t>(channels);

    const Json* tags = field(*object, "tags");
    const auto* array = tags == nullptr ? nullptr : std::get_if<Json::Array>(&tags->value);
    if (array == nullptr) {
        set_error(error, "tags must be an array");
        return false;
    }
    for (const Json& tag : *array) {
        const auto* value = std::get_if<std::string>(&tag.value);
        if (value == nullptr) {
            set_error(error, "each tag must be a string");
            return false;
        }
        result.tags.push_back(*value);
    }
    const Errors errors = validate_profile(result);
    if (!errors.empty()) {
        set_error(error, errors.front());
        return false;
    }
    profile = std::move(result);
    return true;
}

} // namespace

std::vector<std::string> validate_stream_config(const StreamConfig& config) {
    Errors errors;
    static constexpr std::uint32_t rates[] = {
        8000, 16000, 32000, 44100, 48000, 88200, 96000, 176400, 192000
    };
    if (std::find(std::begin(rates), std::end(rates), config.sample_rate_hz) ==
        std::end(rates)) {
        errors.emplace_back("unsupported sample rate");
    }
    if (config.channels == 0 || config.channels > 32) {
        errors.emplace_back("channels must be between 1 and 32");
    }
    if (format_name(config.format).empty()) {
        errors.emplace_back("invalid sample format");
    }
    if (config.period_frames < 16 || config.period_frames > 8192 ||
        (config.period_frames & (config.period_frames - 1U)) != 0) {
        errors.emplace_back("period frames must be a power of two from 16 to 8192");
    }
    if (config.buffer_periods < 2 || config.buffer_periods > 16) {
        errors.emplace_back("buffer periods must be between 2 and 16");
    }
    return errors;
}

std::vector<std::string> validate_level_config(const LevelConfig& config) {
    Errors errors;
    if (!std::isfinite(config.gain_db) ||
        config.gain_db < -60.0 || config.gain_db > 24.0) {
        errors.emplace_back("gain must be from -60 to 24 dB");
    }
    if (!std::isfinite(config.target_peak_dbfs) ||
        config.target_peak_dbfs < -60.0 || config.target_peak_dbfs > 0.0) {
        errors.emplace_back("target peak must be from -60 to 0 dBFS");
    }
    if (config.meter_window_ms < 10 || config.meter_window_ms > 1000) {
        errors.emplace_back("meter window must be from 10 to 1000 ms");
    }
    return errors;
}

std::vector<std::string> validate_clock_config(const ClockConfig& config) {
    Errors errors;
    if (clock_name(config.mode).empty()) {
        errors.emplace_back("invalid clock mode");
    }
    if (!std::isfinite(config.drift_ppm) ||
        config.drift_ppm < -500.0 || config.drift_ppm > 500.0) {
        errors.emplace_back("clock drift must be from -500 to 500 ppm");
    }
    return errors;
}

std::vector<std::string> validate_profile(const Profile& profile) {
    Errors errors;
    if (!valid_id_name(profile.id, profile.name) || profile.device_id.empty()) {
        errors.emplace_back("profile id, name, and device id must be non-empty");
    }
    const auto config_errors = validate_stream_config(profile.config);
    errors.insert(errors.end(), config_errors.begin(), config_errors.end());
    const auto level_errors = validate_level_config(profile.level);
    errors.insert(errors.end(), level_errors.begin(), level_errors.end());
    const auto clock_errors = validate_clock_config(profile.clock);
    errors.insert(errors.end(), clock_errors.begin(), clock_errors.end());
    std::set<std::string, std::less<>> tags;
    for (const auto& tag : profile.tags) {
        if (tag.empty()) errors.emplace_back("tags must be non-empty");
        if (!tags.insert(tag).second) errors.emplace_back("tags must be unique");
    }
    return errors;
}

bool ProfileRegistry::upsert_device(Device device, std::string* error) {
    if (!validate_device(device).empty()) {
        set_error(error, "device id and name must be non-empty");
        return false;
    }
    devices_.insert_or_assign(device.id, std::move(device));
    if (error != nullptr) error->clear();
    return true;
}

bool ProfileRegistry::upsert_profile(Profile profile, std::string* error) {
    const Errors errors = validate_profile(profile);
    if (!errors.empty()) {
        set_error(error, errors.front());
        return false;
    }
    if (find_device(profile.device_id) == nullptr) {
        set_error(error, "profile references an unknown device");
        return false;
    }
    profiles_.insert_or_assign(profile.id, std::move(profile));
    if (error != nullptr) error->clear();
    return true;
}

bool ProfileRegistry::remove_device(std::string_view id) {
    const bool referenced = std::any_of(
        profiles_.begin(), profiles_.end(),
        [id](const auto& item) { return item.second.device_id == id; });
    if (referenced) return false;
    return devices_.erase(std::string(id)) != 0;
}

bool ProfileRegistry::remove_profile(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0;
}

const Device* ProfileRegistry::find_device(std::string_view id) const {
    const auto found = devices_.find(id);
    return found == devices_.end() ? nullptr : &found->second;
}

const Profile* ProfileRegistry::find_profile(std::string_view id) const {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::vector<Device> ProfileRegistry::devices() const {
    std::vector<Device> result;
    for (const auto& [id, device] : devices_) {
        (void)id;
        result.push_back(device);
    }
    return result;
}

std::vector<Profile> ProfileRegistry::profiles() const {
    std::vector<Profile> result;
    for (const auto& [id, profile] : profiles_) {
        (void)id;
        result.push_back(profile);
    }
    return result;
}

std::vector<Profile> search_profiles(const ProfileRegistry& registry,
                                     const SearchOptions& options) {
    std::vector<Profile> result;
    for (const Profile& profile : registry.profiles()) {
        const Device* device = registry.find_device(profile.device_id);
        if (options.device_id && profile.device_id != *options.device_id) continue;
        if (options.sample_rate_hz &&
            profile.config.sample_rate_hz != *options.sample_rate_hz) continue;
        if (options.channels && profile.config.channels != *options.channels) continue;
        if (options.enabled_devices_only && (device == nullptr || !device->enabled)) {
            continue;
        }
        if (!std::all_of(options.required_tags.begin(), options.required_tags.end(),
                         [&profile](const std::string& tag) {
                             return has_tag_ci(profile, tag);
                         })) {
            continue;
        }
        if (!options.query.empty()) {
            bool match = contains_ci(profile.id, options.query) ||
                         contains_ci(profile.name, options.query) ||
                         contains_ci(profile.device_id, options.query);
            if (device != nullptr) match = match || contains_ci(device->name, options.query);
            for (const auto& tag : profile.tags) {
                match = match || contains_ci(tag, options.query);
            }
            if (!match) continue;
        }
        result.push_back(profile);
    }

    const auto compare = [&registry, &options](const Profile& a, const Profile& b) {
        int order = 0;
        switch (options.sort) {
        case ProfileSort::name: {
            const std::string left = folded(a.name);
            const std::string right = folded(b.name);
            order = left < right ? -1 : (left > right ? 1 : 0);
            break;
        }
        case ProfileSort::id:
            order = a.id < b.id ? -1 : (a.id > b.id ? 1 : 0);
            break;
        case ProfileSort::sample_rate:
            order = a.config.sample_rate_hz < b.config.sample_rate_hz
                        ? -1 : (a.config.sample_rate_hz > b.config.sample_rate_hz ? 1 : 0);
            break;
        case ProfileSort::channels:
            order = a.config.channels < b.config.channels
                        ? -1 : (a.config.channels > b.config.channels ? 1 : 0);
            break;
        case ProfileSort::device_name: {
            const Device* da = registry.find_device(a.device_id);
            const Device* db = registry.find_device(b.device_id);
            const std::string left = da == nullptr ? std::string{} : folded(da->name);
            const std::string right = db == nullptr ? std::string{} : folded(db->name);
            order = left < right ? -1 : (left > right ? 1 : 0);
            break;
        }
        }
        if (order == 0) return a.id < b.id;
        return options.descending ? order > 0 : order < 0;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

std::optional<Profile> select_fallback(
    const ProfileRegistry& registry, const FallbackPolicy& policy,
    const std::set<std::string, std::less<>>& available_device_ids) {
    const auto usable = [&registry, &available_device_ids](std::string_view id)
        -> std::optional<Profile> {
        const Profile* profile = registry.find_profile(id);
        if (profile == nullptr ||
            available_device_ids.find(profile->device_id) == available_device_ids.end()) {
            return std::nullopt;
        }
        const Device* device = registry.find_device(profile->device_id);
        if (device == nullptr || !device->enabled) return std::nullopt;
        return *profile;
    };
    for (const auto& id : policy.profile_ids) {
        if (auto profile = usable(id)) return profile;
    }
    return usable(policy.default_profile_id);
}

const std::vector<PresetTemplate>& preset_templates() {
    static const std::vector<PresetTemplate> presets{
        {"voice_mono", "Voice mono",
         {48000, 1, SampleFormat::s16le, 256, 4},
         {0.0, -3.0, 100}, {ClockMode::interface_clock, 0.0}},
        {"studio_stereo", "Studio stereo",
         {48000, 2, SampleFormat::f32le, 256, 4},
         {0.0, -1.0, 100}, {ClockMode::interface_clock, 0.0}},
        {"high_res_stereo", "High resolution stereo",
         {96000, 2, SampleFormat::s24le, 512, 4},
         {0.0, -1.0, 100}, {ClockMode::interface_clock, 0.0}}
    };
    return presets;
}

std::optional<Profile> profile_from_preset(std::string_view preset_id,
                                           std::string profile_id,
                                           std::string name,
                                           std::string device_id) {
    const auto& presets = preset_templates();
    const auto found = std::find_if(presets.begin(), presets.end(),
                                    [preset_id](const PresetTemplate& item) {
                                        return item.id == preset_id;
                                    });
    if (found == presets.end()) return std::nullopt;
    Profile profile;
    profile.id = std::move(profile_id);
    profile.name = std::move(name);
    profile.device_id = std::move(device_id);
    profile.config = found->config;
    profile.level = found->level;
    profile.clock = found->clock;
    return profile;
}

std::string encode_profile(const Profile& profile) {
    std::string out = "{\"clock\":{\"drift_ppm\":" + number(profile.clock.drift_ppm) +
        ",\"mode\":" + escape_json(clock_name(profile.clock.mode)) +
        "},\"config\":{\"buffer_periods\":" +
        std::to_string(profile.config.buffer_periods) +
        ",\"channels\":" + std::to_string(profile.config.channels) +
        ",\"format\":" + escape_json(format_name(profile.config.format)) +
        ",\"period_frames\":" + std::to_string(profile.config.period_frames) +
        ",\"sample_rate_hz\":" + std::to_string(profile.config.sample_rate_hz) +
        "},\"device_id\":" + escape_json(profile.device_id) +
        ",\"id\":" + escape_json(profile.id) +
        ",\"level\":{\"gain_db\":" + number(profile.level.gain_db) +
        ",\"meter_window_ms\":" + std::to_string(profile.level.meter_window_ms) +
        ",\"target_peak_dbfs\":" + number(profile.level.target_peak_dbfs) +
        "},\"name\":" + escape_json(profile.name) + ",\"tags\":[";
    for (std::size_t i = 0; i < profile.tags.size(); ++i) {
        if (i != 0) out.push_back(',');
        out += escape_json(profile.tags[i]);
    }
    out += "]}";
    return out;
}

bool decode_profile(std::string_view encoded, Profile& profile, std::string* error) {
    if (error != nullptr) error->clear();
    Json json;
    if (!JsonParser(encoded).parse(json, error)) return false;
    return parse_profile_json(json, profile, error);
}

std::string export_profiles(const ProfileRegistry& registry) {
    std::string out{"["};
    const auto items = registry.profiles();
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0) out.push_back(',');
        out += encode_profile(items[i]);
    }
    out.push_back(']');
    return out;
}

bool import_profiles(ProfileRegistry& registry, std::string_view encoded,
                     ImportMode mode, std::string* error) {
    if (error != nullptr) error->clear();
    Json json;
    if (!JsonParser(encoded).parse(json, error)) return false;
    const auto* array = std::get_if<Json::Array>(&json.value);
    if (array == nullptr) {
        set_error(error, "profile export must be an array");
        return false;
    }

    std::vector<Profile> incoming;
    std::set<std::string, std::less<>> ids;
    for (const Json& item : *array) {
        Profile profile;
        if (!parse_profile_json(item, profile, error)) return false;
        if (!ids.insert(profile.id).second) {
            set_error(error, "duplicate profile id in import");
            return false;
        }
        if (registry.find_device(profile.device_id) == nullptr) {
            set_error(error, "imported profile references an unknown device");
            return false;
        }
        incoming.push_back(std::move(profile));
    }

    ProfileRegistry candidate = registry;
    for (Profile& profile : incoming) {
        const Profile* old = candidate.find_profile(profile.id);
        if (old != nullptr && mode == ImportMode::keep_existing) continue;
        if (old != nullptr && mode == ImportMode::merge) {
            std::vector<std::string> merged_tags = old->tags;
            for (const auto& tag : profile.tags) {
                if (std::find(merged_tags.begin(), merged_tags.end(), tag) ==
                    merged_tags.end()) {
                    merged_tags.push_back(tag);
                }
            }
            profile.tags = std::move(merged_tags);
        }
        if (!candidate.upsert_profile(std::move(profile), error)) return false;
    }
    registry = std::move(candidate);
    return true;
}

} // namespace lumen::usbaudpi
