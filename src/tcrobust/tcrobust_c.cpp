#include "lumen/tcrobust/tcrobust_c.h"
#include "lumen/tcrobust/tcrobust.hpp"
int lumen_tcrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::tcrobust;
    Profile profile{Rate::fps2997_drop};
    Label label{0, 1, 0, 2};
    auto error = validate(profile, label);
    auto encoded = encode(profile, label, 42);
    auto decoded = encoded.ok() ? decode(encoded.packet) : DecodeResult{};
    auto corrupt = encoded.packet;
    corrupt.back() ^= 1U;
    auto bad = decode(corrupt);
    Synchronizer sync;
    auto event = sync.ingest(decoded, 100);
    out[0] = static_cast<double>(static_cast<int>(error));
    out[1] = static_cast<double>(packet_size);
    out[2] = decoded.ok() ? 1.0 : 0.0;
    out[3] = !bad.ok() ? 1.0 : 0.0;
    out[4] = static_cast<double>(static_cast<int>(event.state));
    out[5] = static_cast<double>(event.missed_frames);
    out[6] = decoded.ok() && decoded.sequence == 42 ? 1.0 : 0.0;
    return 7;
}
