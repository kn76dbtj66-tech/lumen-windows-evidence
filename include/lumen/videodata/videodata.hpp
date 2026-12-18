#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::videodata {

enum class Codec : std::uint8_t { raw = 0, rle = 1 };
enum class PixelFormat : std::uint8_t { gray8 = 0, rgb8 = 1, rgba8 = 2 };

struct Profile {
    Codec codec = Codec::raw;
    PixelFormat pixel_format = PixelFormat::rgba8;
    std::uint32_t width = 1920;
    std::uint32_t height = 1080;
    std::uint32_t fps_numerator = 30;
    std::uint32_t fps_denominator = 1;

    [[nodiscard]] bool validate(std::string* error = nullptr) const;
    [[nodiscard]] std::uint64_t frame_bytes() const noexcept;
    friend bool operator==(const Profile&, const Profile&) = default;
};

struct BlobResult {
    bool ok = false;
    std::vector<std::uint8_t> data;
    std::string error;

    explicit operator bool() const noexcept { return ok; }
};

[[nodiscard]] BlobResult encode(
    const Profile& profile, std::span<const std::uint8_t> bytes);
[[nodiscard]] BlobResult decode(
    const Profile& profile, std::span<const std::uint8_t> packet);

struct VideoLayer {
    std::string id;
    std::string name;
    std::string source;
    std::uint64_t first_frame = 0;
    std::uint64_t last_frame = 0;
    std::uint32_t stack_order = 0;
    bool visible = true;
    bool locked = false;
    std::uint16_t opacity_milli = 1000;

    friend bool operator==(const VideoLayer&, const VideoLayer&) = default;
};

[[nodiscard]] bool validate_layer(
    const VideoLayer& layer, std::string* error = nullptr);

enum class LayerSort { stack_order, name, source, first_frame, id };

struct LayerFilter {
    std::string text;
    std::optional<bool> visible;
    std::optional<bool> locked;
    std::optional<std::string> source;
    std::optional<std::uint64_t> first_frame;
    std::optional<std::uint64_t> last_frame;
};

class VideoLayerRegistry {
public:
    [[nodiscard]] bool insert(VideoLayer layer);
    [[nodiscard]] bool update(VideoLayer layer);
    [[nodiscard]] bool erase(std::string_view id);
    [[nodiscard]] const VideoLayer* find(std::string_view id) const;
    [[nodiscard]] bool contains(std::string_view id) const;
    [[nodiscard]] std::vector<VideoLayer> list() const;
    [[nodiscard]] std::vector<VideoLayer> query(
        const LayerFilter& filter,
        LayerSort sort = LayerSort::stack_order,
        bool ascending = true) const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::map<std::string, VideoLayer, std::less<>> layers_;
};

struct Preset {
    std::string name;
    Profile profile;
    friend bool operator==(const Preset&, const Preset&) = default;
};

class PresetCatalog {
public:
    [[nodiscard]] bool insert(Preset preset);
    [[nodiscard]] bool erase(std::string_view name);
    [[nodiscard]] const Preset* find(std::string_view name) const;
    [[nodiscard]] std::vector<Preset> list() const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::map<std::string, Preset, std::less<>> presets_;
};

struct VideoTemplate {
    std::string name;
    Profile profile;
    std::vector<VideoLayer> layers;
    friend bool operator==(const VideoTemplate&, const VideoTemplate&) = default;
};

class TemplateCatalog {
public:
    [[nodiscard]] bool insert(VideoTemplate video_template);
    [[nodiscard]] bool erase(std::string_view name);
    [[nodiscard]] const VideoTemplate* find(std::string_view name) const;
    [[nodiscard]] std::vector<VideoTemplate> list() const;
    [[nodiscard]] std::size_t size() const noexcept;

private:
    std::map<std::string, VideoTemplate, std::less<>> templates_;
};

struct VideoDocument {
    std::string title;
    Profile profile;
    VideoLayerRegistry layers;
    PresetCatalog presets;
    TemplateCatalog templates;
};

[[nodiscard]] bool validate(
    const VideoDocument& document, std::string* error = nullptr);
[[nodiscard]] std::string export_document(
    const VideoDocument& document, std::string* error = nullptr);
[[nodiscard]] bool import_document(
    std::string_view data,
    VideoDocument& output,
    std::string* error = nullptr);

} // namespace lumen::videodata
