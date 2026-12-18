#include "lumen/vidinter/vidinter_c.h"
#include "lumen/vidinter/vidinter.hpp"
int lumen_vidinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::vidinter;
    InteractionRegistry registry;
    registry.add_layer({"layer-1", "Background", 0, true, false});
    MediaProfile profile; profile.id = "hd"; profile.container = "mp4";
    profile.video_codec = "h264"; profile.audio_codec = "aac";
    registry.put_profile(profile);
    registry.add_clip({"clip-a", "Intro loop", "intro.mp4", "layer-1", "hd", 0, 100, true});
    registry.add_clip({"clip-b", "Logo sting", "logo.mp4", "layer-1", "hd", 100, 50, true});
    registry.select_many({"clip-a", "clip-b"}, SelectionMode::Replace);
    ClipQuery query; query.text = "intro";
    auto matches = registry.search(query);
    auto label = registry.accessible_label("clip-a");
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    out[0] = static_cast<double>(registry.search().size());
    out[1] = static_cast<double>(registry.selected_ids().size());
    out[2] = static_cast<double>(matches.size());
    out[3] = static_cast<double>(registry.revision());
    out[4] = !label.empty() ? 1.0 : 0.0;
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded ? 1.0 : 0.0;
    return 7;
}
