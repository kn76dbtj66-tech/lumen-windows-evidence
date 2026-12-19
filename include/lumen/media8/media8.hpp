#pragma once
// LUMEN media8 umbrella: restoration (noise/blocking/banding estimation,
// median/bilateral/temporal denoise, deblock, deband+dither, unsharp,
// deinterlace, stabilisation path/crop, suggest-only plan), immersive
// (equirect viewport/cubemap, fisheye conversion, stereo pack/unpack/
// convergence/depth synthesis/disparity), content analysis (histograms,
// adaptive scene cuts, keyframes, dHash duplicates, PSNR/SSIM-lite,
// contact sheets) and provenance (SHA-256/CRC-32 fixity manifests,
// sidecars, version graph, review annotations + approval gate,
// suggest-only retention). Demo/virtual only: no decoder, encoder,
// headset/display/projector/LED/DMX/network output, no file deletion.
#include "lumen/media8/analysis.hpp"
#include "lumen/media8/immersive.hpp"
#include "lumen/media8/provenance.hpp"
#include "lumen/media8/restoration.hpp"
