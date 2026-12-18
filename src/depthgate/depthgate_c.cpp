#include "lumen/depthgate/depthgate_c.h"
#include "lumen/depthgate/depthgate.hpp"
int lumen_depthgate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::depthgate;
    Registry registry;
    auto demo = make_preset("demo", "S02.01");
    auto offline = make_preset("offline", "S36.01");
    if (demo.has_value()) registry.upsert(*demo);
    if (offline.has_value()) registry.upsert(*offline);
    int complete = 0;
    for (const auto& feature : registry.values())
        if (evaluate(feature).depth_complete) ++complete;
    auto hits = search(registry, "");
    auto encoded = encode_registry(registry);
    auto decoded = decode_registry(encoded);
    bool codec = decoded.has_value() && encode_registry(*decoded) == encoded;
    bool gate_ok = !registry.values().empty()
        && !evaluate(registry.values().front()).depth_complete;
    out[0]=static_cast<double>(registry.size());
    out[1]=2.0;
    out[2]=static_cast<double>(complete);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=gate_ok?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
