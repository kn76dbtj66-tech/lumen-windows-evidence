#pragma once
// LUMEN media22 umbrella: Ising lattice MOCK (Metropolis sweeps,
// Onsager Tc / spontaneous magnetisation, domain walls, clusters,
// suggest-only temperature), Kuramoto ensemble MOCK (RK4, order
// parameter, mean-field Kc, suggest-only coupling), gravitational
// N-body MOCK (softened direct summation, KDK leapfrog, energy/
// virial diagnostics, presets, suggest-only timestep) and Bridson
// Poisson-disc MOCK (min-separation blue noise, fixed points,
// relaxation, suggest-only radius). Demo/virtual only: no materials,
// oscillator, ephemeris, placement or decoder claim and no sensor,
// display/projector/LED/DMX/network output — suggestions are never
// auto-applied.
#include "lumen/media22/discsample.hpp"
#include "lumen/media22/ising.hpp"
#include "lumen/media22/kuramoto.hpp"
#include "lumen/media22/nbody.hpp"
