#pragma once
// LUMEN fixture depth-20 layer (lumen::fix20): hanging-cable
// catenary planning (exact uniform catenary from span/sag: cable
// length, extra length, support angle, horizontal/max tension,
// clearance and length/tension inverses, labelled parabolic
// approximation), clamp/fastener preload & friction-slip planning
// (torque -> preload via entered nut factor, slip capacity via
// entered friction, required preload/torque for a factored load,
// utilisation/margin), and SDOF resonance planning (natural/damped
// frequency from stiffness or static deflection, damping from log
// decrement, transmissibility/amplification, isolation region,
// separation and frequency inverses).
// None duplicates fix2-fix19: fix9 planned electrical distribution,
// fix10 span statics from entered ratings, fix14 DMX chain topology,
// fix17 tilt-axis gravity torque, fix19 pendulum sway, static span
// deflection and drop arrest; cable shape, bolted-joint friction
// and elastic vibration were unmodelled.
// Demo mode only: lengths, tensions, preloads, frequencies and
// verdicts are data; nothing hangs, clamps, vibrates or powers a
// fixture or enables physical output. Unknown linear mass, nut
// factor, friction, stiffness/deflection or damping stay unknown
// and are named as such, never counted as clearing/holding/
// separated. No rating, clearance, material or limit is built in.
#include "lumen/fix20/catenary.hpp"
#include "lumen/fix20/clamp.hpp"
#include "lumen/fix20/resonance.hpp"
