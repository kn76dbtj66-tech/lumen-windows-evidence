#include "lumen/showrobust/showrobust_c.h"
#include "lumen/showrobust/showrobust.hpp"
#include <vector>
int lumen_showrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::showrobust;
    Show show{"Amber Night", {{1, "Intro", 4000}, {2, "Chorus", 8000}, {3, "Finale", 6000}}};
    auto issues = validate_show(show);
    auto encoded = encode(show);
    auto decoded = encoded.ok() ? decode(encoded.bytes) : DecodeResult{};
    auto corrupt_bytes = encoded.bytes;
    if (corrupt_bytes.size() > 20) corrupt_bytes[20] ^= 0xFF;
    auto corrupt = decode(corrupt_bytes);
    out[0] = static_cast<double>(show.cues.size());
    out[1] = static_cast<double>(issues.size());
    out[2] = static_cast<double>(encoded.bytes.size());
    out[3] = decoded.accepted() ? 1.0 : 0.0;
    out[4] = !corrupt.accepted() ? 1.0 : 0.0;
    out[5] = decoded.recovered ? 1.0 : 0.0;
    out[6] = decoded.show.has_value() && *decoded.show == show ? 1.0 : 0.0;
    return 7;
}
