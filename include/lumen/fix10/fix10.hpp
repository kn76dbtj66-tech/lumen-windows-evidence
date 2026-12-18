#pragma once
// LUMEN fixture depth-10 layer (lumen::fix10): rigging load planning
// (simply-supported span statics, entered ratings, two-leg bridles),
// thermal heat-load planning (room heat, ventilation airflow, fixture
// ambient derating), and spares/reliability planning (independent-failure
// binomial from entered MTBF, spare counts for a confidence target).
// Demo mode only: plans and reports are data; nothing here suspends loads,
// switches power, polls hardware, emits DMX or enables physical output.
// Unknown values stay unknown and are named as such, never counted as
// zero, a fit, or a safe value. Rigging/thermal figures are planning
// estimates from entered data, not engineering designs.
#include "lumen/fix10/rigging.hpp"
#include "lumen/fix10/spares.hpp"
#include "lumen/fix10/thermal.hpp"
