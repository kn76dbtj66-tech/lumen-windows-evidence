#pragma once
// LUMEN color20 — scenic bamboo culm: node banding, age yellowing,
// soak darkening, deterministic per-culm variation, waxy gloss.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry. Distinct from color19 thatch (loose straw strands) and
// color16 wood stain; bamboo is a segmented hollow culm.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color20 {
using color::Srgb;
struct BambooPreset { const char* name; Srgb base; double node01; double silica01; };
std::vector<BambooPreset> bambooPresets();
std::optional<BambooPreset> bambooByName(const std::string& name);
struct BambooMatch { BambooPreset bamboo; double deltaE = 0; double runnerUpDeltaE = 0; };
BambooMatch nearestBamboo(const Srgb& baseColor);
// Node band: phase01 is position along one internode (0 and 1 = node).
// factor = 1 - 0.35*node*exp(-(d/0.06)^2), d = distance to nearest node.
// Inverse returns that distance in [0,0.5]; NaN when factor unreachable
// (above 1 or below the node minimum); node-free culm: 0 at factor 1.
double bambooNodeFactor(const BambooPreset& bamboo, double phase01);
double bambooNodeDistanceForFactor(const BambooPreset& bamboo, double factor);
Srgb bambooNodeColor(const BambooPreset& bamboo, double phase01);
// Age yellowing (green culm -> straw): 1-exp(-0.12*(0.3+exposure)*years);
// inverse years (+inf at fraction 1).
double bambooYellowFraction(double years, double exposure01);
double yearsForBambooYellow(double fraction01, double exposure01);
Srgb yellowedBambooColor(const BambooPreset& bamboo, double years, double exposure01);
// Soak darkening: 1-exp(-0.18*(1.1-silica)*hoursWet); waxy silica skin
// slows uptake. Inverse hours (+inf at fraction 1).
double bambooSoakFraction(const BambooPreset& bamboo, double hoursWet);
double hoursForBambooSoak(const BambooPreset& bamboo, double fraction01);
Srgb soakedBambooColor(const BambooPreset& bamboo, double hoursWet);
// Deterministic per-culm variation, factor in [1-amount,1+amount].
double bambooCulmFactor(int culmIndex, double amount01);
Srgb bambooCulmColor(const BambooPreset& bamboo, int culmIndex, double amount01);
double bambooGlossWidthDeg(const BambooPreset& bamboo);
Srgb bambooHighlightColor(const BambooPreset& bamboo, double angleFromSpecularDeg);
std::string explainBamboo(const BambooPreset& bamboo);
} // namespace lumen::color20
