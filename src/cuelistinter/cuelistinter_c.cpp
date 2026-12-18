#include "lumen/cuelistinter/cuelistinter_c.h"
#include "lumen/cuelistinter/cuelistinter.hpp"
int lumen_cuelistinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::cuelistinter;
    InteractionModel model;
    CueList list; list.id = "main"; list.name = "Main";
    list.cues = {{"c1","Warm open",3000,0,true},{"c2","Cool wash",4000,500,true},{"c3","Warm finale",5000,0,false}};
    bool ok = model.registerList(list);
    ok = model.setActiveList("main") && ok;
    ok = model.setSelection("main", {"c1","c3"}, std::string("c3")) && ok;
    ok = model.setSearch("main", "warm") && ok;
    auto info = model.accessibilityListInfo("main");
    auto encoded = encodeProfile(model.profile());
    auto decoded = decodeProfile(encoded);
    const auto* st = model.state("main");
    out[0] = static_cast<double>(model.listIds().size());
    out[1] = 3.0;
    out[2] = st ? static_cast<double>(st->selected_cue_ids.size()) : 0.0;
    out[3] = static_cast<double>(model.visibleCueIds("main").size());
    out[4] = info ? static_cast<double>(info->item_count) : 0.0;
    out[5] = static_cast<double>(encoded.size());
    out[6] = (ok && decoded.profile.has_value() && encodeProfile(*decoded.profile) == encoded) ? 1.0 : 0.0;
    return 7;
}
