#pragma once
// LUMEN media6 umbrella: colour pipeline (3D LUTs/.cube, gamut, tone
// mapping, patch-fit suggestion), dynamic text (metrics/wrap/bitmap
// render, templates, ticker, lower thirds, SRT/WebVTT captions), output
// planning (mode timing, HDMI/DP link checks, canvas slicing/coverage/
// feathered virtual render, frame pacing) and media automation (daypart
// scheduling, interrupt stack, hysteresis/debounce/cooldown triggers).
// Demo/virtual only: no display/projector/LED/DMX/network output.
#include "lumen/media6/automation.hpp"
#include "lumen/media6/lut.hpp"
#include "lumen/media6/outputs.hpp"
#include "lumen/media6/text.hpp"
