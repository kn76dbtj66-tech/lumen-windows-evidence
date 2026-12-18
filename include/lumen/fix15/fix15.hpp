#pragma once
// LUMEN fixture depth-15 layer (lumen::fix15): front-accessory
// planning (gel stacks, barn-door cut angles, snoot/top-hat angles,
// gel-sheet shelf-packing cut plans, accessory fit against a declared
// clearance range), dimmer planning (declared curve families and
// inverses, bit-depth quantisation, low-end steps, fade jumps,
// PWM-vs-camera cycles/beat against a declared threshold,
// dim-to-warm Kelvin interpolation), and pan/tilt motion planning
// (trapezoidal profiles, distance/velocity at a time, peak velocity
// or acceleration for a target time, synchronised group arrival,
// angular deltas/turns/cable wrap, exponential settling).
// Demo mode only: figures and verdicts are data; nothing here cuts or
// fits an accessory, dims or moves a fixture, emits DMX or enables
// physical output. Unknown values stay unknown and are named as such,
// never counted as fitting, meeting a threshold or arriving on time.
// No gel transmission, banding threshold, clearance or motor limit is
// built in: those are caller-declared.
#include "lumen/fix15/accessories.hpp"
#include "lumen/fix15/dimmer.hpp"
#include "lumen/fix15/motion.hpp"
