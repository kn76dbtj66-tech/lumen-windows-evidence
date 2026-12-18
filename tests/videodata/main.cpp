#include "lumen/videodata/videodata.hpp"

#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::videodata;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (!(condition)) {                                                \
            ++failures;                                                    \
            std::cerr << "CHECK FAIL: " #condition << '\n';                \
        }                                                                  \
    } while (false)

VideoLayer make_layer(
    std::string id,
    std::string name,
    std::string source,
    std::uint32_t order,
    std::uint64_t first,
    std::uint64_t last) {
    VideoLayer layer;
    layer.id = std::move(id);
    layer.name = std::move(name);
    layer.source = std::move(source);
    layer.stack_order = order;
    layer.first_frame = first;
    layer.last_frame = last;
    return layer;
}

} // namespace

int main() {
    Profile profile;
    profile.codec = Codec::raw;
    profile.pixel_format = PixelFormat::rgb8;
    profile.width = 2;
    profile.height = 1;
    profile.fps_numerator = 30;
    profile.fps_denominator = 1;

    const std::vector<std::uint8_t> frame{1, 2, 3, 4, 5, 6};
    const auto raw_packet = encode(profile, std::span<const std::uint8_t>(frame));
    CHECK(raw_packet.ok);
    const auto raw_decoded =
        decode(profile, std::span<const std::uint8_t>(raw_packet.data));
    CHECK(raw_decoded.ok);
    CHECK(raw_decoded.data == frame);

    auto rle_profile = profile;
    rle_profile.codec = Codec::rle;
    const std::vector<std::uint8_t> repeated{7, 7, 7, 7, 9, 9};
    const auto rle_packet =
        encode(rle_profile, std::span<const std::uint8_t>(repeated));
    CHECK(rle_packet.ok);
    const auto rle_decoded =
        decode(rle_profile, std::span<const std::uint8_t>(rle_packet.data));
    CHECK(rle_decoded.ok);
    CHECK(rle_decoded.data == repeated);
    CHECK(!encode(profile, std::span<const std::uint8_t>(repeated.data(), 5)).ok);
    CHECK(!decode(profile, std::span<const std::uint8_t>(rle_packet.data)).ok);

    VideoLayerRegistry registry;
    auto wash = make_layer("wash", "Warm Wash", "media/a", 2, 0, 20);
    auto key = make_layer("key", "Key Light", "media/b", 1, 10, 30);
    CHECK(registry.insert(wash));
    CHECK(registry.insert(key));
    CHECK(!registry.insert(wash));
    CHECK(registry.size() == 2U);
    CHECK(registry.find("wash") != nullptr);
    CHECK(registry.find("missing") == nullptr);

    LayerFilter filter;
    filter.text = "WARM";
    auto found = registry.query(filter, LayerSort::name);
    CHECK(found.size() == 1U);
    CHECK(found.front().id == "wash");

    filter = LayerFilter{};
    filter.visible = true;
    filter.first_frame = 15;
    filter.last_frame = 25;
    found = registry.query(filter, LayerSort::stack_order);
    CHECK(found.size() == 2U);

    found = registry.query(LayerFilter{}, LayerSort::name, false);
    CHECK(found.size() == 2U);
    CHECK(found.front().name == "Warm Wash");

    auto updated = wash;
    updated.name = "Updated Wash";
    CHECK(registry.update(updated));
    CHECK(registry.find("wash")->name == "Updated Wash");
    CHECK(!registry.erase("absent"));
    CHECK(registry.erase("wash"));
    CHECK(!registry.contains("wash"));

    VideoDocument document;
    document.title = "Studio\n:Scene";
    document.profile = profile;
    CHECK(document.layers.insert(key));
    CHECK(document.layers.insert(wash));
    CHECK(document.presets.insert(Preset{"compact", profile}));
    CHECK(!document.presets.insert(Preset{"compact", profile}));
    CHECK(document.presets.find("compact") != nullptr);

    VideoTemplate video_template;
    video_template.name = "starter";
    video_template.profile = rle_profile;
    video_template.layers.push_back(
        make_layer("base", "Base Video", "media/base", 0, 0, 100));
    CHECK(document.templates.insert(video_template));
    CHECK(document.templates.find("starter") != nullptr);

    std::string export_error;
    const auto serialized = export_document(document, &export_error);
    CHECK(!serialized.empty());
    CHECK(export_error.empty());
    CHECK(serialized == export_document(document));

    VideoDocument restored;
    std::string import_error;
    CHECK(import_document(serialized, restored, &import_error));
    CHECK(import_error.empty());
    CHECK(restored.title == document.title);
    CHECK(restored.profile == document.profile);
    CHECK(restored.layers.size() == document.layers.size());
    CHECK(restored.presets.find("compact") != nullptr);
    CHECK(restored.templates.find("starter") != nullptr);
    CHECK(restored.templates.find("starter")->layers.size() == 1U);
    CHECK(export_document(restored) == serialized);

    const auto saved_title = restored.title;
    CHECK(!import_document("not a document", restored));
    CHECK(restored.title == saved_title);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}
