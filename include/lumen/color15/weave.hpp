#pragma once
// LUMEN color15 — woven textile colour: warp/weft coverage by weave
// structure, heather (melange) yarn blends, pile-nap direction, dye-bath
// uptake, wash fading and thread-pitch moire. Virtual/parametric scenic
// costume planning only: not calibrated, not photometry, and distinct
// from the color8 material BRDF "velvet" preset (no BRDF here).
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color15 {

using color::LinearRgb;
using color::Srgb;

enum class WeaveKind { Plain, Basket, Twill22, Rib, Satin5 };
std::vector<WeaveKind> allWeaveKinds();
const char* weaveKindName(WeaveKind kind);
// Fraction of the visible face covered by warp yarn (parametric):
// plain/basket/twill 2/2 = 0.50, rib warp-faced 0.65, satin-5 0.80.
double warpCoverage(WeaveKind kind);
// Face colour: linear-light mix of warp/weft by warp coverage.
Srgb weaveColor(const Srgb& warp, const Srgb& weft, WeaveKind kind);
// Cover factor of one yarn system: yarn diameter / thread pitch, 0..1
// (0 for non-positive pitch).
double yarnCoverFactor(double yarnDiameterMm, double pitchMm);

struct FabricPreset {
    const char* name;
    Srgb warp;
    Srgb weft;
    WeaveKind kind;
};
std::vector<FabricPreset> fabricPresets();
std::optional<FabricPreset> fabricByName(const std::string& name);
Srgb fabricColor(const FabricPreset& fabric);

struct FabricMatch {
    FabricPreset fabric;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
FabricMatch nearestFabric(const Srgb& color);

// Heather/melange blend of dyed fibres: weights are normalised (negative
// weights ignored); empty/degenerate input returns black.
Srgb heatherColor(const std::vector<Srgb>& fibres,
                  const std::vector<double>& weights);
// Weighted mean CIEDE2000 of the fibres from their blend colour: the
// visible speckle strength of the heather (0 for a single fibre).
double heatherSpread(const std::vector<Srgb>& fibres,
                     const std::vector<double>& weights);

// Pile nap (cut-pile cloth): looking along the nap (0 deg) deepens the
// colour, looking against it (180 deg) lifts it toward a pale sheen tint
// of the same hue. `pile01` scales the effect; 0 returns the base colour.
Srgb napColor(const Srgb& base, double viewVsNapDeg, double pile01);

// Dye bath: fraction of dye taken up, 1 - exp(-affinity * concentration).
// affinity <= 0 or concentration <= 0 gives 0.
double dyeUptake(double concentration, double affinity);
// Inverse: concentration needed for a target uptake; +inf for uptake >= 1
// or affinity <= 0, 0 for uptake <= 0.
double concentrationForUptake(double uptake, double affinity);
// Subtractive dyeing of a substrate: each linear channel is pulled toward
// (substrate * dye) by the uptake, so overdyeing can only darken.
Srgb dyedColor(const Srgb& substrate, const Srgb& dye, double concentration,
               double affinity);

// Wash fading: exponential approach (per wash, rate `fadePerWash` 0..1)
// toward a pale, desaturated version of the colour itself.
Srgb washFadedColor(const Srgb& color, double washes, double fadePerWash);
// Fraction of the way to fully faded after `washes` washes.
double fadeFraction(double washes, double fadePerWash);
// Washes needed to reach a fade fraction; +inf if unreachable
// (fraction >= 1 or fadePerWash <= 0), 0 for fraction <= 0.
double washesForFade(double fraction, double fadePerWash);

// Moire beat period (mm) between two thread pitches; +inf when the
// pitches match (no beat), 0 for non-positive pitches.
double moireBeatPeriodMm(double pitchAMm, double pitchBMm);
// Moire visibility 0..1 for two grids rotated by `angleDeg`: strongest
// near parallel, fading as the grids cross.
double moireVisibility(double angleDeg);

std::string explainFabric(const FabricPreset& fabric);

} // namespace lumen::color15
