#pragma once
// LUMEN color13 — birefringence / polarisation colour (Michel-Levy
// chart): retardance of a birefringent layer (cellophane, tape, stressed
// acrylic, ice) between polarisers gives interference colours that cycle
// black -> grey -> white -> yellow -> red -> violet -> blue -> green...
// with increasing retardance. Spectral sin^2(pi*R/lambda) model between
// crossed polarisers; parallel polarisers give the complementary colour.
// Stokes/Mueller calculus lives in color9, thin-film colour in color8;
// this is the retardance-colour chart for polarised-light looks.
// Virtual colours only.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color13 {

using color::LinearRgb;
using color::Srgb;

// Retardance R = deltaN * thickness. thickness in micrometres, R in nm.
double retardanceNm(double birefringence, double thicknessUm);
// Inverse: thickness (um) for a target retardance; +inf if deltaN <= 0.
double thicknessForRetardanceUm(double retardanceNm, double birefringence);
// Michel-Levy order: 1st order 0..550 nm, 2nd 550..1100, etc.
int retardanceOrder(double retardanceNm);
// Position within the order, 0..1 (0 = order boundary / sensitive tint).
double retardanceOrderFraction(double retardanceNm);
// True near an order boundary (the magenta "sensitive tint" region,
// within +-40 nm of a multiple of 550, excluding R = 0 black).
bool isSensitiveTint(double retardanceNm);

// Interference colour between crossed polarisers (default) or parallel
// polarisers (complementary: crossed + parallel ~= white at every R).
Srgb retardanceColor(double retardanceNm, bool crossedPolarisers = true);
// Relative transmitted luminance 0..~1 (crossed: 0 at R = 0).
double retardanceLuminance(double retardanceNm, bool crossedPolarisers = true);
// Colour sweep: n samples from 0 to maxRetardanceNm inclusive.
std::vector<Srgb> retardanceSweep(double maxRetardanceNm, int samples,
                                  bool crossedPolarisers = true);
// Nearest retardance in [0, maxRetardanceNm] whose crossed-polariser
// colour matches `target` (grid + local refine by CIEDE2000), with the
// achieved delta-E. Honest: saturated spectral colours may match poorly.
struct RetardanceMatch {
    double retardanceNm = 0;
    double deltaE = 0;
    Srgb color{};
};
RetardanceMatch retardanceForColor(const Srgb& target,
                                   double maxRetardanceNm = 2200.0);

// ------------------------------------------------------------ materials
struct BirefringentMaterial {
    std::string name;
    double birefringence = 0.01;   // deltaN, planning value
    double typicalThicknessUm = 25;
};
std::vector<BirefringentMaterial> birefringentMaterials();
std::optional<BirefringentMaterial> birefringentMaterialByName(const std::string& name);
// Stacked layers add retardance (axes aligned): colour of `layers`
// sheets of the material at its typical thickness.
double stackedRetardanceNm(const BirefringentMaterial& m, int layers);
Srgb stackedColor(const BirefringentMaterial& m, int layers,
                  bool crossedPolarisers = true);
// Rotating the layer between crossed polarisers modulates brightness as
// sin^2(2*angle): dark at 0/90 deg (axes aligned), brightest at 45.
double rotationTransmission(double angleDeg);
// Colour at a rotation angle (retardance colour scaled in linear light).
Srgb retardanceColorAtAngle(double retardanceNm, double angleDeg);

std::string explainRetardance(double retardanceNm);

} // namespace lumen::color13
