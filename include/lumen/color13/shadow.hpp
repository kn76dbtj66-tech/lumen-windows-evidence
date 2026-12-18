#pragma once
// LUMEN color13 — coloured shadows & penumbra geometry. With several
// coloured sources a shadow is not black: it is lit by every source the
// occluder does not block (plus ambient fill). This layer computes that
// residual colour, umbra/penumbra sizes for an extended source, edge
// softness across a gobo/shadow boundary, and the fill needed to lift a
// shadow to a target contrast. Shadow-map rendering lives in render2;
// this is the colour/geometry planning model. Virtual light only.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color13 {

using color::LinearRgb;
using color::Srgb;

struct ShadowSource {
    LinearRgb color{1, 1, 1}; // linear-light source colour
    double intensity = 1.0;   // relative, >= 0
    double diameterM = 0.05;  // emitting aperture diameter (lens/LED array)
};

// Total incident light: sum of sources + ambient fill (linear RGB).
LinearRgb totalLight(const std::vector<ShadowSource>& sources,
                     const LinearRgb& ambient = {0, 0, 0});
// Light inside the shadow of source `blockedIndex`: that source scaled by
// (1 - occlusion), everything else untouched. occlusion 1 = full umbra
// for that source, 0 = no shadow. Out-of-range index -> totalLight.
LinearRgb shadowLight(const std::vector<ShadowSource>& sources,
                      std::size_t blockedIndex, double occlusion = 1.0,
                      const LinearRgb& ambient = {0, 0, 0});
Srgb shadowPreview(const std::vector<ShadowSource>& sources,
                   std::size_t blockedIndex, double occlusion = 1.0,
                   const LinearRgb& ambient = {0, 0, 0});

// Rec.709 linear luminance of a light colour.
double lightLuminance(const LinearRgb& light);
// Lit:shadow luminance ratio (>= 1 when the shadow is darker) and the
// same in photographic stops (log2). Shadow luminance 0 -> +inf stops.
double shadowContrastRatio(const std::vector<ShadowSource>& sources,
                           std::size_t blockedIndex,
                           const LinearRgb& ambient = {0, 0, 0});
double shadowStops(const std::vector<ShadowSource>& sources,
                   std::size_t blockedIndex,
                   const LinearRgb& ambient = {0, 0, 0});
// Ambient (neutral white) intensity that must be ADDED to bring the
// shadow within `targetStops` of the lit area. 0 if already there;
// +inf if targetStops <= 0 (a shadow can never equal the lit area by
// adding fill alone while the blocked source still adds light outside).
double fillForShadowStops(const std::vector<ShadowSource>& sources,
                          std::size_t blockedIndex, double targetStops,
                          const LinearRgb& ambient = {0, 0, 0});

// ------------------------------------------------------------- geometry
// Similar-triangles penumbra width on a screen: source diameter D,
// source->occluder distance a, occluder->screen distance b.
// penumbra = D * b / a. Non-positive distances -> 0.
double penumbraWidthM(double sourceDiameterM, double sourceToOccluderM,
                      double occluderToScreenM);
// Umbra width of an occluder of width W: W + (W - D) * b / a, clamped
// at 0 (a source wider than the occluder projected far enough has no
// umbra at all — only a soft dip).
double umbraWidthM(double occluderWidthM, double sourceDiameterM,
                   double sourceToOccluderM, double occluderToScreenM);
// Projected (magnified) occluder width with a point source: W*(a+b)/a.
double projectedWidthM(double occluderWidthM, double sourceToOccluderM,
                       double occluderToScreenM);
// Edge softness 0..1: penumbra share of the whole shadow footprint.
double edgeSoftness(double occluderWidthM, double sourceDiameterM,
                    double sourceToOccluderM, double occluderToScreenM);
// Occlusion profile across one shadow edge: offsetM measured from the
// geometric edge, positive into the shadow. Smoothstep over the
// penumbra width; hard step when penumbra <= 0.
double occlusionAtOffset(double offsetM, double penumbraWidthM);
// Shadow colour at a screen offset from the edge of source
// `blockedIndex`'s shadow (combines geometry profile + residual light).
LinearRgb shadowLightAtOffset(const std::vector<ShadowSource>& sources,
                              std::size_t blockedIndex, double offsetM,
                              double penumbraWidthM,
                              const LinearRgb& ambient = {0, 0, 0});
// Throw distance b at which the penumbra reaches a desired width
// (inverse of penumbraWidthM); +inf for a point source.
double throwForPenumbraM(double desiredPenumbraM, double sourceDiameterM,
                         double sourceToOccluderM);

std::string explainShadow(const std::vector<ShadowSource>& sources,
                          std::size_t blockedIndex,
                          const LinearRgb& ambient = {0, 0, 0});

} // namespace lumen::color13
