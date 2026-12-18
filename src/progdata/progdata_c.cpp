#include "lumen/progdata/progdata_c.h"
#include "lumen/progdata/progdata.hpp"
int lumen_progdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::progdata;
    Profile profile; profile.name = "Studio Night";
    profile.registry.register_group(Group{"g1","Blue room",{5,2,5}});
    profile.registry.register_group(Group{"g2","Alpha",{2}});
    profile.registry.register_selection(Selection{"s1","Front",{8,3,8}});
    register_template(profile, Preset{"warm","Warm look",{{"dimmer",70},{"red",12}}});
    apply_template(profile, "warm", {9,2,9});
    auto hits = profile.registry.search_groups(SearchFilter{"BLUE"});
    auto encoded = export_profile(profile);
    bool codec = encoded.ok && import_profile(encoded.data).ok &&
                 encode_profile(import_profile(encoded.data).profile).data == encoded.data;
    out[0]=static_cast<double>(profile.registry.groups().size());
    out[1]=static_cast<double>(profile.registry.selections().size());
    out[2]=static_cast<double>(profile.templates.size());
    out[3]=static_cast<double>(profile.programmer.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=encoded.ok?static_cast<double>(encoded.data.size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
