#pragma once
// LUMEN hal8 umbrella header: wireless-DMX RF planning (link budget,
// Fresnel clearance, frequency coordination), clock/timecode sync planning
// (simplified BMCA election, holdover, drop-frame timecode), and rack
// thermal planning (airflow, derating, fan N-1). Planning/arithmetic only
// -- nothing here opens a radio/device/socket, transmits RF/DMX/network,
// disciplines a clock, drives a fan, or enables output (S39 / SAFETY.md).
#include "lumen/hal8/rfplan.hpp"
#include "lumen/hal8/syncplan.hpp"
#include "lumen/hal8/thermal.hpp"
