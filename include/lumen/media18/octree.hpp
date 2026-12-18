#pragma once
// LUMEN media18 — point-cloud octree MOCK: Morton (Z-order) codes,
// adaptive octree build with occupancy statistics, radius / nearest
// queries with AABB pruning, voxel-grid downsampling and PCA principal
// axis. Caller-supplied virtual points only: no scanner, depth camera,
// GPU or physical output; plans are suggest-only.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media18 {

inline constexpr bool kOctreeMockOnly = true;
std::string octreeMockDisclaimer();

struct Point3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const Point3&) const = default;
    [[nodiscard]] Point3 operator+(const Point3& o) const {
        return {x + o.x, y + o.y, z + o.z};
    }
    [[nodiscard]] Point3 operator-(const Point3& o) const {
        return {x - o.x, y - o.y, z - o.z};
    }
    [[nodiscard]] Point3 scaled(double s) const { return {x * s, y * s, z * s}; }
    [[nodiscard]] double dot(const Point3& o) const {
        return x * o.x + y * o.y + z * o.z;
    }
    [[nodiscard]] Point3 cross(const Point3& o) const {
        return {y * o.z - z * o.y, z * o.x - x * o.z, x * o.y - y * o.x};
    }
    [[nodiscard]] double norm() const;
    [[nodiscard]] double distanceTo(const Point3& o) const {
        return (*this - o).norm();
    }
};

struct Bounds3 {
    Point3 lo, hi;
    bool valid = false;
    [[nodiscard]] Point3 centre() const {
        return (lo + hi).scaled(0.5);
    }
    [[nodiscard]] Point3 extent() const { return hi - lo; }
    [[nodiscard]] double volume() const;
    [[nodiscard]] bool contains(const Point3& p) const;
    // Squared distance from p to the box (0 inside) — pruning test.
    [[nodiscard]] double distance2To(const Point3& p) const;
};
Bounds3 boundsOf(const std::vector<Point3>& points);
Point3 centroidOf(const std::vector<Point3>& points);

// Interleave the low 21 bits of each coordinate into a 63-bit Morton
// code; decode is its exact inverse.
std::uint64_t mortonEncode21(std::uint32_t x, std::uint32_t y, std::uint32_t z);
std::array<std::uint32_t, 3> mortonDecode21(std::uint64_t code);
// Quantise points into the unit cube of their bounds, then Morton-sort
// indices (spatial locality order). Empty input -> empty.
std::vector<std::size_t> mortonOrder(const std::vector<Point3>& points);

struct OctreeStats {
    std::size_t pointCount = 0, nodeCount = 0, leafCount = 0;
    int maxDepthReached = 0;
    std::size_t maxLeafPoints = 0;
    double meanLeafPoints = 0;
    bool valid = false;
};

class Octree {
public:
    // maxDepth in [0,21]; a leaf splits while it holds more than
    // maxPointsPerLeaf points and depth < maxDepth. Coincident points
    // stop at maxDepth (no infinite recursion).
    Octree(const std::vector<Point3>& points, int maxDepth = 8,
           std::size_t maxPointsPerLeaf = 8);
    [[nodiscard]] bool valid() const { return stats_.valid; }
    [[nodiscard]] const OctreeStats& stats() const { return stats_; }
    [[nodiscard]] const Bounds3& bounds() const { return bounds_; }
    [[nodiscard]] const std::vector<Point3>& points() const { return points_; }
    // Occupied nodes at an exact depth (root = 0).
    [[nodiscard]] std::size_t occupiedAtDepth(int depth) const;
    // Indices of points within radius r of centre, sorted ascending.
    [[nodiscard]] std::vector<std::size_t> queryRadius(const Point3& centre,
                                                       double r) const;
    // Nearest point index + distance; nullopt when empty.
    [[nodiscard]] std::optional<std::pair<std::size_t, double>> nearest(
        const Point3& p) const;
    // k nearest (k clamped to size), sorted by distance then index.
    [[nodiscard]] std::vector<std::pair<std::size_t, double>> kNearest(
        const Point3& p, std::size_t k) const;
    // Text summary of structure (depth:occupied lines), parseable below.
    [[nodiscard]] std::string serializeStats() const;

private:
    struct Node {
        Bounds3 box;
        std::array<int, 8> child;
        std::vector<std::size_t> pts;  // leaves only
        int depth = 0;
        Node() { child.fill(-1); }
    };
    int build(std::vector<std::size_t> idx, Bounds3 box, int depth);
    void queryRadiusRec(int node, const Point3& c, double r2,
                        std::vector<std::size_t>& out) const;
    std::vector<Point3> points_;
    std::vector<Node> nodes_;
    Bounds3 bounds_;
    OctreeStats stats_;
    int maxDepth_ = 8;
    std::size_t maxLeaf_ = 8;
};
std::optional<std::vector<std::pair<int, std::size_t>>> parseOctreeStats(
    const std::string& text);

struct VoxelCell {
    Point3 centroid;
    std::size_t count = 0;
    std::array<long long, 3> key{};
};
// Voxel-grid downsample: one centroid per occupied voxel, sorted by key.
std::vector<VoxelCell> voxelDownsample(const std::vector<Point3>& points,
                                       double voxelSize);
// PCA principal axis (unit) + variance along it, by power iteration on
// the covariance. Nullopt for <2 points or an isotropic cloud.
std::optional<std::pair<Point3, double>> principalAxis(
    const std::vector<Point3>& points);
// 3x3 covariance (row-major), population form. Empty -> zeros.
std::array<double, 9> covariance3(const std::vector<Point3>& points);

struct OctreePlan {
    int suggestedDepth = 0;
    std::size_t suggestedLeafSize = 0;
    double estimatedNodes = 0;
    bool suggestOnly = true, valid = false;
    std::string note;
};
OctreePlan suggestOctreePlan(std::size_t pointCount, double extent,
                             double targetLeafExtent);

}  // namespace lumen::media18
