// Coordinator C ABI for Luna Max M7.08 2D beam overlay.
#include "lumen/beam2d/beam2d.hpp"
using namespace lumen::beam2d;
extern "C" {
int lumen_beam2d_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Scene s;
    s.fixtures = {{1, -2, 0, 6, 0, 10, 30, 1.0},
                  {2, 2, 0, 6, 0, -10, 30, 1.0}};
    s.grid = {-6, -4, 6, 4, 49, 33};
    bool valid = validate(s);
    auto ov = build_overlay(s);
    auto dec = decode(encode(s));
    double peak = 0;
    if (ov) for (auto& g : ov->intensity_grid)
        if (g.intensity > peak) peak = g.intensity;
    out[0] = valid ? 1 : 0;
    out[1] = ov ? static_cast<double>(ov->beams.size()) : -1;
    out[2] = ov ? static_cast<double>(ov->intensity_grid.size()) : -1;
    out[3] = ov ? static_cast<double>(ov->hotspots.size()) : -1;
    out[4] = peak;
    out[5] = dec && dec->fixtures.size() == 2 ? 1 : 0;
    out[6] = ov && !ov->beams.empty() ? ov->beams[0].major_radius : -1;
    return 7;
}
}
