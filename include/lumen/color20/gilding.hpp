#pragma once
// LUMEN color20 — metal-leaf gilding: bole show-through under wear,
// tarnish of imitation leaf, crackle, per-leaf-square variation,
// burnish gloss. Virtual/parametric scenic planning only: not
// calibrated, not photometry, not conservation advice. Distinct from
// color18 mirror (continuous reflective sheet) and color15 patina
// (bulk metal surface); leaf is squares over a coloured bole ground.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color20 {
using color::Srgb;
struct GildingPreset { const char* name; Srgb base; double burnish01; double imitation01; };
std::vector<GildingPreset> gildingPresets();
std::optional<GildingPreset> gildingByName(const std::string& name);
struct GildingMatch { GildingPreset gilding; double deltaE = 0; double runnerUpDeltaE = 0; };
GildingMatch nearestGilding(const Srgb& baseColor);
// Bole show-through as leaf wears: 1-exp(-2.2*wear01). Inverse wear
// may exceed [0,1] (unreachable); +inf at fraction 1.
double gildingBoleFraction(double wear01);
double wearForGildingBole(double fraction01);
Srgb wornGildingColor(const GildingPreset& gilding, double wear01);
// Tarnish (imitation/brass leaf far faster than real gold):
// 1-exp(-0.03*(0.1+imitation)*(0.3+humidity)*months);
// inverse months (+inf at fraction 1).
double gildingTarnishFraction(const GildingPreset& gilding, double months, double humidity01);
double monthsForGildingTarnish(const GildingPreset& gilding, double fraction01, double humidity01);
Srgb tarnishedGildingColor(const GildingPreset& gilding, double months, double humidity01);
// Crackle from flexing (burnished leaf is more brittle here):
// 1-exp(-0.001*(0.3+burnish)*cycles); inverse cycles (+inf at 1).
double gildingCrackleFraction(const GildingPreset& gilding, double cycles);
double cyclesForGildingCrackle(const GildingPreset& gilding, double fraction01);
Srgb crackledGildingColor(const GildingPreset& gilding, double cycles);
// Deterministic per-leaf-square variation, factor in [1-amount,1+amount].
double gildingLeafFactor(int squareIndex, double amount01);
Srgb gildingLeafColor(const GildingPreset& gilding, int squareIndex, double amount01);
double gildingGlossWidthDeg(const GildingPreset& gilding);
Srgb gildingHighlightColor(const GildingPreset& gilding, double angleFromSpecularDeg);
std::string explainGilding(const GildingPreset& gilding);
} // namespace lumen::color20
