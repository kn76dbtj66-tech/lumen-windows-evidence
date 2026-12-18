#pragma once
// LUMEN color9 — human vision & luminance adaptation: photopic/scotopic/
// mesopic luminous efficiency, Purkinje shift, pupil size, retinal
// illuminance, dark/light adaptation time courses, flicker fusion,
// contrast sensitivity, Weber/de Vries-Rose thresholds, Stevens
// brightness, afterimages and Broca-Sulzer. Parametric approximations of
// published visual-science models for preview/planning — NOT a medical
// or eye-safety assessment. Virtual colours only; no physical output.
#include "lumen/color/color.hpp"

#include <string>

namespace lumen::color9 {

using color::Srgb;

// ------------------------------------------------------------ regimes
enum class AdaptationRegime { Scotopic, Mesopic, Photopic };
const char* adaptationRegimeName(AdaptationRegime r);
// CIE mesopic range is roughly 0.005..5 cd/m^2.
AdaptationRegime regimeForLuminance(double luminanceCdM2);

// ------------------------------------------------- luminous efficiency
// Asymmetric-Gaussian fits to CIE V(lambda) (peak 555 nm) and V'(lambda)
// (peak 507 nm); both normalised to 1 at their peak, 0 outside 360..830.
double photopicEfficiency(double wavelengthNm);
double scotopicEfficiency(double wavelengthNm);
// CIE 191 mesopic blend coefficient m in [0,1]: 0 = scotopic, 1 = photopic.
double mesopicCoefficient(double adaptationLuminanceCdM2);
double mesopicEfficiency(double wavelengthNm, double adaptationLuminanceCdM2);
// Wavelength of peak sensitivity: slides 507 -> 555 nm with luminance
// (the Purkinje shift: blues gain relative brightness as light falls).
double peakSensitivityNm(double adaptationLuminanceCdM2);
// Relative luminous efficacy of monochromatic light vs its photopic value;
// >1 in the blue at low luminance, <1 in the red.
double purkinjeGain(double wavelengthNm, double adaptationLuminanceCdM2);

// ------------------------------------------------------------ pupil
// Moon-Spencer style pupil diameter (mm) vs adaptation luminance,
// with a simple age-related maximum-diameter reduction.
double pupilDiameterMm(double luminanceCdM2, double ageYears = 30.0);
// Retinal illuminance in trolands: luminance (cd/m^2) x pupil area (mm^2).
double retinalIlluminanceTd(double luminanceCdM2, double pupilMm);
double trolandsForLuminance(double luminanceCdM2, double ageYears = 30.0);

// ------------------------------------------------------------ adaptation
// Fraction (0..1) of full dark adaptation after `minutes` in darkness:
// fast cone branch (~5 min) + slow rod branch (~30 min), two exponentials.
double darkAdaptationFraction(double minutes);
// Absolute threshold luminance (cd/m^2) after `minutes`, interpolating in
// log space from a light-adapted threshold to the fully adapted floor.
double darkAdaptationThresholdCdM2(double minutes,
                                   double fullyAdaptedCdM2 = 1e-6,
                                   double lightAdaptedCdM2 = 1e-2);
// Light adaptation is much faster: fraction complete after `seconds`.
double lightAdaptationFraction(double seconds);
// Sensitivity gain in stops relative to the light-adapted state.
double darkAdaptationGainStops(double minutes);

// ------------------------------------------------- temporal / spatial
// Critical flicker-fusion frequency (Hz), Ferry-Porter log law with a
// peripheral-retina bonus (flicker is easier to see off-axis).
double criticalFlickerFusionHz(double luminanceCdM2, double eccentricityDeg = 0.0);
// Mannos-Sakrison contrast sensitivity vs spatial frequency (cycles/deg),
// scaled down at low luminance. Peak sensitivity is near 4-8 cpd.
double contrastSensitivity(double cyclesPerDeg, double luminanceCdM2 = 100.0);
double peakSensitivityCpd(double luminanceCdM2 = 100.0);
// Minimum angle of resolution (arcmin): ~1 at photopic levels, far worse
// in scotopic conditions.
double visualAcuityArcmin(double luminanceCdM2);

// ------------------------------------------------------------ thresholds
// Weber fraction dL/L: de Vries-Rose sqrt law at low luminance flattening
// to a Weber plateau (~0.015) at high luminance.
double weberFraction(double luminanceCdM2);
// Just-noticeable luminance step (cd/m^2) on a background of `luminance`.
double jndLuminanceStep(double luminanceCdM2);
// Stevens power-law brightness (arbitrary units, =1 at 100 cd/m^2);
// exponent grows slightly for dark surrounds.
double stevensBrightness(double luminanceCdM2, double surroundLuminanceCdM2 = 100.0);

// ------------------------------------------------------------ afterimage
// Complementary afterimage colour seen on a neutral field after staring
// at `adapting` (linear-light inversion about mid grey, strength 0..1).
Srgb afterimageColor(const Srgb& adapting, double strength = 1.0);
// Afterimage strength decay after the adapting stimulus ends (seconds);
// brighter adapting fields leave stronger, longer afterimages.
double afterimageStrength(double secondsSince, double adaptingLuminanceCdM2 = 100.0);
// Broca-Sulzer: brief flashes (~50-150 ms) look brighter than steady
// light of the same luminance. Factor >= 1, peaking near 100 ms.
double brocaSulzerFactor(double durationMs);

std::string explainVision(double luminanceCdM2);

} // namespace lumen::color9
