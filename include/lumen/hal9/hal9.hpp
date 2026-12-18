#pragma once
// LUMEN hal9 umbrella header: mains power planning (circuit loading,
// inrush, voltage drop, phase balancing, UPS sizing), network bandwidth
// planning (Art-Net/sACN frame arithmetic, unicast vs multicast flooding,
// link/fabric utilisation), and cable planning (inventory allocation,
// spares, cut-stock packing, run-length limits). Planning/arithmetic only
// -- nothing here opens a device/socket, transmits DMX/RF/network, switches
// power, tests a cable, or enables output (S39 / SAFETY.md).
#include "lumen/hal9/bandwidthplan.hpp"
#include "lumen/hal9/cableplan.hpp"
#include "lumen/hal9/powerplan.hpp"
