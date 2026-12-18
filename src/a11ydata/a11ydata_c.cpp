#include "lumen/a11ydata/a11ydata_c.h"
#include "lumen/a11ydata/a11ydata.hpp"
int lumen_a11ydata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::a11ydata;
    Registry registry;
    auto basic = make_template("basic", "Basic", "it");
    auto contrast = make_preset("high-contrast", "contrast");
    auto motion = make_preset("reduced-motion", "motion");
    if (basic) registry.add(basic.value);
    if (contrast) registry.add(contrast.value);
    if (motion) registry.add(motion.value);
    SearchFilter filter; filter.locale = "it";
    auto hits = registry.search(filter);
    auto encoded = export_profiles(registry);
    auto restored = import_profiles(encoded);
    bool codec = restored && restored.value.size() == registry.size();
    out[0]=static_cast<double>(registry.size());
    out[1]=2.0;
    out[2]=basic?static_cast<double>(basic.value.help.size()):0.0;
    out[3]=contrast?static_cast<double>(contrast.value.text_scale):0.0;
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}
