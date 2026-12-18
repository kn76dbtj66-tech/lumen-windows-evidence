#include "lumen/fxdata/fxdata_c.h"
#include "lumen/fxdata/fxdata.hpp"
int lumen_fxdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::fxdata;
    auto registry = make_builtin_registry();
    auto templates = make_builtin_templates();
    auto effect = make_effect(registry, "phaser", "Lead phaser");
    std::string error;
    if (effect) { auto* wide = templates.find("wide-sweep");
        if (wide) apply_template(*effect, *wide, registry, &error); }
    Profile profile{"Night Show", effect ? std::vector<Effect>{*effect} : std::vector<Effect>{}};
    auto encoded = export_profile(profile, registry, &error);
    bool codec = encoded && import_profile(*encoded, registry, &error) &&
                 encode_profile(*import_profile(*encoded, registry, &error), registry, &error) == encoded;
    out[0]=static_cast<double>(registry.all().size());
    out[1]=static_cast<double>(templates.all().size());
    out[2]=effect?static_cast<double>(effect->parameters.size()):0.0;
    out[3]=effect?effect->parameters.at("depth"):0.0;
    out[4]=effect?effect->parameters.at("rate_hz"):0.0;
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
