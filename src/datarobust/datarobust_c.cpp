#include "lumen/datarobust/datarobust_c.h"
#include "lumen/datarobust/datarobust.hpp"
int lumen_datarobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::datarobust;
    auto verified = [](const char* id, const char* content, Split split, bool label) {
        Example e; e.id=id; e.content=content; e.split=split; e.label=label;
        e.provenance.status=ProvenanceStatus::verified;
        e.provenance.source="local test fixture";
        e.provenance.content_digest=fingerprint(e.content);
        return e;
    };
    Example blocked; blocked.id="unknown"; blocked.content="unverified unique";
    blocked.split=Split::validation; blocked.provenance.source="claimed";
    blocked.provenance.content_digest=fingerprint(blocked.content);
    std::vector<Example> dataset={verified("train-1","bright",Split::train,true),
        verified("val-1","dark",Split::validation,false), blocked};
    auto audit = audit_dataset(dataset);
    ModelProfile profile; profile.bias=-0.25; profile.weights={{"bright",1.0},{"dark",-1.0}};
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    auto sweep = run_mutation_sweep(profile, "bright", 32);
    auto evaluation = evaluate(profile, dataset, Split::validation);
    out[0] = static_cast<double>(audit.total);
    out[1] = static_cast<double>(audit.eligible_training);
    out[2] = static_cast<double>(audit.blocked_records);
    out[3] = audit.leakage_free() ? 1.0 : 0.0;
    out[4] = static_cast<double>(sweep.cases);
    out[5] = evaluation.accuracy;
    out[6] = decoded && encode_profile(*decoded.profile) == encoded ? 1.0 : 0.0;
    return 7;
}
