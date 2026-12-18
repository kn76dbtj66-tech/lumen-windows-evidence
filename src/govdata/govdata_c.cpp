#include "lumen/govdata/govdata_c.h"
#include "lumen/govdata/govdata.hpp"
int lumen_govdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::govdata;
    Profile profile = make_profile("S01.91");
    Feature data = make_feature("S01.91", "Governance depth model");
    apply_template(profile, "data", data);
    data.status = Status::Implemented; data.evidence = "src/govdata";
    profile.registry.add(data);
    Feature docs = make_feature("S01.90", "Governance documentation");
    apply_template(profile, "docs", docs);
    profile.registry.add(docs);
    Query query; query.text = "GOVERNANCE"; query.status = Status::Implemented;
    auto hits = search(profile, query);
    Feature complete = data;
    for (auto& item : complete.microfunctionalities) item.complete = true;
    for (auto& hook : complete.ai_hooks) hook.implemented = true;
    auto encoded = encode_profile(profile);
    bool codec = false;
    if (encoded) { auto decoded = decode_profile(*encoded);
        codec = decoded && encode_profile(*decoded) == encoded; }
    out[0]=static_cast<double>(profile.registry.entries().size());
    out[1]=static_cast<double>(profile.templates.size());
    out[2]=static_cast<double>(hits.size());
    out[3]=static_cast<double>(standard_microfunctionality_keys().size());
    out[4]=depth_complete(complete)?1.0:0.0;
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}
