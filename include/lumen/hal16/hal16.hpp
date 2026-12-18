#pragma once
// LUMEN hal16 umbrella header: chain-hoist/rigging-point load
// planning, UPS ride-through planning, and firmware rollout
// planning. Planning/arithmetic only -- nothing here drives a hoist,
// switches a UPS, sheds a load, flashes firmware, opens a
// device/socket, transmits DMX/RF/network, or enables output
// (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal16/firmwareplan.hpp"
#include "lumen/hal16/hoistplan.hpp"
#include "lumen/hal16/upsplan.hpp"
