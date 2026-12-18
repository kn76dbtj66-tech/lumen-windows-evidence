#include "lumen/cueinter/cueinter_c.h"
#include "lumen/cueinter/cueinter.hpp"
int lumen_cueinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::cueinter;
    CueInteractionRegistry registry;
    int events = 0;
    registry.set_accessibility_hook([&events](const AccessibilityEvent&) { ++events; });
    (void)registry.add({"c1", "Intro", true, {"music"}});
    (void)registry.add({"c2", "Chorus", true, {"music"}});
    (void)registry.add({"c3", "Finale", true, {"visual"}});
    CueFilter filter; filter.tag = "music";
    registry.set_filter(filter);
    (void)registry.select_all_visible();
    CuePatch patch; patch.enabled = false;
    auto batch = registry.batch_update(registry.selected_ids(), patch);
    auto profile = registry.profile();
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    out[0] = static_cast<double>(registry.cues().size());
    out[1] = static_cast<double>(registry.visible_ids().size());
    out[2] = static_cast<double>(registry.selected_ids().size());
    out[3] = static_cast<double>(batch.changed);
    out[4] = static_cast<double>(events);
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}
