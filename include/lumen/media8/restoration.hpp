#pragma once
// LUMEN media8 — restoration depth: noise/blockiness/banding/detail
// estimation, median + bilateral + motion-gated temporal denoise,
// deblocking, debanding with ordered dither, unsharp masking,
// deinterlacing (weave/bob/motion-adaptive), camera-path smoothing for
// stabilisation with crop budgeting, and a suggest-only restoration plan.
// Deterministic math on caller-supplied virtual frames only: no decoder,
// no GPU, no display/projector/LED/DMX output; plans are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <optional>
#include <string>
#include <vector>

namespace lumen::media8 {

enum class DenoiseMode { None, Median3, Bilateral, Temporal };
std::string toString(DenoiseMode m);
std::optional<DenoiseMode> denoiseModeFromString(const std::string& s);
enum class DeinterlaceMode { Weave, Bob, MotionAdaptive };
std::string toString(DeinterlaceMode m);
std::optional<DeinterlaceMode> deinterlaceModeFromString(const std::string& s);

// ---- quality estimation (all 0 on invalid frames) --------------------------
// Robust noise sigma in 0..255 luma units (MAD of horizontal differences).
double estimateNoiseSigma(const ledvideo::Frame& f);
// Mean |step| across block boundaries minus mean |step| inside blocks,
// normalized 0..1. High = visible codec blocking at blockSize grid.
double blockinessScore(const ledvideo::Frame& f, int blockSize = 8);
// Fraction of horizontal neighbour pairs that are equal-but-not-flat-region
// steps of exactly 1..2 levels in a smooth area, 0..1. High = banding.
double bandingScore(const ledvideo::Frame& f);
// Variance of the Laplacian (detail/sharpness energy), >= 0.
double detailScore(const ledvideo::Frame& f);

// ---- denoise / cleanup (empty frame on invalid input) ----------------------
ledvideo::Frame medianDenoise(const ledvideo::Frame& f);
// Edge-preserving: spatial gaussian (sigmaPx) x range gaussian (sigmaLevels).
ledvideo::Frame bilateralDenoise(const ledvideo::Frame& f, double sigmaPx = 1.5,
                                 double sigmaLevels = 25.0);
// Motion-gated temporal denoise of `cur` against prev/next: neighbours only
// contribute where their luma is within motionThresholdLevels of cur, so
// moving edges are not ghosted. strength01 blends cur with the temporal mean.
ledvideo::Frame temporalDenoise(const ledvideo::Frame& prev,
                                const ledvideo::Frame& cur,
                                const ledvideo::Frame& next, double strength01,
                                double motionThresholdLevels = 24.0);
// Smooth only across blockSize-grid boundaries, strength01 0..1.
ledvideo::Frame deblock(const ledvideo::Frame& f, int blockSize = 8,
                        double strength01 = 0.7);
// Blend a light blur in low-gradient areas + Bayer ordered dither of
// ditherLevels peak amplitude, breaking up contour bands.
ledvideo::Frame deband(const ledvideo::Frame& f, double strength01 = 0.7,
                       double ditherLevels = 1.0);
// out = f + amount * (f - boxBlur(f, radius)); amount clamped 0..4.
ledvideo::Frame unsharpMask(const ledvideo::Frame& f, double amount = 0.6,
                            int radius = 1);

// ---- deinterlace -------------------------------------------------------------
// `interlaced` holds both fields woven. topFieldFirst selects which parity
// Bob/MotionAdaptive keep as-is. Weave returns the input unchanged. Bob
// interpolates missing lines from kept neighbours. MotionAdaptive keeps the
// woven line where prev/cur agree (static) and bobs where they differ;
// without a usable prev it degenerates to Bob.
ledvideo::Frame deinterlace(const ledvideo::Frame& interlaced,
                            DeinterlaceMode mode, bool topFieldFirst = true,
                            const ledvideo::Frame* prev = nullptr);

// ---- stabilisation -----------------------------------------------------------
struct CameraPoint {
    double timeSec = 0, xPx = 0, yPx = 0, rotDeg = 0;
    bool operator==(const CameraPoint&) const = default;
};
// Moving-average path smoothing (window odd, clamped >=1), blended by
// strength01. Endpoints use shrinking windows; size/order preserved.
std::vector<CameraPoint> smoothCameraPath(const std::vector<CameraPoint>& path,
                                          int window, double strength01);
// Correction (smoothed - original) that must be applied per point.
std::vector<CameraPoint> stabilizationCorrections(
    const std::vector<CameraPoint>& original,
    const std::vector<CameraPoint>& smoothed);
struct CropBudget {
    double scale = 1.0;       // >=1 zoom needed to hide empty borders
    int cropXPx = 0, cropYPx = 0;  // total px cropped (both sides)
    bool feasible = false;    // scale <= maxScale
};
// Zoom/crop needed so applying corrections (incl. rotation, approximated by
// corner displacement) never reveals outside the frame.
CropBudget stabilizationCrop(const std::vector<CameraPoint>& corrections,
                             int frameW, int frameH, double maxScale = 1.25);
// Translate by (dx,dy) px with bilinear sampling; exposed area = fill.
ledvideo::Frame translateFrame(const ledvideo::Frame& f, double dx, double dy,
                               ledvideo::Pixel fill = {0, 0, 0, 255});

// ---- suggest-only plan ---------------------------------------------------------
struct RestorationPlan {
    DenoiseMode denoise = DenoiseMode::None;
    double denoiseStrength01 = 0;
    bool deblockSuggested = false;
    double deblockStrength01 = 0;
    bool debandSuggested = false;
    double sharpenAmount = 0;
    double confidence01 = 0;
    std::string reason;  // human-readable, includes measured values
    bool operator==(const RestorationPlan&) const = default;
    [[nodiscard]] std::string serialize() const;
    static std::optional<RestorationPlan> parse(const std::string& text);
};
// Measure f and propose settings. Never applies anything.
RestorationPlan suggestRestoration(const ledvideo::Frame& f);

} // namespace lumen::media8
