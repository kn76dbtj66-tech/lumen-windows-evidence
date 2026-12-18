#include "lumen/phaserrobust/phaserrobust_c.h"
#include "lumen/phaserrobust/phaserrobust.hpp"
#include <cmath>
#include <limits>
int lumen_phaserrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::phaserrobust;
    Profile profile{1.5, 0.25, 0.8, 8, true};
    auto encoded = encode(profile);
    auto decoded = decode(encoded);
    int handled = 0, mutations = 0;
    for (std::size_t i = 0; i < encoded.size(); i += 3) {
        auto bad = encoded; bad[i] = bad[i] == '9' ? 'x' : '9'; ++mutations;
        auto r = decode(bad);
        if (!r.ok() || valid_profile(r.value)) ++handled;
    }
    Engine engine(profile);
    auto frame = engine.advance(0.5);
    engine.advance(std::numeric_limits<double>::quiet_NaN());
    auto sanitized = sanitize(Profile{std::numeric_limits<double>::infinity(), -2.0, 5.0, 0, true});
    out[0] = static_cast<double>(profile.stages);
    out[1] = valid_profile(profile) && valid_profile(sanitized.value) ? 1.0 : 0.0;
    out[2] = static_cast<double>(encoded.size());
    out[3] = mutations > 0 && handled == mutations ? 1.0 : 0.0;
    out[4] = static_cast<double>(handled);
    out[5] = engine.invariant() && frame.accepted ? 1.0 : 0.0;
    out[6] = decoded.ok() && encode(decoded.value) == encoded ? 1.0 : 0.0;
    return 7;
}
