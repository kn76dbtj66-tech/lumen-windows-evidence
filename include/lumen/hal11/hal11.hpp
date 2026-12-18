#pragma once
// LUMEN hal11 umbrella header: EMC/cable-segregation planning (separation,
// shielding, ferrites, parallel-run coupling), fibre-optic link planning
// (loss budget, receiver margin/overload, modal bandwidth, dispersion),
// and mains power-quality planning (harmonics/THD, true PF, triplen
// neutral stacking, crest factor, inrush, PF correction).
// Planning/arithmetic only -- nothing here opens a device/socket, lights
// a transceiver, measures mains or emissions, transmits DMX/RF/network,
// or enables output (S39 / SAFETY.md).
#include "lumen/hal11/emcplan.hpp"
#include "lumen/hal11/fibreplan.hpp"
#include "lumen/hal11/powerquality.hpp"
