// Coordinator C ABI for Luna Max M12.02 session save/restore.
#include "lumen/sessave/sessave.hpp"
using namespace lumen::sessave;
extern "C" {
int lumen_sessave_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Snapshot s; s.workspace = "live"; s.page = "audio";
    s.selection = {3, 1, 2};
    s.executor_levels = {{"exec1", 0.8}};
    s.programmer_values = {{"dimmer", 0.5}};
    auto enc = encode(s);
    auto dec = enc ? decode(enc.value) : Result<Snapshot>{};
    bool roundtrip = dec && dec.value.workspace == "live" &&
                     dec.value.selection.size() == 3;
    bool corrupt = false;
    if (enc && enc.value.size() > 10) {
        Buffer bad = enc.value;
        bad[bad.size() / 2] ^= std::byte{0xFF};
        corrupt = !decode(bad);
    }
    AutosaveRing ring(3);
    auto w1 = ring.save(s);
    auto latest = ring.restore_latest();
    out[0] = enc ? 1 : 0;
    out[1] = roundtrip ? 1 : 0;
    out[2] = corrupt ? 1 : 0;
    out[3] = w1 ? 1 : 0;
    out[4] = latest && latest.value.page == "audio" ? 1 : 0;
    out[5] = static_cast<double>(ring.write_count());
    out[6] = static_cast<double>(CurrentVersion);
    return 7;
}
}
