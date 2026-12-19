#pragma once
// LUMEN media3 — mapping depth on top of media2 zones: perspective
// homography (exact + least-squares), bicubic Bezier warp patches, SDF mask
// shapes with boolean stacks, alpha morphology, calibration patterns,
// projector/surface physics (throw, brightness, pixel pitch), automatic
// soft-edge widths, LED panel slicing/wiring maps, distortion diagnostics
// and snapshot undo history. Coordinates normalized 0..1 unless named.
// Virtual frames only: no projector/display/LED output is performed.
#include "lumen/media2/mapping.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media3 {

using media2::Bounds;
using media2::EdgeBlend;
using media2::Point2;
using media2::Polygon;
using media2::Quad;

// ---- homography (perspective transform) -------------------------------------
struct Homography {
    std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1}; // row-major
    [[nodiscard]] Point2 apply(Point2 p) const;
    [[nodiscard]] std::optional<Homography> inverse() const;
    [[nodiscard]] double determinant() const;
    [[nodiscard]] bool isIdentity(double eps = 1e-9) const;
    Homography operator*(const Homography& o) const; // apply o, then *this
    // Exact solve from 4 correspondences; nullopt if degenerate.
    static std::optional<Homography> fromCorrespondences(
        const std::array<Point2, 4>& src, const std::array<Point2, 4>& dst);
    static std::optional<Homography> fromQuadToQuad(const Quad& src, const Quad& dst);
    // Least-squares DLT for >= 4 correspondences (calibration point sets).
    static std::optional<Homography> estimate(const std::vector<Point2>& src,
                                              const std::vector<Point2>& dst);
    [[nodiscard]] double reprojectionError(const std::vector<Point2>& src,
                                           const std::vector<Point2>& dst) const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<Homography> deserialize(const std::string& s);
};
// Warp a frame through a homography (dst pixel -> inverse -> sample src).
// Pixels mapping outside the source get `background`.
ledvideo::Frame warpFrame(const ledvideo::Frame& src, const Homography& srcToDst,
                          int outW, int outH,
                          ledvideo::Pixel background = {0, 0, 0, 255});

// ---- bicubic Bezier warp patch -------------------------------------------------
class BezierPatch {
public:
    BezierPatch();                        // identity 4x4 grid over unit square
    [[nodiscard]] Point2 control(int cx, int cy) const; // cx,cy in 0..3
    bool setControl(int cx, int cy, Point2 p);
    void resetIdentity();
    [[nodiscard]] Point2 forward(double u, double v) const;
    // Newton iteration seeded from a coarse grid search; nullopt if the
    // point is far outside the patch image.
    [[nodiscard]] std::optional<Point2> inverse(Point2 pt) const;
    [[nodiscard]] double maxDisplacement() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<BezierPatch> deserialize(const std::string& s);
private:
    std::array<Point2, 16> pts_{};
};

// ---- SDF mask shapes + boolean stacks ---------------------------------------------
enum class MaskKind { PolygonShape, Ellipse, RoundedRect, RectShape };
struct MaskShape {
    MaskKind kind = MaskKind::RectShape;
    Polygon polygon;                      // PolygonShape outline
    std::vector<Polygon> holes;           // subtracted outlines (any kind)
    Point2 center{0.5, 0.5};
    double radiusX = 0.4, radiusY = 0.3;  // Ellipse / RoundedRect half-extents
    double cornerRadius = 0.05;           // RoundedRect
    double rotationDeg = 0;
    double feather = 0.0;                 // normalized SDF feather width
    bool invert = false;
    // Signed distance (negative inside), holes applied. Approximate for
    // ellipse (scaled), exact for rect/rounded-rect/polygon edges.
    [[nodiscard]] double signedDistance(Point2 pt) const;
    [[nodiscard]] double alphaAt(Point2 pt) const; // 0..1 incl. feather/invert
    [[nodiscard]] Bounds bounds() const;
    [[nodiscard]] std::vector<std::string> validate() const;
    static MaskShape ellipse(Point2 c, double rx, double ry, double feather = 0);
    static MaskShape roundedRect(Point2 c, double hx, double hy, double corner,
                                 double feather = 0);
    static MaskShape fromPolygon(Polygon p, double feather = 0);
};
enum class MaskOp { Union, Intersect, Subtract, Xor };
struct MaskLayer { MaskShape shape; MaskOp op = MaskOp::Union; double opacity = 1; };
class MaskStack {
public:
    void add(MaskLayer layer) { layers_.push_back(std::move(layer)); }
    void clear() { layers_.clear(); }
    [[nodiscard]] std::size_t size() const { return layers_.size(); }
    [[nodiscard]] const std::vector<MaskLayer>& layers() const { return layers_; }
    [[nodiscard]] double alphaAt(Point2 pt) const; // empty stack = 1 (no mask)
    [[nodiscard]] double coverage(int samplesPerAxis = 96) const;
    // Grayscale frame: white * alpha, alpha channel = alpha.
    ledvideo::Frame rasterize(int width, int height) const;
    // Multiply a frame's alpha by the mask (returns new frame).
    ledvideo::Frame applyTo(const ledvideo::Frame& frame) const;
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& s, std::string* error = nullptr);
private:
    std::vector<MaskLayer> layers_;
};
// Alpha-channel morphology / cleanup (operate on alpha, keep RGB).
ledvideo::Frame blurAlpha(const ledvideo::Frame& frame, int radius);
ledvideo::Frame dilateAlpha(const ledvideo::Frame& frame, int radius);
ledvideo::Frame erodeAlpha(const ledvideo::Frame& frame, int radius);
ledvideo::Frame thresholdAlpha(const ledvideo::Frame& frame, double level01);

// ---- calibration patterns -------------------------------------------------------------
enum class PatternKind { Checker, Grid, Circles, CornerMarks, ColorBars,
                         Crosshatch, GrayRamp, PanelIds };
std::string toString(PatternKind k);
std::vector<PatternKind> allPatterns();
// PanelIds encodes the panel index as binary blocks (font-free) so a photo
// of the wall identifies every panel; cols/rows = panel grid there.
ledvideo::Frame renderPattern(PatternKind kind, int width, int height,
                              int cols = 8, int rows = 8,
                              ledvideo::Pixel fg = {255, 255, 255, 255},
                              ledvideo::Pixel bg = {0, 0, 0, 255});

// ---- projector / surface physics ---------------------------------------------------------
struct ProjectorSpec {
    std::string name;
    double lumens = 10000;
    double throwRatioMin = 1.2, throwRatioMax = 2.0; // distance / image width
    int nativeW = 1920, nativeH = 1080;
    double lensShiftX = 0.3, lensShiftY = 0.5;       // fraction of image size
};
struct Surface {
    std::string id, name;
    double widthM = 6, heightM = 3.375;   // physical image size
    int resW = 1920, resH = 1080;
    double distanceM = 9;                 // projector to surface
    ProjectorSpec projector{};
    Quad canvasQuad = Quad::unit();       // placement in output canvas
    [[nodiscard]] double throwRatio() const;          // distance / width
    [[nodiscard]] bool lensFits() const;
    [[nodiscard]] double areaM2() const { return widthM * heightM; }
    [[nodiscard]] double illuminanceLux() const;      // lumens / area
    [[nodiscard]] double luminanceNits(double gain = 1.0) const;
    [[nodiscard]] double pixelPitchMm() const;
    [[nodiscard]] double aspect() const { return heightM > 0 ? widthM / heightM : 0; }
    // |surface aspect - projector aspect| / projector aspect.
    [[nodiscard]] double aspectMismatch() const;
    [[nodiscard]] std::vector<std::string> validate() const;
};
// Distance range a projector can fill a given image width from.
std::pair<double, double> throwDistanceRange(const ProjectorSpec& p, double widthM);
// Required lumens for a target illuminance on an area.
double lumensForLux(double lux, double areaM2);

// Automatic soft-edge: given two axis-aligned canvas rects, the EdgeBlend
// `a` needs so its overlap with `b` feathers out (gamma curve). Widths are
// in a's local uv. No overlap -> zero blend.
EdgeBlend autoEdgeBlend(ledvideo::RectF a, ledvideo::RectF b, double gamma = 2.2);
double rectOverlapArea(ledvideo::RectF a, ledvideo::RectF b);

// ---- LED panel slicing / wiring --------------------------------------------------------------
struct PanelGrid {
    int cols = 4, rows = 2;
    int panelW = 128, panelH = 128;       // LEDs per panel
    int gapX = 0, gapY = 0;               // dead pixels between panels (source px)
    bool serpentine = true;               // wiring snakes row by row
    std::vector<int> rotationsDeg;        // per panel 0/90/180/270; empty = all 0
    [[nodiscard]] int panelCount() const { return cols * rows; }
    [[nodiscard]] int totalW() const { return cols * panelW + (cols - 1) * gapX; }
    [[nodiscard]] int totalH() const { return rows * panelH + (rows - 1) * gapY; }
    [[nodiscard]] int rotationOf(int panelIndex) const;
    [[nodiscard]] bool valid() const;
};
// Wiring order of panel indices (serpentine or raster).
std::vector<int> wiringOrder(const PanelGrid& grid);
// Source-pixel coordinate of one LED: panel index (raster) + local x/y in
// panel space (before rotation is undone). nullopt when out of range.
std::optional<std::pair<int, int>> ledSourcePixel(const PanelGrid& grid,
                                                  int panelIndex, int lx, int ly);
// Split a source frame (scaled to totalW x totalH) into per-panel frames in
// raster panel order, rotations applied so each panel frame is what the
// physical panel must display.
std::vector<ledvideo::Frame> sliceToPanels(const ledvideo::Frame& src,
                                           const PanelGrid& grid);
// Inverse of sliceToPanels (gaps filled with background).
ledvideo::Frame assemblePanels(const std::vector<ledvideo::Frame>& panels,
                               const PanelGrid& grid,
                               ledvideo::Pixel background = {0, 0, 0, 255});
// Text pixel map for external processors: "wire,panel,lx,ly,srcX,srcY" lines.
std::string exportPixelMap(const PanelGrid& grid);

// ---- diagnostics + editing helpers --------------------------------------------------------------
struct DistortionStats {
    double minAreaScale = 1, maxAreaScale = 1, meanAreaScale = 1;
    double maxAnisotropy = 1;   // worst singular-value ratio (stretch)
    bool flips = false;         // negative Jacobian somewhere (mirrored)
};
DistortionStats distortionOf(const Homography& h, int samplesPerAxis = 16);
DistortionStats distortionOf(const Quad& quad, int samplesPerAxis = 16);
// Heuristic 0..1 seam visibility: wide overlap + matched gamma = low score.
double seamVisibility(double overlapWidth01, double gammaA, double gammaB,
                      double brightnessMismatch01);
// Nudge one quad corner with optional grid snap; returns the moved quad.
Quad nudgeCorner(Quad q, int corner, double dx, double dy, double snapStep = 0);
// Snapshot undo/redo for serialized mapping states (layout/mask/graph text).
class SnapshotHistory {
public:
    void push(std::string label, std::string state); // clears redo branch
    [[nodiscard]] bool canUndo() const { return index_ > 0; }
    [[nodiscard]] bool canRedo() const {
        return index_ + 1 < static_cast<int>(entries_.size());
    }
    std::optional<std::string> undo();
    std::optional<std::string> redo();
    [[nodiscard]] std::optional<std::string> current() const;
    [[nodiscard]] std::string currentLabel() const;
    [[nodiscard]] std::size_t depth() const { return entries_.size(); }
    void setCapacity(std::size_t cap) { capacity_ = cap; trim(); }
private:
    void trim();
    std::vector<std::pair<std::string, std::string>> entries_;
    int index_ = -1;
    std::size_t capacity_ = 100;
};

} // namespace lumen::media3
