#pragma once
// LUMEN media6 — output/canvas depth: display-mode timing estimates
// (CVT reduced-blanking style), HDMI/DisplayPort link-bandwidth checks,
// canvas slicing (source rect -> output rect, rotation/flip, edge-blend
// feathering, coverage/gap analysis, virtual render) and frame-pacing
// analysis. Planning/simulation only: no GPU, display, projector, LED
// processor or network output is opened or driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media6 {

enum class Chroma6 { Rgb444, Ycbcr422, Ycbcr420 };
std::string toString(Chroma6 c);
std::optional<Chroma6> chroma6FromString(const std::string& s);
double bitsPerPixel(Chroma6 c, int bitDepth);

struct DisplayMode {
    int width = 1920, height = 1080;
    double refreshHz = 60;
    bool interlaced = false;
    int bitDepth = 8;                 // 8/10/12
    Chroma6 chroma = Chroma6::Rgb444;
    bool hdr = false;
    bool operator==(const DisplayMode&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string name() const;  // 1920x1080p60
};
std::vector<DisplayMode> commonModes();

struct ModeTiming {
    int hTotal = 0, vTotal = 0, hBlank = 0, vBlank = 0;
    double pixelClockMHz = 0;
};
// CVT reduced-blanking style estimate (160px H blank, >=460us V blank).
// An engineering estimate for planning, not a certified timing table.
ModeTiming estimateTiming(const DisplayMode& m);

enum class LinkKind { Hdmi20, Hdmi21, DpHbr2, DpHbr3, DpUhbr10, DpUhbr135 };
std::string toString(LinkKind k);
std::optional<LinkKind> linkKindFromString(const std::string& s);
double linkCapacityGbps(LinkKind k);  // usable data rate after encoding
struct LinkCheck {
    bool fits = false;
    double requiredGbps = 0, capacityGbps = 0, headroom01 = 0;
    bool dscRecommended = false;  // would fit with ~3:1 DSC
    std::vector<std::string> warnings;
};
LinkCheck checkLink(const DisplayMode& m, LinkKind k);
// Best mode (pixels, then refresh, then bit depth) that fits the link and
// meets the minimums; nullopt when none does.
std::optional<DisplayMode> suggestMode(const std::vector<DisplayMode>& modes,
                                       LinkKind k, int minWidth, int minHeight,
                                       double minRefreshHz);

// ---- canvas slicing -------------------------------------------------------------
struct CanvasSlice {
    std::string id, outputId;
    ledvideo::RectF src{};        // normalized canvas rect sampled
    ledvideo::RectI dst{};        // pixels on that output
    int rotationDeg = 0;          // 0/90/180/270 clockwise
    bool flipH = false, flipV = false;
    double featherPx = 0;         // edge-blend ramp inside dst edges
    bool enabled = true;
    [[nodiscard]] std::vector<std::string> validate() const;
};

struct Canvas {
    int width = 1920, height = 1080;
    std::vector<CanvasSlice> slices;
    [[nodiscard]] std::vector<std::string> validate() const;
    // Fraction of the canvas covered by >=1 enabled slice src rect
    // (exact via coordinate compression, rects clamped to 0..1).
    [[nodiscard]] double coverage01() const;
    // Uncovered canvas cells as normalized rects (compression cells).
    [[nodiscard]] std::vector<ledvideo::RectF> gapRects() const;
    [[nodiscard]] const CanvasSlice* sliceAt(double u, double v) const;
    [[nodiscard]] std::vector<std::string> outputIds() const;  // sorted unique
};
// Edge-blend weight at an output pixel: 0 at the very edge ramping to 1
// featherPx inside (1 everywhere when featherPx<=0; 0 outside dst).
double featherWeight(const CanvasSlice& s, int x, int y);
// Render one output from a canvas frame: each enabled slice for outputId
// is sampled (rotation/flip honoured) and feather-blended over black.
ledvideo::Frame renderOutput(const ledvideo::Frame& canvas, const Canvas& c,
                             const std::string& outputId, int outWidth, int outHeight);

// ---- frame pacing -----------------------------------------------------------------
struct PacingReport {
    std::size_t frames = 0;
    double meanIntervalMs = 0, jitterStdMs = 0, maxGapMs = 0;
    std::size_t droppedEstimate = 0;   // gaps > 1.5x expected interval
    std::size_t duplicateEstimate = 0; // intervals < 0.25x expected
    double measuredFps = 0;
    bool stable = true;  // jitterStd <= 10% of interval and no drops
};
// Caller-observed presentation timestamps (monotonic us).
PacingReport analyzePacing(const std::vector<std::int64_t>& timestampsUs,
                           double expectedFps);
// Vsync grid helpers: phaseUs anchors the grid.
std::int64_t nextVsyncUs(std::int64_t nowUs, double fps, std::int64_t phaseUs = 0);
std::int64_t frameIndexAtUs(std::int64_t nowUs, double fps, std::int64_t phaseUs = 0);
// Delay to add per output so all align to the slowest (ms, >=0).
std::vector<double> outputAlignmentDelaysMs(const std::vector<double>& latencyMs);

} // namespace lumen::media6
