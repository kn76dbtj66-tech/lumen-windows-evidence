#include "lumen/fxinter/fxinter_c.h"
#include "lumen/fxinter/fxinter.hpp"
#include <vector>
int lumen_fxinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::fxinter;
    EffectRegistry registry;
    (void)registry.add({"fx1", "Circle Pan", "movement", {"music"}, false, 1.0});
    (void)registry.add({"fx2", "Color Chase", "color", {"music"}, false, 0.8});
    (void)registry.add({"fx3", "Strobe", "intensity", {"visual"}, false, 0.5});
    SearchFilter filter; filter.tag = "music";
    auto matches = registry.search(filter);
    std::vector<std::string_view> ids;
    for (const auto& e : matches) ids.push_back(e.id);
    auto batch = registry.set_enabled(ids, true);
    auto nodes = registry.accessibility_nodes();
    auto profile = registry.capture_profile("demo");
    auto encoded = encode_profile(profile);
    auto decoded = encoded ? decode_profile(*encoded) : std::nullopt;
    out[0] = static_cast<double>(registry.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed.size());
    out[3] = static_cast<double>(batch.missing.size());
    out[4] = static_cast<double>(nodes.size());
    out[5] = static_cast<double>(encoded ? encoded->size() : 0);
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}
