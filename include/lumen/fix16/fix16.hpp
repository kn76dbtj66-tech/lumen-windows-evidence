#pragma once
// LUMEN fixture depth-16 layer (lumen::fix16): position-feedback
// planning (encoder quantisation bins and error bound, stepper /
// microstep / gear step size and rate, backlash deadband resting
// offset and approach-direction compensation, homing index offset
// and drift, repeatability statistics against a declared tolerance),
// mechanical shutter-blade planning (circular-segment open fraction
// for one blade and a symmetric pair, edge position for a target
// fraction, open-region centroid shift, transit times, pulse
// exposure vs wall clock, fastest full-open pulse rate), and
// moving-head swept-envelope clearance (conservative spherical
// envelope, tilt-range extent, plane/floor clearance, neighbour
// spacing, pairwise fleet report).
// Demo mode only: angles, fractions, clearances and verdicts are
// data; nothing homes, moves, flashes or hangs a fixture, emits DMX
// or enables physical output. Unknown values stay unknown and are
// named as such, never counted as on-target, fast enough or clear.
// No encoder accuracy, blade behaviour, head dimension, tolerance,
// dwell or required gap is built in: those are caller-declared.
#include "lumen/fix16/encoder.hpp"
#include "lumen/fix16/envelope.hpp"
#include "lumen/fix16/shutter.hpp"
