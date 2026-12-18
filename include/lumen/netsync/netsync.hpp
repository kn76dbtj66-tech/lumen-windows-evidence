#pragma once
// LUMEN netsync umbrella header — multi-console session sync model,
// conflict resolution and backup-console failover simulation.
// Virtual only: no sockets, nothing is transmitted (demo-mode safe).
#include "lumen/netsync/bus.hpp"
#include "lumen/netsync/common.hpp"
#include "lumen/netsync/conflict.hpp"
#include "lumen/netsync/document.hpp"
#include "lumen/netsync/failover.hpp"
#include "lumen/netsync/node.hpp"
#include "lumen/netsync/protocol.hpp"
#include "lumen/netsync/simulation.hpp"
