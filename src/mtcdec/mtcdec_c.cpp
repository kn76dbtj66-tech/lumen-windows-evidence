// Coordinator C ABI for Luna Max S23.02 MTC decode.
#include "lumen/mtcdec/mtcdec.hpp"
using namespace lumen::mtcdec;
extern "C" {
int lumen_mtcdec_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Decoder d;
    Timecode tc{1, 2, 3, 4, FrameRate::fps25};
    bool updated = false;
    for (std::uint8_t t = 0; t < 8; ++t) {
        auto p = Decoder::encode_quarter_frame(tc, t);
        if (p) updated = d.feed_quarter_frame((*p)[0], (*p)[1]).updated || updated;
    }
    bool qf = updated && d.current_timecode() && *d.current_timecode() == tc;
    auto ff = Decoder::encode_full_frame({5, 6, 7, 8, FrameRate::fps30});
    bool sysex = ff && d.feed_sysex(*ff).updated &&
                 d.current_timecode()->hours == 5;
    d.notify_dropout();
    bool retain = d.current_timecode().has_value() &&
                  d.direction() == Direction::unknown;
    out[0] = qf ? 1 : 0;
    out[1] = sysex ? 1 : 0;
    out[2] = retain ? 1 : 0;
    out[3] = Decoder::nominal_fps(FrameRate::fps29_97_drop);
    out[4] = Decoder::valid_timecode({0, 1, 0, 0, FrameRate::fps29_97_drop}) ? 0 : 1;
    out[5] = d.current_timecode() ? d.current_timecode()->minutes : -1;
    out[6] = d.current_timecode() ? d.current_timecode()->frames : -1;
    return 7;
}
}
