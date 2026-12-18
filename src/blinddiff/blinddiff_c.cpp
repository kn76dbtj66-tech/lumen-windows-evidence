// Coordinator C ABI for Luna Max S10.05 blind programmer diff.
#include "lumen/blinddiff/blinddiff.hpp"
using namespace lumen::blinddiff;
extern "C" {
int lumen_blinddiff_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    ProgrammerState live{{{"wash1", "dimmer"}, 80}, {{"wash1", "red"}, 255}};
    ProgrammerState blind{{{"wash1", "dimmer"}, 50}, {{"spot2", "pan"}, 120}};
    Diff d = compute_diff(live, blind);
    MergePolicy pol; pol.strategy = MergeStrategy::PerAttribute;
    pol.per_attribute[{"wash1", "dimmer"}] = Side::Blind;
    auto plan = make_merge_plan(d, pol);
    auto applied = apply_to_virtual(live, plan);
    auto dec = decode_diff(encode_diff(d));
    out[0] = static_cast<double>(d.entries.size());
    out[1] = applied.state[{"wash1", "dimmer"}] == 50 ? 1 : 0;
    out[2] = static_cast<double>(applied.unresolved_conflicts.size());
    out[3] = dec && dec.diff == d ? 1 : 0;
    MergePolicy keep; keep.strategy = MergeStrategy::KeepBlind;
    auto full = apply_to_virtual(live, make_merge_plan(d, keep));
    out[4] = full.state.count({"spot2", "pan"}) ? 1 : 0;
    out[5] = full.state.count({"wash1", "red"}) ? 0 : 1;
    out[6] = compute_diff(live, live).entries.empty() ? 1 : 0;
    return 7;
}
}
