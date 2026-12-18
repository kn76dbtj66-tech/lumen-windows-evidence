#pragma once
// LUMEN media12 — burst / temporal depth: sub-pixel inter-frame shift
// estimation (block matching + parabolic peak, gradient-weighted),
// shift-and-add / drizzle super-resolution from a burst, robust temporal
// fusion (median, trimmed mean, MAD ghost rejection), flicker
// measurement + gain-smoothing deflicker, and a suggest-only burst plan.
// Pure math on caller-supplied virtual frames: no camera, capture,
// display, projector, LED, DMX or network output; plans never auto-apply.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media12 {

struct ShiftEstimate {
    double dx = 0, dy = 0;    // content of `moving` sits at +dx,+dy vs reference
    double confidence01 = 0;  // peak sharpness / texture
    double residualMad = 0;   // mean abs luma diff after alignment, 0..255
    bool valid = false;
    bool operator==(const ShiftEstimate&) const = default;
    std::string serialize() const;
    static std::optional<ShiftEstimate> parse(const std::string& text);
};
// Estimate global translation of `moving` relative to `reference`
// (search +-maxShiftPx integer, then parabolic sub-pixel). Same size.
ShiftEstimate estimateShift(const ledvideo::Frame& reference,
                            const ledvideo::Frame& moving, int maxShiftPx = 16);
// Shift a frame by sub-pixel (dx,dy) with bilinear sampling; edges clamp.
ledvideo::Frame shiftFrame(const ledvideo::Frame& f, double dx, double dy);

// ---- burst super-resolution ------------------------------------------------------
// Shift-and-add: align every burst frame to frame 0 (or use supplied
// shifts), accumulate on a scale-times finer grid (scale clamped 1..4),
// normalise by coverage. Frames whose shift confidence is below
// minConfidence01 are skipped (frame 0 always kept). Empty burst or
// size mismatch -> invalid frame. Output is w*scale x h*scale.
ledvideo::Frame burstSuperResolve(const std::vector<ledvideo::Frame>& burst,
                                  int scale = 2, double minConfidence01 = 0.15);
ledvideo::Frame burstSuperResolveWithShifts(
    const std::vector<ledvideo::Frame>& burst,
    const std::vector<std::pair<double, double>>& shifts, int scale = 2);
// Coverage/weight map of the same accumulation (grayscale, 255 = full).
ledvideo::Frame burstCoverage(const std::vector<ledvideo::Frame>& burst,
                              const std::vector<std::pair<double, double>>& shifts,
                              int scale = 2);

// ---- robust temporal fusion ---------------------------------------------------------
enum class FusionKind { Median, TrimmedMean, GhostRejectMean };
std::string toString(FusionKind k);
std::optional<FusionKind> fusionKindFromString(const std::string& s);
// Per-pixel temporal fusion of same-size frames (already aligned).
// TrimmedMean drops the brightest/darkest quarter; GhostRejectMean
// averages samples within madK * MAD of the median (moving-object
// removal). Empty/mismatched -> invalid.
ledvideo::Frame temporalFuse(const std::vector<ledvideo::Frame>& frames,
                             FusionKind kind = FusionKind::Median,
                             double madK = 3.0);
// Per-pixel temporal standard deviation of luma, scaled x4 to grayscale
// (motion/instability map). 
ledvideo::Frame temporalStddevMap(const std::vector<ledvideo::Frame>& frames);

// ---- flicker --------------------------------------------------------------------------
struct FlickerReport {
    std::vector<double> meanLuma;   // per frame, 0..255
    double flickerIndex01 = 0;      // stddev of frame-to-frame gain, clamped
    double dominantPeriodFrames = 0;// autocorrelation peak lag, 0 = none
    bool valid = false;
    bool operator==(const FlickerReport&) const = default;
};
FlickerReport analyzeFlicker(const std::vector<ledvideo::Frame>& frames);
// Gain-smoothing deflicker: per-frame gain pulled toward a moving
// average of mean luma (strength01 blends; gain clamped 0.5..2).
std::vector<ledvideo::Frame> deflicker(const std::vector<ledvideo::Frame>& frames,
                                       double strength01 = 0.8, int windowFrames = 5);

// ---- suggest-only burst plan -------------------------------------------------------------
struct BurstPlan {
    int usableFrames = 0;
    int suggestedScale = 1;
    double meanShiftPx = 0;      // mean |shift| of usable frames
    double subpixelDiversity01 = 0; // spread of fractional shifts, 0..1
    double confidence01 = 0;
    std::string reason;
    bool operator==(const BurstPlan&) const = default;
    std::string serialize() const;
    static std::optional<BurstPlan> parse(const std::string& text);
};
// Measure a burst and propose super-resolution settings. Never applies.
BurstPlan suggestBurstPlan(const std::vector<ledvideo::Frame>& burst);

} // namespace lumen::media12
