#include "lumen/playdata/playdata_c.h"
#include "lumen/playdata/playdata.hpp"
int lumen_playdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::playdata;
    Registry registry;
    registry.upsert({"fx-2","Back","profile-a","",true,{{"mode","cool"}}});
    registry.upsert({"fx-1","Front","profile-a","",true,{{"mode","warm"}}});
    registry.upsert({"fx-3","Side","profile-b","",false,{{"mode","warm"}}});
    PresetLibrary presets;
    presets.upsert({"studio","Studio look","profile-b",{{"mode","stage"},{"level","42"}}});
    ExecutorQuery query; query.text = "WARM"; query.profile_id = "profile-a";
    auto hits = search_executors(registry, query, ExecutorSort::Name);
    PresetQuery pq; pq.text = "STAGE";
    auto preset_hits = search_presets(presets, pq);
    Surface surface{registry, presets};
    auto encoded = encode_surface(surface);
    bool codec = encoded && decode_surface(*encoded.value) &&
                 encode_surface(*decode_surface(*encoded.value).value).value == encoded.value;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(presets.size());
    out[2]=static_cast<double>(hits.size());
    out[3]=static_cast<double>(preset_hits.size());
    out[4]=static_cast<double>(registry.find("fx-1")->values.size());
    out[5]=encoded?static_cast<double>(encoded.value->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
