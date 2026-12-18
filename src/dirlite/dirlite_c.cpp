#include "lumen/dirlite/dirlite_c.h"
#include "lumen/dirlite/dirlite.hpp"
int lumen_dirlite_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::dirlite;
    ProfileRegistry registry;
    for (auto& preset : preset_profiles()) registry.add(preset);
    auto profiles = registry.search();
    IntentOutputModel model; IntentRequest request;
    request.value=0.8; request.confidence=0.9; request.explanation="demo";
    auto result = model.infer(profiles.front(), request);
    ProfileSearch search; search.text="demo";
    auto hits = registry.search(search);
    auto encoded = encode_profile(profiles.front());
    auto decoded = decode_profile(encoded);
    bool codec = decoded.has_value() && encode_profile(*decoded) == encoded;
    out[0]=static_cast<double>(profiles.size());
    out[1]=static_cast<double>(built_in_templates().size());
    out[2]=result.accepted?1.0:0.0;
    out[3]=static_cast<double>(result.adjustments.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}
