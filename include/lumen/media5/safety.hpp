#pragma once
// LUMEN media5 — photosensitivity / broadcast-safety analysis for media
// content. WCAG-2.3-inspired flash counting over caller-supplied luminance
// series or virtual frames. This is an engineering aid, NOT a medical or
// regulatory certification; final compliance needs qualified review.
// Virtual frames only: no display/projector/LED output.
#include "lumen/ledvideo/frame.hpp"
#include <string>
#include <vector>

namespace lumen::media5 {

struct LumaSample {
    double tSec = 0;
    double luma01 = 0;    // mean relative luminance 0..1
    double red01 = 0;     // saturated-red share/level 0..1
    double area01 = 1;    // fraction of screen area flashing 0..1
};

struct FlashThresholds {
    double lumaDelta = 0.10;      // qualifying transition size
    double darkerBelow = 0.80;    // darker state must be below this
    double redDelta = 0.10;       // saturated-red transition size
    int maxFlashesPerSecond = 3;  // general + red, any 1s window
    double minArea01 = 0.0;       // ignore flashes below this screen area
};

struct FlashReport {
    int generalFlashes = 0, redFlashes = 0;
    int maxInAnySecond = 0;
    double worstWindowStartSec = 0;
    double durationSec = 0, peakLuma01 = 0, meanLuma01 = 0;
    bool pass = true;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string toText() const;
};
// A flash = a pair of opposing qualifying transitions. Events are timed at
// the second transition; the report slides a 1-second window over them.
FlashReport analyzeFlashes(const std::vector<LumaSample>& samples,
                           const FlashThresholds& th = {});
// Reduce virtual frames to samples: mean luma, saturated-red level
// (r high, g/b low), flashing area vs previous frame (changed-pixel share).
std::vector<LumaSample> samplesFromFrames(const std::vector<ledvideo::Frame>& frames,
                                          double fps);

// Temporal limiter: blend `next` toward `prev` so mean-luma change per
// frame stays within maxDelta01. Returns the (possibly unchanged) frame.
ledvideo::Frame limitFlashFrame(const ledvideo::Frame& prev,
                                const ledvideo::Frame& next, double maxDelta01);
// Whole-sequence version at a target flash-safe rate for the given fps.
std::vector<ledvideo::Frame> limitFlashSequence(
    const std::vector<ledvideo::Frame>& frames, double fps,
    int maxFlashesPerSecond = 3);

// Strobe gate with a hard rate ceiling (photosafety + fixture protection).
class StrobeLimiter {
public:
    explicit StrobeLimiter(double maxHz = 3.0);
    void setMaxHz(double hz);
    [[nodiscard]] double maxHz() const { return maxHz_; }
    [[nodiscard]] double effectiveHz(double requestedHz) const;
    // Square-wave gate at the clamped rate; duty 0..1. Deterministic in t.
    [[nodiscard]] bool gate(double tSec, double requestedHz, double duty01 = 0.5) const;
    // True when a requested rate had to be clamped (surface in UI/log).
    [[nodiscard]] bool wasClamped(double requestedHz) const;
private:
    double maxHz_;
};

// ---- broadcast / venue safe areas -------------------------------------------
struct SafeAreas {
    ledvideo::RectI action, title, graphics;  // pixels, inside w x h
};
// Margins: action 3.5%, title 5%, graphics 10% (common broadcast practice).
SafeAreas safeAreas(int width, int height);
bool rectInsideSafe(ledvideo::RectI rect, ledvideo::RectI safe);
double safeMarginPercent(ledvideo::RectI rect, int width, int height);

// ---- luminance / contrast -----------------------------------------------------
double relativeLuminance(ledvideo::Pixel p);          // sRGB -> linear Y
double contrastRatio(double lumaA, double lumaB);     // >= 1
struct FrameLumaStats { double mean = 0, min = 0, max = 0, redShare = 0; };
FrameLumaStats frameLumaStats(const ledvideo::Frame& f);

// Suggest-only mitigation steps for a failing report (pure function).
std::vector<std::string> suggestMitigation(const FlashReport& r,
                                           double requestedStrobeHz = 0);

} // namespace lumen::media5
