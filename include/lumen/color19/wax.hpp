#pragma once
// LUMEN color19 — faux candle wax (scenic prop): backlit translucency
// vs thickness, melt-pool fraction vs temperature, soot darkening,
// drip coverage, waxy gloss. Virtual/parametric planning only: not
// calibrated, not photometry, not fire/workshop advice. Distinct from
// color13 flame colour (no flame is modelled here) and color18 resin.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color19 {
using color::Srgb;
struct WaxPreset { const char* name; Srgb base; double translucency01; double meltPointC; double gloss01; };
std::vector<WaxPreset> waxPresets();
std::optional<WaxPreset> waxByName(const std::string& name);
struct WaxMatch { WaxPreset wax; double deltaE = 0; double runnerUpDeltaE = 0; };
WaxMatch nearestWax(const Srgb& baseColor);
// Backlit glow: translucency*exp(-thicknessMm/6). Inverse thickness:
// 0 at/above translucency, +inf at/below 0.
double waxGlowFraction(const WaxPreset& wax, double thicknessMm);
double thicknessForWaxGlow(const WaxPreset& wax, double fraction01);
Srgb backlitWaxColor(const WaxPreset& wax, double thicknessMm);
// Melt pool: logistic in temperature around the parametric melt
// point (width 3 C). Inverse temperature (+-inf at fractions 1/0).
double meltPoolFraction(const WaxPreset& wax, double temperatureC);
double temperatureForMeltPool(const WaxPreset& wax, double fraction01);
Srgb moltenWaxColor(const WaxPreset& wax, double temperatureC);
// Soot: 1-exp(-0.04*(0.3+draft)*hours); inverse hours (+inf at 1).
double waxSootFraction(double hours, double draft01);
double hoursForWaxSoot(double fraction01, double draft01);
Srgb sootyWaxColor(const WaxPreset& wax, double hours, double draft01);
// Drip coverage vs drips per cm: 1-exp(-0.8*density); inverse (+inf at 1).
double waxDripCoverage(double dripsPerCm);
double dripsForWaxCoverage(double fraction01);
Srgb waxDripColor(const WaxPreset& wax, double dripsPerCm);
double waxGlossWidthDeg(const WaxPreset& wax);
Srgb waxHighlightColor(const WaxPreset& wax, double angleFromSpecularDeg);
std::string explainWax(const WaxPreset& wax);
} // namespace lumen::color19
