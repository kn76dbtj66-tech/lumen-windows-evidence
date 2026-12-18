#pragma once
// LUMEN color20 — unglazed terracotta/clay: kiln firing colour, water
// absorption, salt efflorescence, chip core, speckle, matte gloss.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry, not ceramics/workshop advice. Distinct from color15
// ceramic glaze (glossy coated ware) and color17 plaster.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color20 {
using color::Srgb;
struct TerracottaPreset { const char* name; Srgb base; double porosity01; double iron01; };
std::vector<TerracottaPreset> terracottaPresets();
std::optional<TerracottaPreset> terracottaByName(const std::string& name);
struct TerracottaMatch { TerracottaPreset terracotta; double deltaE = 0; double runnerUpDeltaE = 0; };
TerracottaMatch nearestTerracotta(const Srgb& baseColor);
// Kiln maturity: logistic in firing temperature, midpoint 1000 C,
// scale 60 C. Inverse temperature: -inf at fraction 0, +inf at 1.
double terracottaKilnFraction(double tempC);
double tempForTerracottaKiln(double fraction01);
Srgb firedTerracottaColor(const TerracottaPreset& terracotta, double tempC);
// Water absorption: 1-exp(-0.08*(0.2+porosity)*minutesWet);
// inverse minutes (+inf at fraction 1).
double terracottaAbsorbFraction(const TerracottaPreset& terracotta, double minutesWet);
double minutesForTerracottaAbsorb(const TerracottaPreset& terracotta, double fraction01);
Srgb wetTerracottaColor(const TerracottaPreset& terracotta, double minutesWet);
// Salt efflorescence bloom: 1-exp(-0.05*(0.3+porosity)*months);
// inverse months (+inf at fraction 1).
double terracottaEfflorescenceFraction(const TerracottaPreset& terracotta, double months);
double monthsForTerracottaEfflorescence(const TerracottaPreset& terracotta, double fraction01);
Srgb efflorescedTerracottaColor(const TerracottaPreset& terracotta, double months);
// Chip exposing paler core: lightening factor 1+0.3*depth01.
// Inverse may exceed [0,1] (unreachable depth, honestly reported).
double terracottaChipFactor(double depth01);
double terracottaChipDepthForFactor(double factor);
Srgb chippedTerracottaColor(const TerracottaPreset& terracotta, double depth01);
// Deterministic per-grain speckle, factor in [1-amount,1+amount].
double terracottaSpeckleFactor(int grainIndex, double amount01);
Srgb terracottaSpeckleColor(const TerracottaPreset& terracotta, int grainIndex, double amount01);
double terracottaGlossWidthDeg(const TerracottaPreset& terracotta);
Srgb terracottaHighlightColor(const TerracottaPreset& terracotta, double angleFromSpecularDeg);
std::string explainTerracotta(const TerracottaPreset& terracotta);
} // namespace lumen::color20
