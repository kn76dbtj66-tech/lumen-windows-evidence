#pragma once
// LUMEN color9 — optical glass, dispersion, lenses and polarisation:
// Sellmeier refractive indices (BK7 / fused silica / SF10) + Cauchy
// approximations (acrylic / water), Abbe numbers, prism deviation and
// angular dispersion, Snell / critical angle, thin-lens maker formula,
// longitudinal chromatic aberration, Airy disc / diffraction cutoff,
// depth of field, fibre numerical aperture, etendue, and Stokes/Mueller
// polarisation calculus (polariser, retarder, rotator, Malus, waveplates).
// Planning/preview maths only; no physical output.
#include "lumen/color/color.hpp"

#include <array>
#include <optional>
#include <string>

namespace lumen::color9 {

// ------------------------------------------------------------ glass
enum class Glass { Bk7, FusedSilica, Sf10, Acrylic, Water };
const char* glassName(Glass g);
std::optional<Glass> glassFromName(const std::string& s);
// Refractive index at wavelength (nm). Sellmeier for the three glasses,
// Cauchy fits for acrylic/water. Wavelength clamped to 300..2000 nm.
double refractiveIndex(Glass g, double wavelengthNm);
// Abbe number Vd = (nd-1)/(nF-nC): high = low dispersion (crown ~64,
// flint ~28).
double abbeNumber(Glass g);
// dn/dlambda per nm at the given wavelength (negative: normal dispersion).
double dispersionPerNm(Glass g, double wavelengthNm);

// ------------------------------------------------------------ refraction
// Snell: refracted angle (deg) or nullopt on total internal reflection.
std::optional<double> snellAngleDeg(double n1, double n2, double incidenceDeg);
// Critical angle (deg) going n1 -> n2 (n1 > n2), else nullopt.
std::optional<double> criticalAngleDeg(double n1, double n2);
// Prism deviation (deg) for apex angle and incidence angle; nullopt when
// the ray cannot exit (TIR at the second face).
std::optional<double> prismDeviationDeg(double n, double apexDeg,
                                        double incidenceDeg);
// Minimum deviation (deg) and the incidence angle that achieves it.
double prismMinimumDeviationDeg(double n, double apexDeg);
double prismMinDeviationIncidenceDeg(double n, double apexDeg);
// Angular spread (deg) between two wavelengths through the same prism.
std::optional<double> prismAngularDispersionDeg(Glass g, double apexDeg,
                                                 double incidenceDeg,
                                                 double lambda1Nm = 486.1,
                                                 double lambda2Nm = 656.3);

// ------------------------------------------------------------ lenses
// Thin-lens maker: focal length (mm) from index and surface radii (mm,
// sign convention: R > 0 when the centre is to the right of the surface;
// use a huge radius for a flat surface).
double lensmakerFocalMm(double n, double radius1Mm, double radius2Mm);
// Focal length at a wavelength given the focal length at the d-line
// (587.6 nm): f(lambda) = f_d (nd-1)/(n(lambda)-1).
double focalAtWavelengthMm(Glass g, double focalAtDMm, double wavelengthNm);
// Longitudinal chromatic aberration: focal spread F..C (mm).
double chromaticFocalSpreadMm(Glass g, double focalAtDMm);
// Airy disc radius (um) at the focal plane: 1.22 lambda N.
double airyRadiusUm(double fNumber, double wavelengthNm = 550.0);
// Incoherent diffraction cutoff (cycles/mm): 1/(lambda N).
double diffractionCutoffCyclesPerMm(double fNumber, double wavelengthNm = 550.0);
double hyperfocalMm(double focalMm, double fNumber, double circleOfConfusionMm = 0.03);
struct DepthOfField {
    double nearMm = 0;
    double farMm = 0; // may be +inf past the hyperfocal distance
    double totalMm = 0;
};
DepthOfField depthOfFieldMm(double focalMm, double fNumber, double focusMm,
                            double circleOfConfusionMm = 0.03);

// ------------------------------------------------------------ fibre / etendue
double fiberNumericalAperture(double nCore, double nClad);
double fiberAcceptanceAngleDeg(double nCore, double nClad, double nAmbient = 1.0);
// Etendue (mm^2 sr) = area x solid angle; conserved through ideal optics.
double etendueMm2Sr(double areaMm2, double solidAngleSr);
double etendueFromNaMm2Sr(double areaMm2, double numericalAperture);

// ------------------------------------------------------------ polarisation
struct Stokes {
    double i = 0; // total intensity
    double q = 0; // horizontal - vertical
    double u = 0; // +45 - -45
    double v = 0; // right - left circular
};
Stokes stokesUnpolarized(double intensity = 1.0);
Stokes stokesLinear(double intensity, double angleDeg);
Stokes stokesCircular(double intensity, bool rightHanded = true);
double degreeOfPolarization(const Stokes& s); // 0..1
double polarizationAngleDeg(const Stokes& s); // [0,180)
double ellipticityAngleDeg(const Stokes& s);  // [-45,45], sign = handedness
bool isPhysicalStokes(const Stokes& s, double eps = 1e-9);

using MuellerMatrix = std::array<std::array<double, 4>, 4>;
MuellerMatrix muellerIdentity();
MuellerMatrix muellerPolarizer(double angleDeg);       // ideal linear
MuellerMatrix muellerRetarder(double retardanceDeg, double fastAxisDeg = 0.0);
MuellerMatrix muellerRotator(double angleDeg);         // optical activity
MuellerMatrix muellerDepolarizer(double depolarization01);
MuellerMatrix multiplyMueller(const MuellerMatrix& a, const MuellerMatrix& b);
Stokes applyMueller(const MuellerMatrix& m, const Stokes& s);
// Malus: intensity through an analyser at angle difference, with a finite
// extinction ratio (leakage fraction) for real polarisers.
double malusIntensity(double intensity, double angleDiffDeg,
                      double leakageFraction = 0.0);
// Waveplate retardance (deg) and the thickness for quarter/half wave.
double waveplateRetardanceDeg(double birefringence, double thicknessUm,
                              double wavelengthNm = 550.0);
double quarterWaveThicknessUm(double birefringence, double wavelengthNm = 550.0,
                              int order = 0);
double halfWaveThicknessUm(double birefringence, double wavelengthNm = 550.0,
                           int order = 0);

std::string explainOptics(Glass g);

} // namespace lumen::color9
