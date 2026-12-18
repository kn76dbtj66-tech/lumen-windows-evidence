#pragma once
// LUMEN hal18 umbrella header: guy-wire/ground-anchor planning,
// lightning-protection (rolling sphere / down conductors /
// separation) planning, and snow/ice accretion load planning.
// Planning/arithmetic only -- nothing here installs or tensions a
// guy or anchor, installs or tests lightning protection, clears or
// heats snow/ice, opens a device/socket, transmits DMX/RF/network,
// or enables output (AGENTS.md S39 / SAFETY.md).
#include "lumen/hal18/anchorplan.hpp"
#include "lumen/hal18/lightningplan.hpp"
#include "lumen/hal18/snowplan.hpp"
