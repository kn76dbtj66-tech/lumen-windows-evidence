#pragma once
// LUMEN hal10 umbrella header: DMX/RS-485 signal-integrity planning
// (reflections, stubs, rise-time eye budget), earthing/bonding/ground-loop
// planning (electrode resistance, adiabatic bond sizing, touch voltage
// under stated assumptions), and quantitative reliability planning
// (availability, mission reliability, k-out-of-n, Poisson spares).
// Planning/arithmetic only -- nothing here opens a device/socket, drives
// a transceiver, tests earth, polls health, transmits DMX/RF/network, or
// enables output (S39 / SAFETY.md).
#include "lumen/hal10/groundingplan.hpp"
#include "lumen/hal10/reliability.hpp"
#include "lumen/hal10/signalintegrity.hpp"
