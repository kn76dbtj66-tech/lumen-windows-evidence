#include "lumen/winevid/winevid_c.h"
#include "lumen/winevid/winevid.hpp"
int lumen_winevid_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::winevid;
    Registry registry;
    Feature feature;
    feature.id = "M1.01"; feature.name = "Virtual DMX";
    feature.status = Status::verified; feature.platform = "linux";
    feature.preset = "windows-core";
    registry.upsert_feature(feature);
    Feature impl;
    impl.id = "S36.01"; impl.name = "Windows packaging";
    impl.status = Status::implemented; impl.platform = "linux";
    registry.upsert_feature(impl);
    int eligible = 0;
    for (const auto& entry : registry.features())
        if (evaluate_windows_gate(entry.second).eligible) ++eligible;
    auto hits = registry.search(Query{});
    auto encoded = encode(registry);
    Registry restored; std::string error;
    bool codec = decode(encoded, restored, &error) && encode(restored) == encoded;
    bool gate_ok = eligible == 0;
    out[0]=static_cast<double>(registry.features().size());
    out[1]=static_cast<double>(registry.presets().size());
    out[2]=static_cast<double>(eligible);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=gate_ok?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
