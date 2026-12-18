#include "lumen/dirinter/dirinter_c.h"
#include "lumen/dirinter/dirinter.hpp"
int lumen_dirinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::dirinter;
    Registry registry;
    registry.add(Intent{"i1","wash",IntentKind::SetIntensity,0.5,0.9,true,"warm wash"});
    registry.add(Intent{"i2","beam",IntentKind::SetRate,0.7,0.85,true,"sweep"});
    registry.add(Intent{"i3","cap",IntentKind::TightenIntensityLimit,0.8,0.95,true,"safety cap"});
    registry.select("i1"); registry.select("i2");
    auto applied = registry.apply_selected();
    auto visible = registry.search(SearchFilter{"",std::nullopt,0.8,false});
    auto a11y = registry.accessibility_snapshot();
    auto encoded = Registry::encode(registry.profile());
    auto decoded = Registry::decode(encoded);
    out[0] = 3.0;
    out[1] = static_cast<double>(registry.selected_ids().size());
    out[2] = static_cast<double>(visible.size());
    out[3] = static_cast<double>(applied.applied.size());
    out[4] = static_cast<double>(a11y.intents.size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = decoded.has_value() && Registry::encode(*decoded) == encoded ? 1.0 : 0.0;
    return 7;
}
