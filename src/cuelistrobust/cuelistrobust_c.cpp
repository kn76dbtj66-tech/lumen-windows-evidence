#include "lumen/cuelistrobust/cuelistrobust_c.h"
#include "lumen/cuelistrobust/cuelistrobust.hpp"
int lumen_cuelistrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::cuelistrobust;
    CueList list; list.cues = {{1,0,3000,800},{2,3000,4000,600},{3,7000,5000,1000}};
    list.total_duration_ms = 12000;
    auto enc = encode(list);
    auto dec = enc.ok() ? decode(enc.bytes) : DecodeResult{};
    int mutations_rejected = 0, mutations = 0;
    if (enc.ok()) for (std::size_t i = 0; i < enc.bytes.size(); i += 7) {
        auto bad = enc.bytes; bad[i] ^= 0xFF; ++mutations;
        if (!decode(bad).ok()) ++mutations_rejected;
    }
    auto timing = track(list, 4500);
    out[0] = static_cast<double>(list.cues.size());
    out[1] = validate(list) == Error::none ? 1.0 : 0.0;
    out[2] = static_cast<double>(enc.bytes.size());
    out[3] = mutations > 0 && mutations_rejected == mutations ? 1.0 : 0.0;
    out[4] = static_cast<double>(mutations_rejected);
    out[5] = timing.error == Error::none && timing.snapshot.active ? 1.0 : 0.0;
    out[6] = dec.ok() && dec.value == list ? 1.0 : 0.0;
    return 7;
}
