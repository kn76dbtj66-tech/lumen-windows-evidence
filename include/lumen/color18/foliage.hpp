#pragma once
// LUMEN color18 — scenic foliage (artificial greenery and leaf
// dressing): leaf-density coverage over a backing, backlit leaf
// translucency, autumn colour shift, UV fade of artificial leaves,
// deterministic per-leaf variation and waxy gloss. Virtual/parametric
// scenic planning only: not calibrated, not photometry. Distinct from
// color11 memory colours (foliage as a familiar colour) and color17
// confetti coverage (falling pieces); here fixed leaves overlap a
// backing and transmit backlight.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color18 {

using color::Srgb;

struct FoliagePreset {
    const char* name;
    Srgb base;
    double translucency01;  // backlight transmission
    double gloss01;         // 0 matte fabric leaf, 1 waxy/plastic
};
std::vector<FoliagePreset> foliagePresets();
std::optional<FoliagePreset> foliageByName(const std::string& name);

struct FoliageMatch {
    FoliagePreset foliage;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
FoliageMatch nearestFoliage(const Srgb& baseColor);

// Backing coverage from leaf density and leaf area (Poisson overlap):
// 1-exp(-1.4*leavesPerM2*leafAreaCm2/10000). Inverse leaf density
// (+inf at coverage 1 or for zero-area leaves).
double foliageCoverage(double leavesPerM2, double leafAreaCm2);
double leavesForFoliageCoverage(double leafAreaCm2, double coverage01);
Srgb foliageColorOver(const FoliagePreset& foliage, double leavesPerM2,
                      double leafAreaCm2, const Srgb& backing);

// Backlit leaf: transmitted glow tinted by the leaf colour.
Srgb backlitLeafColor(const FoliagePreset& foliage, double backlight01);

// Autumn shift with days and cold: 1-exp(-0.02*(0.3+cold)*days);
// inverse days (+inf at fraction 1).
double autumnShiftFraction(double days, double cold01);
double daysForAutumnShift(double fraction01, double cold01);
Srgb autumnLeafColor(const FoliagePreset& foliage, double days,
                     double cold01);

// UV fade of artificial foliage toward blue-grey-green:
// 1-exp(-0.04*(0.2+uv)*months); inverse months (+inf at fraction 1).
double foliageFadeFraction(double months, double uv01);
double monthsForFoliageFade(double fraction01, double uv01);
Srgb fadedFoliageColor(const FoliagePreset& foliage, double months,
                       double uv01);

// Deterministic per-leaf lightness variation in [0.85,1.15] from a
// seed in [0,1]: same seed, same leaf, every run.
double leafVariationFactor(double seed01);
Srgb leafVariationColor(const FoliagePreset& foliage, double seed01);

// Waxy-leaf gloss: gloss narrows the highlight band.
double foliageGlossWidthDeg(const FoliagePreset& foliage);
Srgb foliageHighlightColor(const FoliagePreset& foliage,
                           double angleFromSpecularDeg);

std::string explainFoliage(const FoliagePreset& foliage);

} // namespace lumen::color18
