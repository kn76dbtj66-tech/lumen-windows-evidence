#pragma once
// LUMEN fixture depth-19 layer (lumen::fix19): secondary-retention
// drop-arrest planning (drop energy/speed, distance-averaged and
// linear-spring peak arrest force, dynamic factors, arrest-distance
// / drop-height / mass inverses), suspended-fixture pendulum sway
// planning (small-angle period, displacement/rise/bottom speed and
// tension, declared per-cycle decay and settle time, length/angle
// inverses), and span deflection planning (Euler-Bernoulli centre
// deflection by superposition, end slope, off-centre point-load and
// uniform-load deflection curves, required-EI and max-load inverses).
// None duplicates fix2-fix18: fix10 planned span statics and
// explicitly left secondary safety, dynamics and deflection
// unmodelled, fix13 outdoor wind load, fix17 mount mislevel.
// Demo mode only: forces, periods, deflections and verdicts are
// data; nothing suspends, drops, swings, loads or powers a fixture
// or enables physical output. Unknown values stay unknown and are
// named as such, never counted as within limit or clearing a gap.
// No rating, force/deflection limit, clearance or material is built
// in: those are caller-declared.
#include "lumen/fix19/deflection.hpp"
#include "lumen/fix19/retention.hpp"
#include "lumen/fix19/sway.hpp"
