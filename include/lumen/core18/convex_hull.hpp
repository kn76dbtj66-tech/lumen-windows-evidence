#pragma once
// LUMEN core18 — convex hull & rotating-calipers geometry.
// Stage-footprint questions over a set of fixture/truss positions:
// the outline they span, its area, the widest pair (cable/truss
// span), the smallest-area rectangle that contains the rig (truck
// pack / stage plot bounds), whether a point lies inside the
// footprint, and the width across any direction. Build-once
// immutable snapshot; appending means rebuilding, and explain()
// says so. Pure logic, no Qt, no I/O, no physical output.
//
// Honesty rules:
//  * Coordinates are finite doubles with |c| <= 1e6 (metres at
//    stage scale); anything else throws instead of producing a
//    NaN hull. Duplicate input points are counted, not hidden.
//  * Collinear points on a hull edge are EXCLUDED (only the
//    extreme endpoints are vertices) — stated here and in
//    explain(), because vertex count depends on the policy.
//  * Degenerate inputs are first-class: empty, one point, two
//    points and all-collinear sets have defined area/perimeter/
//    diameter/rectangle answers, never a fabricated polygon.
//  * Geometry is double arithmetic: answers are exact for the
//    stored coordinates up to floating-point rounding, and
//    pointLocation() uses exact sign of the cross product of the
//    stored doubles (no epsilon fudge that could flip a verdict
//    silently). verify() re-checks every input point is inside.
//  * JSON persists points as raw-bit halves and the hull as
//    indices; restore rebuilds and refuses any hull that is not
//    exactly the rebuilt one.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core18 {

struct Point2 {
    double x = 0.0, y = 0.0;
    bool operator==(const Point2&) const = default;
};

enum class PointLocation { Inside, OnBoundary, Outside };

struct HullStats {
    std::uint64_t inputPoints = 0, duplicates = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct DiameterResult {
    Point2 a, b;
    double distance = 0.0;
};

// Smallest-area enclosing rectangle: centre, unit axes (u along
// width), extents. For degenerate hulls height is 0 and the
// rectangle collapses onto the segment/point, honestly.
struct MinAreaRect {
    Point2 centre;
    Point2 axisU{1.0, 0.0};  // unit
    double width = 0.0, height = 0.0;
    [[nodiscard]] double area() const { return width * height; }
    [[nodiscard]] std::vector<Point2> corners() const;
};

class ConvexHull {
public:
    static constexpr std::size_t kMaxPoints = 1000000;
    static constexpr double kMaxCoord = 1.0e6;

    ConvexHull() = default;
    // Throws on oversize input or any non-finite / out-of-range
    // coordinate; a throwing build constructs nothing.
    explicit ConvexHull(const std::vector<Point2>& points);

    [[nodiscard]] std::size_t inputCount() const {
        return static_cast<std::size_t>(stats_.inputPoints);
    }
    [[nodiscard]] std::size_t uniqueCount() const { return points_.size(); }
    // Hull vertices counter-clockwise from the lexicographically
    // smallest point; 0, 1 or 2 vertices for degenerate inputs
    // (segment endpoints, smallest first).
    [[nodiscard]] const std::vector<Point2>& vertices() const {
        return hull_;
    }
    [[nodiscard]] bool degenerate() const { return hull_.size() < 3; }
    [[nodiscard]] double area() const;       // 0 when degenerate
    // Closed-tour length; a segment counts both ways (2*length),
    // a point/empty hull 0. Documented, not a surprise.
    [[nodiscard]] double perimeter() const;
    [[nodiscard]] std::optional<Point2> centroid() const;  // of hull area;
    // segment midpoint / the point itself when degenerate,
    // nullopt when empty.
    // Widest pair of input points (rotating calipers over hull
    // vertices); nullopt when empty, a == b for a single point.
    [[nodiscard]] std::optional<DiameterResult> diameter() const;
    [[nodiscard]] std::optional<MinAreaRect> minAreaRectangle() const;
    // Width across a direction: max-min projection onto the
    // normalised direction. Zero/non-finite direction throws.
    [[nodiscard]] double widthInDirection(Point2 direction) const;
    [[nodiscard]] PointLocation locate(Point2 p) const;
    [[nodiscard]] bool contains(Point2 p) const {
        return locate(p) != PointLocation::Outside;
    }
    // Every unique input point inside/on the hull (real re-check).
    [[nodiscard]] bool verify() const;
    [[nodiscard]] const HullStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core18-hull/1: sorted unique points as raw-bit
    // halves, hull as indices into them, stats with
    // inputPoints - duplicates == uniqueCount. Restore rebuilds
    // and refuses a hull that differs from the rebuilt one.
    [[nodiscard]] core::json::Value toJson() const;
    static ConvexHull fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requirePoint(Point2 p) const;
    void build();

    std::vector<Point2> points_;  // sorted unique
    std::vector<Point2> hull_;
    mutable HullStats stats_;
};

}  // namespace lumen::core18
