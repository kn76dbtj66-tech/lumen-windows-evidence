#pragma once
// LUMEN color3 — colour fades, chases and procedural looks for playback.
// Deterministic (seeded) generators; flash-safety limiter included because a
// console must not be able to strobe an audience into harm by accident.
// Demo mode only: frames are virtual values, nothing is transmitted.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <cstdint>
#include <vector>

namespace lumen::color3 {

using color::EmitterSet;
using color::Srgb;

// ------------------------------------------------------------ easing
enum class Easing {
    Linear, SmoothStep, EaseInQuad, EaseOutQuad, EaseInOutQuad,
    EaseInCubic, EaseOutCubic, EaseInOutCubic, EaseInSine, EaseOutSine,
    EaseInOutSine, EaseInExpo, EaseOutExpo, StepEnd, StepStart,
};
const char* easingName(Easing e);
double applyEasing(Easing e, double t01); // clamped, monotonic, f(0)=0 f(1)=1

// ------------------------------------------------------- colour interpolation
enum class InterpSpace { Srgb, LinearRgb, OkLab, Lab, LchShortest, LchLongest, Hsv, Xyz };
const char* interpSpaceName(InterpSpace s);
Srgb interpolateColor(const Srgb& a, const Srgb& b, double t01,
                      InterpSpace space = InterpSpace::OkLab);
// Multi-stop gradient sampled at t (stops evenly spaced, >= 2; else first/black).
Srgb gradientAt(const std::vector<Srgb>& stops, double t01,
                InterpSpace space = InterpSpace::OkLab);
std::vector<Srgb> gradientSteps(const std::vector<Srgb>& stops, std::size_t count,
                                InterpSpace space = InterpSpace::OkLab);

// ------------------------------------------------------------ fade plans
struct FadeFrame {
    double timeSec = 0;
    Srgb color{};
    double intensity = 1.0; // master level 0..1 at this frame
};
struct FadeOptions {
    double durationSec = 2.0;
    double fps = 40.0;                 // console frame rate
    Easing easing = Easing::EaseInOutSine;
    InterpSpace space = InterpSpace::OkLab;
    double fromIntensity = 1.0;
    double toIntensity = 1.0;
    // Dip intensity mid-fade (classic crossfade look): 0 = none, 1 = full dip
    // to dipFloor at the midpoint, shaped by sin(pi*t).
    double dipAmount = 0.0;
    double dipFloor = 0.0;
};
// Frames from t=0 to t=duration inclusive (duration<=0 -> single end frame).
std::vector<FadeFrame> planFade(const Srgb& from, const Srgb& to, const FadeOptions& opts = {});
// Sample a planned fade at an arbitrary time (clamped), interpolating frames.
FadeFrame sampleFade(const std::vector<FadeFrame>& frames, double timeSec);

// Crossfade between two emitter drive vectors. `dipCompensation` > 0 boosts
// the midpoint so total light does not sag when colours are complementary
// (boost capped so no drive exceeds its maxDrive).
struct DriveFadeOptions {
    double dipCompensation = 0.0; // 0..1
    Easing easing = Easing::Linear;
};
std::vector<double> crossfadeDrives(const EmitterSet& set,
                                    const std::vector<double>& from,
                                    const std::vector<double>& to, double t01,
                                    const DriveFadeOptions& opts = {});
// Total relative output (Y) of a drive vector — for dip measurement.
double drivesOutputY(const EmitterSet& set, const std::vector<double>& drives);

// ------------------------------------------------------------ chases
enum class ChasePattern { Forward, Reverse, PingPong, CenterOut, EdgesIn, RandomOrder, Alternate };
const char* chasePatternName(ChasePattern p);
// Per-fixture level 0..1 at `phase` (0..1 over one chase cycle) with a soft
// window of `width` (fraction of the rig lit at once, 0..1).
std::vector<double> chaseLevels(std::size_t fixtureCount, double phase,
                                ChasePattern pattern = ChasePattern::Forward,
                                double width = 0.25, std::uint64_t seed = 42);
// Colour chase: fixtures take colours from the palette, offset by position
// and phase; `spread` = palette cycles across the rig.
std::vector<Srgb> chaseColors(std::size_t fixtureCount, const std::vector<Srgb>& palette,
                              double phase, double spread = 1.0,
                              InterpSpace space = InterpSpace::OkLab);
// Rainbow across the rig, rotating with phase (OKLCh hue wheel).
std::vector<Srgb> rainbowRig(std::size_t fixtureCount, double phase,
                             double lightness = 0.72, double chroma = 0.14,
                             double spread = 1.0);

// ------------------------------------------------- procedural looks (seeded)
// Flickering warm source (candle/fire): returns intensity 0..1 and colour.
// Deterministic in (timeSec, seed): same inputs, same output, any frame rate.
struct FlickerSample { double intensity = 1; Srgb color{}; double kelvin = 2200; };
FlickerSample candleFlicker(double timeSec, std::uint64_t seed = 1, double depth = 0.35);
FlickerSample fireFlicker(double timeSec, std::uint64_t seed = 1, double depth = 0.6);
// Lightning: mostly dark with brief double-strike flashes. intensity 0..1.
double lightningIntensity(double timeSec, std::uint64_t seed = 1,
                          double strikesPerMinute = 6.0);
// Slow breathing (sine with a held top), period in seconds.
double breathingLevel(double timeSec, double periodSec = 6.0, double floorLevel = 0.15);

// ------------------------------------------------------- flash safety
// Photosensitivity guard (heuristic, WCAG-inspired): limits how often the
// output may swing by more than `swingThreshold` in relative luminance.
// Feed it every output frame; it holds/clamps unsafe transitions and reports.
struct FlashGuardOptions {
    double maxFlashesPerSecond = 3.0;
    double swingThreshold = 0.25;   // relative-luminance swing counted as a flash edge
    double darkLuminance = 0.8;     // swings only count below this (WCAG-ish)
};
struct FlashGuardResult {
    Srgb color{};
    double intensity = 1.0;
    bool clamped = false;      // this frame was held back
    int flashesInWindow = 0;   // counted flash edges in the last second
};
class FlashGuard {
public:
    explicit FlashGuard(FlashGuardOptions opts = {}) : opts_(opts) {}
    FlashGuardResult process(const Srgb& color, double intensity, double timeSec);
    void reset();
    [[nodiscard]] int totalClamped() const { return clampedCount_; }
private:
    FlashGuardOptions opts_;
    std::vector<double> edgeTimes_;
    double lastLuminance_ = -1;
    double lastDirection_ = 0;
    Srgb heldColor_{};
    double heldIntensity_ = 1.0;
    bool haveHeld_ = false;
    int clampedCount_ = 0;
};
// Offline check: would this frame sequence violate the guard? Returns the
// index of the first offending frame, or -1. Frames need timeSec set.
int firstFlashViolation(const std::vector<FadeFrame>& frames,
                        const FlashGuardOptions& opts = {});

} // namespace lumen::color3
