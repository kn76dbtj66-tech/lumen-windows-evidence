#pragma once
// LUMEN net2 umbrella: Art-Net/sACN discovery model, universe-conflict
// detection, backup-console sync, wire parsers, listen-only receive
// engine + UDP listener feeding a virtual DMX monitor. No transmit API
// exists in this module; received data never reaches a physical output.
#include "lumen/net2/backup_sync.hpp"
#include "lumen/net2/common.hpp"
#include "lumen/net2/conflict.hpp"
#include "lumen/net2/discovery.hpp"
#include "lumen/net2/packet.hpp"
#include "lumen/net2/receiver.hpp"
#include "lumen/net2/udp_listener.hpp"
