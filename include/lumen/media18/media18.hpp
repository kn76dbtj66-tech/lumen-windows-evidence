#pragma once
// LUMEN media18 umbrella: particle-filter MOCK tracking (SIR, systematic
// resampling, ESS/entropy, deterministic simulated track), point-cloud
// octree MOCK (Morton codes, radius/kNN queries, voxel downsampling,
// PCA axis), marching-squares iso-contours (asymptotic-decider saddles,
// chained polylines, analytic mock fields) and motion maths MOCK
// (Bezier/B-spline paths, quaternion slerp, orientation tracks, easing).
// Demo/virtual only: no camera, sensor, scanner, PTZ/gimbal, GPU,
// display/projector/LED/DMX output — plans are suggest-only.
#include "lumen/media18/marching.hpp"
#include "lumen/media18/motion.hpp"
#include "lumen/media18/octree.hpp"
#include "lumen/media18/particle.hpp"
