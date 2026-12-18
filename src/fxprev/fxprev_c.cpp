// Coordinator C ABI for Luna Max M6.07 effect preview.
#include "lumen/fxprev/fxprev.hpp"
#include <cmath>
using namespace lumen::fxprev;
extern "C" {
int lumen_fxprev_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Session s;
    s.duration_seconds = 4.0;
    s.fixtures = {{"left", {0.1, 0.2}, 0.0}, {"right", {0.9, 0.8}, 0.25}};
    Attributes v1{0.2, 4, 0, 0.2, 0.3, 0, 0}, v2{0.8, 8, 1, 0.2, 0.3, 0, 0};
    s.a.name = "A"; s.a.tracks = {{"left", {{0, v1}, {4, v2}}},
                                  {"right", {{0, v1}, {4, v2}}}};
    s.b = s.a; s.b.name = "B";
    bool valid = validate(s);
    bool tight = tighten_caps(s, {0.3, 3.0});
    Frame f = render(s, VariantSlot::a, 0.0);
    Comparison cmp = compare(s, 1.0);
    auto dec = decode(encode(s));
    out[0] = valid ? 1 : 0;
    out[1] = static_cast<double>(f.fixtures.size());
    out[2] = f.fixtures[0].values.strobe_hz;
    out[3] = tight && s.caps.max_intensity == 0.3 ? 1 : 0;
    out[4] = static_cast<double>(cmp.fixtures.size());
    out[5] = dec && dec->fixtures.size() == 2 ? 1 : 0;
    out[6] = std::abs(f.fixtures[1].values.intensity - 0.3) < 1e-9 ? 1 : 0;
    return 7;
}
}
