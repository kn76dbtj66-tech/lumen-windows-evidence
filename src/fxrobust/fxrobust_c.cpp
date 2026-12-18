#include "lumen/fxrobust/fxrobust_c.h"
#include "lumen/fxrobust/fxrobust.hpp"
#include <limits>
int lumen_fxrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::fxrobust;
    Profile profile;
    profile.state.generation = 42;
    profile.state.effects = {Effect{1, true, 0.75, 4.0, 0.25}, Effect{9, false, 0.0, 10.0, 1.0}};
    auto diagnostics = validate(profile.state);
    auto encoded = encode(profile);
    auto decoded = encoded.ok ? decode(encoded.bytes) : DecodeResult{};
    auto corrupt = encoded.bytes;
    if (corrupt.size() > 20) corrupt[20] ^= 1U;
    auto bad = decode(corrupt);
    EffectState broken;
    broken.effects = {Effect{0, true, std::numeric_limits<double>::quiet_NaN(), -1.0, 2.0},
                      Effect{8, true, 0.5, 2.0, 0.5}};
    auto recovered = recover(broken, RecoveryPolicy::DropInvalidEffects);
    out[0] = static_cast<double>(profile.state.effects.size());
    out[1] = static_cast<double>(diagnostics.size());
    out[2] = static_cast<double>(encoded.bytes.size());
    out[3] = decoded.ok ? 1.0 : 0.0;
    out[4] = !bad.ok ? 1.0 : 0.0;
    out[5] = recovered.accepted ? 1.0 : 0.0;
    out[6] = decoded.ok && decoded.profile.state == profile.state ? 1.0 : 0.0;
    return 7;
}
