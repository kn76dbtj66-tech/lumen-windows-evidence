#pragma once
// LUMEN diagnostics depth-2 umbrella header.
// DMX monitor analysis (per-frame stats, diffs, stuck/flicker/saturation
// detection over virtual snapshots) + frame timing statistics (percentiles,
// jitter, dropped-frame estimate, health grade) + combined report with
// text/JSON/explain renderings. Pure C++20 model, demo mode: nothing here
// transmits or mutates show state.
#include "lumen/diag2/dmx_monitor.hpp"
#include "lumen/diag2/frame_timing.hpp"
#include "lumen/diag2/report.hpp"
