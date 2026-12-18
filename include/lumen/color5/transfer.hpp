#pragma once
// LUMEN color5 — transfer functions & exposure: display EOTFs (gamma,
// BT.1886, CIE L*), camera log encodings (generic parametric log plus
// LogC / S-Log3 / V-Log style presets), exposure-stop maths, ND filters,
// quantisation banding risk. PQ/HLG live in lumen::color3.
// Honesty: the named log presets are preview-grade approximations of the
// published curves, not certified camera pipelines. Demo mode only.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>

namespace lumen::color5 {

using color::LinearRgb;

enum class TransferCurve {
    Linear,
    Gamma18,
    Gamma22,
    Gamma24,
    Bt1886,    // gamma 2.4 with black offset (see bt1886* for Lw/Lb)
    Lstar,     // CIE L* / 100
    LogGeneric,
    LogC,      // ARRI LogC3-style (EI800) approximation
    SLog3,     // Sony S-Log3-style approximation
    VLog,      // Panasonic V-Log-style approximation
};
const char* transferCurveName(TransferCurve c);
std::optional<TransferCurve> transferCurveFromName(const std::string& name);

// Encode linear-light (nominally 0..1, HDR > 1 allowed for log curves) to
// signal; decode is its inverse. Sign-preserving for gamma/L* below zero;
// log curves clamp at their linear toe.
double transferEncode(TransferCurve curve, double linear);
double transferDecode(TransferCurve curve, double encoded);
LinearRgb transferEncodeColor(TransferCurve curve, const LinearRgb& lin);
LinearRgb transferDecodeColor(TransferCurve curve, const LinearRgb& enc);

// BT.1886 with explicit white/black luminance (relative, Lw > Lb >= 0).
double bt1886Decode(double signal, double lw = 1.0, double lb = 0.0);
double bt1886Encode(double linear, double lw = 1.0, double lb = 0.0);

// Parametric log: encoded = c*log10(a*x + b) + d above the cut,
// e*x + f below it. Presets below fill these from published constants.
struct LogCurveParams {
    double a = 5.555556, b = 0.052272, c = 0.247190, d = 0.385537;
    double e = 5.367655, f = 0.092809;
    double cutLinear = 0.010591;
};
LogCurveParams logCurveParams(TransferCurve curve); // log curves only
double logEncode(const LogCurveParams& p, double linear);
double logDecode(const LogCurveParams& p, double encoded);

// -------------------------------------------------------------- exposure
double stopsToMultiplier(double stops);       // 2^stops
double multiplierToStops(double multiplier);  // log2, <=0 -> -inf guard
LinearRgb applyExposureStops(const LinearRgb& lin, double stops);
// EV at ISO 100 from aperture f-number and shutter seconds, corrected for
// ISO: EV = log2(N^2 / t) - log2(iso/100).
double exposureValue(double apertureF, double shutterSec, double iso = 100.0);
// ND filter: stops of attenuation for a transmittance (0..1) and inverse.
double ndStops(double transmittance);
double ndTransmittance(double stops);
// Stops between two positive luminance levels (max/min).
double dynamicRangeStops(double maxLevel, double minLevel);

// Smooth highlight roll-off: identity below knee, asymptotic to ceiling.
double softClip(double x, double knee = 0.8, double ceiling = 1.0);
LinearRgb softClipColor(const LinearRgb& lin, double knee = 0.8,
                        double ceiling = 1.0);

// ---------------------------------------------------------- quantisation
// Encoded-domain dither amplitude (half an LSB) for a bit depth.
double ditherAmplitude(int bitsPerChannel);
// Approx. encoded code steps per exposure stop at a linear level: low
// values mean visible banding risk in gradients at that level.
double codeStepsPerStop(TransferCurve curve, double linearLevel,
                        int bitsPerChannel = 8);
enum class BandingRisk { Low, Medium, High };
const char* bandingRiskName(BandingRisk r);
BandingRisk bandingRisk(TransferCurve curve, double linearLevel,
                        int bitsPerChannel = 8);

} // namespace lumen::color5
