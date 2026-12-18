#pragma once
// LUMEN fixture depth-13 layer (lumen::fix13): strobe/flash timing
// planning against caller-declared limits, colour/gobo wheel motion
// (slot layout, shortest-path indexing, trapezoidal moves, spin), and
// outdoor/environmental planning (wind load and stability ratio, IP
// ratings, operating temperature).
// Demo mode only: figures and verdicts are data; nothing here flashes
// or moves a fixture, turns a wheel, anchors or powers anything, emits
// DMX or enables physical output. Unknown values stay unknown and are
// named as such, never counted as within limit, indexed, or stable.
// Strobe figures are not a photosensitivity/medical assessment and
// outdoor figures are not structural engineering (see disclaimers).
#include "lumen/fix13/outdoor.hpp"
#include "lumen/fix13/strobe.hpp"
#include "lumen/fix13/wheel.hpp"
