// LUMEN S23.01 LTC timecode — C ABI implementation.
#include "lumen/timecode/timecode_c.h"
#include "lumen/timecode/timecode.hpp"

#include <algorithm>
#include <cstring>

using namespace lumen::timecode;

struct lumen_ltc_decoder {
    Decoder dec;
    lumen_ltc_decoder(int sr, int rate)
        : dec(sr, Rate(std::clamp(rate, 0, 3))) {}
};

namespace {
int fill(const std::vector<Frame>& frames, lumen_ltc_frame* out, int maxOut) {
    if (!out || maxOut <= 0) return 0;
    int n = int(std::min<std::size_t>(frames.size(), std::size_t(maxOut)));
    for (int i = 0; i < n; ++i) {
        const Frame& f = frames[i];
        out[i] = {f.tc.hours, f.tc.minutes, f.tc.seconds, f.tc.frames,
                  int(f.tc.rate), f.dropFrame ? 1 : 0,
                  f.colorFrame ? 1 : 0, f.direction, f.userBits,
                  f.measuredFps};
    }
    return n;
}
}  // namespace

extern "C" {

lumen_ltc_decoder* lumen_ltc_create(int sample_rate, int rate_code) {
    return new lumen_ltc_decoder(sample_rate, rate_code);
}
void lumen_ltc_destroy(lumen_ltc_decoder* dec) { delete dec; }
void lumen_ltc_reset(lumen_ltc_decoder* dec) {
    if (dec) dec->dec.reset();
}
int lumen_ltc_feed_float(lumen_ltc_decoder* dec, const float* samples, int n,
                         lumen_ltc_frame* out, int max_out) {
    if (!dec || !samples || n <= 0) return 0;
    return fill(dec->dec.feed({samples, std::size_t(n)}), out, max_out);
}
int lumen_ltc_feed_int16(lumen_ltc_decoder* dec, const int16_t* samples, int n,
                         lumen_ltc_frame* out, int max_out) {
    if (!dec || !samples || n <= 0) return 0;
    return fill(dec->dec.feedInt16({samples, std::size_t(n)}), out, max_out);
}
int lumen_ltc_flush(lumen_ltc_decoder* dec, lumen_ltc_frame* out, int max_out) {
    if (!dec) return 0;
    return fill(dec->dec.flush(), out, max_out);
}
void lumen_ltc_advance_silence(lumen_ltc_decoder* dec, int64_t samples) {
    if (dec) dec->dec.advanceSilence(samples);
}
int lumen_ltc_state(const lumen_ltc_decoder* dec) {
    if (!dec) return 0;
    return dec->dec.state() == LockState::Locked ? 1
           : dec->dec.state() == LockState::Freewheel ? 2 : 0;
}
int lumen_ltc_direction(const lumen_ltc_decoder* dec) {
    return dec ? dec->dec.direction() : 0;
}
double lumen_ltc_measured_fps(const lumen_ltc_decoder* dec) {
    return dec ? dec->dec.measuredFps() : 0.0;
}
uint64_t lumen_ltc_frames_decoded(const lumen_ltc_decoder* dec) {
    return dec ? dec->dec.framesDecoded() : 0;
}
int lumen_ltc_current_tc(const lumen_ltc_decoder* dec, char* buf, int buf_len) {
    if (!dec || !buf || buf_len < 12) return -1;
    auto tc = dec->dec.currentTc();
    if (!tc) return -1;
    std::string s = tc->toString();
    std::memcpy(buf, s.c_str(), s.size() + 1);
    return lumen_ltc_state(dec);
}
int lumen_ltc_encode(int rate_code, int hours, int minutes, int seconds,
                     int frames, int frame_count, int sample_rate,
                     float amplitude, uint32_t user_bits, int direction,
                     float* out, int capacity) {
    Timecode tc{hours, minutes, seconds, frames,
                Rate(std::clamp(rate_code, 0, 3))};
    auto pcm = encode(tc, frame_count, sample_rate, amplitude, user_bits,
                      direction);
    if (out && capacity > 0) {
        int n = int(std::min<std::size_t>(pcm.size(), std::size_t(capacity)));
        std::memcpy(out, pcm.data(), std::size_t(n) * sizeof(float));
    }
    return int(pcm.size());
}

}  // extern "C"
