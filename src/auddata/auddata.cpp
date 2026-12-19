#include "lumen/auddata/auddata.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <limits>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::auddata {
namespace {

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
}

bool valid_text(std::string_view value, bool required) {
    if (required && value.empty()) {
        return false;
    }
    return value.find('\0') == std::string_view::npos;
}

bool validate_profile_impl(const AudioDeviceProfile& profile,
                           std::string* error) {
    if (!valid_text(profile.id, true) ||
        !valid_text(profile.name, true) ||
        !valid_text(profile.device_id, true)) {
        set_error(error, "profile id, name, and device id are required");
        return false;
    }
    if (profile.sample_rate_hz < 8000 ||
        profile.sample_rate_hz > 384000) {
        set_error(error, "sample rate must be between 8000 and 384000 Hz");
        return false;
    }
    if (profile.channels == 0 || profile.channels > 64) {
        set_error(error, "channel count must be between 1 and 64");
        return false;
    }
    if (profile.buffer_frames < 16 || profile.buffer_frames > 65536) {
        set_error(error, "buffer size must be between 16 and 65536 frames");
        return false;
    }
    if (!valid_text(profile.note, false)) {
        set_error(error, "profile note must contain no NUL");
        return false;
    }
    for (const auto& tag : profile.tags) {
        if (!valid_text(tag, true)) {
            set_error(error, "profile tags must be non-empty and contain no NUL");
            return false;
        }
    }
    switch (profile.sample_format) {
        case SampleFormat::pcm_s16:
        case SampleFormat::pcm_s24:
        case SampleFormat::pcm_s32:
        case SampleFormat::float_32:
            return true;
    }
    set_error(error, "unsupported sample format");
    return false;
}

std::string_view format_token(SampleFormat format) {
    switch (format) {
        case SampleFormat::pcm_s16:
            return "s16";
        case SampleFormat::pcm_s24:
            return "s24";
        case SampleFormat::pcm_s32:
            return "s32";
        case SampleFormat::float_32:
            return "f32";
    }
    return "invalid";
}

bool parse_format(std::string_view token, SampleFormat* format) {
    if (token == "s16") {
        *format = SampleFormat::pcm_s16;
    } else if (token == "s24") {
        *format = SampleFormat::pcm_s24;
    } else if (token == "s32") {
        *format = SampleFormat::pcm_s32;
    } else if (token == "f32") {
        *format = SampleFormat::float_32;
    } else {
        return false;
    }
    return true;
}

bool unescaped_byte(unsigned char value) {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9') ||
           value == '-' || value == '.' || value == '_' || value == '~';
}

std::string percent_encode(std::string_view value) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string encoded;
    for (unsigned char byte : value) {
        if (unescaped_byte(byte)) {
            encoded.push_back(static_cast<char>(byte));
        } else {
            encoded.push_back('%');
            encoded.push_back(digits[(byte >> 4U) & 0x0FU]);
            encoded.push_back(digits[byte & 0x0FU]);
        }
    }
    return encoded;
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

bool percent_decode(std::string_view encoded,
                    std::string* decoded,
                    std::string* error) {
    decoded->clear();
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        const unsigned char byte =
            static_cast<unsigned char>(encoded[index]);
        if (byte == '%') {
            if (index + 2 >= encoded.size()) {
                set_error(error, "incomplete percent escape");
                return false;
            }
            const int high = hex_value(encoded[index + 1]);
            const int low = hex_value(encoded[index + 2]);
            if (high < 0 || low < 0) {
                set_error(error, "invalid percent escape");
                return false;
            }
            decoded->push_back(
                static_cast<char>((high << 4) | low));
            index += 2;
        } else if (unescaped_byte(byte)) {
            decoded->push_back(static_cast<char>(byte));
        } else {
            set_error(error, "unescaped byte in encoded field");
            return false;
        }
    }
    return true;
}

void append_encoded_field(std::string* output, std::string_view value) {
    output->push_back('\t');
    *output += percent_encode(value);
}

template <typename UInt>
bool parse_unsigned(std::string_view value, UInt* result) {
    if (value.empty()) {
        return false;
    }
    UInt parsed{};
    const auto converted =
        std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (converted.ec != std::errc{} ||
        converted.ptr != value.data() + value.size()) {
        return false;
    }
    *result = parsed;
    return true;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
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

bool decode_profile_fields(const std::vector<std::string_view>& fields,
                           std::size_t offset,
                           AudioDeviceProfile* profile,
                           std::string* error) {
    if (offset > fields.size() || fields.size() - offset != 8 ||
        fields[offset] != "AP1") {
        set_error(error, "invalid AP1 profile record");
        return false;
    }

    AudioDeviceProfile parsed;
    if (!percent_decode(fields[offset + 1], &parsed.id, error) ||
        !percent_decode(fields[offset + 2], &parsed.name, error) ||
        !percent_decode(fields[offset + 3], &parsed.device_id, error)) {
        return false;
    }

    std::uint64_t sample_rate = 0;
    std::uint64_t channels = 0;
    std::uint64_t buffer_frames = 0;
    if (!parse_unsigned(fields[offset + 4], &sample_rate) ||
        !parse_unsigned(fields[offset + 5], &channels) ||
        !parse_unsigned(fields[offset + 6], &buffer_frames) ||
        sample_rate > std::numeric_limits<std::uint32_t>::max() ||
        channels > std::numeric_limits<std::uint16_t>::max() ||
        buffer_frames > std::numeric_limits<std::uint32_t>::max()) {
        set_error(error, "invalid numeric profile field");
        return false;
    }

    parsed.sample_rate_hz = static_cast<std::uint32_t>(sample_rate);
    parsed.channels = static_cast<std::uint16_t>(channels);
    parsed.buffer_frames = static_cast<std::uint32_t>(buffer_frames);
    if (!parse_format(fields[offset + 7], &parsed.sample_format)) {
        set_error(error, "invalid profile sample format");
        return false;
    }
    if (!validate_profile_impl(parsed, error)) {
        return false;
    }
    *profile = std::move(parsed);
    return true;
}

bool validate_preset_impl(const ProfilePreset& preset, std::string* error) {
    if (!valid_text(preset.note, false)) {
        set_error(error, "preset note must contain no NUL");
        return false;
    }
    if (!valid_text(preset.id, true) || !valid_text(preset.name, true)) {
        set_error(error, "preset id and name are required");
        return false;
    }
    return validate_profile_impl(preset.profile, error);
}

bool validate_capture_impl(const CaptureEntry& capture,
                           std::string* error) {
    if (!valid_text(capture.id, true) ||
        !valid_text(capture.title, true) ||
        !valid_text(capture.profile_id, true) ||
        !valid_text(capture.notes, false)) {
        set_error(error, "capture id, title, and profile id are required");
        return false;
    }
    for (const auto& tag : capture.tags) {
        if (!valid_text(tag, true)) {
            set_error(error, "capture tags must be non-empty and contain no NUL");
            return false;
        }
    }
    return true;
}

void normalize_tag_list(std::vector<std::string>* tags) {
    std::sort(tags->begin(), tags->end());
    tags->erase(std::unique(tags->begin(), tags->end()), tags->end());
}
void normalize_tags(CaptureEntry* capture) {
    normalize_tag_list(&capture->tags);
}
bool move_in_order(std::vector<std::string>& order, std::string_view id,
                   std::size_t new_index, std::string* error) {
    const auto at = std::find(order.begin(), order.end(), std::string(id));
    if (at == order.end()) { set_error(error, "entry not in registry order"); return false; }
    if (new_index >= order.size()) { set_error(error, "registry index out of range"); return false; }
    std::string value = *at;
    order.erase(at);
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(new_index),
                 std::move(value));
    clear_error(error);
    return true;
}
void erase_from_order(std::vector<std::string>& order, std::string_view id) {
    order.erase(std::remove(order.begin(), order.end(), std::string(id)),
                order.end());
}
std::string csv_escape(std::string_view value) {
    // Simple quoting only when needed.
    if (value.find_first_of(",\"\n") == std::string_view::npos) return std::string(value);
    std::string quoted = "\"";
    for (char ch : value) { if (ch == '"') quoted += "\"\""; else quoted.push_back(ch); }
    quoted.push_back('"');
    return quoted;
}
std::string join_tags(const std::vector<std::string>& tags, const char* sep) {
    std::string out;
    for (const auto& tag : tags) { if (!out.empty()) out += sep; out += tag; }
    return out;
}

std::string ascii_lower(std::string_view value) {
    std::string lowered;
    lowered.reserve(value.size());
    for (unsigned char byte : value) {
        if (byte >= 'A' && byte <= 'Z') {
            byte = static_cast<unsigned char>(byte + ('a' - 'A'));
        }
        lowered.push_back(static_cast<char>(byte));
    }
    return lowered;
}

bool contains_case_insensitive(std::string_view value,
                               std::string_view needle) {
    return ascii_lower(value).find(ascii_lower(needle)) != std::string::npos;
}

bool next_line(std::string_view text,
               std::size_t* cursor,
               std::string_view* line) {
    if (*cursor >= text.size()) {
        return false;
    }
    const std::size_t end = text.find('\n', *cursor);
    if (end == std::string_view::npos) {
        *line = text.substr(*cursor);
        *cursor = text.size();
    } else {
        *line = text.substr(*cursor, end - *cursor);
        *cursor = end + 1;
    }
    if (!line->empty() && line->back() == '\r') {
        line->remove_suffix(1);
    }
    return true;
}

int compare_text(std::string_view left, std::string_view right) {
    const std::string left_lower = ascii_lower(left);
    const std::string right_lower = ascii_lower(right);
    if (left_lower < right_lower) {
        return -1;
    }
    if (left_lower > right_lower) {
        return 1;
    }
    if (left < right) {
        return -1;
    }
    if (left > right) {
        return 1;
    }
    return 0;
}

}  // namespace

bool validate_profile(const AudioDeviceProfile& profile, std::string* error) {
    clear_error(error);
    return validate_profile_impl(profile, error);
}

std::string encode_profile(const AudioDeviceProfile& profile) {
    std::string encoded{"AP1"};
    append_encoded_field(&encoded, profile.id);
    append_encoded_field(&encoded, profile.name);
    append_encoded_field(&encoded, profile.device_id);
    encoded.push_back('\t');
    encoded += std::to_string(profile.sample_rate_hz);
    encoded.push_back('\t');
    encoded += std::to_string(profile.channels);
    encoded.push_back('\t');
    encoded += std::to_string(profile.buffer_frames);
    encoded.push_back('\t');
    encoded += format_token(profile.sample_format);
    return encoded;
}

std::optional<AudioDeviceProfile> decode_profile(std::string_view encoded,
                                                 std::string* error) {
    clear_error(error);
    const auto fields = split_tabs(encoded);
    AudioDeviceProfile profile;
    if (!decode_profile_fields(fields, 0, &profile, error)) {
        return std::nullopt;
    }
    return profile;
}

bool AudioDeviceProfileRegistry::add(AudioDeviceProfile profile,
                                     std::string* error) {
    clear_error(error);
    if (!validate_profile_impl(profile, error)) {
        return false;
    }
    if (profiles_.find(profile.id) != profiles_.end()) {
        set_error(error, "profile already exists");
        return false;
    }
    normalize_tag_list(&profile.tags);
    const std::string key = profile.id;
    profiles_.emplace(key, std::move(profile));
    return true;
}

bool AudioDeviceProfileRegistry::update(AudioDeviceProfile profile,
                                        std::string* error) {
    clear_error(error);
    if (!validate_profile_impl(profile, error)) {
        return false;
    }
    const auto found = profiles_.find(profile.id);
    if (found == profiles_.end()) {
        set_error(error, "profile does not exist");
        return false;
    }
    normalize_tag_list(&profile.tags);
    if (found->second.locked && !(found->second == profile)) {
        set_error(error, "profile is locked");
        return false;
    }
    found->second = std::move(profile);
    return true;
}

bool AudioDeviceProfileRegistry::erase(std::string_view id,
                                       std::string* error) {
    clear_error(error);
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) {
        set_error(error, "profile does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "profile is locked");
        return false;
    }
    profiles_.erase(std::string{id});
    return true;
}

const AudioDeviceProfile* AudioDeviceProfileRegistry::find(
    std::string_view id) const {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}
AudioDeviceProfile* AudioDeviceProfileRegistry::find_mutable(
    std::string_view id) {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::vector<AudioDeviceProfile> AudioDeviceProfileRegistry::all() const {
    std::vector<AudioDeviceProfile> result;
    result.reserve(profiles_.size());
    for (const auto& item : profiles_) {
        result.push_back(item.second);
    }
    return result;
}

bool Library::add_profile(AudioDeviceProfile profile, std::string* error) {
    const std::string id = profile.id;
    if (!profiles_.add(std::move(profile), error)) return false;
    order_.push_back(id);
    return true;
}

bool Library::update_profile(AudioDeviceProfile profile, std::string* error) {
    return profiles_.update(std::move(profile), error);
}

bool Library::remove_profile(std::string_view id, std::string* error) {
    clear_error(error);
    const std::string key{id};
    for (const auto& item : captures_) {
        if (item.second.profile_id == key) {
            set_error(error, "profile is used by a capture");
            return false;
        }
    }
    if (!profiles_.erase(id, error)) return false;
    erase_from_order(order_, id);
    return true;
}

const AudioDeviceProfileRegistry& Library::profiles() const {
    return profiles_;
}

bool Library::add_preset(ProfilePreset preset, std::string* error) {
    clear_error(error);
    if (!validate_preset_impl(preset, error)) {
        return false;
    }
    if (presets_.find(preset.id) != presets_.end()) {
        set_error(error, "preset already exists");
        return false;
    }
    normalize_tag_list(&preset.profile.tags);
    const std::string key = preset.id;
    presets_.emplace(key, std::move(preset));
    preset_order_.push_back(key);
    return true;
}

bool Library::update_preset(ProfilePreset preset, std::string* error) {
    clear_error(error);
    if (!validate_preset_impl(preset, error)) {
        return false;
    }
    const auto found = presets_.find(preset.id);
    if (found == presets_.end()) {
        set_error(error, "preset does not exist");
        return false;
    }
    normalize_tag_list(&preset.profile.tags);
    if (found->second.locked && !(found->second == preset)) {
        set_error(error, "preset is locked");
        return false;
    }
    found->second = std::move(preset);
    return true;
}

bool Library::remove_preset(std::string_view id, std::string* error) {
    clear_error(error);
    const auto found = presets_.find(id);
    if (found == presets_.end()) {
        set_error(error, "preset does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "preset is locked");
        return false;
    }
    presets_.erase(std::string{id});
    erase_from_order(preset_order_, id);
    return true;
}

const ProfilePreset* Library::find_preset(std::string_view id) const {
    const auto found = presets_.find(id);
    return found == presets_.end() ? nullptr : &found->second;
}

std::vector<ProfilePreset> Library::presets() const {
    std::vector<ProfilePreset> result;
    result.reserve(presets_.size());
    for (const auto& id : preset_order_) {
        const auto found = presets_.find(id);
        if (found != presets_.end()) result.push_back(found->second);
    }
    return result;
}

bool Library::apply_preset(std::string_view preset_id,
                           std::string profile_id,
                           std::string profile_name,
                           std::string device_id,
                           std::string* error) {
    clear_error(error);
    const auto found = presets_.find(preset_id);
    if (found == presets_.end()) {
        set_error(error, "preset does not exist");
        return false;
    }
    AudioDeviceProfile profile = found->second.profile;
    profile.id = std::move(profile_id);
    profile.name = std::move(profile_name);
    profile.device_id = std::move(device_id);
    profile.locked = false;
    profile.favorite = found->second.favorite;
    return add_profile(std::move(profile), error);
}

bool Library::add_capture(CaptureEntry capture, std::string* error) {
    clear_error(error);
    if (!validate_capture_impl(capture, error)) {
        return false;
    }
    if (profiles_.find(capture.profile_id) == nullptr) {
        set_error(error, "capture profile does not exist");
        return false;
    }
    if (captures_.find(capture.id) != captures_.end()) {
        set_error(error, "capture already exists");
        return false;
    }
    normalize_tags(&capture);
    const std::string key = capture.id;
    captures_.emplace(key, std::move(capture));
    capture_order_.push_back(key);
    return true;
}

bool Library::update_capture(CaptureEntry capture, std::string* error) {
    clear_error(error);
    if (!validate_capture_impl(capture, error)) {
        return false;
    }
    const auto found = captures_.find(capture.id);
    if (found == captures_.end()) {
        set_error(error, "capture does not exist");
        return false;
    }
    if (profiles_.find(capture.profile_id) == nullptr) {
        set_error(error, "capture profile does not exist");
        return false;
    }
    normalize_tags(&capture);
    if (found->second.locked && !(found->second == capture)) {
        set_error(error, "capture is locked");
        return false;
    }
    found->second = std::move(capture);
    return true;
}

bool Library::remove_capture(std::string_view id, std::string* error) {
    clear_error(error);
    const auto found = captures_.find(id);
    if (found == captures_.end()) {
        set_error(error, "capture does not exist");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "capture is locked");
        return false;
    }
    captures_.erase(std::string{id});
    erase_from_order(capture_order_, id);
    return true;
}

const CaptureEntry* Library::find_capture(std::string_view id) const {
    const auto found = captures_.find(id);
    return found == captures_.end() ? nullptr : &found->second;
}

std::vector<CaptureEntry> Library::captures() const {
    std::vector<CaptureEntry> result;
    result.reserve(captures_.size());
    for (const auto& id : capture_order_) {
        const auto found = captures_.find(id);
        if (found != captures_.end()) result.push_back(found->second);
    }
    return result;
}

std::vector<CaptureEntry> Library::search(const CaptureQuery& query) const {
    std::vector<CaptureEntry> result;
    if (query.min_duration_ms.has_value() &&
        query.max_duration_ms.has_value() &&
        *query.min_duration_ms > *query.max_duration_ms) {
        return result;
    }

    for (const auto& item : captures_) {
        const CaptureEntry& capture = item.second;
        if (query.profile_id.has_value() &&
            capture.profile_id != *query.profile_id) {
            continue;
        }
        if (query.min_duration_ms.has_value() &&
            capture.duration_ms < *query.min_duration_ms) {
            continue;
        }
        if (query.max_duration_ms.has_value() &&
            capture.duration_ms > *query.max_duration_ms) {
            continue;
        }

        bool has_all_tags = true;
        for (const auto& required : query.required_tags) {
            if (std::find(capture.tags.begin(), capture.tags.end(), required) ==
                capture.tags.end()) {
                has_all_tags = false;
                break;
            }
        }
        if (!has_all_tags) {
            continue;
        }
        if (query.favorites_only && !capture.favorite) continue;
        if (query.locked_only && !capture.locked) continue;
        if (!query.tags_any.empty()) {
            bool any = false;
            for (const auto& wanted : query.tags_any)
                if (std::find(capture.tags.begin(), capture.tags.end(),
                              wanted) != capture.tags.end()) any = true;
            if (!any) continue;
        }

        if (!query.text.empty()) {
            const AudioDeviceProfile* profile =
                profiles_.find(capture.profile_id);
            bool text_matches =
                contains_case_insensitive(capture.id, query.text) ||
                contains_case_insensitive(capture.title, query.text) ||
                contains_case_insensitive(capture.profile_id, query.text) ||
                contains_case_insensitive(capture.notes, query.text);
            for (const auto& tag : capture.tags) {
                text_matches =
                    text_matches ||
                    contains_case_insensitive(tag, query.text);
            }
            if (profile != nullptr) {
                text_matches =
                    text_matches ||
                    contains_case_insensitive(profile->name, query.text) ||
                    contains_case_insensitive(profile->device_id, query.text);
            }
            if (!text_matches) {
                continue;
            }
        }
        result.push_back(capture);
    }

    std::map<std::string, std::size_t> registry_index;
    for (std::size_t i = 0; i < capture_order_.size(); ++i)
        registry_index[capture_order_[i]] = i;
    const auto compare = [&query, &registry_index](
                             const CaptureEntry& left,
                             const CaptureEntry& right) {
        int order = 0;
        switch (query.sort_by) {
            case CaptureSort::id:
                break;
            case CaptureSort::title:
                order = compare_text(left.title, right.title);
                break;
            case CaptureSort::duration_ms:
                if (left.duration_ms < right.duration_ms) {
                    order = -1;
                } else if (left.duration_ms > right.duration_ms) {
                    order = 1;
                }
                break;
            case CaptureSort::profile_id:
                if (left.profile_id < right.profile_id) {
                    order = -1;
                } else if (left.profile_id > right.profile_id) {
                    order = 1;
                }
                break;
            case CaptureSort::registry: {
                const auto li = registry_index.count(left.id)
                    ? registry_index.at(left.id) : registry_index.size();
                const auto ri = registry_index.count(right.id)
                    ? registry_index.at(right.id) : registry_index.size();
                if (li < ri) order = -1;
                else if (li > ri) order = 1;
                break;
            }
            case CaptureSort::favorite:
                if (left.favorite != right.favorite)
                    order = left.favorite ? -1 : 1;
                break;
        }
        if (order == 0) {
            if (left.id < right.id) {
                order = -1;
            } else if (left.id > right.id) {
                order = 1;
            }
        }
        return query.descending ? order > 0 : order < 0;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

std::string Library::export_text() const {
    std::string output{"LUMEN_AUDDATA\t1\n"};
    for (const auto& item : profile_list()) {
        output += "P\t";
        output += encode_profile(item);
        output.push_back('\n');
    }
    for (const auto& item : presets()) {
        output += "T";
        append_encoded_field(&output, item.id);
        append_encoded_field(&output, item.name);
        output.push_back('\t');
        output += encode_profile(item.profile);
        output.push_back('\n');
    }
    for (const auto& capture_entry : captures()) {
        const CaptureEntry& capture = capture_entry;
        output += "C";
        append_encoded_field(&output, capture.id);
        append_encoded_field(&output, capture.title);
        append_encoded_field(&output, capture.profile_id);
        output.push_back('\t');
        output += std::to_string(capture.duration_ms);
        append_encoded_field(&output, capture.notes);
        output.push_back('\t');
        output += std::to_string(capture.tags.size());
        for (const auto& tag : capture.tags) {
            append_encoded_field(&output, tag);
        }
        output.push_back('\n');
    }
    return output;
}

std::optional<Library> Library::import_text(std::string_view text,
                                           std::string* error) {
    clear_error(error);
    std::size_t cursor = 0;
    std::string_view line;
    if (!next_line(text, &cursor, &line) ||
        line != "LUMEN_AUDDATA\t1") {
        set_error(error, "missing LUMEN_AUDDATA version 1 header");
        return std::nullopt;
    }

    std::vector<AudioDeviceProfile> profile_rows;
    std::vector<ProfilePreset> preset_rows;
    std::vector<CaptureEntry> capture_rows;

    while (next_line(text, &cursor, &line)) {
        if (line.empty()) {
            set_error(error, "empty records are not allowed");
            return std::nullopt;
        }
        const auto fields = split_tabs(line);
        if (fields[0] == "P") {
            AudioDeviceProfile profile;
            if (!decode_profile_fields(fields, 1, &profile, error)) {
                return std::nullopt;
            }
            profile_rows.push_back(std::move(profile));
        } else if (fields[0] == "T") {
            if (fields.size() != 11) {
                set_error(error, "invalid preset record field count");
                return std::nullopt;
            }
            ProfilePreset preset;
            if (!percent_decode(fields[1], &preset.id, error) ||
                !percent_decode(fields[2], &preset.name, error) ||
                !decode_profile_fields(fields, 3, &preset.profile, error) ||
                !validate_preset_impl(preset, error)) {
                return std::nullopt;
            }
            preset_rows.push_back(std::move(preset));
        } else if (fields[0] == "C") {
            if (fields.size() < 7) {
                set_error(error, "invalid capture record field count");
                return std::nullopt;
            }
            std::size_t tag_count = 0;
            if (!parse_unsigned(fields[6], &tag_count) ||
                fields.size() - 7 != tag_count) {
                set_error(error, "invalid capture tag count");
                return std::nullopt;
            }

            CaptureEntry capture;
            if (!percent_decode(fields[1], &capture.id, error) ||
                !percent_decode(fields[2], &capture.title, error) ||
                !percent_decode(fields[3], &capture.profile_id, error) ||
                !parse_unsigned(fields[4], &capture.duration_ms) ||
                !percent_decode(fields[5], &capture.notes, error)) {
                if (error != nullptr && error->empty()) {
                    set_error(error, "invalid capture field");
                }
                return std::nullopt;
            }
            for (std::size_t index = 7; index < fields.size(); ++index) {
                std::string tag;
                if (!percent_decode(fields[index], &tag, error)) {
                    return std::nullopt;
                }
                capture.tags.push_back(std::move(tag));
            }
            if (!validate_capture_impl(capture, error)) {
                return std::nullopt;
            }
            capture_rows.push_back(std::move(capture));
        } else {
            set_error(error, "unknown audio data record type");
            return std::nullopt;
        }
    }

    Library library;
    for (auto& profile : profile_rows) {
        if (!library.add_profile(std::move(profile), error)) {
            return std::nullopt;
        }
    }
    for (auto& preset : preset_rows) {
        if (!library.add_preset(std::move(preset), error)) {
            return std::nullopt;
        }
    }
    for (auto& capture : capture_rows) {
        if (!library.add_capture(std::move(capture), error)) {
            return std::nullopt;
        }
    }
    clear_error(error);
    return library;
}


// ---- Depth (S21.91) -------------------------------------------------
std::vector<AudioDeviceProfile> Library::profile_list() const {
    std::vector<AudioDeviceProfile> result;
    result.reserve(order_.size());
    for (const auto& id : order_) {
        const auto* found = profiles_.find(id);
        if (found != nullptr) result.push_back(*found);
    }
    return result;
}
std::vector<std::string> Library::registry_order() const { return order_; }
std::vector<std::string> Library::preset_order() const {
    return preset_order_;
}
std::vector<std::string> Library::capture_order() const {
    return capture_order_;
}

std::vector<AudioDeviceProfile> Library::search_profiles(
        const ProfileFilter& filter, ProfileSort sort_by,
        bool descending) const {
    std::vector<AudioDeviceProfile> result;
    if (filter.min_rate_hz && filter.max_rate_hz &&
        *filter.min_rate_hz > *filter.max_rate_hz) return result;
    for (const auto& profile : profile_list()) {
        if (filter.tag && std::find(profile.tags.begin(),
                profile.tags.end(), *filter.tag) == profile.tags.end())
            continue;
        if (!filter.tags_any.empty()) {
            bool any = false;
            for (const auto& wanted : filter.tags_any)
                if (std::find(profile.tags.begin(), profile.tags.end(),
                              wanted) != profile.tags.end()) any = true;
            if (!any) continue;
        }
        if (filter.min_rate_hz &&
            profile.sample_rate_hz < *filter.min_rate_hz) continue;
        if (filter.max_rate_hz &&
            profile.sample_rate_hz > *filter.max_rate_hz) continue;
        if (filter.min_channels &&
            profile.channels < *filter.min_channels) continue;
        if (filter.favorites_only && !profile.favorite) continue;
        if (filter.locked_only && !profile.locked) continue;
        if (!filter.text.empty()) {
            bool matches =
                contains_case_insensitive(profile.id, filter.text) ||
                contains_case_insensitive(profile.name, filter.text) ||
                contains_case_insensitive(profile.device_id, filter.text) ||
                contains_case_insensitive(profile.note, filter.text);
            for (const auto& tag : profile.tags)
                matches = matches ||
                    contains_case_insensitive(tag, filter.text);
            if (!matches) continue;
        }
        result.push_back(profile);
    }
    std::map<std::string, std::size_t> index;
    for (std::size_t i = 0; i < order_.size(); ++i) index[order_[i]] = i;
    std::sort(result.begin(), result.end(),
        [&](const AudioDeviceProfile& a, const AudioDeviceProfile& b) {
            int order = 0;
            switch (sort_by) {
                case ProfileSort::id: break;
                case ProfileSort::name:
                    order = compare_text(a.name, b.name); break;
                case ProfileSort::rate:
                    order = a.sample_rate_hz < b.sample_rate_hz ? -1
                          : a.sample_rate_hz > b.sample_rate_hz ? 1 : 0;
                    break;
                case ProfileSort::channels:
                    order = a.channels < b.channels ? -1
                          : a.channels > b.channels ? 1 : 0; break;
                case ProfileSort::buffer:
                    order = a.buffer_frames < b.buffer_frames ? -1
                          : a.buffer_frames > b.buffer_frames ? 1 : 0;
                    break;
                case ProfileSort::registry: {
                    const auto ai = index.count(a.id) ? index.at(a.id)
                                                      : index.size();
                    const auto bi = index.count(b.id) ? index.at(b.id)
                                                      : index.size();
                    order = ai < bi ? -1 : ai > bi ? 1 : 0; break;
                }
                case ProfileSort::favorite:
                    if (a.favorite != b.favorite)
                        order = a.favorite ? -1 : 1;
                    break;
            }
            if (order == 0)
                order = a.id < b.id ? -1 : a.id > b.id ? 1 : 0;
            return descending ? order > 0 : order < 0;
        });
    return result;
}

bool Library::set_locked(std::string_view id, bool value,
                         std::string* error) {
    clear_error(error);
    auto* found = profiles_.find_mutable(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    found->locked = value;
    return true;
}
bool Library::set_favorite(std::string_view id, bool value,
                           std::string* error) {
    clear_error(error);
    auto* found = profiles_.find_mutable(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    if (found->locked) { set_error(error, "profile is locked"); return false; }
    found->favorite = value;
    return true;
}
bool Library::set_note(std::string_view id, std::string note,
                       std::string* error) {
    clear_error(error);
    auto* found = profiles_.find_mutable(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    if (found->locked) { set_error(error, "profile is locked"); return false; }
    if (!valid_text(note, false)) {
        set_error(error, "profile note must contain no NUL"); return false;
    }
    found->note = std::move(note);
    return true;
}
bool Library::set_tags(std::string_view id,
                       std::vector<std::string> tags, std::string* error) {
    clear_error(error);
    auto* found = profiles_.find_mutable(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    if (found->locked) { set_error(error, "profile is locked"); return false; }
    AudioDeviceProfile candidate = *found;
    candidate.tags = std::move(tags);
    if (!validate_profile_impl(candidate, error)) return false;
    normalize_tag_list(&candidate.tags);
    *found = std::move(candidate);
    return true;
}
bool Library::move_profile(std::string_view id, std::size_t new_index,
                           std::string* error) {
    clear_error(error);
    const auto* found = profiles_.find(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    if (found->locked) { set_error(error, "profile is locked"); return false; }
    return move_in_order(order_, id, new_index, error);
}
bool Library::rename_profile(std::string_view id, std::string new_id,
                             std::string* error) {
    clear_error(error);
    auto* found = profiles_.find_mutable(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    if (found->locked) { set_error(error, "profile is locked"); return false; }
    if (!valid_text(new_id, true)) {
        set_error(error, "profile id must not be empty"); return false;
    }
    if (new_id != id && profiles_.find(new_id) != nullptr) {
        set_error(error, "profile id already exists"); return false;
    }
    AudioDeviceProfile moved = *found;
    moved.id = new_id;
    profiles_.profiles_.erase(std::string(id));
    profiles_.profiles_.emplace(new_id, std::move(moved));
    for (auto& entry : order_) if (entry == id) entry = new_id;
    for (auto& item : captures_)
        if (item.second.profile_id == id) item.second.profile_id = new_id;
    return true;
}
bool Library::duplicate_profile(std::string_view id, std::string new_id,
                                std::string* error) {
    clear_error(error);
    const auto* found = profiles_.find(id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    if (found->locked) { set_error(error, "profile is locked"); return false; }
    if (!valid_text(new_id, true) || profiles_.find(new_id) != nullptr) {
        set_error(error, "duplicate profile id must be new and non-empty");
        return false;
    }
    AudioDeviceProfile copy = *found;
    copy.id = new_id;
    copy.locked = false;  // copy is editable
    if (!validate_profile_impl(copy, error)) return false;
    const auto at = std::find(order_.begin(), order_.end(), std::string(id));
    order_.insert(at + 1, new_id);
    profiles_.profiles_.emplace(new_id, std::move(copy));
    return true;
}
bool Library::set_preset_locked(std::string_view id, bool value,
                                std::string* error) {
    clear_error(error);
    auto found = presets_.find(id);
    if (found == presets_.end()) { set_error(error, "preset not found"); return false; }
    found->second.locked = value;
    return true;
}
bool Library::set_preset_favorite(std::string_view id, bool value,
                                  std::string* error) {
    clear_error(error);
    auto found = presets_.find(id);
    if (found == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (found->second.locked) { set_error(error, "preset is locked"); return false; }
    found->second.favorite = value;
    return true;
}
bool Library::set_preset_note(std::string_view id, std::string note,
                              std::string* error) {
    clear_error(error);
    auto found = presets_.find(id);
    if (found == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (found->second.locked) { set_error(error, "preset is locked"); return false; }
    if (!valid_text(note, false)) {
        set_error(error, "preset note must contain no NUL"); return false;
    }
    found->second.note = std::move(note);
    return true;
}
bool Library::move_preset(std::string_view id, std::size_t new_index,
                          std::string* error) {
    clear_error(error);
    const auto* found = find_preset(id);
    if (found == nullptr) { set_error(error, "preset not found"); return false; }
    if (found->locked) { set_error(error, "preset is locked"); return false; }
    return move_in_order(preset_order_, id, new_index, error);
}
bool Library::rename_preset(std::string_view id, std::string new_name,
                            std::string* error) {
    clear_error(error);
    auto found = presets_.find(id);
    if (found == presets_.end()) { set_error(error, "preset not found"); return false; }
    if (found->second.locked) { set_error(error, "preset is locked"); return false; }
    if (!valid_text(new_name, true)) {
        set_error(error, "preset name must not be empty"); return false;
    }
    found->second.name = std::move(new_name);
    return true;
}
bool Library::duplicate_preset(std::string_view id, std::string new_id,
                               std::string* error) {
    clear_error(error);
    const auto* found = find_preset(id);
    if (found == nullptr) { set_error(error, "preset not found"); return false; }
    if (found->locked) { set_error(error, "preset is locked"); return false; }
    if (!valid_text(new_id, true) || find_preset(new_id) != nullptr) {
        set_error(error, "duplicate preset id must be new and non-empty");
        return false;
    }
    ProfilePreset copy = *found;
    copy.id = new_id;
    copy.locked = false;
    const auto at = std::find(preset_order_.begin(), preset_order_.end(),
                              std::string(id));
    preset_order_.insert(at + 1, new_id);
    presets_.emplace(new_id, std::move(copy));
    return true;
}
bool Library::add_preset_from_profile(std::string preset_id,
                                      std::string name,
                                      std::string_view profile_id,
                                      std::string* error) {
    clear_error(error);
    const auto* found = profiles_.find(profile_id);
    if (found == nullptr) { set_error(error, "profile not found"); return false; }
    ProfilePreset preset;
    preset.id = std::move(preset_id);
    preset.name = std::move(name);
    preset.profile = *found;
    preset.profile.locked = false;
    preset.favorite = found->favorite;
    preset.note = found->note;
    return add_preset(std::move(preset), error);
}
bool Library::set_capture_locked(std::string_view id, bool value,
                                 std::string* error) {
    clear_error(error);
    auto found = captures_.find(id);
    if (found == captures_.end()) { set_error(error, "capture not found"); return false; }
    found->second.locked = value;
    return true;
}
bool Library::set_capture_favorite(std::string_view id, bool value,
                                   std::string* error) {
    clear_error(error);
    auto found = captures_.find(id);
    if (found == captures_.end()) { set_error(error, "capture not found"); return false; }
    if (found->second.locked) { set_error(error, "capture is locked"); return false; }
    found->second.favorite = value;
    return true;
}
bool Library::move_capture(std::string_view id, std::size_t new_index,
                           std::string* error) {
    clear_error(error);
    const auto* found = find_capture(id);
    if (found == nullptr) { set_error(error, "capture not found"); return false; }
    if (found->locked) { set_error(error, "capture is locked"); return false; }
    return move_in_order(capture_order_, id, new_index, error);
}
bool Library::rename_capture(std::string_view id, std::string new_id,
                             std::string* error) {
    clear_error(error);
    auto found = captures_.find(id);
    if (found == captures_.end()) { set_error(error, "capture not found"); return false; }
    if (found->second.locked) { set_error(error, "capture is locked"); return false; }
    if (!valid_text(new_id, true) ||
        (new_id != id && find_capture(new_id) != nullptr)) {
        set_error(error, "capture id must be new and non-empty"); return false;
    }
    CaptureEntry moved = found->second;
    moved.id = new_id;
    captures_.erase(found);
    captures_.emplace(new_id, std::move(moved));
    for (auto& entry : capture_order_) if (entry == id) entry = new_id;
    return true;
}
bool Library::duplicate_capture(std::string_view id, std::string new_id,
                                std::string* error) {
    clear_error(error);
    const auto* found = find_capture(id);
    if (found == nullptr) { set_error(error, "capture not found"); return false; }
    if (found->locked) { set_error(error, "capture is locked"); return false; }
    if (!valid_text(new_id, true) || find_capture(new_id) != nullptr) {
        set_error(error, "duplicate capture id must be new and non-empty");
        return false;
    }
    CaptureEntry copy = *found;
    copy.id = new_id;
    copy.locked = false;
    const auto at = std::find(capture_order_.begin(), capture_order_.end(),
                              std::string(id));
    capture_order_.insert(at + 1, new_id);
    captures_.emplace(new_id, std::move(copy));
    return true;
}

BatchResult Library::batch_profiles(const std::vector<std::string>& ids,
                                    std::string_view op,
                                    std::string_view value_text,
                                    int value_int, std::string* error) {
    BatchResult result;
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-name" || op == "favorite" ||
        op == "lock" || op == "shift-buffer-frames" ||
        op == "set-buffer-frames";
    if (!known) { set_error(error, "unknown batch op"); return result; }
    if ((op == "add-tag" || op == "remove-tag" ||
         op == "prefix-name") && value_text.empty()) {
        set_error(error, "batch value must not be empty"); return result;
    }
    if (op == "set-buffer-frames" &&
        (value_int < 16 || value_int > 65536)) {
        set_error(error, "buffer size must be between 16 and 65536 frames");
        return result;
    }
    result.valid = true;
    std::set<std::string> seen;
    for (const auto& id : ids) {
        if (!seen.insert(id).second) { ++result.skipped; continue; }
        auto* profile = profiles_.find_mutable(id);
        if (profile == nullptr) { ++result.missing; continue; }
        if (op == "lock") {
            if (profile->locked) { ++result.skipped; continue; }
            profile->locked = true; ++result.changed; continue;
        }
        if (profile->locked) { ++result.locked; continue; }
        if (op == "delete") {
            bool used = false;
            for (const auto& item : captures_)
                if (item.second.profile_id == id) used = true;
            if (used) { ++result.skipped; continue; }
            profiles_.profiles_.erase(id);
            erase_from_order(order_, id);
            ++result.changed;
        } else if (op == "add-tag") {
            if (std::find(profile->tags.begin(), profile->tags.end(),
                          value_text) != profile->tags.end()) {
                ++result.skipped;
            } else {
                profile->tags.emplace_back(value_text);
                normalize_tag_list(&profile->tags);
                ++result.changed;
            }
        } else if (op == "remove-tag") {
            const auto at = std::find(profile->tags.begin(),
                                      profile->tags.end(), value_text);
            if (at == profile->tags.end()) ++result.skipped;
            else { profile->tags.erase(at); ++result.changed; }
        } else if (op == "prefix-name") {
            profile->name = std::string(value_text) + profile->name;
            ++result.changed;
        } else if (op == "favorite") {
            if (profile->favorite) ++result.skipped;
            else { profile->favorite = true; ++result.changed; }
        } else if (op == "shift-buffer-frames" ||
                   op == "set-buffer-frames") {
            const long long next = op == "set-buffer-frames"
                ? value_int
                : static_cast<long long>(profile->buffer_frames) + value_int;
            if (next < 16 || next > 65536 ||
                next == static_cast<long long>(profile->buffer_frames)) {
                ++result.skipped; continue;
            }
            profile->buffer_frames = static_cast<std::uint32_t>(next);
            ++result.changed;
        }
    }
    clear_error(error);
    return result;
}

AudStats Library::stats() const {
    AudStats out;
    out.profiles = profiles_.size();
    out.presets = presets_.size();
    out.captures = captures_.size();
    std::map<std::string, std::size_t> name_device;
    std::set<std::string> used_profiles;
    for (const auto& capture : captures())
        used_profiles.insert(capture.profile_id);
    for (const auto& profile : profile_list())
        name_device[ascii_lower(profile.name) + "|" +
                    ascii_lower(profile.device_id)]++;
    for (const auto& profile : profile_list()) {
        if (profile.locked) ++out.locked;
        if (profile.favorite) ++out.favorites;
        if (profile.tags.empty())
            out.diagnostics.push_back(profile.id + ": untagged");
        if (!used_profiles.count(profile.id))
            out.diagnostics.push_back(profile.id + ": no-capture");
        if (name_device[ascii_lower(profile.name) + "|" +
                        ascii_lower(profile.device_id)] > 1)
            out.diagnostics.push_back(profile.id +
                                      ": duplicate-name-device");
        if (profile.buffer_frames > 4096)
            out.diagnostics.push_back(profile.id + ": high-buffer");
        if (profile.sample_rate_hz < 44100)
            out.diagnostics.push_back(profile.id + ": low-sample-rate");
    }
    for (const auto& preset : presets()) {
        if (preset.locked) ++out.locked;
        if (preset.favorite) ++out.favorites;
        if (preset.profile.tags.empty())
            out.diagnostics.push_back(preset.id + ": preset-untagged");
    }
    for (const auto& capture : captures()) {
        if (capture.locked) ++out.locked;
        if (capture.favorite) ++out.favorites;
        if (capture.duration_ms == 0)
            out.diagnostics.push_back(capture.id + ": zero-duration");
        if (capture.tags.empty())
            out.diagnostics.push_back(capture.id + ": capture-untagged");
    }
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t Library::favorite_tag_hits(
        const std::vector<std::string>& tags) const {
    std::size_t hits = 0;
    for (const auto& profile : profile_list()) {
        if (!profile.favorite) continue;
        for (const auto& tag : tags)
            if (std::find(profile.tags.begin(), profile.tags.end(), tag) !=
                profile.tags.end()) ++hits;
    }
    return hits;
}

std::optional<std::string> Library::report(int format,
                                           std::string* error) const {
    clear_error(error);
    if (format < 0 || format > 2) {
        set_error(error, "report format must be 0 text, 1 csv, 2 markdown");
        return std::nullopt;
    }
    const AudStats st = stats();
    std::string out;
    if (format == 1) {
        out = "id,name,device_id,sample_rate_hz,channels,buffer_frames,"
              "format,tags,locked,favorite,note\n";
        for (const auto& p : profile_list()) {
            out += csv_escape(p.id) + "," + csv_escape(p.name) + "," +
                   csv_escape(p.device_id) + "," +
                   std::to_string(p.sample_rate_hz) + "," +
                   std::to_string(p.channels) + "," +
                   std::to_string(p.buffer_frames) + "," +
                   std::string(format_token(p.sample_format)) + "," +
                   csv_escape(join_tags(p.tags, ";")) + "," +
                   (p.locked ? "1" : "0") + "," +
                   (p.favorite ? "1" : "0") + "," +
                   csv_escape(p.note) + "\n";
        }
        return out;
    }
    const bool md = format == 2;
    out += md ? "# Auddata report\n\n" : "Auddata report\n";
    out += "profiles " + std::to_string(st.profiles) + " presets " +
           std::to_string(st.presets) + " captures " +
           std::to_string(st.captures) + " locked " +
           std::to_string(st.locked) + " favorites " +
           std::to_string(st.favorites) + " issues " +
           std::to_string(st.issue_count) +
           " noAudioDevice=1 txOff=1\n";
    if (md) out += "\n| id | name | device | rate | ch | buffer | format "
                   "| tags | locked | favorite |\n|---|---|---|---|---|---|"
                   "---|---|---|---|\n";
    for (const auto& p : profile_list()) {
        if (md) {
            out += "| " + p.id + " | " + p.name + " | " + p.device_id +
                   " | " + std::to_string(p.sample_rate_hz) + " | " +
                   std::to_string(p.channels) + " | " +
                   std::to_string(p.buffer_frames) + " | " +
                   std::string(format_token(p.sample_format)) + " | " +
                   join_tags(p.tags, ";") + " | " +
                   (p.locked ? "1" : "0") + " | " +
                   (p.favorite ? "1" : "0") + " |\n";
        } else {
            out += p.id + " " + p.name + " " + p.device_id + " " +
                   std::to_string(p.sample_rate_hz) + "Hz " +
                   std::to_string(p.channels) + "ch " +
                   std::to_string(p.buffer_frames) + "f " +
                   std::string(format_token(p.sample_format)) +
                   (p.tags.empty() ? "" : " tags=" + join_tags(p.tags, ",")) +
                   (p.locked ? " locked" : "") +
                   (p.favorite ? " favorite" : "") +
                   (p.note.empty() ? "" : " note=" + p.note) + "\n";
        }
    }
    for (const auto& preset : presets())
        out += std::string(md ? "- preset " : "preset ") + preset.id +
               " " + preset.name + "\n";
    for (const auto& capture : captures())
        out += std::string(md ? "- capture " : "capture ") + capture.id +
               " " + capture.title + " profile=" + capture.profile_id +
               " " + std::to_string(capture.duration_ms) + "ms\n";
    for (const auto& issue : st.diagnostics)
        out += "issue " + issue + "\n";
    return out;
}

namespace {
std::vector<std::string_view> split_pipes(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = line.find('|', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}
void append_pipe(std::string* out, std::string_view value) {
    out->push_back('|');
    *out += percent_encode(value);
}
void append_profile_row(std::string* out, const AudioDeviceProfile& p) {
    append_pipe(out, p.id);
    append_pipe(out, p.name);
    append_pipe(out, p.device_id);
    *out += "|" + std::to_string(p.sample_rate_hz);
    *out += "|" + std::to_string(p.channels);
    *out += "|" + std::to_string(p.buffer_frames);
    out->push_back('|');
    *out += format_token(p.sample_format);
    *out += p.locked ? "|1" : "|0";
    *out += p.favorite ? "|1" : "|0";
    append_pipe(out, p.note);
    *out += "|" + std::to_string(p.tags.size());
    for (const auto& tag : p.tags) append_pipe(out, tag);
}
bool decode_profile_row(const std::vector<std::string_view>& f,
                        std::size_t offset, AudioDeviceProfile* p,
                        std::string* error) {
    if (offset + 11 > f.size()) {
        set_error(error, "invalid profile row"); return false;
    }
    std::uint64_t rate = 0, channels = 0, buffer = 0, tag_count = 0;
    if (!percent_decode(f[offset], &p->id, error) ||
        !percent_decode(f[offset + 1], &p->name, error) ||
        !percent_decode(f[offset + 2], &p->device_id, error) ||
        !parse_unsigned(f[offset + 3], &rate) ||
        !parse_unsigned(f[offset + 4], &channels) ||
        !parse_unsigned(f[offset + 5], &buffer) ||
        !parse_format(f[offset + 6], &p->sample_format) ||
        (f[offset + 7] != "0" && f[offset + 7] != "1") ||
        (f[offset + 8] != "0" && f[offset + 8] != "1") ||
        !percent_decode(f[offset + 9], &p->note, error) ||
        !parse_unsigned(f[offset + 10], &tag_count) ||
        offset + 11 + tag_count != f.size() ||
        rate > std::numeric_limits<std::uint32_t>::max() ||
        channels > std::numeric_limits<std::uint16_t>::max() ||
        buffer > std::numeric_limits<std::uint32_t>::max()) {
        if (error != nullptr && error->empty())
            set_error(error, "invalid profile row field");
        return false;
    }
    p->sample_rate_hz = static_cast<std::uint32_t>(rate);
    p->channels = static_cast<std::uint16_t>(channels);
    p->buffer_frames = static_cast<std::uint32_t>(buffer);
    p->locked = f[offset + 7] == "1";
    p->favorite = f[offset + 8] == "1";
    p->tags.clear();
    for (std::size_t i = 0; i < tag_count; ++i) {
        std::string tag;
        if (!percent_decode(f[offset + 11 + i], &tag, error)) return false;
        p->tags.push_back(std::move(tag));
    }
    return validate_profile_impl(*p, error);
}
}  // namespace

std::string Library::export_catalog() const {
    std::string out = "LUMEN_AUDDATA/2\nS|noAudioDevice=1|txOff=1\n";
    for (const auto& profile : profile_list()) {
        out += "P";
        append_profile_row(&out, profile);
        out.push_back('\n');
    }
    for (const auto& preset : presets()) {
        out += "T";
        append_pipe(&out, preset.id);
        append_pipe(&out, preset.name);
        out += preset.locked ? "|1" : "|0";
        out += preset.favorite ? "|1" : "|0";
        append_pipe(&out, preset.note);
        append_profile_row(&out, preset.profile);
        out.push_back('\n');
    }
    for (const auto& capture : captures()) {
        out += "C";
        append_pipe(&out, capture.id);
        append_pipe(&out, capture.title);
        append_pipe(&out, capture.profile_id);
        out += "|" + std::to_string(capture.duration_ms);
        append_pipe(&out, capture.notes);
        out += capture.locked ? "|1" : "|0";
        out += capture.favorite ? "|1" : "|0";
        out += "|" + std::to_string(capture.tags.size());
        for (const auto& tag : capture.tags) append_pipe(&out, tag);
        out.push_back('\n');
    }
    return out;
}

bool Library::import_catalog(std::string_view text, std::string* error) {
    clear_error(error);
    if (text.rfind("LUMEN_AUDDATA\t1\n", 0) == 0) {
        auto candidate = import_text(text, error);
        if (!candidate) return false;
        *this = std::move(*candidate);
        return true;
    }
    std::size_t cursor = 0;
    std::string_view line;
    if (!next_line(text, &cursor, &line) || line != "LUMEN_AUDDATA/2") {
        set_error(error, "missing LUMEN_AUDDATA/2 header");
        return false;
    }
    if (!next_line(text, &cursor, &line) ||
        line != "S|noAudioDevice=1|txOff=1") {
        set_error(error, "safety row refused: noAudioDevice/txOff must be 1");
        return false;
    }
    Library candidate;
    while (next_line(text, &cursor, &line)) {
        if (line.empty()) {
            set_error(error, "empty records are not allowed");
            return false;
        }
        const auto f = split_pipes(line);
        if (f[0] == "P") {
            AudioDeviceProfile profile;
            if (!decode_profile_row(f, 1, &profile, error) ||
                !candidate.add_profile(std::move(profile), error))
                return false;
        } else if (f[0] == "T") {
            if (f.size() < 6) {
                set_error(error, "invalid preset row"); return false;
            }
            ProfilePreset preset;
            if (!percent_decode(f[1], &preset.id, error) ||
                !percent_decode(f[2], &preset.name, error) ||
                (f[3] != "0" && f[3] != "1") ||
                (f[4] != "0" && f[4] != "1") ||
                !percent_decode(f[5], &preset.note, error)) {
                if (error != nullptr && error->empty())
                    set_error(error, "invalid preset row field");
                return false;
            }
            preset.locked = f[3] == "1";
            preset.favorite = f[4] == "1";
            if (!decode_profile_row(f, 6, &preset.profile, error) ||
                !candidate.add_preset(std::move(preset), error))
                return false;
        } else if (f[0] == "C") {
            if (f.size() < 9) {
                set_error(error, "invalid capture row"); return false;
            }
            CaptureEntry capture;
            std::uint64_t tag_count = 0;
            if (!percent_decode(f[1], &capture.id, error) ||
                !percent_decode(f[2], &capture.title, error) ||
                !percent_decode(f[3], &capture.profile_id, error) ||
                !parse_unsigned(f[4], &capture.duration_ms) ||
                !percent_decode(f[5], &capture.notes, error) ||
                (f[6] != "0" && f[6] != "1") ||
                (f[7] != "0" && f[7] != "1") ||
                !parse_unsigned(f[8], &tag_count) ||
                9 + tag_count != f.size()) {
                if (error != nullptr && error->empty())
                    set_error(error, "invalid capture row field");
                return false;
            }
            capture.locked = f[6] == "1";
            capture.favorite = f[7] == "1";
            for (std::size_t i = 0; i < tag_count; ++i) {
                std::string tag;
                if (!percent_decode(f[9 + i], &tag, error)) return false;
                capture.tags.push_back(std::move(tag));
            }
            if (!candidate.add_capture(std::move(capture), error))
                return false;
        } else {
            set_error(error, "unknown audio data record type");
            return false;
        }
    }
    *this = std::move(candidate);
    clear_error(error);
    return true;
}

bool Library::import_policy(std::string_view text, ImportPolicy policy,
                            ImportResult* result, std::string* error) {
    clear_error(error);
    ImportResult out;
    Library candidate;
    if (!candidate.import_catalog(text, error)) {
        if (result != nullptr) *result = out;
        return false;
    }
    if (policy == ImportPolicy::Reject) {
        for (const auto& p : candidate.profile_list())
            if (profiles_.find(p.id) != nullptr) {
                set_error(error, "import rejected: duplicate profile " + p.id);
                if (result != nullptr) *result = out;
                return false;
            }
        for (const auto& preset : candidate.presets())
            if (find_preset(preset.id) != nullptr) {
                set_error(error, "import rejected: duplicate preset " + preset.id);
                if (result != nullptr) *result = out;
                return false;
            }
        for (const auto& capture : candidate.captures())
            if (find_capture(capture.id) != nullptr) {
                set_error(error, "import rejected: duplicate capture " + capture.id);
                if (result != nullptr) *result = out;
                return false;
            }
    }
    Library merged = *this;
    std::map<std::string, std::string> profile_map;
    auto fresh_id = [](const std::string& base, auto exists) {
        std::string id = base + "-imported";
        for (int n = 2; exists(id); ++n)
            id = base + "-imported-" + std::to_string(n);
        return id;
    };
    for (auto profile : candidate.profile_list()) {
        const std::string original = profile.id;
        const auto* existing = merged.profiles_.find(profile.id);
        if (existing == nullptr) {
            profile_map[original] = profile.id;
            if (!merged.add_profile(std::move(profile), error)) return false;
            ++out.added;
        } else if (policy == ImportPolicy::SkipExisting ||
                   policy == ImportPolicy::Reject) {
            profile_map[original] = original;
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            profile_map[original] = original;
            if (existing->locked || *existing == profile) {
                ++out.skipped;
            } else {
                merged.profiles_.profiles_[profile.id] = std::move(profile);
                ++out.replaced;
            }
        } else {  // RenameIncoming
            profile.id = fresh_id(original, [&](const std::string& id) {
                return merged.profiles_.find(id) != nullptr;
            });
            profile_map[original] = profile.id;
            if (!merged.add_profile(std::move(profile), error)) return false;
            ++out.renamed;
        }
    }
    for (auto preset : candidate.presets()) {
        const auto* existing = merged.find_preset(preset.id);
        if (existing == nullptr) {
            if (!merged.add_preset(std::move(preset), error)) return false;
            ++out.added;
        } else if (policy == ImportPolicy::SkipExisting ||
                   policy == ImportPolicy::Reject) {
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->locked || *existing == preset) ++out.skipped;
            else {
                merged.presets_[preset.id] = std::move(preset);
                ++out.replaced;
            }
        } else {
            preset.id = fresh_id(preset.id, [&](const std::string& id) {
                return merged.find_preset(id) != nullptr;
            });
            if (!merged.add_preset(std::move(preset), error)) return false;
            ++out.renamed;
        }
    }
    for (auto capture : candidate.captures()) {
        const auto mapped = profile_map.find(capture.profile_id);
        if (mapped != profile_map.end()) capture.profile_id = mapped->second;
        const auto* existing = merged.find_capture(capture.id);
        if (existing == nullptr) {
            if (!merged.add_capture(std::move(capture), error)) return false;
            ++out.added;
        } else if (policy == ImportPolicy::SkipExisting ||
                   policy == ImportPolicy::Reject) {
            ++out.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->locked || *existing == capture) ++out.skipped;
            else {
                merged.captures_[capture.id] = std::move(capture);
                ++out.replaced;
            }
        } else {
            capture.id = fresh_id(capture.id, [&](const std::string& id) {
                return merged.find_capture(id) != nullptr;
            });
            if (!merged.add_capture(std::move(capture), error)) return false;
            ++out.renamed;
        }
    }
    out.valid = true;
    *this = std::move(merged);
    if (result != nullptr) *result = out;
    clear_error(error);
    return true;
}

std::string profile_signature(const AudioDeviceProfile& profile) {
    return std::to_string(profile.sample_rate_hz) + "|" +
           std::to_string(profile.channels) + "|" +
           std::to_string(profile.buffer_frames) + "|" +
           std::string(format_token(profile.sample_format)) + "|" +
           ascii_lower(profile.device_id);
}

ProfileProposal propose_profile(const Library& library,
                                const ProfileRequest& request,
                                const TeachFeedback& teach) {
    ProfileProposal proposal;
    const std::string purpose = ascii_lower(request.purpose);
    struct Spec { const char* key; std::uint32_t rate;
                  std::uint16_t channels; std::uint32_t buffer;
                  SampleFormat format; };
    const Spec specs[] = {
        {"live", 48000, 2, 256, SampleFormat::pcm_s24},
        {"studio", 96000, 2, 512, SampleFormat::float_32},
        {"broadcast", 48000, 2, 512, SampleFormat::pcm_s24},
        {"podcast", 44100, 1, 256, SampleFormat::pcm_s16},
        {"rehearsal", 48000, 2, 128, SampleFormat::pcm_s24},
        {"measurement", 96000, 2, 1024, SampleFormat::float_32},
        {"custom", 48000, 2, 512, SampleFormat::pcm_s24},
    };
    const Spec* spec = &specs[6];
    bool recognized = false;
    for (const auto& candidate : specs) {
        if (purpose == candidate.key) {
            spec = &candidate;
            recognized = true;
            break;
        }
    }
    AudioDeviceProfile profile;
    profile.name = "AI " + std::string(spec->key) + " profile";
    profile.device_id = "demo:ai-" + std::string(spec->key);
    profile.sample_rate_hz = spec->rate;
    profile.channels = spec->channels;
    profile.buffer_frames = spec->buffer;
    profile.sample_format = spec->format;
    profile.tags = request.tags;
    if (std::find(profile.tags.begin(), profile.tags.end(),
                  std::string(spec->key)) == profile.tags.end())
        profile.tags.emplace_back(spec->key);
    normalize_tag_list(&profile.tags);
    profile.favorite = request.favorite;
    profile.note = "AI proposal: registry data only, no audio device";
    // Teach-rejected signatures excluded: shift buffer one step.
    for (int step = 0; step < 6; ++step) {
        profile.id = "ai-" + std::string(spec->key) + "-" +
                     std::to_string(profile.sample_rate_hz) + "-" +
                     std::to_string(profile.channels) + "ch-" +
                     std::to_string(profile.buffer_frames) + "f";
        if (std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(),
                      profile_signature(profile)) ==
            teach.rejected_signatures.end()) break;
        profile.buffer_frames = profile.buffer_frames >= 65536
            ? 128 : profile.buffer_frames * 2;
    }
    std::string base_id = profile.id;
    for (int n = 2; library.profiles().find(profile.id) != nullptr; ++n)
        profile.id = base_id + "-" + std::to_string(n);
    bool free_slot = true;
    for (const auto& existing : library.profile_list())
        if (existing.sample_rate_hz == profile.sample_rate_hz &&
            existing.channels == profile.channels &&
            existing.buffer_frames == profile.buffer_frames)
            free_slot = false;
    const std::size_t hits = library.favorite_tag_hits(profile.tags);
    proposal.score = (recognized ? 50 : 20) +
        static_cast<int>(std::min<std::size_t>(hits * 10, 30)) +
        (free_slot ? 20 : 5);
    proposal.profile = profile;
    proposal.valid = validate_profile_impl(profile, nullptr);
    proposal.rationale =
        std::string("purpose ") + spec->key +
        (recognized ? " recognized" : " unrecognized, custom fallback") +
        ", favorite-tag hits " + std::to_string(hits) +
        (free_slot ? ", free rate/channels/buffer slot"
                   : ", slot already present");
    proposal.explain =
        "inputs purpose=" + request.purpose + " tags=" +
        join_tags(request.tags, ",") + " favorite=" +
        (request.favorite ? "1" : "0") + "; teach accepted=" +
        std::to_string(teach.accepted) + " rejected=" +
        std::to_string(teach.rejected) + " edited=" +
        std::to_string(teach.edited) + "; score=" +
        std::to_string(proposal.score) + " (" + proposal.rationale +
        "); safety envelope: registry data only, no audio device "
        "opened, nothing recorded or played, output blocked, TX OFF";
    return proposal;
}

std::string preview_profile(const Library& library,
                            const AudioDeviceProfile& profile) {
    std::string error;
    if (!validate_profile_impl(profile, &error))
        return "invalid: " + error + "; output blocked, TX OFF";
    const auto* existing = library.profiles().find(profile.id);
    if (existing != nullptr && existing->locked)
        return "duplicate id " + profile.id +
               " is locked; output blocked, TX OFF";
    if (existing != nullptr)
        return "duplicate id " + profile.id +
               "; output blocked, TX OFF";
    for (const auto& other : library.profile_list())
        if (ascii_lower(other.name) == ascii_lower(profile.name) &&
            ascii_lower(other.device_id) == ascii_lower(profile.device_id))
            return "same name/device as " + other.id +
                   "; output blocked, TX OFF";
    return "ok: validated insert, no audio device, output blocked, TX OFF";
}

}  // namespace lumen::auddata
