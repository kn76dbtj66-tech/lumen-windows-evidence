#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::vidinter {

enum class ProfileDirection { Encode, Decode, Both };

struct MediaProfile {
    std::string id;
    std::string container;
    ProfileDirection direction = ProfileDirection::Both;
    std::string video_codec;
    std::string audio_codec;
    std::uint32_t width = 1920;
    std::uint32_t height = 1080;
    std::uint32_t fps_num = 30;
    std::uint32_t fps_den = 1;
    std::uint32_t bitrate_kbps = 8000;
    bool audio_enabled = true;
};

struct ProfileDecodeResult {
    std::optional<MediaProfile> value;
    std::string error;

    explicit operator bool() const noexcept { return value.has_value(); }
};

std::string validate_profile(const MediaProfile& profile);
std::string encode_profile(const MediaProfile& profile);
ProfileDecodeResult decode_profile(std::string_view encoded);

struct Layer {
    std::string id;
    std::string name;
    int order = 0;
    bool visible = true;
    bool locked = false;
};

struct Clip {
    std::string id;
    std::string name;
    std::string media_ref;
    std::string layer_id;
    std::string profile_id;
    std::int64_t start = 0;
    std::int64_t duration = 1;
    bool enabled = true;
};

struct Status {
    bool ok = true;
    std::string message;

    explicit operator bool() const noexcept { return ok; }
};

enum class SelectionMode { Replace, Add, Toggle, Remove };
enum class EventKind { SelectionChanged, ClipsChanged, LayersChanged, ProfilesChanged };

struct AccessibilityEvent {
    EventKind kind = EventKind::SelectionChanged;
    std::vector<std::string> ids;
    std::string message;
};

struct ClipQuery {
    std::string text;
    std::optional<std::string> layer_id;
    std::optional<bool> enabled;
    bool visible_only = false;
    std::optional<std::pair<std::int64_t, std::int64_t>> time_range;
};

struct AccessibilityItem {
    std::string id;
    std::string label;
    bool selected = false;
    bool enabled = false;
};

class InteractionRegistry {
public:
    using AccessibilityHook = std::function<void(const AccessibilityEvent&)>;

    Status add_layer(Layer layer);
    Status set_layer_flags(std::string_view id, bool visible, bool locked);
    Status put_profile(MediaProfile profile);
    Status add_clip(Clip clip);

    std::optional<Layer> layer(std::string_view id) const;
    std::optional<MediaProfile> profile(std::string_view id) const;
    std::optional<Clip> clip(std::string_view id) const;

    Status select_many(const std::vector<std::string>& ids, SelectionMode mode);
    void clear_selection();
    std::vector<std::string> selected_ids() const;

    Status move_selected(std::string_view destination_layer, std::int64_t start_delta);
    Status set_selected_enabled(bool enabled);
    Status erase_selected();

    std::vector<Clip> search(const ClipQuery& query = {}) const;
    std::string accessible_label(std::string_view clip_id) const;
    std::vector<AccessibilityItem> accessibility_snapshot() const;
    void set_accessibility_hook(AccessibilityHook hook);

    std::uint64_t revision() const noexcept { return revision_; }

private:
    void changed(EventKind kind, std::vector<std::string> ids, std::string message);

    std::map<std::string, Layer, std::less<>> layers_;
    std::map<std::string, Clip, std::less<>> clips_;
    std::map<std::string, MediaProfile, std::less<>> profiles_;
    std::set<std::string, std::less<>> selection_;
    AccessibilityHook accessibility_hook_;
    std::uint64_t revision_ = 0;
};

} // namespace lumen::vidinter
