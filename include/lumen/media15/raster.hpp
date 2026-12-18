#pragma once
// LUMEN media15 — vector rasterization depth: anti-aliased thick
// polylines with caps/joins/dash patterns, scanline polygon fill under
// even-odd and nonzero rules, adaptive Bezier/arc flattening, and
// linear/radial/conic gradient fills clipped to a polygon. Rendering is
// into caller-supplied virtual frames only: no GPU, display, projector,
// LED, DMX or network output.
#include "lumen/ledvideo/frame.hpp"
#include "lumen/media15/geometry.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media15 {

enum class FillRule { EvenOdd, NonZero };
enum class LineCap { Butt, Round, Square };
enum class LineJoin { Miter, Bevel, Round };
std::string toString(FillRule r);
std::string toString(LineCap c);
std::string toString(LineJoin j);
std::optional<FillRule> fillRuleFromString(const std::string& s);
std::optional<LineCap> lineCapFromString(const std::string& s);
std::optional<LineJoin> lineJoinFromString(const std::string& s);

struct StrokeStyle {
    double width = 2.0;                 // px, clamped 0.1..512
    LineCap cap = LineCap::Round;
    LineJoin join = LineJoin::Round;
    double miterLimit = 4.0;            // miter length / width, >= 1
    std::vector<double> dash;           // on/off lengths; empty = solid
    double dashOffset = 0.0;            // arc-length phase, px
    ledvideo::Pixel color{255, 255, 255, 255};
    double opacity = 1.0;               // 0..1
    bool operator==(const StrokeStyle&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// ---- curve flattening -----------------------------------------------------------
// Adaptive subdivision until the curve is within `tolerancePx` of the
// chord. Endpoints are included exactly.
std::vector<Vec2> flattenQuadratic(Vec2 p0, Vec2 p1, Vec2 p2,
                                   double tolerancePx = 0.25);
std::vector<Vec2> flattenCubic(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3,
                               double tolerancePx = 0.25);
// Elliptical arc, angles in degrees, screen orientation (y down, positive
// angle sweeps clockwise visually). Sweeps from startDeg to endDeg in the
// direction of increasing angle when endDeg > startDeg.
std::vector<Vec2> flattenArc(Vec2 center, double rx, double ry,
                             double startDeg, double endDeg,
                             double tolerancePx = 0.25);
// Point on a cubic Bezier at t in 0..1 (clamped) and its derivative.
Vec2 cubicBezierPoint(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t);
Vec2 cubicBezierTangent(Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, double t);
// Arc length of a polyline (closed adds the closing segment).
double polylineLength(const std::vector<Vec2>& pts, bool closed = false);
// Point at arc-length distance s along a polyline (clamped to the ends;
// closed wraps). Nullopt for <2 points.
std::optional<Vec2> pointAtArcLength(const std::vector<Vec2>& pts, double s,
                                     bool closed = false);

// ---- stroking ---------------------------------------------------------------------
// Anti-aliased stroke via a signed-distance coverage estimate per pixel
// (coverage = clamp(width/2 + 0.5 - distance)). Dash pattern follows arc
// length, including across vertices. Returns pixels touched (coverage > 0).
// Invalid frame / <2 points / non-finite input -> 0, frame untouched.
std::size_t strokePolyline(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                           bool closed, const StrokeStyle& style);
std::size_t strokeCubic(ledvideo::Frame& f, Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3,
                        const StrokeStyle& style);
std::size_t strokeArc(ledvideo::Frame& f, Vec2 center, double rx, double ry,
                      double startDeg, double endDeg, const StrokeStyle& style);

// ---- filling ------------------------------------------------------------------------
struct GradientStop {
    double pos = 0;  // 0..1
    ledvideo::Pixel color{0, 0, 0, 255};
    bool operator==(const GradientStop&) const = default;
};
enum class GradientKind { Linear, Radial, Conic };
std::string toString(GradientKind k);
std::optional<GradientKind> gradientKindFromString(const std::string& s);

struct Gradient {
    GradientKind kind = GradientKind::Linear;
    Vec2 from{0, 0}, to{1, 0};   // linear axis (pixel coords)
    Vec2 center{0, 0};           // radial / conic centre
    double radius = 1.0;         // radial outer radius, px (>0)
    double innerRadius = 0.0;    // radial inner radius, px
    double startAngleDeg = 0.0;  // conic start (0 = +x, clockwise, y down)
    std::vector<GradientStop> stops;  // sorted by pos on use
    bool operator==(const Gradient&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    // Colour at a pixel-space point. Stops interpolate in sRGB space;
    // outside the stop range the end colours hold. Empty stops -> magenta
    // (visible error colour, never silently black).
    [[nodiscard]] ledvideo::Pixel sample(Vec2 pt) const;
};

// Supersampled (4x4) polygon fill honouring the fill rule, so
// self-intersecting polygons (stars, bowties) fill correctly.
// Returns pixels touched. `opacity` scales coverage.
std::size_t fillPolygon(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                        ledvideo::Pixel color, FillRule rule = FillRule::NonZero,
                        double opacity = 1.0);
std::size_t fillPolygonGradient(ledvideo::Frame& f, const std::vector<Vec2>& pts,
                                const Gradient& gradient,
                                FillRule rule = FillRule::NonZero,
                                double opacity = 1.0);
// Whole-frame gradient (no clip polygon).
std::size_t fillGradient(ledvideo::Frame& f, const Gradient& gradient,
                         double opacity = 1.0);
// Filled ellipse / ring (annulus) with distance-based AA coverage.
std::size_t fillEllipse(ledvideo::Frame& f, Vec2 center, double rx, double ry,
                        ledvideo::Pixel color, double opacity = 1.0);
std::size_t fillRing(ledvideo::Frame& f, Vec2 center, double rOuter, double rInner,
                     ledvideo::Pixel color, double opacity = 1.0);

}  // namespace lumen::media15
