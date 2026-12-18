#include "lumen/vidinter/vidinter.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace lumen::vidinter {
namespace {

Status failure(std::string message) {
    return Status{false, std::move(message)};
}

bool safe_byte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

char hex_digit(unsigned char value) {
    constexpr char digits[] = "0123456789ABCDEF";
    return digits[value & 0x0fU];
}

std::string encode_component(std::string_view value) {
    std::string result;
    for (const unsigned char c : value) {
        if (safe_byte(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex_digit(static_cast<unsigned char>(c >> 4U)));
            result.push_back(hex_digit(c));
        }
    }
    return result;
}

int from_hex(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool decode_component(std::string_view value, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < value.size(); ++i) {
        const char c = value[i];
        if (c == '%') {
            if (i + 2 >= value.size()) return false;
            const int high = from_hex(value[i + 1]);
            const int low = from_hex(value[i + 2]);
            if (high < 0 || low < 0) return false;
            result.push_back(static_cast<char>((high << 4) | low));
            i += 2;
        } else {
            if (!safe_byte(static_cast<unsigned char>(c))) return false;
            result.push_back(c);
        }
    }
    return true;
}

bool parse_u32(std::string_view value, std::uint32_t& result) {
    if (value.empty()) return false;
    std::uint32_t parsed = 0;
    const auto conversion = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (conversion.ec != std::errc{} || conversion.ptr != value.data() + value.size()) {
        return false;
    }
    result = parsed;
    return true;
}

ProfileDecodeResult decode_failure(std::string message) {
    return ProfileDecodeResult{std::nullopt, std::move(message)};
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char c : text) {
        result.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A'))
                                               : static_cast<char>(c));
    }
    return result;
}

bool contains_ascii(std::string_view haystack, std::string_view needle) {
    return lower_ascii(haystack).find(needle) != std::string::npos;
}

std::vector<std::string> set_to_vector(const std::set<std::string, std::less<>>& values) {
    return {values.begin(), values.end()};
}

} // namespace

std::string validate_profile(const MediaProfile& profile) {
    if (profile.id.empty()) return "profile id is required";
    if (profile.container.empty()) return "profile container is required";
    if (profile.video_codec.empty()) return "video codec is required";
    if (profile.width == 0 || profile.height == 0) return "profile dimensions must be positive";
    if (profile.fps_num == 0 || profile.fps_den == 0) return "profile frame rate must be positive";
    if (profile.bitrate_kbps == 0) return "profile bitrate must be positive";
    if (profile.audio_enabled && profile.audio_codec.empty()) return "audio codec is required";
    return {};
}

std::string encode_profile(const MediaProfile& profile) {
    const std::string error = validate_profile(profile);
    if (!error.empty()) throw std::invalid_argument(error);

    const char* direction = "both";
    if (profile.direction == ProfileDirection::Encode) direction = "encode";
    if (profile.direction == ProfileDirection::Decode) direction = "decode";

    std::string result = "LUMEN_PROFILE_V1\n";
    const auto field = [&result](std::string_view key, std::string_view value) {
        result.append(key);
        result.push_back('=');
        result.append(value);
        result.push_back('\n');
    };
    field("id", encode_component(profile.id));
    field("container", encode_component(profile.container));
    field("direction", direction);
    field("video_codec", encode_component(profile.video_codec));
    field("audio_codec", encode_component(profile.audio_codec));
    field("width", std::to_string(profile.width));
    field("height", std::to_string(profile.height));
    field("fps_num", std::to_string(profile.fps_num));
    field("fps_den", std::to_string(profile.fps_den));
    field("bitrate_kbps", std::to_string(profile.bitrate_kbps));
    field("audio_enabled", profile.audio_enabled ? "1" : "0");
    return result;
}

ProfileDecodeResult decode_profile(std::string_view encoded) {
    constexpr std::string_view header = "LUMEN_PROFILE_V1";
    const std::size_t first_end = encoded.find('\n');
    if (first_end == std::string_view::npos || encoded.substr(0, first_end) != header) {
        return decode_failure("invalid profile header");
    }

    std::map<std::string, std::string, std::less<>> fields;
    std::size_t position = first_end + 1;
    while (position < encoded.size()) {
        const std::size_t end = encoded.find('\n', position);
        const std::size_t line_end = end == std::string_view::npos ? encoded.size() : end;
        const std::string_view line = encoded.substr(position, line_end - position);
        const std::size_t equals = line.find('=');
        if (line.empty() || equals == std::string_view::npos) {
            return decode_failure("invalid profile field");
        }
        const std::string key(line.substr(0, equals));
        const std::string value(line.substr(equals + 1));
        if (!fields.emplace(key, value).second) return decode_failure("duplicate profile field");
        position = end == std::string_view::npos ? encoded.size() : end + 1;
    }

    constexpr std::size_t expected_fields = 11;
    if (fields.size() != expected_fields) return decode_failure("missing or unknown profile field");

    const auto get = [&fields](std::string_view key) -> const std::string* {
        const auto found = fields.find(key);
        return found == fields.end() ? nullptr : &found->second;
    };
    const std::string* id = get("id");
    const std::string* container = get("container");
    const std::string* direction = get("direction");
    const std::string* video_codec = get("video_codec");
    const std::string* audio_codec = get("audio_codec");
    const std::string* width = get("width");
    const std::string* height = get("height");
    const std::string* fps_num = get("fps_num");
    const std::string* fps_den = get("fps_den");
    const std::string* bitrate = get("bitrate_kbps");
    const std::string* audio_enabled = get("audio_enabled");
    if (!id || !container || !direction || !video_codec || !audio_codec || !width ||
        !height || !fps_num || !fps_den || !bitrate || !audio_enabled) {
        return decode_failure("missing profile field");
    }

    MediaProfile profile;
    if (!decode_component(*id, profile.id) ||
        !decode_component(*container, profile.container) ||
        !decode_component(*video_codec, profile.video_codec) ||
        !decode_component(*audio_codec, profile.audio_codec)) {
        return decode_failure("invalid encoded profile text");
    }
    if (*direction == "encode") profile.direction = ProfileDirection::Encode;
    else if (*direction == "decode") profile.direction = ProfileDirection::Decode;
    else if (*direction == "both") profile.direction = ProfileDirection::Both;
    else return decode_failure("invalid profile direction");

    if (!parse_u32(*width, profile.width) || !parse_u32(*height, profile.height) ||
        !parse_u32(*fps_num, profile.fps_num) || !parse_u32(*fps_den, profile.fps_den) ||
        !parse_u32(*bitrate, profile.bitrate_kbps)) {
        return decode_failure("invalid profile number");
    }
    if (*audio_enabled == "1") profile.audio_enabled = true;
    else if (*audio_enabled == "0") profile.audio_enabled = false;
    else return decode_failure("invalid audio_enabled value");

    const std::string error = validate_profile(profile);
    if (!error.empty()) return decode_failure(error);
    return ProfileDecodeResult{std::move(profile), {}};
}

Status InteractionRegistry::add_layer(Layer layer_value) {
    if (layer_value.id.empty() || layer_value.name.empty()) {
        return failure("layer id and name are required");
    }
    const std::string id = layer_value.id;
    if (!layers_.emplace(id, std::move(layer_value)).second) return failure("layer already exists");
    changed(EventKind::LayersChanged, {id}, "Layer added");
    return {};
}

Status InteractionRegistry::set_layer_flags(std::string_view id, bool visible, bool locked) {
    const auto found = layers_.find(id);
    if (found == layers_.end()) return failure("layer not found");
    if (found->second.visible == visible && found->second.locked == locked) return {};
    found->second.visible = visible;
    found->second.locked = locked;
    changed(EventKind::LayersChanged, {found->first}, "Layer settings changed");
    return {};
}

Status InteractionRegistry::put_profile(MediaProfile profile_value) {
    const std::string error = validate_profile(profile_value);
    if (!error.empty()) return failure(error);
    const std::string id = profile_value.id;
    profiles_.insert_or_assign(id, std::move(profile_value));
    changed(EventKind::ProfilesChanged, {id}, "Media profile stored");
    return {};
}

Status InteractionRegistry::add_clip(Clip clip_value) {
    if (clip_value.id.empty() || clip_value.name.empty() || clip_value.media_ref.empty()) {
        return failure("clip id, name and media reference are required");
    }
    if (clip_value.start < 0 || clip_value.duration <= 0 ||
        clip_value.duration > std::numeric_limits<std::int64_t>::max() - clip_value.start) {
        return failure("clip timeline range is invalid");
    }
    const auto layer_found = layers_.find(clip_value.layer_id);
    if (layer_found == layers_.end()) return failure("clip layer not found");
    if (layer_found->second.locked) return failure("clip layer is locked");
    if (!clip_value.profile_id.empty() && !profiles_.contains(clip_value.profile_id)) {
        return failure("clip profile not found");
    }
    const std::string id = clip_value.id;
    if (!clips_.emplace(id, std::move(clip_value)).second) return failure("clip already exists");
    changed(EventKind::ClipsChanged, {id}, "Clip added");
    return {};
}

std::optional<Layer> InteractionRegistry::layer(std::string_view id) const {
    const auto found = layers_.find(id);
    if (found == layers_.end()) return std::nullopt;
    return found->second;
}

std::optional<MediaProfile> InteractionRegistry::profile(std::string_view id) const {
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) return std::nullopt;
    return found->second;
}

std::optional<Clip> InteractionRegistry::clip(std::string_view id) const {
    const auto found = clips_.find(id);
    if (found == clips_.end()) return std::nullopt;
    return found->second;
}

Status InteractionRegistry::select_many(const std::vector<std::string>& ids, SelectionMode mode) {
    for (const std::string& id : ids) {
        if (!clips_.contains(id)) return failure("selection contains an unknown clip");
    }

    auto next = selection_;
    if (mode == SelectionMode::Replace) next.clear();
    for (const std::string& id : ids) {
        if (mode == SelectionMode::Toggle) {
            if (!next.erase(id)) next.insert(id);
        } else if (mode == SelectionMode::Remove) {
            next.erase(id);
        } else {
            next.insert(id);
        }
    }
    if (next == selection_) return {};
    selection_ = std::move(next);
    changed(EventKind::SelectionChanged, set_to_vector(selection_), "Clip selection changed");
    return {};
}

void InteractionRegistry::clear_selection() {
    if (selection_.empty()) return;
    selection_.clear();
    changed(EventKind::SelectionChanged, {}, "Clip selection cleared");
}

std::vector<std::string> InteractionRegistry::selected_ids() const {
    return set_to_vector(selection_);
}

Status InteractionRegistry::move_selected(std::string_view destination_layer,
                                          std::int64_t start_delta) {
    if (selection_.empty()) return failure("no clips selected");
    const auto destination = layers_.find(destination_layer);
    if (destination == layers_.end()) return failure("destination layer not found");
    if (destination->second.locked) return failure("destination layer is locked");

    for (const std::string& id : selection_) {
        const Clip& item = clips_.at(id);
        const Layer& source = layers_.at(item.layer_id);
        if (source.locked) return failure("selected clip is in a locked layer");
        if (start_delta < -item.start ||
            (start_delta > 0 &&
             start_delta > std::numeric_limits<std::int64_t>::max() - item.start)) {
            return failure("clip move would exceed the timeline range");
        }
        const std::int64_t next_start = item.start + start_delta;
        if (item.duration > std::numeric_limits<std::int64_t>::max() - next_start) {
            return failure("clip move would exceed the timeline range");
        }
    }

    std::vector<std::string> changed_ids;
    for (const std::string& id : selection_) {
        Clip& item = clips_.at(id);
        const std::int64_t next_start = item.start + start_delta;
        if (item.start != next_start || item.layer_id != destination->first) {
            item.start = next_start;
            item.layer_id = destination->first;
            changed_ids.push_back(id);
        }
    }
    if (!changed_ids.empty()) changed(EventKind::ClipsChanged, changed_ids, "Selected clips moved");
    return {};
}

Status InteractionRegistry::set_selected_enabled(bool enabled) {
    if (selection_.empty()) return failure("no clips selected");
    for (const std::string& id : selection_) {
        const Clip& item = clips_.at(id);
        if (layers_.at(item.layer_id).locked) return failure("selected clip is in a locked layer");
    }

    std::vector<std::string> changed_ids;
    for (const std::string& id : selection_) {
        Clip& item = clips_.at(id);
        if (item.enabled != enabled) {
            item.enabled = enabled;
            changed_ids.push_back(id);
        }
    }
    if (!changed_ids.empty()) {
        changed(EventKind::ClipsChanged, changed_ids, "Selected clip enabled state changed");
    }
    return {};
}

Status InteractionRegistry::erase_selected() {
    if (selection_.empty()) return failure("no clips selected");
    for (const std::string& id : selection_) {
        if (layers_.at(clips_.at(id).layer_id).locked) {
            return failure("selected clip is in a locked layer");
        }
    }

    const std::vector<std::string> erased = set_to_vector(selection_);
    for (const std::string& id : erased) clips_.erase(id);
    selection_.clear();
    changed(EventKind::ClipsChanged, erased, "Selected clips removed");
    changed(EventKind::SelectionChanged, {}, "Clip selection cleared");
    return {};
}

std::vector<Clip> InteractionRegistry::search(const ClipQuery& query) const {
    std::vector<Clip> result;
    const std::string needle = lower_ascii(query.text);
    if (query.time_range &&
        (query.time_range->first < 0 || query.time_range->second <= query.time_range->first)) {
        return result;
    }

    for (const auto& [id, item] : clips_) {
        (void)id;
        const Layer& item_layer = layers_.at(item.layer_id);
        if (query.layer_id && item.layer_id != *query.layer_id) continue;
        if (query.enabled && item.enabled != *query.enabled) continue;
        if (query.visible_only && !item_layer.visible) continue;
        if (!needle.empty() && !contains_ascii(item.name, needle) &&
            !contains_ascii(item.media_ref, needle)) continue;
        if (query.time_range &&
            (item.start >= query.time_range->second ||
             item.start + item.duration <= query.time_range->first)) continue;
        result.push_back(item);
    }

    std::sort(result.begin(), result.end(), [this](const Clip& left, const Clip& right) {
        const int left_order = layers_.at(left.layer_id).order;
        const int right_order = layers_.at(right.layer_id).order;
        if (left_order != right_order) return left_order < right_order;
        if (left.start != right.start) return left.start < right.start;
        return left.id < right.id;
    });
    return result;
}

std::string InteractionRegistry::accessible_label(std::string_view clip_id) const {
    const auto found = clips_.find(clip_id);
    if (found == clips_.end()) return "Clip unavailable";
    const Clip& item = found->second;
    const Layer& item_layer = layers_.at(item.layer_id);
    std::string label = item.name + ", layer " + item_layer.name + ", start " +
                        std::to_string(item.start) + ", duration " +
                        std::to_string(item.duration);
    label += item.enabled ? ", enabled" : ", disabled";
    label += selection_.contains(item.id) ? ", selected" : ", not selected";
    return label;
}

std::vector<AccessibilityItem> InteractionRegistry::accessibility_snapshot() const {
    std::vector<AccessibilityItem> result;
    for (const Clip& item : search()) {
        result.push_back(AccessibilityItem{
            item.id, accessible_label(item.id), selection_.contains(item.id), item.enabled});
    }
    return result;
}

void InteractionRegistry::set_accessibility_hook(AccessibilityHook hook) {
    accessibility_hook_ = std::move(hook);
}

void InteractionRegistry::changed(EventKind kind, std::vector<std::string> ids,
                                   std::string message) {
    ++revision_;
    if (accessibility_hook_) {
        accessibility_hook_(AccessibilityEvent{kind, std::move(ids), std::move(message)});
    }
}

} // namespace lumen::vidinter
