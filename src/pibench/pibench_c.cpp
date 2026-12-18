#include "lumen/pibench/pibench_c.h"
#include "lumen/pibench/pibench.hpp"
int lumen_pibench_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::pibench;
    Registry registry; std::string error;
    for (auto& templ : built_in_templates()) registry.add_profile(templ, &error);
    auto profiles = registry.list_profiles();
    auto run = registry.run_synthetic(profiles.front().id, "run-demo", 8, &error);
    auto budget = check_budget(profiles.front(), *run);
    SearchOptions options; options.query = profiles.front().name;
    auto hits = registry.search(options);
    auto encoded = encode_profile(profiles.front(), &error);
    auto decoded = decode_profile(encoded, &error);
    bool codec = decoded.has_value() && encode_profile(*decoded, &error) == encoded;
    out[0]=static_cast<double>(registry.profile_count());
    out[1]=static_cast<double>(registry.run_count());
    out[2]=budget.passed?1.0:0.0;
    out[3]=static_cast<double>(run->samples.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}
