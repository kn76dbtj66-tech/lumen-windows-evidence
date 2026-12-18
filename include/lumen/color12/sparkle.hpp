#pragma once
// LUMEN color12 — sparkle surfaces: mirror balls, sequins, glitter,
// crystal beads and metal-flake paint. Facet glint probability and
// counts, angular size versus eye resolution, glint/background contrast
// in stops, iridescent glint colour, deterministic sparkle-field
// simulation and facet-count planning. Emitter/laser speckle lives in
// color11; this layer is reflective facets under stage light.
// Presets are original planning approximations. Virtual only.
#include "lumen/color/color.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color12 {

using color::Srgb;

enum class SparkleSurface {
    MirrorBall,     // large flat mirrors, sparse hard glints
    SequinFabric,   // medium discs, tilted in rows
    Glitter,        // tiny flakes, dense soft sparkle
    CrystalBead,    // faceted beads, dispersive colour fringes
    MetalFlakePaint // micro flakes in a coloured base coat
};
const char* sparkleSurfaceName(SparkleSurface surface);
std::optional<SparkleSurface> sparkleSurfaceFromName(const std::string& name);

struct SparklePreset {
    double facetSizeMm = 1;
    double reflectance = 0.9;      // glint strength 0..1
    double orientationSpreadDeg = 30; // facet-normal spread (sigma-ish)
    double iridescence = 0;        // 0..1 hue rotation with tilt
    double diffuseBase = 0.05;     // non-glint background level 0..1
};
SparklePreset sparklePreset(SparkleSurface surface);

// Probability that one facet glints toward the viewer: the fraction of
// the orientation distribution aligned within the acceptance angle
// (source size + eye). Wider spread or narrower acceptance = rarer,
// harder glints.
double glintProbability(SparkleSurface surface,
                        double acceptanceDeg = 1.0);
double expectedGlints(SparkleSurface surface, double facetCount,
                      double acceptanceDeg = 1.0);
// Binomial spread / chance of at least one glint among the facets.
double glintCountStdDev(SparkleSurface surface, double facetCount,
                        double acceptanceDeg = 1.0);
double probabilityAtLeastOneGlint(SparkleSurface surface, double facetCount,
                                  double acceptanceDeg = 1.0);
// Facets needed for an expected glint count (inverse of expectedGlints).
double facetCountForGlints(SparkleSurface surface, double targetGlints,
                           double acceptanceDeg = 1.0);
// Facets to cover an area at a coverage fraction (square-facet approx).
double facetCountForCoverage(SparkleSurface surface, double areaM2,
                             double coverageFraction = 0.8);

// Angular size of one facet at a viewing distance, and whether the eye
// (~1 arcmin) resolves it as a point or a shape.
double facetAngularSizeArcmin(SparkleSurface surface, double distanceM);
bool facetResolvable(SparkleSurface surface, double distanceM);
// Distance at which facets cross the 1-arcmin resolution limit.
double resolutionDistanceM(SparkleSurface surface);

// Glint peak vs diffuse background, as a ratio and in photographic stops.
double glintContrastRatio(SparkleSurface surface);
double glintContrastStops(SparkleSurface surface);
// Colour of one glint: light colour tinted by reflectance, hue-rotated
// by facet tilt for iridescent surfaces (crystal/glitter).
Srgb glintColor(SparkleSurface surface, const Srgb& lightColor,
                double facetTiltDeg = 0.0);

struct SparkleField {
    std::vector<double> intensities; // per-facet 0..1 (0 = no glint)
    std::vector<Srgb> colors;        // per-facet glint colour
    double brightFraction = 0;       // intensity > 0.5
    double meanIntensity = 0;
    double maxIntensity = 0;
};
// Deterministic (seeded LCG) field of facets under a light colour: the
// same seed always reproduces the same field, for cue previews/tests.
SparkleField simulateSparkleField(SparkleSurface surface, int facetCount,
                                  const Srgb& lightColor,
                                  std::uint32_t seed = 1,
                                  double acceptanceDeg = 1.0);

std::string explainSparkle(SparkleSurface surface, double distanceM);

} // namespace lumen::color12
