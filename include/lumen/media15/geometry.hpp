#pragma once
// LUMEN media15 — computational geometry depth: polygon measures,
// ear-clipping triangulation, Bowyer-Watson Delaunay triangulation,
// Voronoi cells by half-plane clipping, minimum enclosing circle,
// convex layers (onion peeling), closest pair and virtual-frame
// renderers. Pure math on caller-supplied points: no capture, display,
// projector, LED, DMX or network output.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace lumen::media15 {

struct Vec2 {
    double x = 0, y = 0;
    bool operator==(const Vec2&) const = default;
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
    [[nodiscard]] double dot(Vec2 o) const { return x * o.x + y * o.y; }
    [[nodiscard]] double cross(Vec2 o) const { return x * o.y - y * o.x; }
    [[nodiscard]] double length() const;
    [[nodiscard]] double distanceTo(Vec2 o) const { return (*this - o).length(); }
};

struct RectD {
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool operator==(const RectD&) const = default;
    [[nodiscard]] bool valid() const { return x1 > x0 && y1 > y0; }
    [[nodiscard]] double width() const { return x1 - x0; }
    [[nodiscard]] double height() const { return y1 - y0; }
};

// ---- polygon measures --------------------------------------------------------
// Signed area: positive for counter-clockwise winding (math orientation,
// y up; in screen coordinates with y down the visual sense flips).
double polygonSignedArea(const std::vector<Vec2>& p);
double polygonArea(const std::vector<Vec2>& p);
double polygonPerimeter(const std::vector<Vec2>& p);
// Area centroid; nullopt for <3 points or (near-)zero area.
std::optional<Vec2> polygonCentroid(const std::vector<Vec2>& p);
bool polygonIsConvex(const std::vector<Vec2>& p);
// Boundary counts as inside (within 1e-9). Works for either winding and
// for self-intersecting polygons under the even-odd rule.
bool pointInPolygon(Vec2 pt, const std::vector<Vec2>& p);
// Winding number (0 = outside); nonzero rule companion to pointInPolygon.
int polygonWindingNumber(Vec2 pt, const std::vector<Vec2>& p);
double pointSegmentDistance(Vec2 pt, Vec2 a, Vec2 b);
// Proper or endpoint intersection point of segments ab and cd. Parallel /
// collinear-overlapping pairs return nullopt (no unique point).
std::optional<Vec2> segmentIntersection(Vec2 a, Vec2 b, Vec2 c, Vec2 d);

// ---- point-set queries ---------------------------------------------------------
struct ClosestPair {
    std::size_t i = 0, j = 0;
    double distance = 0;
};
// Divide-and-conquer closest pair; nullopt for <2 points. Ties resolve to
// the lexicographically smallest index pair for determinism.
std::optional<ClosestPair> closestPair(const std::vector<Vec2>& pts);

struct Circle {
    Vec2 center{};
    double radius = 0;
    bool valid = false;
    bool operator==(const Circle&) const = default;
};
// Exact minimum enclosing circle (incremental boundary algorithm).
Circle minimumEnclosingCircle(const std::vector<Vec2>& pts);

// Convex layers by repeated hull peeling (outermost first). Every input
// index appears in exactly one layer; collinear hull-edge points belong
// to the layer whose hull they lie on.
std::vector<std::vector<std::size_t>> convexLayers(const std::vector<Vec2>& pts);
// Indices of the k nearest neighbours of pts[idx] (excluding itself),
// nearest first, ties by index. Empty when idx is out of range.
std::vector<std::size_t> kNearestNeighbours(const std::vector<Vec2>& pts,
                                            std::size_t idx, std::size_t k);

// ---- triangulation -------------------------------------------------------------
struct TriangleIdx {
    std::size_t a = 0, b = 0, c = 0;
    bool operator==(const TriangleIdx&) const = default;
};
// Ear-clipping triangulation of a simple polygon (either winding).
// Returns n-2 triangles whose areas sum to the polygon area, or empty
// when the polygon is degenerate / no ear can be found (self-intersecting).
std::vector<TriangleIdx> triangulatePolygon(const std::vector<Vec2>& p);

struct DelaunayTriangle {
    std::size_t a = 0, b = 0, c = 0;  // indices into the input points
    Vec2 circumcenter{};
    double circumradius = 0;
    bool operator==(const DelaunayTriangle&) const = default;
};
// Bowyer-Watson Delaunay triangulation. Duplicate points are ignored
// (first occurrence wins, indices still refer to the input). Empty for
// <3 distinct points or all-collinear input. No input point lies strictly
// inside any returned circumcircle (empty-circle property).
std::vector<DelaunayTriangle> delaunay(const std::vector<Vec2>& pts);
// Circumcircle of three points; nullopt when collinear.
std::optional<Circle> circumcircle(Vec2 a, Vec2 b, Vec2 c);

// ---- Voronoi -------------------------------------------------------------------
struct VoronoiCell {
    std::size_t site = 0;
    std::vector<Vec2> polygon;  // clipped to bounds, CCW in math orientation
    double area = 0;
};
// Voronoi cells clipped to `bounds` by successive bisector half-plane
// clipping. One cell per distinct site (duplicates get an empty cell).
// Cell areas sum to the bounds area when every site is inside bounds.
std::vector<VoronoiCell> voronoiCells(const std::vector<Vec2>& pts, RectD bounds);

// ---- virtual renderers (demo only) ----------------------------------------------
// Nearest-site colouring; site colours cycle a fixed 12-colour palette.
// Points are in pixel coordinates. Invalid size -> invalid frame.
ledvideo::Frame renderVoronoi(int w, int h, const std::vector<Vec2>& pts,
                              ledvideo::Pixel background = {16, 18, 24, 255});
// Delaunay edges + site markers over a background.
ledvideo::Frame renderDelaunay(int w, int h, const std::vector<Vec2>& pts,
                               ledvideo::Pixel background = {16, 18, 24, 255},
                               ledvideo::Pixel edge = {99, 102, 241, 255},
                               ledvideo::Pixel site = {34, 211, 238, 255});

}  // namespace lumen::media15
