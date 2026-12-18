#pragma once
// LUMEN color15 — ceramic glaze colour: thickness pooling (thin edges
// pale, pooled recesses deep), kiln under/over-firing shift and firing
// window, heatwork (temperature x hold), matte/gloss specular proxy and
// crackle-glaze coverage. Virtual/parametric prop-pottery planning
// only: not calibrated, not photometry, not kiln control.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color15 {

using color::LinearRgb;
using color::Srgb;

struct GlazePreset {
    const char* name;
    Srgb thin;          // colour where the glaze is thin (edges)
    Srgb pooled;        // colour where it pools thick (recesses)
    double poolScaleMm; // thickness at which pooling fraction = 1 - 1/e
    double optimumTempC;
    double gloss01;     // 0 matte .. 1 mirror gloss
};
std::vector<GlazePreset> glazePresets();
std::optional<GlazePreset> glazeByName(const std::string& name);

// Pooling fraction 0..1 for a glaze thickness: 1 - exp(-t / poolScale).
double poolFraction(const GlazePreset& glaze, double thicknessMm);
// Inverse thickness for a pooling fraction; +inf for fraction >= 1.
double thicknessForPoolFraction(const GlazePreset& glaze, double fraction);
Srgb glazeColor(const GlazePreset& glaze, double thicknessMm);

// Firing shift at a fixed thickness: under-fired (below optimum) goes
// pale/milky, over-fired darkens toward brown-grey. Shift strength is
// tanh(deltaT / 80 C), so small misses are gentle.
Srgb firedColor(const GlazePreset& glaze, double thicknessMm, double tempC);
// CIEDE2000 between the fired colour and the optimum-fired colour.
double firingDeltaE(const GlazePreset& glaze, double thicknessMm,
                    double tempC);
// Temperature window around the optimum inside which firingDeltaE stays
// within `toleranceDeltaE` (bisection each side, capped at +-400 C).
struct FiringWindow {
    double lowC = 0;
    double highC = 0;
};
FiringWindow firingWindow(const GlazePreset& glaze, double thicknessMm,
                          double toleranceDeltaE);

// Heatwork: equivalent peak temperature for a hold at temperature.
// Holding longer does more work: +25 C per decade of hold beyond 1 min
// (parametric cone-like proxy, not a real pyrometric cone).
double heatworkEquivalentTempC(double tempC, double holdMinutes);
// Hold needed at `tempC` to match a target equivalent temperature;
// +inf if tempC already exceeds the target by more than the model can
// undo (hold cannot be negative), 0 if tempC >= target.
double holdMinutesForHeatwork(double tempC, double targetEquivalentTempC);

// Specular proxy 0..~1 for a glaze surface: Schlick Fresnel (F0 = 0.04)
// times a gloss lobe that narrows as gloss01 rises. `halfAngleDeg` is
// the angle between the surface normal and the half-vector.
double glazeSpecular(const GlazePreset& glaze, double halfAngleDeg,
                     double viewAngleDeg);
// Diffuse share left after specular at normal viewing: 1 - F0 scaled
// by (1 - gloss01 * 0.5); matte glazes keep more diffuse colour.
double glazeDiffuseShare(const GlazePreset& glaze);

// Crackle density 0..1: logistic in cooling rate and glaze/body
// thermal-expansion mismatch (both parametric, arbitrary units >= 0).
double crackleDensity(double coolingRate, double expansionMismatch);
// Colour with crackle lines: mixes toward the stain colour by
// density * lineCoverage01.
Srgb crackleColor(const Srgb& glaze, const Srgb& stain, double density,
                  double lineCoverage01);

struct GlazeMatch {
    GlazePreset glaze;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
// Nearest preset at a given thickness, fired at its optimum.
GlazeMatch nearestGlaze(const Srgb& color, double thicknessMm);

std::string explainGlaze(const GlazePreset& glaze);

} // namespace lumen::color15
