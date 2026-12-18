#include "lumen/mcprobust/mcprobust_c.h"
#include "lumen/mcprobust/mcprobust.hpp"
int lumen_mcprobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::mcprobust;
    auto profile = default_profile();
    auto bytes = encode_profile(profile);
    auto decoded = decode_profile(bytes);
    auto sweep = mutation_sweep(bytes);
    bool deny = true;
    for (std::uint8_t raw = 1; raw <= 4; ++raw)
        deny = deny && evaluate_capability(raw) == CapabilityDecision::deny_protected;
    out[0] = static_cast<double>(bytes.size());
    out[1] = static_cast<double>(sweep.cases);
    out[2] = static_cast<double>(sweep.rejected);
    out[3] = static_cast<double>(sweep.accepted);
    out[4] = deny ? 1.0 : 0.0;
    out[5] = evaluate_capability(5) == CapabilityDecision::allow_local ? 1.0 : 0.0;
    out[6] = decoded && encode_profile(*decoded.profile) == bytes ? 1.0 : 0.0;
    return 7;
}
