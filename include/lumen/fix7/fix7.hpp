#pragma once
// LUMEN fixture depth-7 layer (lumen::fix7): rig-level DMX address
// allocation planning (locked/grouped/aligned requests, reserved ranges,
// fragmentation, DIP switches), attribute dependency/interlock analysis
// (gating chains, snapshot findings, safe apply order), and multi-source
// frame merge (HTP/LTP/priority/guarded policies with per-slot
// provenance). Demo mode only: plans, findings and frames are data;
// nothing here emits DMX or enables physical output. Unknown values stay
// unknown and are named as such.
#include "lumen/fix7/addressing.hpp"
#include "lumen/fix7/dependencies.hpp"
#include "lumen/fix7/frame_merge.hpp"
