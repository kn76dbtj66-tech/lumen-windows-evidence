#include "lumen/venueinter/venueinter_c.h"
#include "lumen/venueinter/venueinter.hpp"
int lumen_venueinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::venueinter;
    InteractionRegistry registry;
    registry.upsert({"fx-1", "Wash 1", ObjectKind::fixture, {0, 6, 0}, {"wash"}, true, false});
    registry.upsert({"fx-2", "Wash 2", ObjectKind::fixture, {2, 6, 0}, {"wash"}, true, false});
    registry.upsert({"cam-1", "Camera FOH", ObjectKind::camera, {0, 2, 12}, {"foh"}, true, false});
    registry.select("fx-1", SelectionMode::replace);
    registry.select("fx-2", SelectionMode::add);
    Filter filter; filter.text = "wash";
    auto matches = registry.search(filter);
    auto batch = registry.batch_selected_translate({0, 0.5, 0});
    auto info = registry.accessible_info("fx-1");
    auto encoded = encode_profile(registry.profile("venue"));
    auto decoded = encoded ? decode_profile(*encoded) : std::nullopt;
    out[0] = static_cast<double>(registry.size());
    out[1] = static_cast<double>(registry.selected_ids().size());
    out[2] = static_cast<double>(matches.size());
    out[3] = static_cast<double>(batch.changed);
    out[4] = info.has_value() ? 1.0 : 0.0;
    out[5] = static_cast<double>(encoded ? encoded->size() : 0);
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}
