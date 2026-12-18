// Coordinator C ABI for Luna Max S41.05 technician help model.
#include "lumen/convhelp/convhelp.hpp"
using namespace lumen::convhelp;
extern "C" {
int lumen_convhelp_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    KnowledgeIndex idx = make_demo_index();
    auto cue = ranked_lookup(idx, {"CUE"});
    auto patch = ranked_lookup(idx, {"fixture, patch"});
    auto none = ranked_lookup(idx, {"unmatched-tag"});
    auto back = decode_index(encode_index(idx));
    out[0] = static_cast<double>(idx.features.size());
    out[1] = !cue.empty() && cue.front().feature.id == "cue-preview" ? 1 : 0;
    out[2] = !patch.empty() && patch.front().feature.id == "fixture-patch" ? 1 : 0;
    out[3] = none.empty() ? 1 : 0;
    out[4] = static_cast<double>(idx.troubleshooting.size());
    out[5] = back && *back == idx ? 1 : 0;
    out[6] = !cue.empty() ? cue.front().score : 0;
    return 7;
}
}
