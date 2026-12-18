#pragma once
// LUMEN hal5 umbrella header: capability-aware assignment solver, two-step
// output-enable arm gate (authorisations/advisory steps only), and output
// load/pacing planner. Planning/diagnostics only -- nothing here transmits
// or enables output (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal5/armgate.hpp"
#include "lumen/hal5/assignment.hpp"
#include "lumen/hal5/loadplan.hpp"
