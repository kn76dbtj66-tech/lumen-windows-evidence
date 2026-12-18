#pragma once
// LUMEN color18 — cast scenic resin (epoxy/polyester props): tint depth
// over a background vs cast thickness, bubble scatter, UV yellowing,
// cure clock and polished-surface highlight. Virtual/parametric scenic
// planning only: not calibrated, not photometry, not workshop advice.
// Distinct from color15 ceramic glaze (fired coating pooling) and
// color14 gemstone pleochroism; here a translucent cast solid deepens
// with thickness and scatters from trapped bubbles.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color18 {

using color::Srgb;

struct ResinPreset {
    const char* name;
    Srgb base;              // cast colour at reference thickness
    double clarity01;       // 1 water-clear, 0 milky/opaque
    double yellowingRate;   // per year at full UV (parametric)
};
std::vector<ResinPreset> resinPresets();
std::optional<ResinPreset> resinByName(const std::string& name);

struct ResinMatch {
    ResinPreset resin;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
ResinMatch nearestResin(const Srgb& baseColor);

// Light transmission through a cast of thicknessMm:
// exp(-k*t), k from clarity. Inverse thickness (+inf for target <= 0,
// 0 if target >= 1).
double resinTransmission(const ResinPreset& resin, double thicknessMm);
double thicknessForTransmission(const ResinPreset& resin,
                                double targetTransmission01);
// Apparent colour over a background: per-channel tint absorption deepens
// with thickness, plus milky scatter toward the base colour for
// low-clarity resins. Zero thickness returns the background.
Srgb resinColorOver(const ResinPreset& resin, double thicknessMm,
                    const Srgb& background);

// Trapped-bubble scatter: whitening fraction 1-exp(-2.5*density01);
// inverse density (+inf at fraction 1).
double bubbleScatterFraction(double bubbleDensity01);
double bubbleDensityForScatter(double fraction01);
Srgb bubbledResinColor(const ResinPreset& resin, double bubbleDensity01);

// UV yellowing with years and exposure; inverse years (+inf at
// fraction 1 or for a zero-rate resin).
double resinYellowingFraction(const ResinPreset& resin, double years,
                              double uv01);
double yearsForResinYellowing(const ResinPreset& resin, double fraction01,
                              double uv01);
Srgb yellowedResinColor(const ResinPreset& resin, double years, double uv01);

// Cure clock: fraction 1-exp(-rate*hours), rate doubling per +10 C
// around 20 C. Inverse hours (+inf at fraction 1).
double resinCureFraction(double hours, double tempC);
double hoursForResinCure(double fraction01, double tempC);

// Polished cast surface: polish narrows the highlight band.
double resinGlossWidthDeg(double polish01);
Srgb resinHighlightColor(const ResinPreset& resin, double polish01,
                         double angleFromSpecularDeg);

std::string explainResin(const ResinPreset& resin);

} // namespace lumen::color18
