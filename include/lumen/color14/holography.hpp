#pragma once
// LUMEN color14 — holography & diffraction colour: fringe spacing,
// grating equation, volume-hologram (Bragg) spectral/angular selectivity,
// Kogelnik-style diffraction efficiency, emulsion-shrinkage wavelength
// shift and rainbow-hologram viewing-angle colour. Virtual holograms for
// stage/prop planning (foil, holographic film, Pepper's-ghost style
// displays). Diffraction-grating *angles* also appear in color8; this
// layer is the hologram recording/replay model on top of them.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>

namespace lumen::color14 {

using color::Srgb;

// Transmission hologram fringe spacing (nm) for two beams at angle
// `angleBetweenBeamsDeg` recording wavelength `lambdaNm`:
// Lambda = lambda / (2 sin(theta/2)).
double fringeSpacingNm(double lambdaNm, double angleBetweenBeamsDeg);
// Reflection (Denisyuk) fringe-plane spacing (nm) inside emulsion of
// refractive index n at external incidence `incidenceDeg`:
// Lambda = lambda / (2 sqrt(n^2 - sin^2(incidence))).
double reflectionFringeSpacingNm(double lambdaNm, double refractiveIndex,
                                 double incidenceDeg = 0.0);
// Spatial frequency of a fringe/grating period.
double linesPerMm(double spacingNm);
double spacingNmForLinesPerMm(double linesPerMmValue);

// Grating equation: diffraction angle (degrees) for order m, incidence
// angle (degrees, sign convention d(sin i + sin d) = m lambda).
// nullopt when the order is evanescent (|sin d| > 1).
std::optional<double> gratingDiffractionAngleDeg(double lambdaNm,
                                                 double linesPerMmValue,
                                                 double incidenceDeg,
                                                 int order);
// Highest propagating order at normal incidence.
int maxGratingOrder(double lambdaNm, double linesPerMmValue);
// Angular dispersion d(theta)/d(lambda) in degrees per nm at the given
// geometry; nullopt if the order does not propagate.
std::optional<double> angularDispersionDegPerNm(double lambdaNm,
                                                double linesPerMmValue,
                                                double incidenceDeg,
                                                int order);

// Volume reflection hologram replay bandwidth (nm, FWHM approx):
// dLambda ~ lambda^2 / (2 n L) for emulsion thickness L.
double spectralSelectivityNm(double lambdaNm, double thicknessUm,
                             double refractiveIndex = 1.5);
// Angular selectivity (degrees, approx): fringe spacing / thickness.
double angularSelectivityDeg(double lambdaNm, double thicknessUm,
                             double refractiveIndex = 1.5);
// How many angularly multiplexed holograms fit in an angular range.
double multiplexCapacity(double angularRangeDeg, double lambdaNm,
                         double thicknessUm, double refractiveIndex = 1.5);

// Kogelnik coupled-wave efficiency for a lossless reflection hologram:
// eta = tanh^2(pi * dn * L / (lambda cos theta)). 0..1.
double diffractionEfficiency(double indexModulation, double thicknessUm,
                             double lambdaNm, double incidenceDeg = 0.0);
// Index modulation that reaches a target efficiency (inverse tanh);
// +inf for target >= 1.
double indexModulationForEfficiency(double targetEta, double thicknessUm,
                                    double lambdaNm,
                                    double incidenceDeg = 0.0);

// Emulsion shrinkage blue-shifts replay: lambda' = lambda (1 - shrink).
double shrunkReplayNm(double lambdaNm, double shrinkFraction);
// Recording wavelength needed so that, after shrinkage, replay lands on
// the target: lambda_rec = lambda_target / (1 - shrink).
double recordingNmForTarget(double targetNm, double shrinkFraction);

// Rainbow hologram: replay wavelength vs viewing angle. Model: linear
// sweep from `redAngleDeg` (650 nm) to `blueAngleDeg` (450 nm), clamped.
double rainbowWavelengthNm(double viewAngleDeg, double redAngleDeg = -30.0,
                           double blueAngleDeg = 30.0);
double rainbowAngleForWavelength(double lambdaNm, double redAngleDeg = -30.0,
                                 double blueAngleDeg = 30.0);
Srgb rainbowColor(double viewAngleDeg, double redAngleDeg = -30.0,
                  double blueAngleDeg = 30.0);
// Colour separation between two viewers `separationDeg` apart (CIEDE2000)
// — how differently two seats see the same rainbow hologram.
double rainbowSeatDeltaE(double viewAngleDeg, double separationDeg);

std::string explainHologram(double lambdaNm, double thicknessUm);

} // namespace lumen::color14
