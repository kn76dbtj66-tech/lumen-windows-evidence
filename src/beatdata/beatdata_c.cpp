#include "lumen/beatdata/beatdata_c.h"
#include "lumen/beatdata/beatdata.hpp"
int lumen_beatdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::beatdata;
    Profile profile{"track1","Night Beat","Ada",180000,
        {{"grid-a",127.5,4,-10,0.8,{20,493}},{"grid-b",128.0,4,0,0.9,{0,469,938}}},
        {"house","late"},"demo"};
    Catalog catalog; std::string error;
    catalog.upsert_profile(profile, &error);
    catalog.add_preset({"four","Four count",120.0,4,0,0.75,{"steady"}}, &error);
    std::string encoded; encode_profile(profile, encoded, &error);
    Profile decoded; bool codec = decode_profile(encoded, decoded, &error) && decoded == profile;
    out[0]=static_cast<double>(catalog.profile_count());
    out[1]=static_cast<double>(catalog.presets().size());
    out[2]=static_cast<double>(profile.grids.size());
    out[3]=profile.grids.back().bpm;
    out[4]=static_cast<double>(profile.duration_ms)/1000.0;
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}
