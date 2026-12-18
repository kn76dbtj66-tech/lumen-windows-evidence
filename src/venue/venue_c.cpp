// Coordinator C ABI for Luna Max S17.05 venue house-light.
#include "lumen/venue/venue.hpp"
using namespace lumen::venue;
extern "C" {
int lumen_venue_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Venue v;
    bool a = v.add_group({"stage-main", Zone::stage, 0.4, 0.2, {{0.6, 0.4, 0.2}}});
    bool b = v.add_group({"aud-main", Zone::audience, 0.3, 0.1, {{0.4, 0.2, 0.1}}});
    bool below = !v.set_group_level("stage-main", 0.1);
    v.set_daylight_schedule({{0, 0.0}, {720, 0.6}, {1200, 0.2}});
    bool show = v.apply_scene(ScenePreset::show) &&
                v.groups()[0].level >= v.groups()[0].egress_minimum;
    v.emergency_house_full();
    bool emerg = v.emergency_active() && v.groups()[1].level == 1.0;
    Venue restored;
    bool codec = Venue::decode(v.encode(), restored) &&
                 restored.groups().size() == 2;
    out[0] = a && b ? 1 : 0;
    out[1] = below ? 1 : 0;
    out[2] = v.ambient_daylight(720);
    out[3] = show ? 1 : 0;
    out[4] = emerg ? 1 : 0;
    out[5] = codec ? 1 : 0;
    out[6] = static_cast<double>(v.groups().size());
    return 7;
}
}
