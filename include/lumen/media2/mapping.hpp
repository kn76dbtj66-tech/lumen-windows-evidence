#pragma once
// LUMEN media2 — projection/LED mapping zones: polygon + quad-warp + mesh
// warp, feathered masks, edge blending, coverage/overlap diagnostics.
// Coordinates are normalized (0..1, origin top-left) unless named Px.
// Rendering composites caller-supplied frames into a virtual output frame;
// no projector/display output is performed.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media2 {

struct Point2 { double x = 0, y = 0; bool operator==(const Point2&) const = default; };
Point2 operator+(Point2 a, Point2 b);
Point2 operator-(Point2 a, Point2 b);
Point2 operator*(Point2 a, double s);
double distance(Point2 a, Point2 b);

using Polygon = std::vector<Point2>;
double polygonArea(const Polygon& p);            // signed (shoelace)
Point2 polygonCentroid(const Polygon& p);
struct Bounds { double x0 = 0, y0 = 0, x1 = 0, y1 = 0; bool valid = false;
                [[nodiscard]] double width() const { return x1 - x0; }
                [[nodiscard]] double height() const { return y1 - y0; } };
Bounds polygonBounds(const Polygon& p);
bool pointInPolygon(Point2 pt, const Polygon& p); // boundary counts as in
double distanceToPolygonEdge(Point2 pt, const Polygon& p);
bool polygonSelfIntersects(const Polygon& p);
Polygon clipPolygonToUnit(const Polygon& p);      // Sutherland–Hodgman
Polygon rectPolygon(double x, double y, double w, double h);
Polygon rotatedRectPolygon(Point2 center, double w, double h, double deg);

// Quad warp: corners TL,TR,BR,BL. forward = bilinear uv->point;
// inverse solves point->uv iteratively (nullopt outside quad).
struct Quad { std::array<Point2, 4> c{}; // TL TR BR BL
    [[nodiscard]] Point2 forward(double u, double v) const;
    [[nodiscard]] std::optional<Point2> inverse(Point2 pt) const;
    [[nodiscard]] Polygon polygon() const { return {c[0], c[1], c[2], c[3]}; }
    [[nodiscard]] bool convex() const;
    static Quad unit() { return {{{{0,0},{1,0},{1,1},{0,1}}}}; }
    static Quad rect(double x, double y, double w, double h);
};

// Mesh warp: (cols+1)x(cols...) control grid over unit square, displaced.
class WarpMesh {
public:
    WarpMesh() = default;
    WarpMesh(int cols, int rows); // identity grid; cols/rows = cells, >=1
    [[nodiscard]] bool valid() const { return cols_ >= 1 && rows_ >= 1 &&
        pts_.size() == std::size_t(cols_ + 1) * (rows_ + 1); }
    [[nodiscard]] int cols() const { return cols_; }
    [[nodiscard]] int rows() const { return rows_; }
    bool setPoint(int cx, int cy, Point2 p);
    [[nodiscard]] std::optional<Point2> point(int cx, int cy) const;
    void resetIdentity();
    // Distort a uv point through the mesh (bilinear within its cell).
    [[nodiscard]] Point2 forward(double u, double v) const;
    // Inverse by fixed-point iteration; good for mild warps.
    [[nodiscard]] Point2 inverse(Point2 pt, int iterations = 24) const;
    [[nodiscard]] double maxDisplacement() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<WarpMesh> deserialize(const std::string& s);
private:
    int cols_ = 0, rows_ = 0;
    std::vector<Point2> pts_;
};

struct EdgeBlend { // width in normalized units per side, gamma curve
    double left = 0, right = 0, top = 0, bottom = 0;
    double gamma = 2.2;
    // Multiplier 0..1 at local uv for projector overlap feathering.
    [[nodiscard]] double factor(double u, double v) const;
};

struct MappingZone {
    std::string id, name;
    Polygon shape;                       // destination outline (normalized)
    std::optional<Quad> quadWarp;        // if set, uv comes from quad inverse
    std::optional<WarpMesh> meshWarp;    // applied after quad/rect uv
    ledvideo::RectF srcRect{0, 0, 1, 1}; // source crop
    double feather = 0.0;                // normalized edge feather width
    double opacity = 1.0;
    ledvideo::BlendMode blend = ledvideo::BlendMode::Normal;
    int zOrder = 0;
    bool enabled = true, locked = false, invertMask = false;
    EdgeBlend edgeBlend{};
    std::string contentId;               // asset or shader assignment (info)
    ledvideo::ColorAdjust adjust{};
    // uv for a normalized output point, or nullopt if outside the zone.
    [[nodiscard]] std::optional<Point2> uvAt(Point2 out) const;
    // Mask alpha 0..1 at output point (feather + invert + edge blend).
    [[nodiscard]] double maskAt(Point2 out) const;
    [[nodiscard]] Bounds bounds() const { return polygonBounds(shape); }
    [[nodiscard]] std::vector<std::string> validate() const;
};

class MappingLayout {
public:
    bool addZone(MappingZone z, std::string* error = nullptr);
    bool removeZone(const std::string& id);
    [[nodiscard]] MappingZone* zone(const std::string& id);
    [[nodiscard]] const MappingZone* zone(const std::string& id) const;
    [[nodiscard]] const std::vector<MappingZone>& zones() const { return zones_; }
    bool moveZone(const std::string& id, double dx, double dy);
    bool scaleZone(const std::string& id, double factor); // about centroid
    bool rotateZone(const std::string& id, double deg);   // about centroid
    // Snap every zone vertex to a grid step (e.g. 0.05); returns moved count.
    std::size_t snapToGrid(double step);
    // Align zone bounds edges: mode left/right/top/bottom/centerX/centerY.
    bool alignZones(const std::vector<std::string>& ids, const std::string& mode);
    // Diagnostics (grid-sampled, deterministic).
    [[nodiscard]] double coverage(int samplesPerAxis = 64) const; // 0..1 union
    [[nodiscard]] double overlapArea(int samplesPerAxis = 64) const; // >=2 zones
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> overlappingPairs() const;
    // Composite zoneId->frame into an output frame (zOrder ascending).
    // Zones without a frame are skipped and reported in `missing`.
    ledvideo::Frame render(int width, int height,
        const std::map<std::string, ledvideo::Frame>& zoneFrames,
        ledvideo::Pixel background = {0, 0, 0, 255},
        std::vector<std::string>* missing = nullptr) const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<MappingLayout> deserialize(const std::string& s, std::string* error = nullptr);
private:
    std::vector<MappingZone> zones_;
};

// Preset layouts: "full", "split2h", "split2v", "grid4", "pip", "triptych".
MappingLayout presetLayout(const std::string& name);
std::vector<std::string> presetLayoutNames();

} // namespace lumen::media2
