#pragma once
// LUMEN hal17 umbrella header: ground-support ballast/wind-stability
// planning, overhead cable-span (catenary) planning, and
// test-instrument calibration/uncertainty planning.
// Planning/arithmetic only -- nothing here erects or ballasts a
// structure, rigs or tensions a span, calibrates an instrument,
// opens a device/socket, transmits DMX/RF/network, or enables
// output (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal17/ballastplan.hpp"
#include "lumen/hal17/calibplan.hpp"
#include "lumen/hal17/spanplan.hpp"
