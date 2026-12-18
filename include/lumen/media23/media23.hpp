#pragma once
// LUMEN media23 umbrella: Lorenz attractor MOCK (RK4, perturbed twin,
// fixed points / Hopf threshold, suggest-only timestep), Abelian
// sandpile MOCK (parallel toppling, open/toroidal boundaries,
// avalanche diagnostics, suggest-only grid size), site-percolation
// MOCK (monotone-in-p occupation field, union-find clusters, spanning
// detection, suggest-only probability) and Hopfield memory MOCK
// (Hebbian/Storkey learning, async/sync recall, 0.138N capacity,
// suggest-only network size). Demo/virtual only: no forecast,
// granular, materials, neural or decoder claim and no sensor,
// display/projector/LED/DMX/network output — suggestions are never
// auto-applied.
#include "lumen/media23/hopfield.hpp"
#include "lumen/media23/lorenz.hpp"
#include "lumen/media23/percolation.hpp"
#include "lumen/media23/sandpile.hpp"
