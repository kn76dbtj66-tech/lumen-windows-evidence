// Coordinator C ABI for Luna Max M9.06 timecode cue triggering.
#include "lumen/tccue/tccue.hpp"
using namespace lumen::tccue;
extern "C" {
int lumen_tccue_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    bool codec = encode(1800, {30, true}) == "00:01:00;02" &&
                 decode("00:01:00;02", {30, true}) == 1800;
    Engine e(10);
    bool set = e.set_cues({{"a", 100, true}, {"b", 200, true}});
    bool armed = e.arm(80);
    auto t1 = e.update(95);   // preroll: a triggers at 90
    auto t2 = e.update(95);   // no retrigger
    (void)e.update(50);  // scrub back
    auto t3 = e.update(210);  // b fires, a not again
    out[0] = codec ? 1 : 0;
    out[1] = set && armed ? 1 : 0;
    out[2] = static_cast<double>(t1.size());
    out[3] = static_cast<double>(t2.size());
    out[4] = static_cast<double>(t3.size());
    out[5] = t3.size() == 1 && t3[0].cue_id == "b" ? 1 : 0;
    out[6] = static_cast<double>(e.cues().size());
    return 7;
}
}
