#pragma once
// LUMEN fixture depth-15: dimmer-curve, quantisation, PWM/camera and
// dim-to-warm planning (lumen::fix15).
//
// Declared curve arithmetic only: the caller picks a curve family and
// its parameter; nothing here claims a real fixture follows it.
// Quantisation is round-to-nearest code at a declared bit depth.
// PWM/camera figures compare entered PWM frequency against entered
// frame rate / shutter time and a caller-declared minimum number of
// PWM cycles per exposure: no banding threshold is built in, and an
// unknown frequency, frame rate or shutter is Unknown, never safe.
// Dim-to-warm interpolates between caller-declared Kelvin endpoints.
//
// Demo mode only: levels, codes and verdicts are data; nothing dims,
// emits DMX or enables physical output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix15 {

struct DimmerIssue {
    std::string code;
    std::string detail;
};

// ------------------------------------------------------------ curves
enum class CurveKind {
    Linear,      // y = x                       (param ignored)
    Power,       // y = x^p                     (param p > 0)
    Exponential, // y = (e^(kx)-1)/(e^k-1)     (param k > 0)
    Logarithmic, // y = ln(1+kx)/ln(1+k)       (param k > 0)
    SCurve,      // y = 3x^2 - 2x^3 smoothstep  (param ignored)
};
// Output level for input x in [0,1]. Endpoints are exact: 0 -> 0,
// 1 -> 1 for every family. Invalid x or (where used) param: nullopt.
[[nodiscard]] std::optional<double> curveOutput(CurveKind kind, double x, double param);
// Inverse: input that yields output y in [0,1] on the same curve.
[[nodiscard]] std::optional<double> curveInput(CurveKind kind, double y, double param);

// ------------------------------------------------------------ quantisation
// Round-to-nearest code for a level in [0,1] at `bits` in [1,16]:
// round(level * (2^bits - 1)). Halves round away from zero (up here).
[[nodiscard]] std::optional<long long> quantiseCode(double level, int bits);
// Level of a code: code / (2^bits - 1), code in range.
[[nodiscard]] std::optional<double> codeLevel(long long code, int bits);
// Curve output at a code, and the code whose curve output is nearest
// a target output (via the inverse curve, then quantise).
[[nodiscard]] std::optional<double> curveOutputAtCode(CurveKind kind, long long code, int bits,
                                                      double param);
[[nodiscard]] std::optional<long long> codeForCurveOutput(CurveKind kind, double y, int bits,
                                                          double param);
// Low-end step ratio: curve output at code 2 over output at code 1.
// A ratio near 1 is a fine low end; large means the first steps jump.
// Nullopt when code 2 does not exist (bits < 2) or output is 0 there.
[[nodiscard]] std::optional<double> lowEndStepRatio(CurveKind kind, int bits, double param);
// How many non-zero codes have curve output strictly below `threshold`
// in (0,1]. Exact count over all codes at the declared bit depth.
[[nodiscard]] std::optional<long long> codesBelowOutput(CurveKind kind, int bits, double param,
                                                        double threshold);

// ------------------------------------------------------------ fades
// Largest single-update output jump when fading input from `fromX` to
// `toX` (either direction) linearly in input over `durationSec` at
// `updateHz` updates per second, through the declared curve. The
// fade is sampled at update instants including both ends; a fade
// shorter than one update interval is a single jump. Duration and
// rate must be > 0. This is the declared model, not a perception
// claim: whether a jump is visible is the caller's judgement.
[[nodiscard]] std::optional<double> fadeMaxOutputJump(CurveKind kind, double fromX, double toX,
                                                      double durationSec, double updateHz,
                                                      double param);

// ------------------------------------------------------------ PWM / camera
// PWM cycles inside one camera exposure: pwmHz * shutterSec.
[[nodiscard]] std::optional<double> pwmCyclesPerExposure(double pwmHz, double shutterSec);
// PWM cycles per frame: pwmHz / frameRateHz (need not be integral).
[[nodiscard]] std::optional<double> pwmCyclesPerFrame(double pwmHz, double frameRateHz);
// Alias (beat) frequency of PWM sampled at the frame rate:
// |pwmHz - round(pwmHz/frameRate)*frameRate|, in [0, frameRate/2].
// Zero means the PWM is an exact multiple of the frame rate.
[[nodiscard]] std::optional<double> pwmBeatHz(double pwmHz, double frameRateHz);

struct CameraSpec {
    std::string id;
    std::optional<double> frameRateHz; // unknown -> verdict unknown
    std::optional<double> shutterSec;  // unknown -> verdict unknown
};
enum class PwmVerdict { MeetsDeclared, BelowDeclared, Unknown, Invalid };
struct PwmEntry {
    std::string id;
    PwmVerdict verdict = PwmVerdict::Unknown;
    std::optional<double> cyclesPerExposure;
    std::optional<double> beatHz;
    std::vector<DimmerIssue> issues;
};
struct PwmReport {
    std::vector<PwmEntry> entries; // input order
    std::size_t meets = 0, below = 0, unknown = 0, invalid = 0;
    std::optional<std::string> fewestCyclesId; // smallest known cycles
    std::vector<DimmerIssue> issues;
};
// MeetsDeclared only when cycles per exposure >= the caller-declared
// `minCyclesPerExposure` (> 0). Unknown PWM frequency makes every
// entry Unknown (never MeetsDeclared); present-but-impossible values
// are Invalid. "Meets" is against the entered threshold only, not a
// guarantee of banding-free pictures.
[[nodiscard]] PwmReport assessPwmForCameras(std::optional<double> pwmHz,
                                            double minCyclesPerExposure,
                                            const std::vector<CameraSpec>& cameras);

// ------------------------------------------------------------ dim-to-warm
// Colour temperature at dim level x in [0,1] under the declared model
// warmK + (fullK-warmK) * x^p, p > 0 (p = 1 linear in level).
// Requires 0 < warmK <= fullK. At x=0 the result is warmK, at 1 fullK.
[[nodiscard]] std::optional<double> dimToWarmKelvin(double x, double warmK, double fullK,
                                                    double exponent);
// Inverse: level that yields `kelvin` between warmK and fullK.
// warmK == fullK has no unique level except at that temperature,
// which is reported nullopt rather than an invented level.
[[nodiscard]] std::optional<double> levelForKelvin(double kelvin, double warmK, double fullK,
                                                   double exponent);

} // namespace lumen::fix15
