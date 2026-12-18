#pragma once
// LUMEN media12 umbrella: mathematical morphology (structuring elements,
// erode/dilate/open/close/gradient/top-hat/black-hat, reconstruction,
// h-minima/maxima, exact distance transform, skeletonisation, connected
// components, watershed), features (Harris/Shi-Tomasi/FAST, NMS +
// sub-pixel + orientation, pyramid, steered BRIEF descriptors, ratio +
// cross-check matching, deterministic RANSAC affine/homography), stereo
// depth (SAD/SSD/ZNCC disparity with sub-pixel + left-right consistency,
// median/hole fill, metric depth, point cloud + PLY, suggest-only rig
// plan) and burst/temporal (sub-pixel shift estimation, drizzle
// super-resolution, robust temporal fusion, flicker analysis/deflicker,
// suggest-only burst plan). Demo/virtual only: no camera/PTZ, capture,
// display/projector/LED/DMX/network output — plans and transforms are
// never auto-applied.
#include "lumen/media12/burst.hpp"
#include "lumen/media12/features.hpp"
#include "lumen/media12/morpho.hpp"
#include "lumen/media12/stereo.hpp"
