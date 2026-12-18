#pragma once
// LUMEN led3 content mapping: which content pixel lands on which panel
// pixel. Wall geometry with per-panel rotation/flip, missing panels
// (non-rectangular walls), physical gaps with/without bezel compensation,
// curved walls, fit modes, zones, multi-wall spanning, point lookup in both
// directions (click-to-identify), viewing-distance math and test patterns.
//
// Coordinates: canvas = wall pixel space (what the processor outputs),
// content = source raster space. A Placement is the affine content->canvas
// transform; per-panel mappings are derived from it, so they can never
// disagree with each other. Pure planning math, demo mode only.
#include "lumen/led3/common.hpp"

namespace lumen::led3 {

// --------------------------------------------------------------------- wall
enum class Rotation { Deg0, Deg90, Deg180, Deg270 };
[[nodiscard]] int rotationDegrees(Rotation r) noexcept;
[[nodiscard]] bool rotationSwapsAxes(Rotation r) noexcept;

struct PanelTile {
    std::string id;
    int row = 0, col = 0;
    std::int64_t widthPx = 0, heightPx = 0; // native panel resolution
    Rotation rotation = Rotation::Deg0;
    bool flipH = false, flipV = false;
    bool present = true; // false = hole in a non-rectangular wall
    // Footprint on the canvas after rotation.
    [[nodiscard]] std::int64_t footprintW() const {
        return rotationSwapsAxes(rotation) ? heightPx : widthPx;
    }
    [[nodiscard]] std::int64_t footprintH() const {
        return rotationSwapsAxes(rotation) ? widthPx : heightPx;
    }
};

struct WallSpec {
    int cols = 0, rows = 0;
    double panelWidthMm = 500.0, panelHeightMm = 500.0;
    double gapXMm = 0.0, gapYMm = 0.0; // physical gap between panels
    // Bezel compensation: gap becomes hidden canvas space (content behind
    // the gap is not shown, geometry stays true). Without it the canvas is
    // contiguous and content stretches across the physical gap.
    bool bezelCompensation = true;
    double curveRadiusM = 0.0; // 0 = flat; >0 = concave arc radius
};
struct WallGeometry {
    std::int64_t canvasWidth = 0, canvasHeight = 0;
    std::int64_t gapXPx = 0, gapYPx = 0; // canvas pixels per gap (0 if no comp)
    double pixelPitchMm = 0;             // mean of x/y pitch
    double physicalWidthM = 0, physicalHeightM = 0;
    std::int64_t presentPanels = 0, missingPanels = 0;
    std::int64_t presentPixels = 0;      // sum of present panel footprints
    double coveragePct = 0;              // presentPixels / canvas area
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};
// Tiles must cover the cols x rows grid exactly once (present or not).
[[nodiscard]] WallGeometry computeWallGeometry(const WallSpec& wall,
                                               const std::vector<PanelTile>& tiles);
// Convenience: uniform grid of identical panels.
[[nodiscard]] std::vector<PanelTile> makeGridTiles(int cols, int rows, std::int64_t panelW,
                                                   std::int64_t panelH,
                                                   const std::string& idPrefix = "P");

// ---------------------------------------------------------------- placement
struct ContentSpec {
    std::int64_t width = 1920, height = 1080;
    std::string id;
};
enum class FitMode { Fit, Fill, Stretch, OneToOne, CenterCrop };
[[nodiscard]] const char* toString(FitMode f) noexcept;
struct Placement {
    FitMode fit = FitMode::Fit;
    double scaleX = 1, scaleY = 1;   // content -> canvas
    double offsetX = 0, offsetY = 0; // canvas position of content (0,0)
    RectD visibleSrc{};              // content rect actually shown
    RectD coveredCanvas{};           // canvas rect the content covers
    double distortionPct = 0;        // |scaleX/scaleY - 1| in percent
    double letterboxPct = 0;         // uncovered canvas area, percent
    double croppedPct = 0;           // content area not shown, percent
    IssueList issues;
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
    // content point -> canvas point / canvas point -> content point
    [[nodiscard]] std::pair<double, double> toCanvas(double sx, double sy) const noexcept {
        return {offsetX + sx * scaleX, offsetY + sy * scaleY};
    }
    [[nodiscard]] std::pair<double, double> toContent(double cx, double cy) const noexcept {
        return {scaleX != 0 ? (cx - offsetX) / scaleX : 0.0,
                scaleY != 0 ? (cy - offsetY) / scaleY : 0.0};
    }
};
// alignX/alignY in 0..1 position the content inside leftover space (Fit /
// OneToOne) or choose the crop window (Fill / CenterCrop). 0.5 = centred.
[[nodiscard]] Placement computePlacement(const ContentSpec& content,
                                         std::int64_t canvasWidth, std::int64_t canvasHeight,
                                         FitMode fit, double alignX = 0.5, double alignY = 0.5);

// ------------------------------------------------------------------ mapping
struct PanelMapping {
    std::string panelId;
    int row = 0, col = 0;
    RectI dstRect{};  // canvas footprint (includes gap offset if compensated)
    RectD srcRect{};  // content rect feeding this panel (may exceed content)
    Rotation rotation = Rotation::Deg0;
    bool flipH = false, flipV = false;
    bool present = true;
    double visiblePct = 0; // share of the panel covered by content
};
struct MappingResult {
    WallGeometry geometry{};
    Placement placement{};
    std::vector<PanelMapping> panels; // tile input order
    IssueList issues;                 // geometry + placement + mapping issues
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
    [[nodiscard]] const PanelMapping* find(const std::string& panelId) const;
};
[[nodiscard]] MappingResult buildMapping(const WallSpec& wall,
                                         const std::vector<PanelTile>& tiles,
                                         const ContentSpec& content, FitMode fit,
                                         double alignX = 0.5, double alignY = 0.5);

struct WallPointHit {
    std::string panelId;
    std::int64_t localX = 0, localY = 0; // native panel pixel (rotation/flip applied)
    double contentX = 0, contentY = 0;   // fractional content coordinate
    bool inContent = false;              // false in letterbox / crop-out area
};
// Canvas point -> panel + native pixel + content coordinate. Nullopt when
// the point is in a gap, on a missing panel, or outside the canvas.
[[nodiscard]] std::optional<WallPointHit> mapCanvasPoint(const MappingResult& m,
                                                         std::int64_t canvasX,
                                                         std::int64_t canvasY);
struct ContentPointHit {
    double canvasX = 0, canvasY = 0;
    std::optional<WallPointHit> panel; // nullopt if it lands in gap/hole
};
// Content point -> canvas point (+ panel if it lands on one).
[[nodiscard]] ContentPointHit mapContentPoint(const MappingResult& m, double contentX,
                                              double contentY);

// -------------------------------------------------------------------- zones
struct Zone {
    std::string id;
    std::string contentId;
    RectI wallRect{}; // canvas area this zone drives
    FitMode fit = FitMode::Fit;
    int zOrder = 0;
    bool enabled = true;
};
// Zones outside the canvas / overlapping at equal z / empty are reported;
// uncovered canvas share is returned via uncoveredPct (enabled zones only).
[[nodiscard]] IssueList validateZones(const std::vector<Zone>& zones, std::int64_t canvasWidth,
                                      std::int64_t canvasHeight,
                                      double* uncoveredPct = nullptr);

// -------------------------------------------------------------- multi-wall
struct WallSpanSlice {
    std::size_t wallIndex = 0;
    RectD srcRect{}; // content slice shown on this wall
};
// Split one content raster across side-by-side walls (canvas sizes given),
// with `gapPx` of content hidden between walls (physical separation).
// Slices are proportional to wall widths; height uses the tallest wall.
[[nodiscard]] std::vector<WallSpanSlice> spanContentAcrossWalls(
    const ContentSpec& content, const std::vector<std::pair<std::int64_t, std::int64_t>>& walls,
    double gapPx = 0.0, IssueList* issues = nullptr);

// -------------------------------------------------------------------- curve
struct CurveGeometry {
    bool curved = false;
    double panelAngleDeg = 0;  // angle subtended by one panel
    double totalAngleDeg = 0;
    double arcWidthM = 0;      // along the curve
    double chordWidthM = 0;    // straight-line width
    double sagittaM = 0;       // depth of the arc
    double distortionFactor = 1.0; // arc/chord: horizontal stretch if uncorrected
};
[[nodiscard]] CurveGeometry curveGeometry(const WallSpec& wall) noexcept;

// --------------------------------------------------------- viewing distance
// 1 arcminute pixel pitch distance and 60-PPD "retina" distance.
[[nodiscard]] double minViewingDistanceM(double pixelPitchMm) noexcept;
[[nodiscard]] double optimalViewingDistanceM(double pixelPitchMm) noexcept;
[[nodiscard]] double pixelsPerDegree(double pixelPitchMm, double distanceM) noexcept;
// Content resolution that matches the wall at a viewing distance: canvas
// size capped so PPD does not exceed `targetPpd` (no point feeding more).
[[nodiscard]] std::pair<std::int64_t, std::int64_t> recommendedContentRes(
    std::int64_t canvasWidth, std::int64_t canvasHeight, double pixelPitchMm, double distanceM,
    double targetPpd = 60.0) noexcept;

// ------------------------------------------------------------- test patterns
enum class PatternKind { White, Black, Primaries, GraySteps, Grid, Checker, PanelId, Gradient };
[[nodiscard]] const char* toString(PatternKind p) noexcept;
struct Rgb8 { std::uint8_t r = 0, g = 0, b = 0; bool operator==(const Rgb8&) const = default; };
// Deterministic pattern colour at a canvas pixel. PanelId encodes the panel
// index in a distinct hue-ish colour so a photo identifies every panel.
[[nodiscard]] Rgb8 patternColorAt(PatternKind kind, std::int64_t x, std::int64_t y,
                                  std::int64_t width, std::int64_t height,
                                  std::int64_t panelIndex = 0) noexcept;
struct PatternStep { PatternKind kind; std::string purpose; int holdSeconds; };
// Commissioning sequence: uniformity, primaries, gray tracking, geometry,
// panel identification.
[[nodiscard]] std::vector<PatternStep> commissioningPatternPlan();

// ------------------------------------------------------------------- export
[[nodiscard]] std::string mappingToCsv(const MappingResult& m);
[[nodiscard]] std::string mappingToJson(const MappingResult& m);
[[nodiscard]] std::string mappingReport(const MappingResult& m);

// ----------------------------------------------------------------- AI hooks
struct FitSuggestion {
    FitMode fit = FitMode::Fit;
    double confidence = 0;
    std::string rationale;
};
[[nodiscard]] FitSuggestion suggestFitMode(const ContentSpec& content, std::int64_t canvasWidth,
                                           std::int64_t canvasHeight);
[[nodiscard]] std::vector<std::string> explainMapping(const MappingResult& m);

} // namespace lumen::led3
