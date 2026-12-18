#include "lumen/vidinter/vidinter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::vidinter;

namespace {
int checks = 0;
int passed = 0;

#define CHECK(expression)                                                        \
    do {                                                                         \
        ++checks;                                                                \
        if (expression) {                                                        \
            ++passed;                                                            \
        } else {                                                                 \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression << '\n'; \
        }                                                                        \
    } while (false)

MediaProfile make_profile() {
    MediaProfile profile;
    profile.id = "profile main";
    profile.container = "mkv";
    profile.direction = ProfileDirection::Both;
    profile.video_codec = "h264";
    profile.audio_codec = "aac";
    return profile;
}

Clip make_clip(std::string id, std::string name, std::string layer,
               std::int64_t start, std::string profile = "profile main") {
    Clip clip;
    clip.id = std::move(id);
    clip.name = std::move(name);
    clip.media_ref = "media/" + clip.id + ".mov";
    clip.layer_id = std::move(layer);
    clip.profile_id = std::move(profile);
    clip.start = start;
    clip.duration = 10;
    return clip;
}
} // namespace

int main() {
    const MediaProfile profile = make_profile();
    const std::string encoded = encode_profile(profile);
    const ProfileDecodeResult decoded = decode_profile(encoded);
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.value->id == profile.id);
    CHECK(decoded.value->video_codec == profile.video_codec);
    CHECK(decoded.value->fps_num == profile.fps_num);
    CHECK(!decode_profile("bad").value.has_value());
    CHECK(!decode_profile(encoded + "unexpected=value\n").value.has_value());

    InteractionRegistry registry;
    std::vector<AccessibilityEvent> events;
    registry.set_accessibility_hook(
        [&events](const AccessibilityEvent& event) { events.push_back(event); });

    CHECK(registry.add_layer(Layer{"main", "Main", 0, true, false}).ok);
    CHECK(registry.add_layer(Layer{"hidden", "Hidden", 1, false, false}).ok);
    CHECK(registry.put_profile(profile).ok);
    CHECK(registry.add_clip(make_clip("a", "Intro", "main", 0)).ok);
    CHECK(registry.add_clip(make_clip("b", "Credits", "main", 20)).ok);
    CHECK(registry.add_clip(make_clip("c", "Hidden scene", "hidden", 5)).ok);
    CHECK(!registry.add_clip(make_clip("missing-profile", "Invalid", "main", 0, "absent")).ok);
    CHECK(!registry.add_clip(make_clip("negative", "Invalid", "main", -1)).ok);

    CHECK(registry.select_many({"a", "b"}, SelectionMode::Replace).ok);
    CHECK(registry.selected_ids() == std::vector<std::string>({"a", "b"}));
    CHECK(registry.select_many({"a"}, SelectionMode::Toggle).ok);
    CHECK(registry.selected_ids() == std::vector<std::string>({"b"}));
    CHECK(!registry.select_many({"unknown"}, SelectionMode::Replace).ok);

    ClipQuery query;
    query.text = "CRED";
    CHECK(registry.search(query).size() == 1);
    query.text.clear();
    query.visible_only = true;
    CHECK(registry.search(query).size() == 2);
    query.visible_only = false;
    query.time_range = std::make_pair<std::int64_t, std::int64_t>(8, 12);
    CHECK(registry.search(query).size() == 2);
    query.time_range = std::make_pair<std::int64_t, std::int64_t>(12, 8);
    CHECK(registry.search(query).empty());

    CHECK(registry.select_many({"a", "b"}, SelectionMode::Replace).ok);
    CHECK(registry.set_selected_enabled(false).ok);
    query.time_range.reset();
    query.enabled = false;
    CHECK(registry.search(query).size() == 2);
    CHECK(registry.move_selected("hidden", 5).ok);
    CHECK(registry.clip("a")->start == 5);
    CHECK(registry.clip("b")->layer_id == "hidden");

    CHECK(registry.select_many({"a"}, SelectionMode::Replace).ok);
    CHECK(!registry.move_selected("main", -6).ok);
    CHECK(registry.clip("a")->start == 5);
    CHECK(registry.accessible_label("a").find("selected") != std::string::npos);
    CHECK(registry.accessibility_snapshot().size() == 3);

    CHECK(registry.set_layer_flags("hidden", false, true).ok);
    CHECK(!registry.set_selected_enabled(true).ok);
    CHECK(!registry.erase_selected().ok);
    CHECK(registry.set_layer_flags("hidden", false, false).ok);
    CHECK(registry.erase_selected().ok);
    CHECK(!registry.clip("a").has_value());
    CHECK(registry.revision() > 0);
    CHECK(!events.empty());
    CHECK(events.back().kind == EventKind::SelectionChanged);

    std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
    return passed == checks ? 0 : 1;
}
