// Coordinator C ABI for Luna Max S04.03 history diff.
#include "lumen/histdiff/histdiff.hpp"
using namespace lumen::histdiff;
extern "C" {
int lumen_histdiff_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    History h;
    auto a = h.add("patch", {{"dimmer", "80"}, {"color", "blue"}});
    auto b = h.add("look2", {{"dimmer", "50"}, {"pan", "120"}});
    auto d = h.diff(a, b);
    h.undo();
    auto c = h.add("branch", {{"dimmer", "100"}, {"color", "blue"}});
    bool branch = h.is_branch(c) || h.last_add_was_branch();
    auto plan = h.plan_restore(a, {"dimmer"});
    State st = h.current()->state;
    bool applied = plan && h.apply_restore(*plan, st) && st["dimmer"] == "80";
    auto dec = decode(h.encode());
    out[0] = d ? static_cast<double>(d->added.size() + d->removed.size() +
                                     d->changed.size()) : -1;
    out[1] = branch ? 1 : 0;
    out[2] = applied ? 1 : 0;
    out[3] = dec && dec->snapshots().size() == 3 ? 1 : 0;
    out[4] = static_cast<double>(h.snapshots().size());
    out[5] = d && d->changed.count("dimmer") ? 1 : 0;
    out[6] = d && d->added.count("pan") && d->removed.count("color") ? 1 : 0;
    return 7;
}
}
