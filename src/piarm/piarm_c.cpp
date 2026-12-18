#include "lumen/piarm/piarm_c.h"
#include "lumen/piarm/piarm.hpp"
int lumen_piarm_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::piarm;
    Registry registry;
    int index = 0;
    for (const auto& preset : presets()) {
        auto profile = make_profile_from_preset(
            preset.id, "demo-" + std::to_string(index), preset.name,
            "lumen-arm64.tar", "synthetic-payload-" + std::to_string(index),
            "2026-12-18T00:00:00Z");
        if (profile.has_value()) registry.add(*profile);
        ++index;
    }
    auto profiles = registry.all();
    bool valid = !profiles.empty() && validate_profile(profiles.front()).ok;
    auto hits = registry.search(SearchOptions{});
    auto encoded = registry.export_all();
    Registry restored;
    bool codec = restored.import_all(encoded) && restored.export_all() == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(presets().size());
    out[2]=valid?1.0:0.0;
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=sha256("abc").size()==64?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
