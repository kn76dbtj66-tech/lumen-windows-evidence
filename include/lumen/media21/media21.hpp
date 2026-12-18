#pragma once
// LUMEN media21 umbrella: Physarum agent MOCK (sense/rotate/move/
// deposit, diffusing trail, food attractants, suggest-only coverage
// parameters), wave-equation ripple-tank MOCK (leapfrog, CFL guard,
// boundaries/obstacles, energy, suggest-only step/speed), L-system
// MOCK (bounded rewriting, turtle branches, presets, suggest-only
// iteration budget) and GGX microfacet MOCK (Cook-Torrance, Smith,
// Schlick/exact Fresnel, furnace reflectance, suggest-only roughness).
// Demo/virtual only: no biological/acoustic/renderer claim and no
// sensor, transducer, plotter, GPU, display/projector/LED/DMX/network
// output — suggestions are never auto-applied.
#include "lumen/media21/lsystem.hpp"
#include "lumen/media21/microfacet.hpp"
#include "lumen/media21/physarum.hpp"
#include "lumen/media21/waveeq.hpp"
