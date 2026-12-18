#pragma once
// LUMEN media7 umbrella: frame interpolation/retiming (block-matching
// motion estimation, motion-compensated in-betweens, shutter blur, speed
// ramps, judder), embedded audio (channel mix matrices, gated loudness,
// true peak, lip sync, waveform/silence/fades), streaming/recording
// planning (ABR ladders, segment/GOP, ABR simulation, VBV, latency,
// protocol suggestion, file rotation) and media QC (black/freeze/bars/
// clipping/comb/cadence, aggregate report). Demo/virtual only: no
// decoder, encoder, audio device, network stream or physical output.
#include "lumen/media7/audioembed.hpp"
#include "lumen/media7/interpolation.hpp"
#include "lumen/media7/qc.hpp"
#include "lumen/media7/streaming.hpp"
