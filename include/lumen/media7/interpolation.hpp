#pragma once
// LUMEN media7 — frame interpolation / retiming depth for the virtual
// media server: block-matching motion estimation (SAD + parabolic
// sub-pixel refinement), motion-compensated / blend / nearest in-between
// frames, weighted frame accumulation (shutter motion blur), speed-ramp
// retiming (piecewise-linear speed integrated to source time) and
// cadence/judder analysis. Deterministic math on caller-supplied virtual
// frames only: no decoder, no GPU, no display/projector/LED output.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media7 {

struct Vec2 {
    double x = 0, y = 0;
    bool operator==(const Vec2&) const = default;
    [[nodiscard]] double magnitude() const;
};

enum class InterpMode { Nearest, Blend, MotionCompensated };
std::string toString(InterpMode m);
std::optional<InterpMode> interpModeFromString(const std::string& s);

// ---- motion estimation -----------------------------------------------------
struct MotionVector {
    Vec2 v{};              // displacement a -> b, pixels
    double sadPerPixel = 0;  // mean abs luma error of the best match
    double confidence01 = 0; // 1 = perfect match, ->0 as SAD grows
};
struct MotionField {
    int blockSize = 8;
    int cols = 0, rows = 0;
    std::vector<MotionVector> vectors;  // row-major, cols*rows
    [[nodiscard]] bool valid() const {
        return cols > 0 && rows > 0 &&
               vectors.size() == std::size_t(cols) * std::size_t(rows);
    }
    [[nodiscard]] const MotionVector* at(int col, int row) const;
    [[nodiscard]] double meanMagnitude() const;
    [[nodiscard]] double maxMagnitude() const;
    [[nodiscard]] double meanConfidence() const;
    // Fraction of blocks whose magnitude exceeds px (moving area).
    [[nodiscard]] double movingFraction(double px = 0.5) const;
};
// Exhaustive block matching on luma. Frames must share dimensions;
// blockSize/searchRadius are clamped to sane ranges. Deterministic:
// ties resolve to the smallest displacement (scan order is fixed).
MotionField estimateMotion(const ledvideo::Frame& a, const ledvideo::Frame& b,
                           int blockSize = 8, int searchRadius = 4);

// In-between frame at t in [0,1] (clamped). t==0 returns a, t==1 returns b
// exactly for every mode. Empty frame on invalid/mismatched input.
ledvideo::Frame interpolateFrames(const ledvideo::Frame& a,
                                  const ledvideo::Frame& b, double t,
                                  InterpMode mode = InterpMode::MotionCompensated,
                                  int blockSize = 8, int searchRadius = 4);
// Slow-motion sequence: count in-between frames strictly between a and b
// (count clamped 0..240), at t = i/(count+1).
std::vector<ledvideo::Frame> slowMotionFrames(const ledvideo::Frame& a,
                                              const ledvideo::Frame& b,
                                              int count, InterpMode mode,
                                              int blockSize = 8,
                                              int searchRadius = 4);

// ---- accumulation / shutter -------------------------------------------------
// Weighted average of same-size frames (weights normalized; empty or
// all-zero weights -> empty frame; negative weights are rejected).
ledvideo::Frame accumulateFrames(const std::vector<ledvideo::Frame>& frames,
                                 const std::vector<double>& weights);
// Motion blur between a and b: average of `samples` motion-compensated
// in-betweens spread over shutter01 of the a->b interval, centred on t=0.5.
// shutter01=0 -> the plain midpoint; samples clamped 1..64.
ledvideo::Frame shutterBlur(const ledvideo::Frame& a, const ledvideo::Frame& b,
                            int samples, double shutter01,
                            int blockSize = 8, int searchRadius = 4);

// ---- speed ramp retiming ------------------------------------------------------
struct RetimeKey {
    double outTimeSec = 0;  // output (timeline) time
    double speed = 1.0;     // source seconds per output second, > 0
    bool operator==(const RetimeKey&) const = default;
};
// Piecewise-linear speed over output time; constant extrapolation outside
// the key range. sourceTimeAt integrates speed exactly (trapezoids).
class SpeedRamp {
public:
    SpeedRamp() = default;
    explicit SpeedRamp(std::vector<RetimeKey> keys);
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] const std::vector<RetimeKey>& keys() const { return keys_; }
    [[nodiscard]] double speedAt(double outTimeSec) const;
    // Source time reached at output time t (sourceTimeAt(0)=0; t<0 -> <0).
    [[nodiscard]] double sourceTimeAt(double outTimeSec) const;
    // Output duration needed to play sourceDurationSec of source.
    [[nodiscard]] double outputDurationFor(double sourceDurationSec) const;
    // Mean speed over an output span.
    [[nodiscard]] double averageSpeed(double outBegin, double outEnd) const;
    // Freeze segments (speed ~0 is invalid; use speed<=freezeEps keys are
    // rejected by validate, so this reports near-freeze slow segments).
    [[nodiscard]] std::vector<std::pair<double, double>>
    slowSegments(double speedBelow) const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<SpeedRamp> parse(const std::string& text);

private:
    std::vector<RetimeKey> keys_;
};

// ---- cadence / judder ----------------------------------------------------------
struct JudderReport {
    double meanMs = 0, stddevMs = 0, minMs = 0, maxMs = 0;
    double idealMs = 0;          // 1000/targetFps
    double maxDeviationMs = 0;
    double judderScore01 = 0;    // 0 = perfectly even, 1 = severe
    int longFrames = 0;          // > 1.5x ideal (likely repeats/drops)
    int shortFrames = 0;         // < 0.5x ideal
    std::vector<std::string> warnings;
};
JudderReport analyzeCadence(const std::vector<double>& frameDurationsMs,
                            double targetFps);
// Suggest-only: pick an interpolation mode for a motion/fps situation.
struct InterpSuggestion {
    InterpMode mode = InterpMode::Blend;
    double confidence01 = 0;
    std::string reason;
};
InterpSuggestion suggestInterpMode(double meanMotionPx, double sourceFps,
                                   double targetFps);

} // namespace lumen::media7
