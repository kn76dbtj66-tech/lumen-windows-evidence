// LUMEN audio22 — computational geometry / spatial-index previews for
// feature clouds and fixture/feature layouts: convex hull, polygon
// measures, segment intersection, closest pair, minimum enclosing circle,
// an exact kd-tree kNN/radius index, Voronoi cells by half-plane clipping
// and Delaunay triangulation (Bowyer-Watson). audio16 had Dijkstra and
// audio19 brute-force kNN graphs; no geometric index/predicate existed
// before. Pure maths on caller points: no capture, no output.
#pragma once
#include <cstddef>
#include <string>
#include <vector>
#include "lumen/audio22/meta22.hpp"  // Vec22 / Matrix22

namespace lumen::audio22 {

struct Point22 {
    double x = 0.0, y = 0.0;
    bool operator==(const Point22&) const = default;
};
double dist22(const Point22& a, const Point22& b);
double cross22(const Point22& o, const Point22& a, const Point22& b);

// Andrew monotone chain. CCW hull without repeating the first point;
// collinear edge points excluded. <3 distinct points -> the distinct set.
std::vector<Point22> convexHull22(std::vector<Point22> pts);
double polygonSignedArea22(const std::vector<Point22>& poly);  // CCW positive
Point22 polygonCentroid22(const std::vector<Point22>& poly);   // NaN if degenerate
bool pointInPolygon22(const Point22& p, const std::vector<Point22>& poly);
bool segmentsIntersect22(const Point22& a, const Point22& b,
                         const Point22& c, const Point22& d);

struct ClosestPair22 {
    int i = -1, j = -1;
    double distance = 0.0;
    bool valid = false;
};
ClosestPair22 closestPair22(const std::vector<Point22>& pts);  // divide & conquer

struct Circle22 {
    Point22 centre;
    double radius = 0.0;
    bool valid = false;
};
// Minimum enclosing circle (incremental boundary algorithm, expected O(n)).
Circle22 minEnclosingCircle22(const std::vector<Point22>& pts);

// ---- Exact kd-tree over Matrix22 rows -----------------------------------------
struct Neighbour22 {
    int index = -1;
    double distance = 0.0;
};
class KdTree22 {
public:
    explicit KdTree22(const Matrix22& points);
    bool valid() const { return valid_; }
    std::size_t size() const { return points_.size(); }
    std::size_t dim() const { return dim_; }
    // Exact k nearest neighbours, ascending distance (ties: lower index).
    std::vector<Neighbour22> knn(const Vec22& query, int k) const;
    // Exact radius search, ascending distance.
    std::vector<Neighbour22> radius(const Vec22& query, double r) const;

private:
    struct Node { int index = -1, axis = 0, left = -1, right = -1; };
    Matrix22 points_;
    std::vector<Node> nodes_;
    int root_ = -1;
    std::size_t dim_ = 0;
    bool valid_ = false;
    int build(std::vector<int>& idx, int lo, int hi, int depth);
};

// ---- Voronoi / Delaunay ---------------------------------------------------------
// Nearest site index (ties: lowest) and margin to the second-nearest site.
int voronoiSite22(const std::vector<Point22>& sites, const Point22& p,
                  double* margin = nullptr);
// Cell of site i clipped to an axis-aligned box (Sutherland-Hodgman against
// every bisector half-plane). Empty if the site is outside the box region.
std::vector<Point22> voronoiCell22(const std::vector<Point22>& sites, int i,
                                   Point22 boxLo, Point22 boxHi);

struct Triangle22 { int a = -1, b = -1, c = -1; };
// Bowyer-Watson Delaunay triangulation (indices into pts). Duplicate points
// are the caller's problem; <3 points or all-collinear -> empty.
std::vector<Triangle22> delaunay22(const std::vector<Point22>& pts);
// Circumcentre/radius; valid=false for a degenerate triangle.
Circle22 circumcircle22(const Point22& a, const Point22& b, const Point22& c);

std::string geomJson22(const std::vector<Point22>& hull, const Circle22& mec);
std::string geomExplain22();

}  // namespace lumen::audio22
