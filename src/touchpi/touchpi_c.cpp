#include "lumen/touchpi/touchpi_c.h"
#include "lumen/touchpi/touchpi.hpp"
int lumen_touchpi_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::touchpi;
    Registry registry;
    for (auto& preset : Registry::presets()) registry.upsert(preset);
    auto all = registry.all();
    const Profile& first = all.front();
    auto issues = validate(first);
    auto hits = registry.search(first.name);
    auto encoded = Registry::encode(first);
    std::string error;
    auto decoded = Registry::decode(encoded, &error);
    bool codec = decoded.has_value() && Registry::encode(*decoded) == encoded;
    out[0]=static_cast<double>(all.size());
    out[1]=static_cast<double>(first.controls.size());
    out[2]=static_cast<double>(first.gestures.size());
    out[3]=static_cast<double>(issues.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}
