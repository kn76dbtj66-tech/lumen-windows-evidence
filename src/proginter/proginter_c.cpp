#include "lumen/proginter/proginter_c.h"
#include "lumen/proginter/proginter.hpp"
int lumen_proginter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::proginter;
    Registry registry;
    int events = 0;
    registry.set_accessibility_hook([&events](const AccessibilityEvent&) { ++events; });
    (void)registry.add({"pan", "Pan", "0", "position", true, true});
    (void)registry.add({"tilt", "Tilt", "0", "position", true, true});
    (void)registry.add({"dim", "Dimmer", "0", "intensity", true, true});
    (void)registry.set_selection({"pan", "tilt"});
    bool batch_ok = static_cast<bool>(registry.apply_selected({BatchKind::SetValue, "50"}));
    SearchFilter filter; filter.query = "pan"; filter.category = "position"; filter.selected_only = true;
    auto matches = registry.search(filter);
    auto encoded = registry.encode_profile();
    auto decoded = Registry::decode_profile(encoded);
    out[0] = static_cast<double>(registry.entries().size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(registry.selection().size());
    out[3] = batch_ok ? 1.0 : 0.0;
    out[4] = static_cast<double>(events);
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.status ? 1.0 : 0.0;
    return 7;
}
