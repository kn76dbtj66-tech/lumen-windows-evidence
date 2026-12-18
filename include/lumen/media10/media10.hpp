#pragma once
// LUMEN media10 umbrella: frequency domain (FFT/DFT, windows, spectral
// descriptors, 2D filtering, DCT + quantization planning, Haar
// wavelet), deterministic procedural synthesis (value/gradient/Worley
// noise, fBm, domain warp, marble/wood/plasma, tileable palettes),
// HDR/exposure (float frames, RGBE, bracket merge, EV stats with
// suggest-only correction, tone mapping, false-colour/zebra/peaking
// overlays) and stitching (phase correlation, template matching,
// overlap gain suggestion, feather/multi-band seams, min-cost seam,
// ghost score, panorama planning/render). Demo/virtual only: no
// camera/PTZ/display/projector/LED/DMX/network output — alignment and
// exposure suggestions are never auto-applied.
#include "lumen/media10/frequency.hpp"
#include "lumen/media10/hdr.hpp"
#include "lumen/media10/stitching.hpp"
#include "lumen/media10/synthesis.hpp"
