#pragma once
// LUMEN color20 — scenic cast concrete: curing lightening,
// carbonation front, rust staining, exposed aggregate, matte gloss.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry, not structural/materials advice. Distinct from
// color17 plaster (fine finish coat) and color11 memory-colour
// "concrete" (a recalled-colour swatch, not a material model).
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color20 {
using color::Srgb;
struct ConcretePreset { const char* name; Srgb base; double aggregate01; double porosity01; };
std::vector<ConcretePreset> concretePresets();
std::optional<ConcretePreset> concreteByName(const std::string& name);
struct ConcreteMatch { ConcretePreset concrete; double deltaE = 0; double runnerUpDeltaE = 0; };
ConcreteMatch nearestConcrete(const Srgb& baseColor);
// Curing: dark wet-cast lightens toward base, 1-exp(-0.12*days);
// inverse days (+inf at fraction 1).
double concreteCureFraction(double days);
double daysForConcreteCure(double fraction01);
Srgb curedConcreteColor(const ConcretePreset& concrete, double days);
// Carbonation front advances with sqrt(time):
// fraction = min(1, 0.18*(0.4+porosity)*sqrt(years)).
// Inverse years finite at fraction 1 (when the front completes);
// NaN above 1 (unreachable).
double concreteCarbonationFraction(const ConcretePreset& concrete, double years);
double yearsForConcreteCarbonation(const ConcretePreset& concrete, double fraction01);
Srgb carbonatedConcreteColor(const ConcretePreset& concrete, double years);
// Rust staining from embedded steel: 1-exp(-0.04*(0.2+exposure)*months);
// inverse months (+inf at fraction 1).
double concreteRustFraction(double months, double exposure01);
double monthsForConcreteRust(double fraction01, double exposure01);
Srgb rustStainedConcreteColor(const ConcretePreset& concrete, double months, double exposure01);
// Grinding exposes aggregate: blend toward aggregate tone by
// grind01*aggregate. Deterministic per-stone variation on top.
Srgb groundConcreteColor(const ConcretePreset& concrete, double grind01);
double concreteStoneFactor(int stoneIndex, double amount01);
Srgb concreteStoneColor(const ConcretePreset& concrete, int stoneIndex, double amount01);
double concreteGlossWidthDeg(const ConcretePreset& concrete);
Srgb concreteHighlightColor(const ConcretePreset& concrete, double angleFromSpecularDeg);
std::string explainConcrete(const ConcretePreset& concrete);
} // namespace lumen::color20
