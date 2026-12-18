#pragma once
// LUMEN fixture depth-6 layer (lumen::fix6): instance/pixel expansion with
// patch addressing and selection expressions, fade planning between looks
// (behaviour classification, easing, snap timing, hazardous intermediates),
// and output-state evaluation ("why is it dark?"). Demo mode only: layouts,
// plans and evaluations are data; nothing here emits DMX or enables
// physical output. Unknown values stay unknown and are named as such.
#include "lumen/fix6/fade.hpp"
#include "lumen/fix6/instances.hpp"
#include "lumen/fix6/output_state.hpp"
