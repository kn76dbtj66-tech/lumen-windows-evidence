#pragma once
// LUMEN media11 umbrella: enhancement (histogram equalization, CLAHE,
// histogram matching, colour transfer, suggest-only white balance,
// guided filter/detail, anisotropic diffusion, non-local means,
// suggest-only enhancement plan), content-aware retargeting (energy
// maps with protection, DP seam carving remove/insert, content-aware
// resize, energy/seam overlays, suggest-only retarget plan),
// inpainting/seamless clone (diffusion + fast-marching inpainting,
// Poisson blending normal/mixed, defect-pixel detect/repair, boundary
// continuity) and dense optical flow (Horn-Schunck, Lucas-Kanade with
// confidence, block matching, flow warp + warp error, divergence/curl,
// dominant-motion compensation, forward-backward consistency,
// colour-wheel/arrow overlays). Demo/virtual only: no camera/PTZ,
// capture, display/projector/LED/DMX/network output — suggestions and
// plans are never auto-applied.
#include "lumen/media11/enhance.hpp"
#include "lumen/media11/flow.hpp"
#include "lumen/media11/inpaint.hpp"
#include "lumen/media11/retarget.hpp"
