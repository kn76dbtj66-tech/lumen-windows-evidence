#pragma once
// LUMEN media17 — autostereograms and lenticular interlacing, virtual
// only: single-image random-dot / wallpaper autostereograms from a depth
// map (shift-copy constraint propagation), local shift estimation that
// recovers the hidden depth, and multi-view lenticular strip interlacing
// with viewing-zone / crosstalk planning maths. MOCK print/display: no
// printer, display, projector or LED output is performed; plans describe
// geometry to check elsewhere and are never auto-applied.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media17 {

inline constexpr bool kStereogramMockOnly = true;
std::string stereogramMockDisclaimer();

// Depth in 0..1, 1 = nearest to the viewer. Row-major.
struct DepthMap {
    int width = 0, height = 0;
    std::vector<double> depth;
    [[nodiscard]] bool valid() const;
    [[nodiscard]] double at(int x, int y) const;  // 0 outside
    [[nodiscard]] double meanDepth() const;
    [[nodiscard]] double minDepth() const;
    [[nodiscard]] double maxDepth() const;
};
DepthMap depthFromLuminance(const ledvideo::Frame& frame, bool invert = false);
enum class DepthShape { Disc, Sphere, Box, Pyramid, Ring };
std::string toString(DepthShape s);
std::optional<DepthShape> depthShapeFromString(const std::string& s);
// Analytic depth shape centred in the frame over a flat background.
DepthMap makeDepthShape(int width, int height, DepthShape shape,
                        double background = 0.15, double foreground = 0.9);

// ---- autostereogram ------------------------------------------------------------
struct StereogramOptions {
    int eyeSeparationPx = 96;  // repeat period at depth 0
    double depthFactor = 0.35; // period shrink at depth 1 (0..0.9)
    std::uint32_t seed = 1;    // random-dot strip (ignored with a pattern)
    bool colourDots = false;
    bool operator==(const StereogramOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    // Repeat period for a given depth.
    [[nodiscard]] int periodForDepth(double depth) const;
    // Inverse of periodForDepth.
    [[nodiscard]] double depthForPeriod(int periodPx) const;
};
// Shift-copy SIRDS: the first period is a random-dot strip (or the left
// strip of `pattern` when supplied, wallpaper style); every later pixel
// copies the pixel one local period to its left, so nearer depth repeats
// with a shorter period. Invalid input -> invalid frame.
ledvideo::Frame generateAutostereogram(const DepthMap& depth,
                                       const StereogramOptions& o = {},
                                       const ledvideo::Frame* pattern = nullptr);

struct ShiftEstimate {
    int shiftPx = 0;
    double meanAbsDiff = 0;   // at the winning shift (0 = exact repeat)
    double confidence = 0;    // 0..1, margin over the runner-up shift
    bool valid = false;
};
// Best horizontal self-similarity shift inside a rectangle — recovers the
// local repeat period, hence the hidden depth via depthForPeriod.
ShiftEstimate estimateLocalShift(const ledvideo::Frame& frame,
                                 ledvideo::RectI region, int minShift,
                                 int maxShift);

// ---- lenticular interlacing (mock print geometry) ------------------------------
struct LenticularOptions {
    double lensesPerInch = 40.0;
    double printDpi = 720.0;
    double viewingDistanceMm = 600.0;
    double misalignmentPx = 0.0;  // lens-to-print offset for crosstalk model
    bool operator==(const LenticularOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] double lensPitchMm() const;      // 25.4 / LPI
    [[nodiscard]] double pixelsPerLens() const;    // printDpi / LPI
    // Strip width in print pixels for `views` views under one lens.
    [[nodiscard]] double stripWidthPx(int views) const;
    // Angular width of one view's sweet zone at the viewing distance.
    [[nodiscard]] double viewAngleDeg(int views) const;
    // Fraction of a neighbouring view leaking in at the given
    // misalignment: 0 aligned, ->1 at a full strip of offset.
    [[nodiscard]] double crosstalk(int views) const;
};
// Interlace equal-sized views into vertical strips, one strip per view
// per lens. Exact round-trip when pixelsPerLens is a multiple of the
// view count; otherwise strips are resampled by nearest column.
ledvideo::Frame interlaceLenticular(const std::vector<ledvideo::Frame>& views,
                                    const LenticularOptions& o = {});
// Extract one view back out of an interlaced frame (same geometry).
ledvideo::Frame deinterlaceLenticular(const ledvideo::Frame& interlaced,
                                      int viewIndex, int viewCount,
                                      const LenticularOptions& o = {});

// ---- suggest-only plan ---------------------------------------------------------
struct StereogramPlan {
    int eyeSeparationPx = 96;
    double depthFactor = 0.35;
    int lenticularViews = 0;  // 0 = autostereogram only
    double lensesPerInch = 40.0;
    double predictedCrosstalk = 0;
    std::string rationale;
    bool operator==(const StereogramPlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<StereogramPlan> parse(const std::string& text);
};
// Eye separation scales with width (~1/8, clamped); deep scenes get a
// gentler depth factor so near periods stay fusible.
StereogramPlan suggestStereogramPlan(const DepthMap& depth, int lenticularViews = 0);

}  // namespace lumen::media17
