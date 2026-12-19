#include "lumen/videodata/videodata.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace lumen::videodata {
namespace {

constexpr std::uint64_t kMaxStringBytes = 16U * 1024U * 1024U;
constexpr std::uint64_t kMaxEntries = 100000U;
constexpr std::uint64_t kMaxCatalogEntries = 4096U;
constexpr std::uint32_t kMaxDimension = 32768U;
constexpr std::size_t kPacketHeaderBytes = 30U;

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

BlobResult failed_blob(std::string message) {
    BlobResult result;
    result.error = std::move(message);
    return result;
}

bool valid_codec(Codec codec) {
    return codec == Codec::raw || codec == Codec::rle;
}

bool valid_pixel_format(PixelFormat format) {
    return format == PixelFormat::gray8 ||
           format == PixelFormat::rgb8 ||
           format == PixelFormat::rgba8;
}

std::uint8_t bytes_per_pixel(PixelFormat format) {
    switch (format) {
    case PixelFormat::gray8:
        return 1;
    case PixelFormat::rgb8:
        return 3;
    case PixelFormat::rgba8:
        return 4;
    }
    return 0;
}

void append_u32(std::vector<std::uint8_t>& output, std::uint32_t value) {
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        output.push_back(static_cast<std::uint8_t>((value >> shift) & 0xffU));
    }
}

void append_u64(std::vector<std::uint8_t>& output, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        output.push_back(static_cast<std::uint8_t>((value >> shift) & 0xffU));
    }
}

bool take_u32(
    std::span<const std::uint8_t> input,
    std::size_t& position,
    std::uint32_t& value) {
    if (position > input.size() || input.size() - position < 4U) {
        return false;
    }
    value = 0;
    for (unsigned int shift = 0; shift < 32U; shift += 8U) {
        value |= static_cast<std::uint32_t>(input[position++]) << shift;
    }
    return true;
}

bool take_u64(
    std::span<const std::uint8_t> input,
    std::size_t& position,
    std::uint64_t& value) {
    if (position > input.size() || input.size() - position < 8U) {
        return false;
    }
    value = 0;
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        value |= static_cast<std::uint64_t>(input[position++]) << shift;
    }
    return true;
}

int compare_values(const auto& left, const auto& right) {
    if (left < right) {
        return -1;
    }
    if (right < left) {
        return 1;
    }
    return 0;
}

bool contains_folded(std::string_view text, std::string_view pattern) {
    if (pattern.empty()) {
        return true;
    }
    return std::search(
               text.begin(), text.end(), pattern.begin(), pattern.end(),
               [](char left, char right) {
                   const auto left_char =
                       static_cast<unsigned char>(left);
                   const auto right_char =
                       static_cast<unsigned char>(right);
                   return std::tolower(left_char) ==
                          std::tolower(right_char);
               }) != text.end();
}

bool matches(const VideoLayer& layer, const LayerFilter& filter) {
    if (filter.visible && layer.visible != *filter.visible) {
        return false;
    }
    if (filter.locked && layer.locked != *filter.locked) {
        return false;
    }
    if (filter.source && layer.source != *filter.source) {
        return false;
    }
    if (filter.first_frame && layer.last_frame < *filter.first_frame) {
        return false;
    }
    if (filter.last_frame && layer.first_frame > *filter.last_frame) {
        return false;
    }
    return contains_folded(layer.id, filter.text) ||
           contains_folded(layer.name, filter.text) ||
           contains_folded(layer.source, filter.text);
}

void write_string(std::ostream& output, std::string_view value) {
    output << value.size() << ':';
    output.write(value.data(), static_cast<std::streamsize>(value.size()));
    output << ' ';
}

void write_profile_fields(std::ostream& output, const Profile& profile) {
    output << static_cast<unsigned int>(profile.codec) << ' '
           << static_cast<unsigned int>(profile.pixel_format) << ' '
           << profile.width << ' ' << profile.height << ' '
           << profile.fps_numerator << ' ' << profile.fps_denominator;
}

bool read_string(std::istream& input, std::string& value,
                 std::string* error);

// Depth meta (v2): favorite + note + tags, length-prefixed.
void write_meta(std::ostream& output, bool favorite,
                const std::string& note,
                const std::vector<std::string>& tags) {
    output << ' ' << (favorite ? 1 : 0) << ' ';
    write_string(output, note);
    output << tags.size();
    for (const auto& tag : tags) {
        output << ' ';
        write_string(output, tag);
    }
}

bool read_meta(std::istream& input, bool& favorite,
               std::string& note, std::vector<std::string>& tags,
               std::string* error) {
    unsigned int fav = 0;
    std::uint64_t count = 0;
    if (!(input >> fav) || fav > 1U ||
        !read_string(input, note, error) || !(input >> count) ||
        count > 1024U) {
        set_error(error, "invalid depth meta record");
        return false;
    }
    favorite = fav != 0U;
    tags.clear();
    for (std::uint64_t i = 0; i < count; ++i) {
        std::string tag;
        if (!read_string(input, tag, error)) return false;
        tags.push_back(std::move(tag));
    }
    return true;
}

bool valid_meta(const std::string& note,
                const std::vector<std::string>& tags,
                std::string* error) {
    if (note.size() > kMaxStringBytes || tags.size() > 1024U) {
        set_error(error, "depth meta exceeds size limit");
        return false;
    }
    for (const auto& tag : tags) {
        if (tag.empty() || tag.size() > 128U) {
            set_error(error, "invalid tag");
            return false;
        }
        for (const char c : tag) {
            const auto u = static_cast<unsigned char>(c);
            if (!std::isalnum(u) && c != '-' && c != '_' &&
                c != '.' && c != '/') {
                set_error(error, "invalid tag character");
                return false;
            }
        }
    }
    return true;
}

void write_layer_record(
    std::ostream& output, std::string_view marker, const VideoLayer& layer) {
    output << marker << ' ';
    write_string(output, layer.id);
    write_string(output, layer.name);
    write_string(output, layer.source);
    output << layer.first_frame << ' ' << layer.last_frame << ' '
           << layer.stack_order << ' ' << (layer.visible ? 1 : 0) << ' '
           << (layer.locked ? 1 : 0) << ' ' << layer.opacity_milli;
    write_meta(output, layer.favorite, layer.note, layer.tags);
    output << '\n';
}

bool read_string(
    std::istream& input, std::string& value, std::string* error) {
    std::uint64_t length = 0;
    char delimiter = '\0';
    if (!(input >> length) || !input.get(delimiter) || delimiter != ':') {
        set_error(error, "invalid length-prefixed string");
        return false;
    }
    if (length > kMaxStringBytes ||
        length > static_cast<std::uint64_t>(
                     std::numeric_limits<std::streamsize>::max())) {
        set_error(error, "string exceeds import limit");
        return false;
    }
    value.resize(static_cast<std::size_t>(length));
    if (length != 0U) {
        input.read(value.data(), static_cast<std::streamsize>(length));
        if (input.gcount() != static_cast<std::streamsize>(length)) {
            set_error(error, "truncated length-prefixed string");
            return false;
        }
    }
    return true;
}

bool read_profile_fields(
    std::istream& input, Profile& profile, std::string* error) {
    unsigned int codec = 0;
    unsigned int pixel_format = 0;
    std::uint64_t width = 0;
    std::uint64_t height = 0;
    std::uint64_t fps_numerator = 0;
    std::uint64_t fps_denominator = 0;
    if (!(input >> codec >> pixel_format >> width >> height >>
          fps_numerator >> fps_denominator)) {
        set_error(error, "invalid profile fields");
        return false;
    }
    if (codec > static_cast<unsigned int>(Codec::rle) ||
        pixel_format > static_cast<unsigned int>(PixelFormat::rgba8) ||
        width > std::numeric_limits<std::uint32_t>::max() ||
        height > std::numeric_limits<std::uint32_t>::max() ||
        fps_numerator > std::numeric_limits<std::uint32_t>::max() ||
        fps_denominator > std::numeric_limits<std::uint32_t>::max()) {
        set_error(error, "profile field is out of range");
        return false;
    }
    profile.codec = static_cast<Codec>(codec);
    profile.pixel_format = static_cast<PixelFormat>(pixel_format);
    profile.width = static_cast<std::uint32_t>(width);
    profile.height = static_cast<std::uint32_t>(height);
    profile.fps_numerator = static_cast<std::uint32_t>(fps_numerator);
    profile.fps_denominator = static_cast<std::uint32_t>(fps_denominator);
    return profile.validate(error);
}

bool read_layer_record(
    std::istream& input,
    std::string_view expected_marker,
    VideoLayer& layer,
    std::string* error,
    unsigned int version = 2U) {
    std::string marker;
    if (!(input >> marker) || marker != expected_marker) {
        set_error(error, "unexpected layer record");
        return false;
    }
    if (!read_string(input, layer.id, error) ||
        !read_string(input, layer.name, error) ||
        !read_string(input, layer.source, error)) {
        return false;
    }

    std::uint64_t first_frame = 0;
    std::uint64_t last_frame = 0;
    std::uint64_t stack_order = 0;
    unsigned int visible = 0;
    unsigned int locked = 0;
    unsigned int opacity = 0;
    if (!(input >> first_frame >> last_frame >> stack_order >> visible >>
          locked >> opacity)) {
        set_error(error, "invalid layer fields");
        return false;
    }
    if (stack_order > std::numeric_limits<std::uint32_t>::max() ||
        visible > 1U || locked > 1U ||
        opacity > std::numeric_limits<std::uint16_t>::max()) {
        set_error(error, "layer field is out of range");
        return false;
    }

    layer.first_frame = first_frame;
    layer.last_frame = last_frame;
    layer.stack_order = static_cast<std::uint32_t>(stack_order);
    layer.visible = visible != 0U;
    layer.locked = locked != 0U;
    layer.opacity_milli = static_cast<std::uint16_t>(opacity);
    if (version >= 2U &&
        !read_meta(input, layer.favorite, layer.note, layer.tags,
                   error)) {
        return false;
    }
    return validate_layer(layer, error);
}

void write_layers(
    std::ostream& output,
    std::string_view marker,
    const std::vector<VideoLayer>& layers) {
    for (const auto& layer : layers) {
        write_layer_record(output, marker, layer);
    }
}

} // namespace

bool Profile::validate(std::string* error) const {
    if (!valid_codec(codec)) {
        set_error(error, "unsupported codec");
        return false;
    }
    if (!valid_pixel_format(pixel_format)) {
        set_error(error, "unsupported pixel format");
        return false;
    }
    if (width == 0U || height == 0U ||
        width > kMaxDimension || height > kMaxDimension) {
        set_error(error, "profile dimensions are out of range");
        return false;
    }
    if (fps_numerator == 0U || fps_denominator == 0U) {
        set_error(error, "frame rate must be positive");
        return false;
    }
    if (frame_bytes() == 0U ||
        frame_bytes() > static_cast<std::uint64_t>(
                            std::numeric_limits<std::size_t>::max())) {
        set_error(error, "frame size is out of range");
        return false;
    }
    return true;
}

std::uint64_t Profile::frame_bytes() const noexcept {
    const auto pixel_size = bytes_per_pixel(pixel_format);
    return static_cast<std::uint64_t>(width) *
           static_cast<std::uint64_t>(height) * pixel_size;
}

BlobResult encode(
    const Profile& profile, std::span<const std::uint8_t> bytes) {
    std::string validation_error;
    if (!profile.validate(&validation_error)) {
        return failed_blob(std::move(validation_error));
    }
    const auto frame_size = static_cast<std::size_t>(profile.frame_bytes());
    if (bytes.size() % frame_size != 0U) {
        return failed_blob("input size is not a whole number of frames");
    }

    BlobResult result;
    result.ok = true;
    result.data.reserve(kPacketHeaderBytes + bytes.size());
    result.data.insert(result.data.end(), {'L', 'V', 'D', '1'});
    result.data.push_back(static_cast<std::uint8_t>(profile.codec));
    result.data.push_back(static_cast<std::uint8_t>(profile.pixel_format));
    append_u32(result.data, profile.width);
    append_u32(result.data, profile.height);
    append_u32(result.data, profile.fps_numerator);
    append_u32(result.data, profile.fps_denominator);
    append_u64(result.data, static_cast<std::uint64_t>(bytes.size()));

    if (profile.codec == Codec::raw) {
        result.data.insert(result.data.end(), bytes.begin(), bytes.end());
        return result;
    }

    std::size_t position = 0;
    while (position < bytes.size()) {
        std::size_t run = 1U;
        while (position + run < bytes.size() && run < 255U &&
               bytes[position + run] == bytes[position]) {
            ++run;
        }
        result.data.push_back(static_cast<std::uint8_t>(run));
        result.data.push_back(bytes[position]);
        position += run;
    }
    return result;
}

BlobResult decode(
    const Profile& profile, std::span<const std::uint8_t> packet) {
    std::string validation_error;
    if (!profile.validate(&validation_error)) {
        return failed_blob(std::move(validation_error));
    }
    if (packet.size() < kPacketHeaderBytes ||
        std::memcmp(packet.data(), "LVD1", 4U) != 0) {
        return failed_blob("invalid or truncated video packet header");
    }

    std::size_t position = 4U;
    const auto codec = packet[position++];
    const auto pixel_format = packet[position++];
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint32_t fps_numerator = 0;
    std::uint32_t fps_denominator = 0;
    std::uint64_t raw_size = 0;
    if (!take_u32(packet, position, width) ||
        !take_u32(packet, position, height) ||
        !take_u32(packet, position, fps_numerator) ||
        !take_u32(packet, position, fps_denominator) ||
        !take_u64(packet, position, raw_size)) {
        return failed_blob("truncated video packet header");
    }

    if (codec != static_cast<std::uint8_t>(profile.codec) ||
        pixel_format != static_cast<std::uint8_t>(profile.pixel_format) ||
        width != profile.width || height != profile.height ||
        fps_numerator != profile.fps_numerator ||
        fps_denominator != profile.fps_denominator) {
        return failed_blob("packet profile does not match decoder profile");
    }
    if (raw_size > static_cast<std::uint64_t>(
                       std::numeric_limits<std::size_t>::max())) {
        return failed_blob("decoded payload exceeds addressable size");
    }

    const auto expected_size = static_cast<std::size_t>(raw_size);
    const auto frame_size = static_cast<std::size_t>(profile.frame_bytes());
    if (expected_size % frame_size != 0U) {
        return failed_blob("packet payload is not a whole number of frames");
    }

    BlobResult result;
    result.ok = true;
    if (profile.codec == Codec::raw) {
        if (packet.size() - position != expected_size) {
            return failed_blob("raw packet payload size mismatch");
        }
        result.data.assign(
            packet.begin() + static_cast<std::ptrdiff_t>(position),
            packet.end());
        return result;
    }

    if ((packet.size() - position) % 2U != 0U) {
        return failed_blob("malformed RLE payload");
    }
    result.data.reserve(expected_size);
    while (position < packet.size()) {
        const auto run = static_cast<std::size_t>(packet[position++]);
        const auto value = packet[position++];
        if (run == 0U || result.data.size() > expected_size ||
            run > expected_size - result.data.size()) {
            return failed_blob("RLE run exceeds declared payload size");
        }
        result.data.insert(result.data.end(), run, value);
    }
    if (result.data.size() != expected_size) {
        return failed_blob("RLE payload size mismatch");
    }
    return result;
}

bool validate_layer(const VideoLayer& layer, std::string* error) {
    if (layer.id.empty() || layer.name.empty()) {
        set_error(error, "layer id and name must not be empty");
        return false;
    }
    if (layer.id.size() > kMaxStringBytes ||
        layer.name.size() > kMaxStringBytes ||
        layer.source.size() > kMaxStringBytes) {
        set_error(error, "layer string exceeds size limit");
        return false;
    }
    if (layer.first_frame > layer.last_frame) {
        set_error(error, "layer frame range is reversed");
        return false;
    }
    if (layer.opacity_milli > 1000U) {
        set_error(error, "layer opacity must be between 0 and 1000");
        return false;
    }
    return valid_meta(layer.note, layer.tags, error);
}

bool VideoLayerRegistry::insert(VideoLayer layer) {
    if (!validate_layer(layer)) {
        return false;
    }
    const auto key = layer.id;
    return layers_.emplace(key, std::move(layer)).second;
}

bool VideoLayerRegistry::update(VideoLayer layer) {
    if (!validate_layer(layer)) {
        return false;
    }
    const auto it = layers_.find(layer.id);
    if (it == layers_.end()) {
        return false;
    }
    it->second = std::move(layer);
    return true;
}

bool VideoLayerRegistry::rename(std::string_view id,
                                std::string new_id) {
    auto it = layers_.find(id);
    if (it == layers_.end() || new_id.empty() ||
        layers_.contains(new_id)) {
        return false;
    }
    VideoLayer layer = it->second;
    layer.id = new_id;
    if (!validate_layer(layer)) return false;
    layers_.erase(it);
    return layers_.emplace(new_id, std::move(layer)).second;
}

bool VideoLayerRegistry::erase(std::string_view id) {
    return layers_.erase(std::string(id)) != 0U;
}

const VideoLayer* VideoLayerRegistry::find(std::string_view id) const {
    const auto it = layers_.find(id);
    return it == layers_.end() ? nullptr : &it->second;
}

bool VideoLayerRegistry::contains(std::string_view id) const {
    return layers_.find(id) != layers_.end();
}

std::vector<VideoLayer> VideoLayerRegistry::list() const {
    return query(LayerFilter{});
}

std::vector<VideoLayer> VideoLayerRegistry::query(
    const LayerFilter& filter, LayerSort sort, bool ascending) const {
    std::vector<VideoLayer> result;
    if (filter.first_frame && filter.last_frame &&
        *filter.first_frame > *filter.last_frame) {
        return result;
    }
    for (const auto& [id, layer] : layers_) {
        (void)id;
        if (matches(layer, filter)) {
            result.push_back(layer);
        }
    }

    std::sort(result.begin(), result.end(),
              [sort, ascending](const VideoLayer& left,
                                const VideoLayer& right) {
                  int comparison = 0;
                  switch (sort) {
                  case LayerSort::stack_order:
                      comparison =
                          compare_values(left.stack_order, right.stack_order);
                      break;
                  case LayerSort::name:
                      comparison = compare_values(left.name, right.name);
                      break;
                  case LayerSort::source:
                      comparison = compare_values(left.source, right.source);
                      break;
                  case LayerSort::first_frame:
                      comparison =
                          compare_values(left.first_frame, right.first_frame);
                      break;
                  case LayerSort::id:
                      comparison = compare_values(left.id, right.id);
                      break;
                  }
                  if (comparison == 0) {
                      comparison = compare_values(left.id, right.id);
                  }
                  return ascending ? comparison < 0 : comparison > 0;
              });
    return result;
}

std::size_t VideoLayerRegistry::size() const noexcept {
    return layers_.size();
}

bool PresetCatalog::insert(Preset preset) {
    if (preset.name.empty() || preset.name.size() > kMaxStringBytes ||
        !preset.profile.validate() ||
        !valid_meta(preset.note, preset.tags, nullptr)) {
        return false;
    }
    const auto key = preset.name;
    return presets_.emplace(key, std::move(preset)).second;
}

bool PresetCatalog::update(Preset preset) {
    if (preset.name.empty() || !preset.profile.validate() ||
        !valid_meta(preset.note, preset.tags, nullptr)) {
        return false;
    }
    auto it = presets_.find(preset.name);
    if (it == presets_.end()) return false;
    it->second = std::move(preset);
    return true;
}

bool PresetCatalog::rename(std::string_view name,
                           std::string new_name) {
    auto it = presets_.find(name);
    if (it == presets_.end() || new_name.empty() ||
        presets_.contains(new_name)) {
        return false;
    }
    Preset preset = it->second;
    preset.name = new_name;
    presets_.erase(it);
    return presets_.emplace(new_name, std::move(preset)).second;
}

bool PresetCatalog::erase(std::string_view name) {
    return presets_.erase(std::string(name)) != 0U;
}

const Preset* PresetCatalog::find(std::string_view name) const {
    const auto it = presets_.find(name);
    return it == presets_.end() ? nullptr : &it->second;
}

std::vector<Preset> PresetCatalog::list() const {
    std::vector<Preset> result;
    result.reserve(presets_.size());
    for (const auto& [name, preset] : presets_) {
        (void)name;
        result.push_back(preset);
    }
    return result;
}

std::size_t PresetCatalog::size() const noexcept {
    return presets_.size();
}

bool TemplateCatalog::insert(VideoTemplate video_template) {
    if (video_template.name.empty() ||
        video_template.name.size() > kMaxStringBytes ||
        video_template.layers.size() > kMaxEntries ||
        !video_template.profile.validate() ||
        !valid_meta(video_template.note, video_template.tags,
                    nullptr)) {
        return false;
    }
    VideoLayerRegistry layer_check;
    for (const auto& layer : video_template.layers) {
        if (!layer_check.insert(layer)) {
            return false;
        }
    }
    const auto key = video_template.name;
    return templates_.emplace(key, std::move(video_template)).second;
}

bool TemplateCatalog::update(VideoTemplate video_template) {
    if (video_template.name.empty() ||
        video_template.layers.size() > kMaxEntries ||
        !video_template.profile.validate() ||
        !valid_meta(video_template.note, video_template.tags,
                    nullptr)) {
        return false;
    }
    VideoLayerRegistry layer_check;
    for (const auto& layer : video_template.layers) {
        if (!layer_check.insert(layer)) return false;
    }
    auto it = templates_.find(video_template.name);
    if (it == templates_.end()) return false;
    it->second = std::move(video_template);
    return true;
}

bool TemplateCatalog::rename(std::string_view name,
                             std::string new_name) {
    auto it = templates_.find(name);
    if (it == templates_.end() || new_name.empty() ||
        templates_.contains(new_name)) {
        return false;
    }
    VideoTemplate video_template = it->second;
    video_template.name = new_name;
    templates_.erase(it);
    return templates_.emplace(new_name,
                              std::move(video_template)).second;
}

bool TemplateCatalog::erase(std::string_view name) {
    return templates_.erase(std::string(name)) != 0U;
}

const VideoTemplate* TemplateCatalog::find(std::string_view name) const {
    const auto it = templates_.find(name);
    return it == templates_.end() ? nullptr : &it->second;
}

std::vector<VideoTemplate> TemplateCatalog::list() const {
    std::vector<VideoTemplate> result;
    result.reserve(templates_.size());
    for (const auto& [name, video_template] : templates_) {
        (void)name;
        result.push_back(video_template);
    }
    return result;
}

std::size_t TemplateCatalog::size() const noexcept {
    return templates_.size();
}

bool validate(const VideoDocument& document, std::string* error) {
    if (document.title.size() > kMaxStringBytes) {
        set_error(error, "document title exceeds size limit");
        return false;
    }
    if (!document.profile.validate(error)) {
        return false;
    }
    for (const auto& preset : document.presets.list()) {
        if (preset.name.empty() || !preset.profile.validate(error)) {
            if (preset.name.empty()) {
                set_error(error, "preset name must not be empty");
            }
            return false;
        }
    }
    for (const auto& video_template : document.templates.list()) {
        if (video_template.name.empty() ||
            !video_template.profile.validate(error)) {
            if (video_template.name.empty()) {
                set_error(error, "template name must not be empty");
            }
            return false;
        }
        VideoLayerRegistry layer_check;
        for (const auto& layer : video_template.layers) {
            if (!layer_check.insert(layer)) {
                set_error(error, "template contains an invalid or duplicate layer");
                return false;
            }
        }
    }
    for (const auto& layer : document.layers.list()) {
        if (!validate_layer(layer, error)) {
            return false;
        }
    }
    if (document.order.size() > kMaxEntries) {
        set_error(error, "registry order exceeds size limit");
        return false;
    }
    for (const auto& key : document.order) {
        if (key.empty() || key.size() > kMaxStringBytes) {
            set_error(error, "invalid registry order key");
            return false;
        }
    }
    return true;
}

std::string export_document(
    const VideoDocument& document, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    if (!validate(document, error)) {
        return {};
    }

    std::ostringstream output;
    output.imbue(std::locale::classic());
    // Catalog codec v2: depth meta + registry order + safety
    // row. Metadata only: no decoder/device/output, TX OFF.
    output << "LUMEN-VD 2\n";
    output << "safety noOutput=1 txOff=1\n";
    output << "title ";
    write_string(output, document.title);
    output << '\n';
    output << "profile ";
    write_profile_fields(output, document.profile);
    const auto order = registry_order(document);
    output << "\norder " << order.size() << '\n';
    for (const auto& key : order) {
        output << "order-entry ";
        write_string(output, key);
        output << '\n';
    }
    output << "presets " << document.presets.size() << '\n';
    for (const auto& preset : document.presets.list()) {
        output << "preset ";
        write_string(output, preset.name);
        write_profile_fields(output, preset.profile);
        output << ' ' << (preset.locked ? 1 : 0);
        write_meta(output, preset.favorite, preset.note,
                   preset.tags);
        output << '\n';
    }
    output << "templates " << document.templates.size() << '\n';
    for (const auto& video_template : document.templates.list()) {
        output << "template ";
        write_string(output, video_template.name);
        write_profile_fields(output, video_template.profile);
        output << ' ' << video_template.layers.size() << ' '
               << (video_template.locked ? 1 : 0);
        write_meta(output, video_template.favorite,
                   video_template.note, video_template.tags);
        output << '\n';
        write_layers(output, "t-layer", video_template.layers);
    }
    const auto layers = document.layers.list();
    output << "layers " << layers.size() << '\n';
    write_layers(output, "layer", layers);
    return output.str();
}

bool import_document(
    std::string_view data, VideoDocument& output, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    auto fail = [error](std::string message) {
        set_error(error, std::move(message));
        return false;
    };

    std::istringstream input{std::string(data)};
    input.imbue(std::locale::classic());
    std::string marker;
    unsigned int version = 0;
    if (!(input >> marker >> version) || marker != "LUMEN-VD" ||
        (version != 1U && version != 2U)) {
        return fail("unsupported video document format");
    }
    if (version >= 2U) {
        std::string safety;
        std::string no_output;
        std::string tx_off;
        if (!(input >> safety >> no_output >> tx_off) ||
            safety != "safety" || no_output != "noOutput=1" ||
            tx_off != "txOff=1") {
            return fail(
                "safety row refused: noOutput/txOff must hold, "
                "output blocked, TX OFF");
        }
    }

    VideoDocument temporary;
    if (!(input >> marker) || marker != "title" ||
        !read_string(input, temporary.title, error)) {
        return fail("invalid document title record");
    }
    if (!(input >> marker) || marker != "profile" ||
        !read_profile_fields(input, temporary.profile, error)) {
        return fail("invalid document profile record");
    }

    std::uint64_t count = 0;
    if (version >= 2U) {
        if (!(input >> marker >> count) || marker != "order" ||
            count > kMaxEntries) {
            return fail("invalid registry order count");
        }
        for (std::uint64_t index = 0; index < count; ++index) {
            std::string key;
            if (!(input >> marker) || marker != "order-entry" ||
                !read_string(input, key, error)) {
                return fail("invalid registry order record");
            }
            temporary.order.push_back(std::move(key));
        }
    }
    if (!(input >> marker >> count) || marker != "presets" ||
        count > kMaxCatalogEntries) {
        return fail("invalid preset count");
    }
    for (std::uint64_t index = 0; index < count; ++index) {
        Preset preset;
        if (!(input >> marker) || marker != "preset" ||
            !read_string(input, preset.name, error) ||
            !read_profile_fields(input, preset.profile, error)) {
            return fail("invalid or duplicate preset record");
        }
        if (version >= 2U) {
            unsigned int locked = 0;
            if (!(input >> locked) || locked > 1U ||
                !read_meta(input, preset.favorite, preset.note,
                           preset.tags, error)) {
                return fail("invalid preset meta record");
            }
            preset.locked = locked != 0U;
        }
        if (!temporary.presets.insert(std::move(preset))) {
            return fail("invalid or duplicate preset record");
        }
    }

    if (!(input >> marker >> count) || marker != "templates" ||
        count > kMaxCatalogEntries) {
        return fail("invalid template count");
    }
    for (std::uint64_t index = 0; index < count; ++index) {
        VideoTemplate video_template;
        std::uint64_t layer_count = 0;
        if (!(input >> marker) || marker != "template" ||
            !read_string(input, video_template.name, error) ||
            !read_profile_fields(input, video_template.profile,
                                 error) ||
            !(input >> layer_count) || layer_count > kMaxEntries) {
            return fail("invalid template record");
        }
        if (version >= 2U) {
            unsigned int locked = 0;
            if (!(input >> locked) || locked > 1U ||
                !read_meta(input, video_template.favorite,
                           video_template.note,
                           video_template.tags, error)) {
                return fail("invalid template meta record");
            }
            video_template.locked = locked != 0U;
        }
        for (std::uint64_t layer_index = 0;
             layer_index < layer_count;
             ++layer_index) {
            VideoLayer layer;
            if (!read_layer_record(input, "t-layer", layer, error,
                                   version)) {
                return fail("invalid template layer record");
            }
            video_template.layers.push_back(std::move(layer));
        }
        if (!temporary.templates.insert(std::move(video_template))) {
            return fail("invalid or duplicate template record");
        }
    }

    if (!(input >> marker >> count) || marker != "layers" ||
        count > kMaxEntries) {
        return fail("invalid layer count");
    }
    for (std::uint64_t index = 0; index < count; ++index) {
        VideoLayer layer;
        if (!read_layer_record(input, "layer", layer, error,
                               version) ||
            !temporary.layers.insert(std::move(layer))) {
            return fail("invalid or duplicate layer record");
        }
    }

    input >> std::ws;
    if (!input.eof()) {
        return fail("unexpected trailing data");
    }
    if (!validate(temporary, error)) {
        return false;
    }
    output = std::move(temporary);
    return true;
}


// ---- Depth (S20.91) ----------------------------------------
namespace {

std::string kind_name(EntryKind kind) {
    switch (kind) {
    case EntryKind::Layer: return "layer";
    case EntryKind::Preset: return "preset";
    case EntryKind::Template: return "template";
    }
    return "layer";
}

std::string folded(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(static_cast<char>(
            std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

bool contains_ci(std::string_view text, std::string_view pattern) {
    return contains_folded(text, pattern);
}

std::string profile_detail(const Profile& profile) {
    std::ostringstream out;
    out << static_cast<unsigned int>(profile.codec) << ';'
        << static_cast<unsigned int>(profile.pixel_format) << ';'
        << profile.width << ';' << profile.height << ';'
        << profile.fps_numerator << ';' << profile.fps_denominator;
    return out.str();
}

std::string profile_summary(const Profile& profile) {
    std::ostringstream out;
    out << profile.width << 'x' << profile.height << ' '
        << profile.fps_numerator << '/' << profile.fps_denominator
        << " fps "
        << (profile.codec == Codec::rle ? "rle" : "raw");
    return out.str();
}

std::string layer_detail(const VideoLayer& layer) {
    std::ostringstream out;
    out << layer.source << ';' << layer.first_frame << ';'
        << layer.last_frame << ';' << layer.stack_order << ';'
        << (layer.visible ? 1 : 0) << ';' << layer.opacity_milli;
    return out.str();
}

[[noreturn]] void refuse_missing(EntryKind kind,
                                 std::string_view name) {
    throw std::out_of_range(kind_name(kind) + " not found: " +
                            std::string(name));
}

void require_unlocked(bool locked, EntryKind kind,
                      std::string_view name) {
    if (locked) {
        throw std::invalid_argument(
            kind_name(kind) + " is locked: " + std::string(name) +
            " (unlock explicitly first)");
    }
}

bool entry_locked(const VideoDocument& doc, EntryKind kind,
                  std::string_view name, bool* exists) {
    *exists = true;
    switch (kind) {
    case EntryKind::Layer: {
        const auto* e = doc.layers.find(name);
        if (e == nullptr) { *exists = false; return false; }
        return e->locked;
    }
    case EntryKind::Preset: {
        const auto* e = doc.presets.find(name);
        if (e == nullptr) { *exists = false; return false; }
        return e->locked;
    }
    case EntryKind::Template: {
        const auto* e = doc.templates.find(name);
        if (e == nullptr) { *exists = false; return false; }
        return e->locked;
    }
    }
    *exists = false;
    return false;
}

template <typename Fn>
void mutate_meta(VideoDocument& doc, EntryKind kind,
                 std::string_view name, Fn&& fn) {
    switch (kind) {
    case EntryKind::Layer: {
        const auto* found = doc.layers.find(name);
        if (found == nullptr) refuse_missing(kind, name);
        VideoLayer copy = *found;
        fn(copy.locked, copy.favorite, copy.note, copy.tags);
        copy.tags = normalize_tags(copy.tags);
        if (!doc.layers.update(std::move(copy))) {
            throw std::invalid_argument("invalid layer meta");
        }
        return;
    }
    case EntryKind::Preset: {
        const auto* found = doc.presets.find(name);
        if (found == nullptr) refuse_missing(kind, name);
        Preset copy = *found;
        fn(copy.locked, copy.favorite, copy.note, copy.tags);
        copy.tags = normalize_tags(copy.tags);
        if (!doc.presets.update(std::move(copy))) {
            throw std::invalid_argument("invalid preset meta");
        }
        return;
    }
    case EntryKind::Template: {
        const auto* found = doc.templates.find(name);
        if (found == nullptr) refuse_missing(kind, name);
        VideoTemplate copy = *found;
        fn(copy.locked, copy.favorite, copy.note, copy.tags);
        copy.tags = normalize_tags(copy.tags);
        if (!doc.templates.update(std::move(copy))) {
            throw std::invalid_argument("invalid template meta");
        }
        return;
    }
    }
}

void order_remove(VideoDocument& doc, const std::string& key) {
    doc.order = registry_order(doc);
    doc.order.erase(std::remove(doc.order.begin(), doc.order.end(),
                                key),
                    doc.order.end());
}

void order_rename(VideoDocument& doc, const std::string& old_key,
                  const std::string& new_key) {
    doc.order = registry_order(doc);
    for (auto& key : doc.order) {
        if (key == old_key) key = new_key;
    }
}

std::string csv_escape(std::string_view value) {
    std::string out = "\"";
    for (const char c : value) {
        if (c == '"') out += "\"\"";
        else if (c == '\n' || c == '\r') out += ' ';
        else out += c;
    }
    out += '"';
    return out;
}

std::string join_tags(const std::vector<std::string>& tags) {
    std::string out;
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0U) out += ',';
        out += tags[i];
    }
    return out;
}

} // namespace

std::string entry_key(EntryKind kind, std::string_view name) {
    return kind_name(kind) + ":" + std::string(name);
}

std::vector<std::string> normalize_tags(
    const std::vector<std::string>& tags) {
    std::vector<std::string> out;
    for (const auto& raw : tags) {
        std::string tag = folded(raw);
        const auto begin = tag.find_first_not_of(" \t");
        const auto end = tag.find_last_not_of(" \t");
        if (begin == std::string::npos) continue;
        tag = tag.substr(begin, end - begin + 1U);
        if (std::find(out.begin(), out.end(), tag) == out.end()) {
            out.push_back(tag);
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> registry_order(const VideoDocument& doc) {
    std::vector<std::string> all;
    all.reserve(doc.layers.size() + doc.presets.size() +
                doc.templates.size());
    for (const auto& layer : doc.layers.list()) {
        all.push_back(entry_key(EntryKind::Layer, layer.id));
    }
    for (const auto& preset : doc.presets.list()) {
        all.push_back(entry_key(EntryKind::Preset, preset.name));
    }
    for (const auto& tpl : doc.templates.list()) {
        all.push_back(entry_key(EntryKind::Template, tpl.name));
    }
    std::unordered_set<std::string> known(all.begin(), all.end());
    std::unordered_set<std::string> seen;
    seen.reserve(all.size() * 2U);
    std::vector<std::string> out;
    out.reserve(all.size());
    for (const auto& key : doc.order) {
        if (known.contains(key) && seen.insert(key).second) {
            out.push_back(key);
        }
    }
    for (const auto& key : all) {
        if (seen.insert(key).second) out.push_back(key);
    }
    return out;
}

std::vector<SearchEntry> search_entries_ex(
    const VideoDocument& doc, const SearchQuery& query) {
    std::vector<SearchEntry> entries;
    const auto wanted_tags = normalize_tags(query.tags_any);
    auto accept = [&](SearchEntry entry,
                      std::string_view extra,
                      const auto& make_detail) {
        if (query.kind && entry.kind != *query.kind) return;
        if (query.favorites_only && !entry.favorite) return;
        if (query.locked_only && !entry.locked) return;
        if (!wanted_tags.empty()) {
            bool hit = false;
            for (const auto& tag : wanted_tags) {
                if (std::find(entry.tags.begin(), entry.tags.end(),
                              tag) != entry.tags.end()) {
                    hit = true;
                }
            }
            if (!hit) return;
        }
        if (!query.text.empty() &&
            !contains_ci(entry.name, query.text) &&
            !contains_ci(entry.description, query.text) &&
            !contains_ci(entry.note, query.text) &&
            !contains_ci(extra, query.text) &&
            !contains_ci(join_tags(entry.tags), query.text)) {
            return;
        }
        entry.detail = make_detail();
        entries.push_back(std::move(entry));
    };
    for (const auto& layer : doc.layers.list()) {
        accept(SearchEntry{EntryKind::Layer, layer.id, layer.name,
                           {}, layer.tags, layer.note, layer.locked,
                           layer.favorite},
               layer.source,
               [&] { return layer_detail(layer); });
    }
    for (const auto& preset : doc.presets.list()) {
        accept(SearchEntry{EntryKind::Preset, preset.name,
                           profile_summary(preset.profile), {},
                           preset.tags, preset.note, preset.locked,
                           preset.favorite},
               "",
               [&] { return profile_detail(preset.profile); });
    }
    for (const auto& tpl : doc.templates.list()) {
        accept(SearchEntry{EntryKind::Template, tpl.name,
                           profile_summary(tpl.profile) + " · " +
                               std::to_string(tpl.layers.size()) +
                               " layer",
                           {}, tpl.tags, tpl.note, tpl.locked,
                           tpl.favorite},
               "",
               [&] { return profile_detail(tpl.profile); });
    }
    std::unordered_map<std::string, std::size_t> ranks;
    if (query.order == SortOrder::Registry ||
        query.order == SortOrder::Favorite) {
        const auto order = registry_order(doc);
        ranks.reserve(order.size() * 2U);
        for (std::size_t i = 0; i < order.size(); ++i) {
            ranks.emplace(order[i], i);
        }
    }
    auto rank = [&](const SearchEntry& entry) {
        const auto it = ranks.find(entry_key(entry.kind, entry.name));
        return it == ranks.end() ? ranks.size() : it->second;
    };
    std::vector<std::string> folded_names;
    folded_names.reserve(entries.size());
    for (const auto& entry : entries) {
        folded_names.push_back(folded(entry.name));
    }
    std::vector<std::size_t> indices(entries.size());
    for (std::size_t i = 0; i < indices.size(); ++i) indices[i] = i;
    std::sort(indices.begin(), indices.end(),
              [&](std::size_t ia, std::size_t ib) {
                  const auto& a = entries[ia];
                  const auto& b = entries[ib];
                  switch (query.order) {
                  case SortOrder::NameAscending:
                      return folded_names[ia] < folded_names[ib] ||
                             (folded_names[ia] == folded_names[ib] &&
                              a.kind < b.kind);
                  case SortOrder::NameDescending:
                      return folded_names[ia] > folded_names[ib] ||
                             (folded_names[ia] == folded_names[ib] &&
                              a.kind < b.kind);
                  case SortOrder::KindThenName:
                      return a.kind < b.kind ||
                             (a.kind == b.kind &&
                              folded_names[ia] < folded_names[ib]);
                  case SortOrder::Registry:
                      return rank(a) < rank(b);
                  case SortOrder::Favorite:
                      if (a.favorite != b.favorite) return a.favorite;
                      return rank(a) < rank(b);
                  }
                  return false;
              });
    std::vector<SearchEntry> sorted;
    sorted.reserve(entries.size());
    for (const auto index : indices) {
        sorted.push_back(std::move(entries[index]));
    }
    entries = std::move(sorted);
    return entries;
}

void set_locked(VideoDocument& doc, EntryKind kind,
                std::string_view name, bool value) {
    // Explicit lock/unlock always reaches the entry.
    mutate_meta(doc, kind, name,
                [value](bool& locked, bool&, std::string&,
                        std::vector<std::string>&) {
                    locked = value;
                });
}

void set_favorite(VideoDocument& doc, EntryKind kind,
                  std::string_view name, bool value) {
    mutate_meta(doc, kind, name,
                [value](bool&, bool& favorite, std::string&,
                        std::vector<std::string>&) {
                    favorite = value;
                });
}

void set_note(VideoDocument& doc, EntryKind kind,
              std::string_view name, std::string note) {
    bool exists = false;
    require_unlocked(entry_locked(doc, kind, name, &exists), kind,
                     name);
    if (!exists) refuse_missing(kind, name);
    mutate_meta(doc, kind, name,
                [&note](bool&, bool&, std::string& slot,
                        std::vector<std::string>&) {
                    slot = note;
                });
}

void set_tags(VideoDocument& doc, EntryKind kind,
              std::string_view name,
              std::vector<std::string> tags) {
    bool exists = false;
    require_unlocked(entry_locked(doc, kind, name, &exists), kind,
                     name);
    if (!exists) refuse_missing(kind, name);
    auto normalized = normalize_tags(tags);
    std::string error;
    if (!valid_meta("", normalized, &error)) {
        throw std::invalid_argument(error);
    }
    mutate_meta(doc, kind, name,
                [&normalized](bool&, bool&, std::string&,
                              std::vector<std::string>& slot) {
                    slot = normalized;
                });
}

void move_entry(VideoDocument& doc, EntryKind kind,
                std::string_view name, std::size_t new_index) {
    bool exists = false;
    require_unlocked(entry_locked(doc, kind, name, &exists), kind,
                     name);
    if (!exists) refuse_missing(kind, name);
    auto order = registry_order(doc);
    const auto key = entry_key(kind, name);
    const auto it = std::find(order.begin(), order.end(), key);
    if (it == order.end() || new_index >= order.size()) {
        throw std::out_of_range("registry index out of range");
    }
    order.erase(it);
    order.insert(order.begin() +
                     static_cast<std::ptrdiff_t>(new_index),
                 key);
    doc.order = std::move(order);
}

void rename_entry(VideoDocument& doc, EntryKind kind,
                  std::string_view name, std::string new_name) {
    if (new_name.empty() || new_name == name) {
        throw std::invalid_argument("invalid new name");
    }
    bool exists = false;
    require_unlocked(entry_locked(doc, kind, name, &exists), kind,
                     name);
    if (!exists) refuse_missing(kind, name);
    VideoDocument next = doc;
    bool ok = false;
    switch (kind) {
    case EntryKind::Layer: {
        if (next.layers.contains(new_name)) {
            throw std::invalid_argument("layer id already exists: " +
                                        new_name);
        }
        // Rewrite template copies; locked holders refuse.
        for (const auto& tpl : next.templates.list()) {
            bool holds = false;
            for (const auto& layer : tpl.layers) {
                holds = holds || layer.id == name;
            }
            if (holds && tpl.locked) {
                throw std::invalid_argument(
                    "locked template holds layer: " + tpl.name);
            }
            if (holds) {
                VideoTemplate copy = tpl;
                for (auto& layer : copy.layers) {
                    if (layer.id == name) layer.id = new_name;
                }
                if (!next.templates.update(std::move(copy))) {
                    throw std::invalid_argument(
                        "template rewrite refused");
                }
            }
        }
        ok = next.layers.rename(name, new_name);
        break;
    }
    case EntryKind::Preset:
        if (next.presets.find(new_name) != nullptr) {
            throw std::invalid_argument("preset already exists: " +
                                        new_name);
        }
        ok = next.presets.rename(name, new_name);
        break;
    case EntryKind::Template:
        if (next.templates.find(new_name) != nullptr) {
            throw std::invalid_argument("template already exists: " +
                                        new_name);
        }
        ok = next.templates.rename(name, new_name);
        break;
    }
    if (!ok) throw std::invalid_argument("rename refused");
    order_rename(next, entry_key(kind, name),
                 entry_key(kind, new_name));
    doc = std::move(next);
}

void duplicate_entry(VideoDocument& doc, EntryKind kind,
                     std::string_view name, std::string new_name) {
    if (new_name.empty() || new_name == name) {
        throw std::invalid_argument("invalid duplicate name");
    }
    bool ok = false;
    switch (kind) {
    case EntryKind::Layer: {
        const auto* found = doc.layers.find(name);
        if (found == nullptr) refuse_missing(kind, name);
        VideoLayer copy = *found;
        copy.id = new_name;
        copy.name = found->name + " copy";
        copy.locked = false;
        ok = doc.layers.insert(std::move(copy));
        break;
    }
    case EntryKind::Preset: {
        const auto* found = doc.presets.find(name);
        if (found == nullptr) refuse_missing(kind, name);
        Preset copy = *found;
        copy.name = new_name;
        copy.locked = false;
        ok = doc.presets.insert(std::move(copy));
        break;
    }
    case EntryKind::Template: {
        const auto* found = doc.templates.find(name);
        if (found == nullptr) refuse_missing(kind, name);
        VideoTemplate copy = *found;
        copy.name = new_name;
        copy.locked = false;
        ok = doc.templates.insert(std::move(copy));
        break;
    }
    }
    if (!ok) {
        throw std::invalid_argument("duplicate refused (exists?)");
    }
    doc.order = registry_order(doc);
}

void remove_entry(VideoDocument& doc, EntryKind kind,
                  std::string_view name) {
    bool exists = false;
    require_unlocked(entry_locked(doc, kind, name, &exists), kind,
                     name);
    if (!exists) refuse_missing(kind, name);
    bool ok = false;
    switch (kind) {
    case EntryKind::Layer: ok = doc.layers.erase(name); break;
    case EntryKind::Preset: ok = doc.presets.erase(name); break;
    case EntryKind::Template:
        ok = doc.templates.erase(name);
        break;
    }
    if (!ok) refuse_missing(kind, name);
    order_remove(doc, entry_key(kind, name));
}

void add_preset_from_document(VideoDocument& doc, std::string name) {
    Preset preset;
    preset.name = name;
    preset.profile = doc.profile;
    preset.tags = {"user"};
    preset.note = "captured from document profile";
    if (!doc.presets.insert(std::move(preset))) {
        throw std::invalid_argument(
            "preset from document refused (exists?)");
    }
    doc.order = registry_order(doc);
}

void add_template_from_layers(VideoDocument& doc, std::string name) {
    VideoTemplate tpl;
    tpl.name = name;
    tpl.profile = doc.profile;
    tpl.layers = doc.layers.list();
    tpl.tags = {"user"};
    tpl.note = "captured from current layers";
    if (!doc.templates.insert(std::move(tpl))) {
        throw std::invalid_argument(
            "template from layers refused (exists?)");
    }
    doc.order = registry_order(doc);
}

std::size_t instantiate_template(VideoDocument& doc,
                                 std::string_view name,
                                 std::string_view id_prefix) {
    const auto* found = doc.templates.find(name);
    if (found == nullptr) refuse_missing(EntryKind::Template, name);
    VideoDocument next = doc;
    std::size_t added = 0;
    for (const auto& source : found->layers) {
        VideoLayer copy = source;
        copy.locked = false;
        std::string base = id_prefix.empty()
                               ? source.id
                               : std::string(id_prefix) + "-" +
                                     source.id;
        copy.id = base;
        for (int suffix = 2; next.layers.contains(copy.id);
             ++suffix) {
            copy.id = base + "-" + std::to_string(suffix);
        }
        if (!next.layers.insert(std::move(copy))) {
            throw std::invalid_argument(
                "template instantiate refused");
        }
        ++added;
    }
    next.order = registry_order(next);
    doc = std::move(next);
    return added;
}

BatchResult batch_entries(VideoDocument& doc,
                          const std::vector<std::string>& ids,
                          std::string_view op,
                          std::string_view value_text,
                          int value_int) {
    static const char* kOps[] = {"delete", "add-tag", "remove-tag",
                                 "favorite", "lock", "prefix-note",
                                 "visible"};
    bool known = false;
    for (const char* candidate : kOps) known = known || op == candidate;
    if (!known) {
        throw std::invalid_argument("unknown batch op: " +
                                    std::string(op));
    }
    if ((op == "add-tag" || op == "remove-tag")) {
        auto tags = normalize_tags({std::string(value_text)});
        std::string error;
        if (tags.size() != 1U || !valid_meta("", tags, &error)) {
            throw std::invalid_argument("invalid batch tag");
        }
    }
    BatchResult result;
    result.valid = true;
    std::vector<std::string> seen;
    for (const auto& id : ids) {
        if (std::find(seen.begin(), seen.end(), id) != seen.end()) {
            ++result.skipped;
            continue;
        }
        seen.push_back(id);
        const auto colon = id.find(':');
        if (colon == std::string::npos) {
            ++result.missing;
            continue;
        }
        const auto kind_text = id.substr(0, colon);
        const auto name = id.substr(colon + 1U);
        EntryKind kind = EntryKind::Layer;
        if (kind_text == "layer") kind = EntryKind::Layer;
        else if (kind_text == "preset") kind = EntryKind::Preset;
        else if (kind_text == "template") kind = EntryKind::Template;
        else {
            ++result.missing;
            continue;
        }
        bool exists = false;
        const bool locked = entry_locked(doc, kind, name, &exists);
        if (!exists) {
            ++result.missing;
            continue;
        }
        const bool unlock_op = op == "lock" && value_int == 0;
        if (locked && !unlock_op) {
            ++result.locked;
            continue;
        }
        try {
            if (op == "delete") {
                remove_entry(doc, kind, name);
            } else if (op == "add-tag" || op == "remove-tag") {
                const auto tag =
                    normalize_tags({std::string(value_text)}).front();
                mutate_meta(doc, kind, name,
                            [&](bool&, bool&, std::string&,
                                std::vector<std::string>& tags) {
                                if (op == "add-tag") {
                                    tags.push_back(tag);
                                } else {
                                    tags.erase(
                                        std::remove(tags.begin(),
                                                    tags.end(), tag),
                                        tags.end());
                                }
                            });
            } else if (op == "favorite") {
                set_favorite(doc, kind, name, value_int != 0);
            } else if (op == "lock") {
                if (locked == (value_int != 0)) {
                    ++result.skipped;
                    continue;
                }
                set_locked(doc, kind, name, value_int != 0);
            } else if (op == "prefix-note") {
                mutate_meta(doc, kind, name,
                            [&](bool&, bool&, std::string& note,
                                std::vector<std::string>&) {
                                note = std::string(value_text) + note;
                            });
            } else if (op == "visible") {
                if (kind != EntryKind::Layer) {
                    ++result.skipped;
                    continue;
                }
                const auto* found = doc.layers.find(name);
                VideoLayer copy = *found;
                copy.visible = value_int != 0;
                if (!doc.layers.update(std::move(copy))) {
                    ++result.skipped;
                    continue;
                }
            }
            ++result.changed;
        } catch (const std::exception&) {
            ++result.skipped;
        }
    }
    doc.order = registry_order(doc);
    return result;
}

VideoStats stats(const VideoDocument& doc) {
    VideoStats out;
    out.layers = doc.layers.size();
    out.presets = doc.presets.size();
    out.templates = doc.templates.size();
    auto note_entry = [&](EntryKind kind, const std::string& name,
                          bool locked, bool favorite,
                          const std::vector<std::string>& tags) {
        if (locked) ++out.locked;
        if (favorite) ++out.favorites;
        if (tags.empty()) {
            out.diagnostics.push_back("untagged " +
                                      entry_key(kind, name));
        }
    };
    std::map<std::string, std::size_t> display_names;
    for (const auto& layer : doc.layers.list()) {
        note_entry(EntryKind::Layer, layer.id, layer.locked,
                   layer.favorite, layer.tags);
        ++display_names[folded(layer.name)];
        if (layer.source.empty()) {
            out.diagnostics.push_back("empty source layer:" +
                                      layer.id);
        }
        if (!layer.visible) {
            out.diagnostics.push_back("invisible layer:" + layer.id);
        }
        if (layer.opacity_milli == 0U) {
            out.diagnostics.push_back("opacity 0 layer:" + layer.id);
        }
    }
    for (const auto& [name, count] : display_names) {
        if (count > 1U) {
            out.diagnostics.push_back("duplicate layer name: " + name);
        }
    }
    for (const auto& preset : doc.presets.list()) {
        note_entry(EntryKind::Preset, preset.name, preset.locked,
                   preset.favorite, preset.tags);
        if (!(preset.profile == doc.profile)) {
            out.diagnostics.push_back(
                "preset profile differs from document: " +
                preset.name);
        }
    }
    for (const auto& tpl : doc.templates.list()) {
        note_entry(EntryKind::Template, tpl.name, tpl.locked,
                   tpl.favorite, tpl.tags);
        if (tpl.layers.empty()) {
            out.diagnostics.push_back("empty template: " + tpl.name);
        }
        if (!(tpl.profile == doc.profile)) {
            out.diagnostics.push_back(
                "template profile differs from document: " +
                tpl.name);
        }
    }
    if (out.diagnostics.size() > 64U) {
        out.diagnostics.resize(64U);
    }
    out.issue_count = out.diagnostics.size();
    return out;
}

std::size_t favorite_tag_hits(
    const VideoDocument& doc,
    const std::vector<std::string>& tags) {
    const auto wanted = normalize_tags(tags);
    std::size_t hits = 0;
    auto count = [&](bool favorite,
                     const std::vector<std::string>& entry_tags) {
        if (!favorite) return;
        for (const auto& tag : wanted) {
            if (std::find(entry_tags.begin(), entry_tags.end(), tag) !=
                entry_tags.end()) {
                ++hits;
            }
        }
    };
    for (const auto& layer : doc.layers.list()) {
        count(layer.favorite, layer.tags);
    }
    for (const auto& preset : doc.presets.list()) {
        count(preset.favorite, preset.tags);
    }
    for (const auto& tpl : doc.templates.list()) {
        count(tpl.favorite, tpl.tags);
    }
    return hits;
}

std::string report(const VideoDocument& doc, int format) {
    if (format < 0 || format > 2) {
        throw std::invalid_argument("unknown report format");
    }
    SearchQuery query;
    query.order = SortOrder::Registry;
    const auto entries = search_entries_ex(doc, query);
    const auto summary = stats(doc);
    std::ostringstream out;
    if (format == 1) {
        out << "kind,name,description,tags,locked,favorite,note\n";
        for (const auto& entry : entries) {
            out << csv_escape(kind_name(entry.kind)) << ','
                << csv_escape(entry.name) << ','
                << csv_escape(entry.description) << ','
                << csv_escape(join_tags(entry.tags)) << ','
                << (entry.locked ? 1 : 0) << ','
                << (entry.favorite ? 1 : 0) << ','
                << csv_escape(entry.note) << '\n';
        }
        return out.str();
    }
    if (format == 2) {
        out << "# Video data report · " << doc.title << "\n\n"
            << "Layer " << summary.layers << " · preset "
            << summary.presets << " · template " << summary.templates
            << " · locked " << summary.locked << " · favorite "
            << summary.favorites << " · issue "
            << summary.issue_count
            << " · metadata only, no decoder/device/output, "
               "TX OFF\n\n"
            << "| kind | name | description | tags | locked | "
               "favorite |\n|---|---|---|---|---|---|\n";
        for (const auto& entry : entries) {
            out << "| " << kind_name(entry.kind) << " | "
                << entry.name << " | " << entry.description
                << " | " << join_tags(entry.tags) << " | "
                << (entry.locked ? "yes" : "no") << " | "
                << (entry.favorite ? "yes" : "no") << " |\n";
        }
        return out.str();
    }
    out << "Video data report · " << doc.title << '\n'
        << "profile " << profile_summary(doc.profile) << '\n'
        << "layer " << summary.layers << " preset " << summary.presets
        << " template " << summary.templates << " locked "
        << summary.locked << " favorite " << summary.favorites
        << " issue " << summary.issue_count
        << " · metadata only, no decoder/device/output, TX OFF\n";
    for (const auto& entry : entries) {
        out << entry_key(entry.kind, entry.name) << " · "
            << entry.description;
        if (!entry.tags.empty()) {
            out << " · tags " << join_tags(entry.tags);
        }
        if (entry.locked) out << " · locked";
        if (entry.favorite) out << " · favorite";
        if (!entry.note.empty()) out << " · " << entry.note;
        out << '\n';
    }
    for (const auto& issue : summary.diagnostics) {
        out << "issue: " << issue << '\n';
    }
    return out.str();
}

ImportResult import_policy(VideoDocument& doc,
                           std::string_view text,
                           ImportPolicy policy) {
    VideoDocument incoming;
    std::string error;
    if (!import_document(text, incoming, &error)) {
        throw std::invalid_argument("import refused: " + error);
    }
    ImportResult result;
    result.valid = true;
    auto conflicts = [&]() {
        std::size_t count = 0;
        for (const auto& layer : incoming.layers.list()) {
            count += doc.layers.contains(layer.id) ? 1U : 0U;
        }
        for (const auto& preset : incoming.presets.list()) {
            count += doc.presets.find(preset.name) != nullptr ? 1U
                                                               : 0U;
        }
        for (const auto& tpl : incoming.templates.list()) {
            count += doc.templates.find(tpl.name) != nullptr ? 1U
                                                              : 0U;
        }
        return count;
    };
    if (policy == ImportPolicy::Reject && conflicts() > 0U) {
        result.valid = false;
        result.skipped = conflicts();
        return result;
    }
    VideoDocument next = doc;
    auto unique_name = [](const std::string& base, auto exists) {
        std::string candidate = base + "-imported";
        for (int suffix = 2; exists(candidate); ++suffix) {
            candidate = base + "-imported-" + std::to_string(suffix);
        }
        return candidate;
    };
    for (auto layer : incoming.layers.list()) {
        const auto* existing = next.layers.find(layer.id);
        if (existing == nullptr) {
            if (next.layers.insert(layer)) ++result.added;
            else ++result.skipped;
        } else if (policy == ImportPolicy::SkipExisting ||
                   policy == ImportPolicy::Reject) {
            ++result.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->locked) ++result.skipped;
            else if (next.layers.update(layer)) ++result.replaced;
            else ++result.skipped;
        } else {
            layer.id = unique_name(layer.id, [&](const std::string& n) {
                return next.layers.contains(n);
            });
            layer.locked = false;
            if (next.layers.insert(layer)) ++result.renamed;
            else ++result.skipped;
        }
    }
    for (auto preset : incoming.presets.list()) {
        const auto* existing = next.presets.find(preset.name);
        if (existing == nullptr) {
            if (next.presets.insert(preset)) ++result.added;
            else ++result.skipped;
        } else if (policy == ImportPolicy::SkipExisting ||
                   policy == ImportPolicy::Reject) {
            ++result.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->locked) ++result.skipped;
            else if (next.presets.update(preset)) ++result.replaced;
            else ++result.skipped;
        } else {
            preset.name = unique_name(
                preset.name, [&](const std::string& n) {
                    return next.presets.find(n) != nullptr;
                });
            preset.locked = false;
            if (next.presets.insert(preset)) ++result.renamed;
            else ++result.skipped;
        }
    }
    for (auto tpl : incoming.templates.list()) {
        const auto* existing = next.templates.find(tpl.name);
        if (existing == nullptr) {
            if (next.templates.insert(tpl)) ++result.added;
            else ++result.skipped;
        } else if (policy == ImportPolicy::SkipExisting ||
                   policy == ImportPolicy::Reject) {
            ++result.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->locked) ++result.skipped;
            else if (next.templates.update(tpl)) ++result.replaced;
            else ++result.skipped;
        } else {
            tpl.name = unique_name(tpl.name,
                                   [&](const std::string& n) {
                                       return next.templates.find(
                                                  n) != nullptr;
                                   });
            tpl.locked = false;
            if (next.templates.insert(tpl)) ++result.renamed;
            else ++result.skipped;
        }
    }
    next.order = registry_order(next);
    doc = std::move(next);
    return result;
}

std::string layer_signature(const VideoLayer& layer) {
    std::ostringstream out;
    out << layer.source << '|' << layer.opacity_milli << '|'
        << (layer.last_frame - layer.first_frame) << '|'
        << join_tags(normalize_tags(layer.tags));
    return out.str();
}

LayerProposal propose_layer(const VideoDocument& doc,
                            const LayerRequest& request,
                            const TeachFeedback& teach) {
    const auto purpose = folded(request.purpose);
    struct Recipe {
        const char* keyword;
        const char* label;
        std::uint16_t opacity;
        std::uint64_t seconds;
        bool visible;
    };
    static const Recipe kRecipes[] = {
        {"background", "Background", 850, 60, true},
        {"ambient", "Ambient", 650, 90, true},
        {"loop", "Loop", 900, 30, true},
        {"logo", "Logo", 1000, 20, true},
        {"title", "Title", 1000, 12, true},
        {"text", "Text", 1000, 12, true},
        {"wash", "Wash", 700, 45, true},
        {"beam", "Beam", 800, 20, true},
        {"strobe", "Strobe-safe", 350, 8, true},
        {"flash", "Flash-safe", 350, 8, true},
        {"blackout", "Blackout", 0, 5, false},
    };
    const Recipe* recipe = nullptr;
    for (const auto& candidate : kRecipes) {
        if (purpose.find(candidate.keyword) != std::string::npos) {
            recipe = &candidate;
            break;
        }
    }
    const bool recognized = recipe != nullptr;
    const Recipe fallback{"generic", "Generic", 800, 30, true};
    if (recipe == nullptr) recipe = &fallback;

    LayerProposal proposal;
    auto& layer = proposal.layer;
    std::string slug;
    for (const char c : purpose) {
        const auto u = static_cast<unsigned char>(c);
        slug += std::isalnum(u) ? c : '-';
    }
    if (slug.empty()) slug = "generic";
    layer.id = "ai-" + slug;
    layer.name = std::string(recipe->label) + " AI";
    layer.source = "ai-proposal:" + slug;
    const std::uint64_t fps = doc.profile.fps_denominator == 0U
                                  ? 30U
                                  : std::max<std::uint64_t>(
                                        1U, doc.profile.fps_numerator /
                                                doc.profile
                                                    .fps_denominator);
    layer.first_frame = 0;
    layer.last_frame = recipe->seconds * fps;
    std::uint32_t max_stack = 0;
    for (const auto& existing : doc.layers.list()) {
        max_stack = std::max(max_stack, existing.stack_order);
    }
    layer.stack_order = doc.layers.size() == 0U ? 0U : max_stack + 1U;
    layer.visible = recipe->visible;
    layer.locked = false;
    layer.opacity_milli = recipe->opacity;
    layer.tags = normalize_tags(request.tags);
    if (std::find(layer.tags.begin(), layer.tags.end(), slug) ==
        layer.tags.end()) {
        layer.tags.push_back(slug);
        layer.tags = normalize_tags(layer.tags);
    }
    layer.note = "AI proposal (metadata only)";
    layer.favorite = request.favorite;

    // Teach: a rejected signature forces a variant.
    bool variant = false;
    if (std::find(teach.rejected_signatures.begin(),
                  teach.rejected_signatures.end(),
                  layer_signature(layer)) !=
        teach.rejected_signatures.end()) {
        variant = true;
        layer.id += "-alt";
        layer.name += " alt";
        layer.opacity_milli = static_cast<std::uint16_t>(
            layer.opacity_milli >= 150U ? layer.opacity_milli - 150U
                                        : layer.opacity_milli + 150U);
        layer.last_frame = layer.last_frame * 3U / 2U + fps;
    }
    for (int suffix = 2; doc.layers.contains(layer.id); ++suffix) {
        layer.id = "ai-" + slug + (variant ? "-alt" : "") + "-" +
                   std::to_string(suffix);
    }

    const auto hits = favorite_tag_hits(doc, layer.tags);
    int score = 45 + (recognized ? 25 : 5) +
                static_cast<int>(std::min<std::size_t>(hits, 4U)) * 5 +
                (request.favorite ? 5 : 0) - (variant ? 5 : 0);
    proposal.score = std::clamp(score, 1, 99);
    proposal.valid = validate_layer(layer);
    proposal.rationale =
        std::string(recognized ? "purpose recognized: "
                               : "generic purpose: ") +
        slug + ", favorite/tag hits " + std::to_string(hits) +
        (variant ? ", teach variant (rejected signature excluded)"
                 : "");
    std::ostringstream explain;
    explain << "inputs purpose=" << slug << " tags="
            << join_tags(layer.tags)
            << " favorite=" << (request.favorite ? 1 : 0)
            << " profile=" << profile_summary(doc.profile)
            << " score=" << proposal.score << " · " << proposal.rationale
            << " · envelope: metadata only, no file/decoder/device, "
               "output blocked, TX OFF";
    proposal.explain = explain.str();
    return proposal;
}

std::string preview_layer(const VideoDocument& doc,
                          const VideoLayer& layer) {
    std::string error;
    std::ostringstream out;
    out << "preview layer:" << layer.id << " · " << layer.name
        << " · " << layer.source << " · frame " << layer.first_frame
        << '-' << layer.last_frame << " · stack "
        << layer.stack_order << " · opacity " << layer.opacity_milli
        << "/1000 · " << (layer.visible ? "visible" : "hidden");
    if (!validate_layer(layer, &error)) {
        out << " · INVALID: " << error;
    } else if (doc.layers.contains(layer.id)) {
        out << " · duplicate id (apply refused)";
    } else {
        out << " · valid, apply = undoable intent";
    }
    out << " · metadata only, no decoder/device/output, TX OFF";
    return out.str();
}


} // namespace lumen::videodata
