#include "lumen/optrobust/optrobust_c.h"
#include "lumen/optrobust/optrobust.hpp"
#include <limits>
int lumen_optrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::optrobust;
    Profile profile;
    profile.name = "Beam demo";
    auto errors = validate(profile);
    auto encoded = encode(profile);
    auto decoded = encoded.ok ? decode(encoded.bytes) : DecodeResult{};
    auto corrupt = encoded.bytes;
    if (!corrupt.empty()) corrupt.back() ^= 1U;
    auto bad = decode(corrupt);
    Profile broken = profile;
    broken.beam.intensity = std::numeric_limits<double>::quiet_NaN();
    auto recovered = recover(broken);
    out[0] = static_cast<double>(errors.size());
    out[1] = static_cast<double>(recovered.repaired.size());
    out[2] = static_cast<double>(encoded.bytes.size());
    out[3] = decoded.ok ? 1.0 : 0.0;
    out[4] = !bad.ok ? 1.0 : 0.0;
    out[5] = recovered.changed ? 1.0 : 0.0;
    out[6] = decoded.ok && decoded.profile == profile ? 1.0 : 0.0;
    return 7;
}
