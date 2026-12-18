// Coordinator C ABI for Luna Max M8.08 render quality scaling.
#include "lumen/qualit/qualit.hpp"
using namespace lumen::qualit;
extern "C" {
int lumen_qualit_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    model m(settings{quality_tier::high, true, false, std::nullopt, 16.6667});
    for (int i = 0; i < 3; ++i) m.sample_frame_time(25.0);
    bool stepped_down = m.active_tier() == quality_tier::medium;
    for (int i = 0; i < 8; ++i) m.sample_frame_time(8.0);
    bool stepped_up = m.active_tier() == quality_tier::high;
    m.set_manual_override(quality_tier::low);
    bool override_ok = m.active_tier() == quality_tier::low;
    auto lp = profile_for(quality_tier::ultra, true);
    bool low_power = !lp.haze && !lp.shadows && lp.beam_segments <= 16;
    auto back = decode_settings(encode_settings(m.configuration()));
    out[0] = stepped_down ? 1 : 0;
    out[1] = stepped_up ? 1 : 0;
    out[2] = override_ok ? 1 : 0;
    out[3] = low_power ? 1 : 0;
    out[4] = lp.resolution_scale;
    out[5] = back ? 1 : 0;
    out[6] = static_cast<double>(m.active_profile().beam_segments);
    return 7;
}
}
