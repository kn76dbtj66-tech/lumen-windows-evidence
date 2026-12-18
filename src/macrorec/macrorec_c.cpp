// Coordinator C ABI for Luna Max S10.02 macro record/edit.
#include "lumen/macrorec/macrorec.hpp"
using namespace lumen::macrorec;
extern "C" {
int lumen_macrorec_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Macro m;
    bool r1 = m.record(0, "select", "1 THRU 8");
    bool r2 = m.record(500, "preset", "color.blue");
    bool bad = m.record(600, "tx.enable", "universe 1");
    bool ins = m.insert(1, {250, "intensity", "80"});
    bool re = m.reorder(2, 0);
    auto plan = m.playback_plan(2);
    Macro restored{};
    bool rt = Macro::decode(m.encode(), restored) &&
              restored.size() == m.size();
    out[0] = r1 && r2 ? 1 : 0;
    out[1] = bad ? 0 : 1;
    out[2] = ins && re ? 1 : 0;
    out[3] = static_cast<double>(m.size());
    out[4] = static_cast<double>(plan.size());
    out[5] = rt ? 1 : 0;
    out[6] = SafetyFilter::accepts({0, "laser.fire", ""}) ? 0 : 1;
    return 7;
}
}
