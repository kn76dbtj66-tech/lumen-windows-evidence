#include "lumen/videodata/videodata.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <locale>
#include <sstream>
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

void write_layer_record(
    std::ostream& output, std::string_view marker, const VideoLayer& layer) {
    output << marker << ' ';
    write_string(output, layer.id);
    write_string(output, layer.name);
    write_string(output, layer.source);
    output << layer.first_frame << ' ' << layer.last_frame << ' '
           << layer.stack_order << ' ' << (layer.visible ? 1 : 0) << ' '
           << (layer.locked ? 1 : 0) << ' ' << layer.opacity_milli << '\n';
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
    std::string* error) {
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
    return true;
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
        !preset.profile.validate()) {
        return false;
    }
    const auto key = preset.name;
    return presets_.emplace(key, std::move(preset)).second;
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
        !video_template.profile.validate()) {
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
    output << "LUMEN-VD 1\n";
    output << "title ";
    write_string(output, document.title);
    output << '\n';
    output << "profile ";
    write_profile_fields(output, document.profile);
    output << "\npresets " << document.presets.size() << '\n';
    for (const auto& preset : document.presets.list()) {
        output << "preset ";
        write_string(output, preset.name);
        write_profile_fields(output, preset.profile);
        output << '\n';
    }
    output << "templates " << document.templates.size() << '\n';
    for (const auto& video_template : document.templates.list()) {
        output << "template ";
        write_string(output, video_template.name);
        write_profile_fields(output, video_template.profile);
        output << ' ' << video_template.layers.size() << '\n';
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
        version != 1U) {
        return fail("unsupported video document format");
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
    if (!(input >> marker >> count) || marker != "presets" ||
        count > kMaxCatalogEntries) {
        return fail("invalid preset count");
    }
    for (std::uint64_t index = 0; index < count; ++index) {
        Preset preset;
        if (!(input >> marker) || marker != "preset" ||
            !read_string(input, preset.name, error) ||
            !read_profile_fields(input, preset.profile, error) ||
            !temporary.presets.insert(std::move(preset))) {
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
            !read_profile_fields(input, video_template.profile, error) ||
            !(input >> layer_count) || layer_count > kMaxEntries) {
            return fail("invalid template record");
        }
        for (std::uint64_t layer_index = 0;
             layer_index < layer_count;
             ++layer_index) {
            VideoLayer layer;
            if (!read_layer_record(input, "t-layer", layer, error)) {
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
        if (!read_layer_record(input, "layer", layer, error) ||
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

} // namespace lumen::videodata
