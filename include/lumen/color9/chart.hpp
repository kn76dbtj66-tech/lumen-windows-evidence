#pragma once
// LUMEN color9 — camera colour-chart calibration: 24-patch reference
// chart, white-balance gain estimation (grey-world / white-patch /
// shades-of-grey), least-squares 3x3 colour-correction matrix (CCM)
// fitting in linear RGB, per-patch deltaE reporting, neutral-ramp and
// saturation diagnostics, exposure offset from a grey patch, skin-tone
// ITA classification and chart rasterisation for previews. Reference
// values are the widely published sRGB approximations of the classic
// 24-patch chart. Virtual colours only; no physical output.
#include "lumen/color/color.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::color9 {

using color::Lab;
using color::LinearRgb;
using color::Matrix3;
using color::Srgb;

// ------------------------------------------------------------ reference
struct ChartPatch {
    std::string name;
    Srgb reference; // sRGB approximation of the patch under D65
};
// The classic 24 patches, row-major (6x4): colours, then neutral ramp.
const std::vector<ChartPatch>& colorChecker24();
std::optional<Srgb> chartPatchReference(const std::string& name);
// Indices of the six neutral patches (white .. black) in the chart.
std::vector<std::size_t> neutralPatchIndices();
// Patch centre in normalised chart coordinates (0..1, origin top-left).
struct ChartPoint { double x = 0, y = 0; };
ChartPoint chartPatchCenter(std::size_t index);
// Rasterise the chart (with gaps) into a width*height sRGB pixel buffer.
std::vector<Srgb> renderChartImage(int width, int height,
                                   const std::vector<Srgb>* measured = nullptr);

// ------------------------------------------------------- white balance
enum class WhiteBalanceMethod { GrayWorld, WhitePatch, ShadesOfGray };
const char* whiteBalanceMethodName(WhiteBalanceMethod m);
std::optional<WhiteBalanceMethod> whiteBalanceMethodFromName(const std::string& s);
struct WhiteBalanceGains {
    double r = 1, g = 1, b = 1; // normalised so g == 1
    bool valid = false;
};
// Estimate gains from measured pixels (linear RGB). GrayWorld assumes the
// scene average is neutral; WhitePatch uses the brightest pixels;
// ShadesOfGray is the Minkowski-p generalisation (p=1 grey-world,
// p->inf white-patch).
WhiteBalanceGains estimateWhiteBalance(const std::vector<LinearRgb>& pixels,
                                       WhiteBalanceMethod method =
                                           WhiteBalanceMethod::GrayWorld,
                                       double minkowskiP = 6.0);
// Gains that neutralise one measured neutral patch (e.g. chart grey).
WhiteBalanceGains gainsFromNeutral(const LinearRgb& measuredNeutral);
LinearRgb applyWhiteBalance(const LinearRgb& lin, const WhiteBalanceGains& gains);
Srgb applyWhiteBalance(const Srgb& c, const WhiteBalanceGains& gains);
// Correlated-colour-temperature flavour of a gain set: r/b ratio > 1
// means the illuminant was warm (tungsten-like), < 1 cool (shade-like).
double gainWarmthRatio(const WhiteBalanceGains& gains);

// ------------------------------------------------------------ CCM fit
// Least-squares 3x3 matrix mapping measured linear RGB to reference
// linear RGB, with optional ridge regularisation and optional row-sum
// preservation (rows sum to 1, so neutrals stay neutral). nullopt when
// inputs mismatch / are empty / degenerate.
std::optional<Matrix3> fitColorCorrectionMatrix(
    const std::vector<LinearRgb>& measured,
    const std::vector<LinearRgb>& reference, double ridge = 1e-6,
    bool preserveNeutralRows = false);
LinearRgb applyCcm(const LinearRgb& lin, const Matrix3& ccm);
Srgb applyCcm(const Srgb& c, const Matrix3& ccm);
// Identity check / deviation: max |ccm - I| entry.
double ccmDeviationFromIdentity(const Matrix3& ccm);

// ------------------------------------------------------------ reporting
struct PatchError {
    std::string name;
    Srgb measured{};
    Srgb reference{};
    double deltaE = 0;          // CIEDE2000
    double chromaRatio = 1;     // measured/reference Lab chroma
    double hueErrorDeg = 0;     // signed Lab hue difference
};
struct ChartReport {
    std::vector<PatchError> patches; // worst deltaE first
    double meanDeltaE = 0, maxDeltaE = 0, rmsDeltaE = 0;
    double neutralMeanDeltaE = 0; // over the 6 neutral patches, if present
    double meanChromaRatio = 1;   // >1 oversaturated, <1 washed out
    std::string worstPatch;
    std::string grade; // "excellent" / "good" / "fair" / "poor"
    std::string explain;
};
// Compare measured patches against the 24-patch reference (same order).
// Extra/missing measured patches are compared over the common prefix.
ChartReport evaluateChart(const std::vector<Srgb>& measured);
// Exposure offset in stops implied by a measured grey vs its reference
// (+1 = measured one stop brighter than reference).
double exposureOffsetStops(const Srgb& measuredGrey, const Srgb& referenceGrey);

// ------------------------------------------------------------ skin tone
// Individual Typology Angle (deg) from Lab: atan((L-50)/b). Higher =
// lighter skin. Standard dermatology/colorimetry classification bands.
double skinItaDeg(const Lab& lab);
const char* skinItaCategory(double itaDeg); // very light .. dark
double labChroma(const Lab& lab);
double labHueDeg(const Lab& lab);

std::string explainChart(const ChartReport& report);

} // namespace lumen::color9
