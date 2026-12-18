// Coordinator C ABI for Luna Max S31.03 training reproducibility.
#include "lumen/repro/repro.hpp"
using namespace lumen::repro;
extern "C" {
int lumen_repro_demo(double* out, int cap) {
    if (!out || cap < 6) return -1;
    RunInputs in;
    in.root_seed = 42;
    in.synthetic_dataset_bytes = "synthetic-shows-v1";
    in.configuration_bytes = "lr=0.001;epochs=10";
    in.code_version = "lumen-2.03";
    in.hyperparameters = {{"lr", "0.001"}, {"epochs", "10"}};
    in.stages = {"data", "train", "eval"};
    auto m1 = build_manifest(in);
    auto m2 = build_manifest(in);
    RunInputs changed = in; changed.root_seed = 43;
    auto m3 = build_manifest(changed);
    out[0] = verify_same_manifest(m1, m2) ? 1 : 0;
    out[1] = verify_same_manifest(m1, m3) ? 1 : 0;
    out[2] = static_cast<double>(diff_manifests(m1, m3).size());
    out[3] = static_cast<double>(m1.stage_seeds.size());
    out[4] = canonical_json(m1).size() > 0 ? 1 : 0;
    out[5] = artifact_name(m1).size() > 0 ? 1 : 0;
    return 6;
}
}
