/* LUMEN S23.01 LTC timecode — C ABI over lumen::timecode (see timecode.hpp).
   Rate codes: 0=24, 1=25, 2=29.97 drop-frame, 3=30.
   Generator output is a PCM buffer for test/demo; no audio device is opened. */
#ifndef LUMEN_TIMECODE_C_H
#define LUMEN_TIMECODE_C_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct lumen_ltc_decoder lumen_ltc_decoder;

typedef struct lumen_ltc_frame {
    int hours, minutes, seconds, frames;
    int rate_code;
    int drop_frame;
    int color_frame;
    int direction; /* +1 forward, -1 reverse, 0 unknown */
    uint32_t user_bits;
    double measured_fps;
} lumen_ltc_frame;

lumen_ltc_decoder* lumen_ltc_create(int sample_rate, int rate_code);
void lumen_ltc_destroy(lumen_ltc_decoder* dec);
void lumen_ltc_reset(lumen_ltc_decoder* dec);
/* Feed PCM; writes up to max_out decoded frames, returns count written. */
int lumen_ltc_feed_float(lumen_ltc_decoder* dec, const float* samples, int n,
                         lumen_ltc_frame* out, int max_out);
int lumen_ltc_feed_int16(lumen_ltc_decoder* dec, const int16_t* samples, int n,
                         lumen_ltc_frame* out, int max_out);
/* End-of-stream flush: completes a final frame if possible. */
int lumen_ltc_flush(lumen_ltc_decoder* dec, lumen_ltc_frame* out, int max_out);
void lumen_ltc_advance_silence(lumen_ltc_decoder* dec, int64_t samples);
/* 0 unlocked, 1 locked, 2 freewheel */
int lumen_ltc_state(const lumen_ltc_decoder* dec);
int lumen_ltc_direction(const lumen_ltc_decoder* dec);
double lumen_ltc_measured_fps(const lumen_ltc_decoder* dec);
uint64_t lumen_ltc_frames_decoded(const lumen_ltc_decoder* dec);
/* Extrapolated current TC as "HH:MM:SS:FF" (';' if drop). Returns state,
   or -1 when there is no current TC (buf untouched). */
int lumen_ltc_current_tc(const lumen_ltc_decoder* dec, char* buf, int buf_len);

/* Generator: returns samples needed; writes min(capacity, needed). */
int lumen_ltc_encode(int rate_code, int hours, int minutes, int seconds,
                     int frames, int frame_count, int sample_rate,
                     float amplitude, uint32_t user_bits, int direction,
                     float* out, int capacity);

#ifdef __cplusplus
}
#endif
#endif
