#pragma once
// LUMEN fixture depth-14 layer (lumen::fix14): prism/frost effect
// planning (image count/positions/separation, rotation, frost widening
// under declared flux conservation), DMX daisy-chain run planning
// against caller-declared limits (greedy segmentation, terminators,
// splitter ports, slack cut lists), and battery/wireless energy
// planning (runtime, show requirement, charge time, fleet verdict,
// longest-first charging schedule).
// Demo mode only: figures and verdicts are data; nothing here inserts
// or rotates a prism, patches or terminates a chain, charges a
// battery, emits DMX or enables physical output. Unknown values stay
// unknown and are named as such, never counted as ready, within limit
// or sufficient. No chain limit, usable fraction or derating is built
// in: those are caller-declared.
#include "lumen/fix14/battery.hpp"
#include "lumen/fix14/chain.hpp"
#include "lumen/fix14/prism.hpp"
