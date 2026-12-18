#pragma once
// LUMEN hal12 umbrella header: conduit/tray fill+bend+pull planning,
// low-voltage DC distribution planning (drop/gauge/fuse/selectivity/
// battery), and surge-protection coordination planning (lead inductance,
// let-through margin, stage coordination). Planning/arithmetic only --
// nothing here pulls cable, energises a bus, injects a surge, opens a
// device/socket, transmits DMX/RF/network, or enables output
// (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal12/conduitplan.hpp"
#include "lumen/hal12/dcbusplan.hpp"
#include "lumen/hal12/surgeplan.hpp"
