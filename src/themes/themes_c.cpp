// Coordinator C ABI for Luna Max S34.02 accessible themes.
#include "lumen/themes/themes.hpp"
using namespace lumen::themes;
extern "C" {
int lumen_themes_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Variant vars[] = {Variant::Normal, Variant::HighContrast,
                      Variant::Protanopia, Variant::Deuteranopia,
                      Variant::Tritanopia, Variant::Monochrome};
    int valid = 0;
    for (auto v : vars) if (validate_theme(create_theme(v)).valid) ++valid;
    Theme normal = create_theme(Variant::Normal);
    Theme hc = create_theme(Variant::HighContrast);
    auto diff = diff_themes(normal, hc);
    bool shapes = true;
    for (auto& st : normal.tokens.statuses)
        if (st.label.empty()) shapes = false;
    out[0] = valid;
    out[1] = contrast_ratio({255,255,255}, {0,0,0});
    out[2] = contrast_ratio(normal.tokens.text, normal.tokens.background);
    out[3] = static_cast<double>(diff.size());
    out[4] = shapes ? 1 : 0;
    out[5] = export_theme(hc).size() > 0 ? 1 : 0;
    out[6] = hc.text_contrast_gate;
    return 7;
}
}
