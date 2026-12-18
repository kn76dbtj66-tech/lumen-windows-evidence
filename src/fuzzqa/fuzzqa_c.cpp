// Coordinator C ABI for Luna Max M0.11 fuzz QA harness model.
#include "lumen/fuzzqa/fuzzqa.hpp"
using namespace lumen::fuzzqa;
extern "C" {
int lumen_fuzzqa_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    FunctionRegistry reg;
    SeedCorpus corpus;
    bool seeded = corpus.add("seed1", Bytes{3, 1, 2});
    std::vector<Property> props{
        make_idempotence("sort-idempotent", FunctionId::sort_bytes),
        make_invariant("sort-sorted", FunctionId::sort_bytes, InvariantId::sorted)};
    RunConfig cfg; cfg.seed = 7; cfg.iterations = 200;
    RunReport rep = run(props, reg, corpus, cfg);
    RunReport back;
    bool codec = RunReport::decode(rep.encode(), back) && back == rep;
    out[0] = seeded ? 1 : 0;
    out[1] = static_cast<double>(rep.executed);
    out[2] = static_cast<double>(rep.passed);
    out[3] = static_cast<double>(rep.failures.size());
    out[4] = rep.success() ? 1 : 0;
    out[5] = codec ? 1 : 0;
    out[6] = static_cast<double>(corpus.entries().size());
    return 7;
}
}
