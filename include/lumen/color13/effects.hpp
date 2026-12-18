#pragma once
// LUMEN color13 — psychophysical hue/colourfulness effects that make a
// colour look different at stage intensity or against a surround, even
// though its colorimetry is unchanged: Bezold-Bruecke hue shift with
// intensity, Abney hue shift on desaturation, Hunt colourfulness growth
// with luminance, Helmholtz-Kohlrausch saturated-colours-look-brighter,
// simultaneous-contrast induction and crispening. Parametric planning
// models with the documented invariants (unique hues barely shift);
// appearance spaces live in color3, adaptation in color5, afterimages
// in color9. Virtual colours only.
#include "lumen/color/color.hpp"

#include <string>

namespace lumen::color13 {

using color::Lab;
using color::LinearRgb;
using color::Srgb;

// ------------------------------------------------------- Bezold-Bruecke
// Hue shift (degrees, signed) when intensity changes by intensityRatio
// (1 = reference). Zero at the invariant hues (~60 yellow, ~240 blue in
// HSV terms) and for ratio 1; grows with log intensity, clamped.
double bezoldBruckeShiftDeg(double hueDeg, double intensityRatio);
// Colour as it appears at the new intensity (hue rotated, S/V kept).
Srgb bezoldBruckeAppearance(const Srgb& color, double intensityRatio);

// ---------------------------------------------------------------- Abney
// Hue shift when a colour is desaturated toward white by `desaturation`
// (0 = pure, 1 = white). Zero for greys and at desaturation 0.
double abneyShiftDeg(double hueDeg, double desaturation);
Srgb abneyAppearance(const Srgb& color, double desaturation);

// ----------------------------------------------------------------- Hunt
// Colourfulness multiplier vs luminance: colour looks more colourful in
// bright light. 1.0 at referenceLuminance, < 1 below, > 1 above,
// saturating. Luminances in any consistent unit (e.g. cd/m2).
double huntColourfulnessFactor(double luminance, double referenceLuminance = 100.0);
// Chroma needed at `luminance` to match `referenceChroma` seen at the
// reference luminance (inverse Hunt compensation for dim scenes).
double chromaForConstantColourfulness(double referenceChroma, double luminance,
                                      double referenceLuminance = 100.0);
Srgb huntAppearance(const Srgb& color, double luminance,
                    double referenceLuminance = 100.0);

// ------------------------------------------------- Helmholtz-Kohlrausch
// Perceived-brightness multiplier of a saturated colour vs an equally
// luminous grey: 1 for greys, up to ~1.6 for deep saturated blue/violet.
double helmholtzKohlrauschFactor(const Srgb& color);
// Luminance a grey needs to look as bright as `color` at `luminance`.
double equivalentGreyLuminance(const Srgb& color, double luminance);

// -------------------------------------------------- simultaneous contrast
// Induced Lab shift of a patch on a surround: appearance is pushed AWAY
// from the surround colour (a grey on red looks greenish). strength
// 0..1 scales the induction (large surround, small patch -> stronger).
Lab simultaneousContrastLab(const Lab& patch, const Lab& surround,
                            double strength = 0.5);
Srgb simultaneousContrastAppearance(const Srgb& patch, const Srgb& surround,
                                    double strength = 0.5);
// Surround colour that would induce a desired appearance shift on a
// neutral patch is the complement: helper returning the induced hue
// direction (degrees) for a surround hue.
double inducedHueDeg(double surroundHueDeg);

// ------------------------------------------------------------- crispening
// Perceived lightness-difference amplification for patches whose L* is
// near the background L*: 1 far away, up to ~1.8 at the background.
double crispeningFactor(double patchLightness, double backgroundLightness);
// Perceived delta-L between two patches on a background.
double perceivedLightnessDifference(double l1, double l2, double backgroundL);

std::string explainEffects(const Srgb& color, double intensityRatio,
                           double luminance);

} // namespace lumen::color13
