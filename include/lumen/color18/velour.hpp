#pragma once
// LUMEN color18 — stage velour drape: pile-direction sheen (with vs
// against the pile), fold shading across gathered cloth, dust
// accumulation, crushed-pile recovery and broad sheen highlight.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry. Distinct from color15 woven textile (warp/weft coverage)
// and color16 scrim (translucent gauze reveal); velour is opaque and
// its colour swings with pile direction.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color18 {

using color::Srgb;

struct VelourPreset {
    const char* name;
    Srgb base;
    double pile01;   // pile length/density
    double sheen01;  // strength of pile-direction swing
};
std::vector<VelourPreset> velourPresets();
std::optional<VelourPreset> velourByName(const std::string& name);

struct VelourMatch {
    VelourPreset velour;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
VelourMatch nearestVelour(const Srgb& baseColor);

// Pile direction in [-1,1]: +1 against the pile (lighter), -1 with the
// pile (deeper). Factor 1 + 0.35*sheen*direction. Inverse direction
// may exceed [-1,1] (honestly unreachable); +inf for a zero-sheen
// velour asked for any factor != 1.
double pileShadingFactor(const VelourPreset& velour, double pileDirection);
double pileDirectionForFactor(const VelourPreset& velour, double factor);
Srgb velourPileColor(const VelourPreset& velour, double pileDirection);

// Gathered folds: shading factor across x01 in [0,1] with foldCount
// folds; crests (x at fold boundaries) are 1, troughs darkest.
double foldShadingFactor(double x01, double foldCount, double depth01);
Srgb velourFoldColor(const VelourPreset& velour, double x01,
                     double foldCount, double depth01, double pileDirection);

// Dust accumulation greys the drape (black lightens, white darkens):
// 1-exp(-0.03*(0.3+exposure)*months); inverse months (+inf at 1).
double velourDustFraction(double months, double exposure01);
double monthsForVelourDust(double fraction01, double exposure01);
Srgb dustyVelourColor(const VelourPreset& velour, double months,
                      double exposure01);

// Crushed pile (fold marks) recovers over hours: 1-exp(-hours/18);
// inverse hours (+inf at fraction 1). Crushed areas read lighter.
double pileRecoveryFraction(double hours);
double hoursForPileRecovery(double fraction01);
Srgb crushedVelourColor(const VelourPreset& velour, double crush01,
                        double hoursSinceCrush);

// Broad sheen highlight; longer pile widens the band.
double velourGlossWidthDeg(const VelourPreset& velour);
Srgb velourHighlightColor(const VelourPreset& velour,
                          double angleFromSpecularDeg);

std::string explainVelour(const VelourPreset& velour);

} // namespace lumen::color18
