#pragma once
// LUMEN color14 — gemstone colour: pleochroism (dichroic/trichroic axis
// colours mixed by polarisation/viewing direction), Beer-Lambert depth of
// colour with path length, dispersion "fire", critical angle / light
// return and nearest-gem lookup. Virtual stones for costume/prop and
// lighting planning; axis colours and indices are original approximations
// of the well-known published ranges, not measured data.
#include "lumen/color/color.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color14 {

using color::LinearRgb;
using color::Srgb;

struct Gem {
    const char* name;
    // Pleochroic axis colours (ordinary, extraordinary, third axis for
    // trichroic stones; dichroic stones repeat axis 1 in slot 2).
    std::array<Srgb, 3> axisColors;
    bool trichroic;
    double refractiveIndex; // mean n
    double dispersion;      // nF - nC (diamond ~0.044)
    double hardnessMohs;
    double absorptionPerMm; // colour-depth rate (see colorThroughPath)
};

std::vector<Gem> gemPresets();
std::optional<Gem> gemByName(const std::string& name);

// Dichroic colour seen through a polariser at `angleDeg` (0 = ordinary
// axis, 90 = extraordinary): linear-light mix weighted cos^2 / sin^2.
Srgb pleochroicColor(const Gem& gem, double polarizerAngleDeg);
// Trichroic colour for a viewing direction given by azimuth/elevation
// (degrees): axis weights are the squared direction cosines. For
// dichroic stones this reduces to the two-axis mix.
Srgb trichroicColor(const Gem& gem, double azimuthDeg, double elevationDeg);
// Strength of pleochroism: CIEDE2000 between the two (or the most
// different pair of) axis colours.
double pleochroismDeltaE(const Gem& gem);

// Colour after light travels `pathMm` through the stone. The axis-0
// colour is the transmittance at 1 mm / absorptionPerMm scaling: each
// linear channel is raised to (absorptionPerMm * pathMm), so doubling
// the path squares the transmittance (Beer-Lambert) and deepens colour.
Srgb colorThroughPath(const Gem& gem, double pathMm);
// Path length at which the through-colour luminance falls to
// `targetLuminance` (0..1, bisection); +inf if unreachable (target <= 0
// or the stone never gets that dark within 1000 mm), 0 if the target is
// at/above the zero-path luminance.
double pathForLuminance(const Gem& gem, double targetLuminance);

// Critical angle for total internal reflection (degrees from normal).
double criticalAngleDeg(const Gem& gem);
// Light-return proxy 0..1: fraction of an isotropic internal ray bundle
// trapped by TIR at a pavilion facet, cos^2(critical angle). Higher n
// (diamond) returns more; low-n stones "window" more easily.
double lightReturnProxy(const Gem& gem);
// Angular spread of dispersed fire (degrees) for a facet geometry factor
// (1 = typical crown): planning model ~ dispersion * 57.3 * factor,
// so diamond (0.044) lands near 2.5 degrees at factor 1.
double fireSpreadDeg(const Gem& gem, double facetFactor = 1.0);
// Fire score normalised so diamond = 1.
double fireScore(const Gem& gem);

// Nearest preset gem to a colour by CIEDE2000 against axis-0 colour,
// with the runner-up margin.
struct GemMatch {
    Gem gem;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
GemMatch nearestGem(const Srgb& color);

std::string explainGem(const Gem& gem);

} // namespace lumen::color14
