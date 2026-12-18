#pragma once
// LUMEN fixture depth-8 layer (lumen::fix8): pan/tilt axis calibration
// (measured points, piecewise-linear correction, gain/offset fit, soft
// limits, multi-fixture alignment), sensor telemetry & alarms (thresholds
// with hysteresis/debounce, staleness, trend projection, unit conversion),
// and usage counters / wear / service-due planning (sample integration
// with honest unknown gaps, counter deltas, fleet rollup). Demo mode
// only: calibrations, readings and counters are data; nothing here polls
// hardware, emits DMX or enables physical output. Unknown values stay
// unknown and are named as such.
#include "lumen/fix8/calibration.hpp"
#include "lumen/fix8/telemetry.hpp"
#include "lumen/fix8/wear.hpp"
