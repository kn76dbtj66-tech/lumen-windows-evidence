#pragma once
// LUMEN hal4 umbrella header: adapter diagnostics monitors (sliding-window
// rates, explainable health, error classification), the stateful failover
// machine (debounce/recovery/cooldown/flap damping/pin/manual), and the
// fleet report + redacted support bundle, and the hot-plug registry diff
// (USB/network, virtual adapters only) + virtual loopback self-test.
// Nothing here touches physical hardware or enables physical output
// (AGENTS.md S39 / SAFETY.md); virtual output defaults OFF.
#include "lumen/hal4/diagnostics.hpp"
#include "lumen/hal4/failover.hpp"
#include "lumen/hal4/report.hpp"
#include "lumen/hal4/hotplug.hpp"
