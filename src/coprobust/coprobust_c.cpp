#include "lumen/coprobust/coprobust_c.h"
#include "lumen/coprobust/coprobust.hpp"
int lumen_coprobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::coprobust;
    Profile profile; profile.score_floor = 0.2;
    profile.suggestions.push_back({"cue-1","Use a concise cue",0.82});
    profile.suggestions.push_back({"cue-2","Group related controls",0.64});
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    auto sweep = mutation_sweep(encoded, 1234567U, 128U);
    auto score = score_suggestion({0.8,0.6,0.5,1.0});
    out[0] = static_cast<double>(profile.suggestions.size());
    out[1] = check_invariants(profile) ? 1.0 : 0.0;
    out[2] = static_cast<double>(encoded.size());
    out[3] = static_cast<double>(sweep.cases);
    out[4] = static_cast<double>(sweep.invariant_failures);
    out[5] = score.valid ? score.value : 0.0;
    out[6] = decoded.has_value() && encode_profile(*decoded) == encoded ? 1.0 : 0.0;
    return 7;
}
