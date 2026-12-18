// Coordinator C ABI for Luna Max S29.08 look scoring (advisory only).
#include "lumen/lookscore/lookscore.hpp"
using namespace lumen::lookscore;
extern "C" {
int lumen_lookscore_demo(double* out, int cap) {
    if (!out || cap < 8) return -1;
    std::vector<Fixture> fx;
    for (int i = 0; i < 8; ++i) {
        Fixture f; f.id = "F" + std::to_string(i);
        double x = -3.5 + i;
        f.position = {x, 4.0, 0.0};
        f.target = {x * 0.6, 0.0, 1.0};
        f.color = i % 2 ? Color{0.2, 0.4, 1.0} : Color{1.0, 0.3, 0.6};
        f.intensity = i == 3 ? 1.0 : 0.6;
        f.safety_cap = 0.85;
        fx.push_back(f);
    }
    Score s = score(fx, Viewpoint{});
    bool tighten = true;
    for (auto& sg : s.suggestions)
        if (sg.recommended_intensity_cap > sg.current_intensity) tighten = false;
    out[0] = s.total; out[1] = s.composition; out[2] = s.coverage;
    out[3] = s.visibility; out[4] = s.color_harmony;
    out[5] = s.intensity_balance;
    out[6] = static_cast<double>(s.suggestions.size());
    out[7] = tighten ? 1 : 0;
    return 8;
}
}
