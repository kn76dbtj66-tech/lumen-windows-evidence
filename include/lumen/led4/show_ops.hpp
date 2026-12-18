#pragma once
// led4 show_ops: show-time behaviour of the wall -- ambient-adaptive
// brightness (lux curve + slew limiting + schedule caps), HDR EOTFs
// (PQ/HLG) and tone/gamut mapping, bit-depth dithering, clock-sync drift,
// signal-path failover simulation and fade/blackout ramps with a
// photosafety flash-rate check. Pure arithmetic; no output is produced.
#include "lumen/led4/common.hpp"

namespace lumen::led4 {

// ------------------------------------------------------- adaptive brightness
struct LuxPoint {
    double lux = 0.0;
    double nits = 0.0;
};
struct AmbientCurve {
    std::vector<LuxPoint> points;  // ascending lux, non-decreasing nits
    double minNits = 20.0;
    double maxNits = 5000.0;
};
IssueList validateAmbientCurve(const AmbientCurve& curve);
// Target luminance for an ambient level: interpolation in log10(lux) space
// (perception is roughly logarithmic), clamped to the curve ends and to
// [minNits, maxNits]. Invalid curve/lux -> clamped minNits, never NaN.
double targetNitsForLux(const AmbientCurve& curve, double lux);

// Stateful controller: moves the current brightness toward the ambient
// target at most `slewNitsPerSec` (audience must not see pumping) and
// ignores target changes inside `deadbandPct` (sensor noise / passing
// clouds). Deterministic given the same update sequence.
class BrightnessController {
  public:
    BrightnessController(AmbientCurve curve, double slewNitsPerSec,
                         double deadbandPct = 5.0, double startNits = -1.0);
    double update(double lux, double dtSec);  // returns current nits
    [[nodiscard]] double currentNits() const { return current_; }
    [[nodiscard]] double targetNits() const { return target_; }
    void reset(double nits);
  private:
    AmbientCurve curve_;
    double slew_, deadbandPct_, current_, target_;
};

// Time-of-day brightness cap (curfew / neighbour agreements). Minutes are
// 0..1439; a window may wrap midnight (start > end).
struct BrightnessWindow {
    int startMinute = 0, endMinute = 0;  // [start, end)
    double capNits = 0.0;
    std::string label;
};
// Tightest applicable cap at a minute, or nullopt when uncapped.
std::optional<double> brightnessCapAt(const std::vector<BrightnessWindow>& windows,
                                      int minuteOfDay);
IssueList validateBrightnessWindows(const std::vector<BrightnessWindow>& windows);

// ---------------------------------------------------------------------- HDR
// SMPTE ST 2084 (PQ): signal 0..1 <-> absolute luminance 0..10000 nits.
double pqEotf(double signal);
double pqInverseEotf(double nits);
// Hybrid Log-Gamma (BT.2100, scene-linear 0..1 <-> signal 0..1, no OOTF).
double hlgInverseOetf(double signal);
double hlgOetf(double sceneLinear);

enum class ToneMap { None, Reinhard, AcesFitted };
// Map linear HDR luminance (1.0 = reference white) into display range.
// Reinhard uses `whitePoint` (value that maps to 1.0); ACES fitted is the
// Narkowicz approximation. Negative/NaN input -> 0.
double toneMap(double linear, ToneMap mode, double whitePoint = 4.0);

struct Rgb {
    double r = 0, g = 0, b = 0;
    bool operator==(const Rgb&) const = default;
};
enum class GamutMap { Clamp, DesaturateToLuma };
// Bring an out-of-gamut linear RGB into [0,1]^3. Clamp clips per channel
// (hue shifts); DesaturateToLuma mixes toward Rec.709 luma until in range
// (hue preserved better, saturation lost). In-gamut input is unchanged.
Rgb gamutMap(Rgb c, GamutMap mode);
[[nodiscard]] bool inGamut(Rgb c);

// ----------------------------------------------------------------- dithering
// Quantize a 0..1 value to `bits` (1..16) levels, round-to-nearest.
double quantize(double value01, int bits);
// Ordered Bayer 4x4 dither of one pixel: breaks banding in gradients at
// low bit depth. Deterministic in (x, y).
double ditherBayer(double value01, int bits, std::int64_t x, std::int64_t y);
// Floyd-Steinberg error diffusion over a row-major image. Returns quantized
// values (same size); invalid geometry/bits -> empty.
std::vector<double> ditherFloydSteinberg(const std::vector<double>& image,
                                         std::int64_t width, std::int64_t height,
                                         int bits);
// Banding risk for a smooth gradient spanning `range01` of full scale:
// visible steps are likely when the code step exceeds ~1% of local level in
// the shadows. Returns 0 (smooth) .. 1 (severe banding), advisory.
double bandingRisk(int bits, double gamma, double range01);

// ---------------------------------------------------------------------- sync
// Clock drift of a free-running processor/genlock source.
double driftMsAfter(double ppmOffset, double seconds);
// Seconds until |drift| reaches `budgetMs`; nullopt if it never does
// (zero offset) or inputs are invalid.
std::optional<double> secondsToDriftBudget(double ppmOffset, double budgetMs);
// Phase of a source relative to the frame grid, in [0, framePeriodMs).
double framePhaseMs(double offsetMs, double fps);
// Recommended resync interval keeping drift inside half a frame, capped to
// [1 s, 3600 s]; nullopt for a perfect clock (no resync needed).
std::optional<double> recommendedResyncSec(double ppmOffset, double fps);

// ------------------------------------------------------------------ failover
struct SignalPath {
    std::string id;
    int priority = 0;          // lower = preferred
    bool healthy = true;
    double latencyMs = 0.0;    // end-to-end path latency
};
struct FailoverSpec {
    double detectMs = 100.0;   // loss detection time
    double switchMs = 50.0;    // router/processor switch
    double relockMs = 200.0;   // receiver relock / frame sync
    double fps = 60.0;
    double blackBudgetMs = 1000.0;  // longest acceptable blackout
};
struct FailoverResult {
    bool possible = false;
    std::string fromPath, toPath;
    double blackMs = 0.0;
    std::int64_t blackFrames = 0;
    double latencyJumpMs = 0.0;  // backup latency - primary latency
    IssueList issues;
};
// Simulate losing `primaryId`: pick the best healthy backup, total the
// blackout (detect + switch + relock) in ms and whole frames, and flag
// budget overruns and latency jumps > 1 frame (visible lip-sync step).
FailoverResult simulateFailover(const std::vector<SignalPath>& paths,
                                const std::string& primaryId,
                                const FailoverSpec& spec = {});

// --------------------------------------------------------------------- ramps
enum class RampCurve { Linear, Smoothstep, Exponential };
// Fade/blackout ramp from `from` to `to` (0..1 levels) sampled at `fps`
// over `durationSec`, endpoints exact, monotonic. Invalid input -> empty.
std::vector<double> makeRamp(double from, double to, double durationSec,
                             double fps, RampCurve curve = RampCurve::Smoothstep);

struct FlashCheck {
    int flashes = 0;             // worst 1-second window
    double maxFlashesPerSec = 0.0;
    bool exceedsLimit = false;   // > 3 flashes/s (WCAG 2.3.1 advisory)
    IssueList issues;
};
// Photosafety advisory: count luminance swings of >= `swingThreshold`
// (default 0.25 of full scale) in a per-frame level series; more than 3
// flash pairs in any 1 s window is flagged. Advisory only -- not a
// medical/photosafety certification.
FlashCheck checkFlashRate(const std::vector<double>& levels01, double fps,
                          double swingThreshold = 0.25);

// ------------------------------------------------------------------ exports
std::string ambientCurveCsv(const AmbientCurve& curve);
std::string showOpsJson(const AmbientCurve& curve, const FailoverResult& failover,
                        const FlashCheck& flash);
std::string explainShowOps(const AmbientCurve& curve, const FailoverResult& failover,
                           const FlashCheck& flash);

}  // namespace lumen::led4
