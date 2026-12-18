#pragma once
// LUMEN hal3 umbrella header: USB adapter profiles, USB-serial framing +
// mock serial port, Enttec Pro streaming codec + mock widget, RDM PID
// model + mock responder. Mock/model only -- nothing here enumerates
// hardware, opens a port, or transmits (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal3/enttec_pro.hpp"
#include "lumen/hal3/rdm_pid.hpp"
#include "lumen/hal3/serial_framing.hpp"
#include "lumen/hal3/usb_profiles.hpp"
