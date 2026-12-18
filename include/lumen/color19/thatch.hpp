#pragma once
// LUMEN color19 — scenic thatch / straw roofing: strand-direction
// shading, weathering to grey, rain saturation and drying, moss
// growth, coarse gloss. Virtual/parametric scenic planning only: not
// calibrated, not photometry. Distinct from color15 woven textile and
// color18 foliage.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color19 {
using color::Srgb;
struct ThatchPreset { const char* name; Srgb base; double strand01; double coarseness01; };
std::vector<ThatchPreset> thatchPresets();
std::optional<ThatchPreset> thatchByName(const std::string& name);
struct ThatchMatch { ThatchPreset thatch; double deltaE = 0; double runnerUpDeltaE = 0; };
ThatchMatch nearestThatch(const Srgb& baseColor);
// Light angle vs strand direction: 1+0.28*strand*cos(2*angle), so
// along-strand (0 deg) is brightest, across (90 deg) darkest.
// Inverse angle in [0,90]; NaN if factor unreachable / no strands.
double strandShadingFactor(const ThatchPreset& thatch, double angleDeg);
double strandAngleForFactor(const ThatchPreset& thatch, double factor);
Srgb thatchStrandColor(const ThatchPreset& thatch, double angleDeg);
// Weathering: 1-exp(-0.12*(0.25+exposure)*years); inverse (+inf at 1).
double thatchWeatheringFraction(double years, double exposure01);
double yearsForThatchWeathering(double fraction01, double exposure01);
Srgb weatheredThatchColor(const ThatchPreset& thatch, double years, double exposure01);
// Rain saturation vs mm: 1-exp(-mm*(0.5+coarseness)/8); inverse mm
// (+inf at 1). Drying: 1-exp(-hours*(0.1+0.3*sun)); inverse (+inf at 1).
double thatchSaturationFraction(const ThatchPreset& thatch, double rainMm);
double rainForThatchSaturation(const ThatchPreset& thatch, double fraction01);
Srgb wetThatchColor(const ThatchPreset& thatch, double rainMm);
double thatchDryingFraction(double hours, double sun01);
double hoursForThatchDrying(double fraction01, double sun01);
Srgb dryingThatchColor(const ThatchPreset& thatch, double rainMm, double hours, double sun01);
// Moss: 1-exp(-0.05*(0.2+shade)*months); inverse (+inf at 1).
double thatchMossFraction(double months, double shade01);
double monthsForThatchMoss(double fraction01, double shade01);
Srgb mossyThatchColor(const ThatchPreset& thatch, double months, double shade01);
double thatchGlossWidthDeg(const ThatchPreset& thatch);
Srgb thatchHighlightColor(const ThatchPreset& thatch, double angleFromSpecularDeg);
std::string explainThatch(const ThatchPreset& thatch);
} // namespace lumen::color19
