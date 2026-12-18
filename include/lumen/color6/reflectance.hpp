#pragma once
// LUMEN color6 — spectral reflectance & subtractive mixing depth on the
// color3 SPD grid (380..780 nm / 5 nm): Kubelka-Munk single- and
// two-constant paint mixing, finite-layer (masstone/understone) model,
// Beer-Lambert dye/gel stacking, reflectance <-> XYZ under an illuminant,
// and smooth spectral reconstruction from XYZ with metamerism check.
// Parametric/original models for preview; not measured pigment data.
#include "lumen/color/color.hpp"
#include "lumen/color3/spectral.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color6 {

using color::Srgb;
using color::Xyz;
using color3::Spd;

// Reflectance spectrum R(lambda), nominally 0..1 per sample.
using Reflectance = Spd;

Reflectance reflectanceFlat(double r);                       // neutral grey
Reflectance reflectanceGaussian(double centerNm, double fwhmNm,
                                double peak, double floorR = 0.02);
// Original illustrative pigment set (parametric curves, not measurements).
std::vector<std::string> pigmentNames();
std::optional<Reflectance> pigmentReflectance(const std::string& name);
bool isValidReflectance(const Reflectance& r, double eps = 1e-9);
Reflectance clampReflectance(const Reflectance& r);

// XYZ of a reflectance under an illuminant SPD; perfect diffuser -> Y = 1
// (illuminant white). Black illuminant -> {0,0,0}.
Xyz reflectanceToXyz(const Reflectance& r, const Spd& illuminant);
Srgb reflectancePreview(const Reflectance& r, const Spd& illuminant);

// --------------------------------------------------------- Kubelka-Munk
// Single-constant: K/S = (1-R)^2 / (2R) per wavelength.
Spd kmKsFromReflectance(const Reflectance& r);
Reflectance kmReflectanceFromKs(const Spd& ks);
struct PaintMix {
    Reflectance reflectance;
    double concentration = 1.0; // relative amount, >= 0
};
// Concentration-weighted K/S mixing (opaque layer). Empty / all-zero
// concentrations -> flat mid-grey fallback flagged by valid=false.
struct KmMixResult { Reflectance reflectance; bool valid = false; };
KmMixResult kmMix(const std::vector<PaintMix>& paints);
// Tint (add white) / shade (add black) series, steps+1 entries incl. ends.
std::vector<Reflectance> kmTintSeries(const Reflectance& paint, int steps);
std::vector<Reflectance> kmShadeSeries(const Reflectance& paint, int steps);

// Two-constant model: separate absorption K and scattering S spectra.
struct KmPigment { Spd k, s; };
KmPigment kmPigmentFromReflectance(const Reflectance& r, double scattering = 1.0);
Reflectance kmReflectance(const KmPigment& p); // opaque Rinf
KmMixResult kmMixTwoConstant(const std::vector<KmPigment>& pigments,
                             const std::vector<double>& concentrations);
// Finite layer of thickness X (in 1/S units) over a substrate: masstone
// (thick) vs undertone (thin over white) behaviour.
Reflectance kmFiniteLayer(const KmPigment& p, double thickness,
                          const Reflectance& substrate);

// ---------------------------------------------------------- Beer-Lambert
// Transmittance spectrum T(lambda) 0..1 (gels/dyes). Stacking multiplies.
using Transmittance = Spd;
Transmittance stackTransmittance(const std::vector<Transmittance>& layers);
Spd opticalDensity(const Transmittance& t);          // -log10(T)
Transmittance transmittanceFromDensity(const Spd& od);
Transmittance scalePathLength(const Transmittance& t, double factor); // T^f
double meanTransmittance(const Transmittance& t);
double luminousTransmittance(const Transmittance& t, const Spd& illuminant);
// Illuminant seen through a gel stack -> XYZ (Y relative to bare illuminant).
Xyz gelledIlluminantXyz(const Spd& illuminant,
                        const std::vector<Transmittance>& gels);

// ------------------------------------------------- spectral reconstruction
struct ReconstructionResult {
    Reflectance reflectance;
    Xyz achievedXyz{};
    double deltaE2000 = 0;      // vs target under the fitting illuminant
    bool valid = false;
    int iterations = 0;
};
// Smooth, bounded reflectance matching target XYZ under `illuminant`
// (projected-gradient fit on a Gaussian basis + smoothness penalty).
// Metameric by nature: check under a second illuminant with the helper.
ReconstructionResult reconstructReflectance(const Xyz& target,
                                            const Spd& illuminant,
                                            double smoothness = 1.0);
double metamerismIndex(const Reflectance& a, const Reflectance& b,
                       const Spd& illuminantA, const Spd& illuminantB);

} // namespace lumen::color6
