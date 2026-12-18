#include "lumen/patchrobust/patchrobust_c.h"
#include "lumen/patchrobust/patchrobust.hpp"
int lumen_patchrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::patchrobust;
    Profile profile{{Patch{1, "Key", 1, 1, 8}, Patch{2, "Wash", 1, 9, 16}}};
    auto report = validate_profile(profile);
    auto encoded = encode_profile(profile);
    auto decoded = encoded.ok() ? decode_profile(encoded.bytes) : DecodeResult{};
    auto corrupt = encoded.bytes;
    if (!corrupt.empty()) corrupt.back() ^= 0x80U;
    auto bad = decode_profile(corrupt);
    auto recovery = recovery_for(bad.errors);
    out[0] = static_cast<double>(profile.patches.size());
    out[1] = static_cast<double>(report.errors.size());
    out[2] = static_cast<double>(encoded.bytes.size());
    out[3] = decoded.ok() ? 1.0 : 0.0;
    out[4] = !bad.ok() ? 1.0 : 0.0;
    out[5] = recovery.action == RecoveryAction::Quarantine ? 1.0 : 0.0;
    out[6] = decoded.ok() && decoded.profile == profile ? 1.0 : 0.0;
    return 7;
}
