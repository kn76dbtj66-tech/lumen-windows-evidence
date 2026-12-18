#pragma once
// LUMEN color12 — rainbow optics: Descartes bow angles from the water
// refractive index (Cauchy fit), primary/secondary spectrum order and
// width, Alexander's dark band, arc height versus sun elevation,
// relative intensity and supernumerary fringe spacing versus drop size.
// Lens/dispersion primitives live in color9; this layer is the bow
// itself, for sky looks and water-effect cues. Virtual only.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color12 {

using color::Srgb;

// Refractive index of water (Cauchy approximation, 380..780 nm clamped).
double waterRefractiveIndex(double wavelengthNm);
// Bow angle from the antisolar point for order 1 (primary, ~40.6 deg
// violet to ~42.5 deg red) or 2 (secondary, reversed, ~50.2..53.6 deg).
// Other orders return 0.
double bowAngleDeg(int order, double wavelengthNm);
// Angular width of the coloured band (red-violet separation).
double bowWidthDeg(int order);
// Alexander's dark band: the darker sky between the primary's outer
// (red) edge and the secondary's inner (red) edge.
double alexanderDarkBandDeg();

struct BowStop {
    double wavelengthNm;
    double angleDeg;
    Srgb color;
};
// Spectrum stops across a bow, violet first (so primary angles ascend,
// secondary angles descend — the colour reversal made explicit).
std::vector<BowStop> bowSpectrumStops(int order, int stops);
// Approximate spectral colour for preview (piecewise hue ramp, not a
// colorimetric locus projection).
Srgb spectralPreviewColor(double wavelengthNm);

// Highest point of the bow above the horizon; negative = bow entirely
// below the horizon (sun too high). Primary needs sun below ~42 deg.
double bowArcHeightDeg(int order, double sunElevationDeg);
bool bowVisible(int order, double sunElevationDeg);
// Fraction of the bow's semicircle standing above the horizon, 0..1.
double bowVisibleFraction(int order, double sunElevationDeg);

// Relative brightness: secondary is far dimmer; very small drops wash
// the colours toward a white fogbow, large drops saturate them.
double bowIntensityRelative(int order, double dropDiameterMm);
// Colour saturation 0..1 versus drop size (fogbow -> vivid).
double bowSaturation(double dropDiameterMm);
// Supernumerary fringe spacing inside the primary (deg): finer drops,
// wider fringes. Planning approximation ~ lambda / drop size.
double supernumerarySpacingDeg(double dropDiameterMm,
                               double wavelengthNm = 550.0);

std::string explainRainbow(double sunElevationDeg, double dropDiameterMm);

} // namespace lumen::color12
