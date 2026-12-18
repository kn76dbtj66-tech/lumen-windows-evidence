#pragma once
// LUMEN color5 — chromatic adaptation depth: CAT02 / CAT16 / von Kries /
// XYZ-scaling transforms (Bradford lives in lumen::color), degree of
// adaptation, corresponding colours, mixed-illuminant prediction and
// camera-style illuminant estimation + white-balance gains.
// Demo mode only: colours are virtual; nothing emits DMX/network output.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color5 {

using color::LinearRgb;
using color::Matrix3;
using color::Srgb;
using color::WhitePoint;
using color::Xy;
using color::Xyz;

enum class CatModel { XyzScaling, VonKriesHpe, Bradford, Cat02, Cat16 };
const char* catModelName(CatModel m);
std::optional<CatModel> catModelFromName(const std::string& name); // loose match

// XYZ -> cone-response matrix for the model (identity for XYZ scaling).
Matrix3 catMatrix(CatModel m);

// Full adaptation matrix: M^-1 * diag(degree-blended white ratios) * M.
// degree 1 = complete adaptation (source white maps onto dest white),
// degree 0 = identity. Degenerate whites yield the identity matrix.
Matrix3 chromaticAdaptationMatrix(const Xyz& srcWhite, const Xyz& dstWhite,
                                  CatModel model = CatModel::Cat16,
                                  double degree = 1.0);
Xyz adaptColor(const Xyz& xyz, const Xyz& srcWhite, const Xyz& dstWhite,
               CatModel model = CatModel::Cat16, double degree = 1.0);
Xyz adaptColor(const Xyz& xyz, WhitePoint from, WhitePoint to,
               CatModel model = CatModel::Cat16, double degree = 1.0);
// sRGB convenience: XYZ is taken as D65-referred, adapted, clamped back.
Srgb adaptSrgb(const Srgb& c, WhitePoint from, WhitePoint to,
               CatModel model = CatModel::Cat16, double degree = 1.0);

enum class Surround { Dark, Dim, Average };
// CIECAM02-style degree of adaptation D from adapting luminance (cd/m^2).
// D -> F (0.8 dark / 0.9 dim / 1.0 average) at high luminance, lower in dark.
double degreeOfAdaptation(double adaptingLuminanceCdM2,
                          Surround surround = Surround::Average);

// ------------------------------------------------------ mixed illuminants
struct IlluminantMix {
    Xy xy{};              // chromaticity of the summed light
    double kelvin = 0;    // CCT of the mix (0 if degenerate)
    double duv = 0;       // signed distance from Planckian locus
    bool valid = false;
};
// Additive mix of two illuminants: fractionB is B's share of total
// luminance before intensityRatioB scales B's contribution.
IlluminantMix mixIlluminants(Xy a, Xy b, double fractionB,
                             double intensityRatioB = 1.0);

// ------------------------------------------- illuminant estimation / WB
enum class IlluminantEstimator { GrayWorld, WhitePatch, ShadesOfGray };
const char* illuminantEstimatorName(IlluminantEstimator e);

// Estimate the illuminant colour (linear RGB, brightest channel = 1) from
// gamma-encoded pixels. Empty/degenerate input -> neutral {1,1,1}.
// minkowskiP is the Shades-of-Gray exponent (1 = gray world, inf = white
// patch); whitePatchPercentile (0..1) makes WhitePatch robust to hot pixels.
LinearRgb estimateIlluminant(const std::vector<Srgb>& pixels,
                             IlluminantEstimator method =
                                 IlluminantEstimator::ShadesOfGray,
                             double minkowskiP = 6.0,
                             double whitePatchPercentile = 0.99);

// Per-channel gains that neutralise `illuminant`. preserveLuminance keeps
// the geometric mean of the gains at 1; otherwise the smallest gain is 1
// (boost-only, never attenuates a channel).
LinearRgb whiteBalanceGains(const LinearRgb& illuminant,
                            bool preserveLuminance = true);
Srgb applyWhiteBalance(const Srgb& c, const LinearRgb& gains);
LinearRgb applyWhiteBalanceLinear(const LinearRgb& lin, const LinearRgb& gains);

} // namespace lumen::color5
