#pragma once
// LUMEN media20 umbrella: spherical-harmonics lighting probe MOCK
// (orthonormal real SH to band 4, Fibonacci projection, irradiance,
// z-rotation, suggest-only order), BVH MOCK (median/binned-SAH build,
// closest/any-hit traversal, refit, brute-force verifier, suggest-only
// leaf size), Verlet cloth MOCK (structural/shear/bend constraints,
// pins, sphere colliders, suggest-only iterations) and stable-fluid
// MAC-grid smoke MOCK (semi-Lagrangian advection, Jacobi projection,
// suggest-only step). Demo/virtual only: no probe capture, renderer,
// fabric/fluid hardware, fogger/fan, GPU, display/projector/LED/DMX
// output — suggestions are never auto-applied.
#include "lumen/media20/bvh.hpp"
#include "lumen/media20/cloth.hpp"
#include "lumen/media20/fluid.hpp"
#include "lumen/media20/shprobe.hpp"
