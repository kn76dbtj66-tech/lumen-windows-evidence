#pragma once
// Fixture Studio depth: parametric geometry + hierarchy/pivot/gizmo math.
// Builds on lumen::modules types. Demo mode only; geometry is data, never output.
#include "lumen/modules/fixture_studio.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fstudio {
using modules::Aabb;
using modules::GeometryPart;
using modules::PrimitiveKind;
using modules::Transform;
using modules::Vec3;

// ---------- parametric primitives ----------
struct PrimitiveParams {
    PrimitiveKind kind = PrimitiveKind::Box;
    Vec3 sizeM{0.3, 0.3, 0.3};   // box/plane extents; height in y for cyl/cone
    double radiusM = 0.15;       // cyl/sphere/cone base; torus ring radius
    double tubeRadiusM = 0.05;   // torus only
    int radialSegments = 24;     // cyl/sphere/cone/torus around Y (capped)
    int heightSegments = 1;      // cyl/box subdivisions (capped)
    int rings = 16;              // sphere latitude rings / torus tube segments
    bool capped = true;          // cyl/cone end caps
    double arcDeg = 360.0;       // partial sweep for cyl/sphere/torus (0,360]
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] PrimitiveParams sanitized() const; // clamps to perf caps
};
inline constexpr int kMaxRadialSegments = 256;
inline constexpr int kMaxRings = 128;
inline constexpr std::size_t kMaxTrianglesPerPart = 200000;

struct Mesh {
    std::vector<Vec3> positions;
    std::vector<Vec3> normals;
    std::vector<std::array<double, 2>> uvs;
    std::vector<std::uint32_t> indices;
    [[nodiscard]] std::size_t triangleCount() const { return indices.size() / 3; }
    [[nodiscard]] Aabb bounds() const;
    [[nodiscard]] bool hasDegenerateTriangles(double eps = 1e-12) const;
    [[nodiscard]] bool normalsUnit(double tol = 1e-6) const;
};
// Exact triangle count without generating (for LOD/perf budgeting).
std::size_t estimateTriangles(const PrimitiveParams& p);
Mesh generateMesh(const PrimitiveParams& p); // sanitized params; empty for CustomMesh
PrimitiveParams paramsForPart(const GeometryPart& part, int radialSegments = 24, int rings = 16);
double primitiveVolumeM3(const PrimitiveParams& p);      // analytic where defined
double primitiveSurfaceAreaM2(const PrimitiveParams& p); // analytic approx

// ---------- Mat4 / pivot transforms ----------
// Row-major 4x4, p' = M * p. Euler XYZ convention matches modules::rotateEulerXyz
// (apply X, then Y, then Z), i.e. R = Rz * Ry * Rx.
struct Mat4 {
    std::array<double, 16> m{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    static Mat4 identity() { return {}; }
    static Mat4 translation(const Vec3& t);
    static Mat4 scaling(const Vec3& s);
    static Mat4 rotationEulerXyz(const Vec3& deg);
    static Mat4 rotationAxisAngle(const Vec3& axis, double deg);
    [[nodiscard]] Mat4 operator*(const Mat4& o) const;
    [[nodiscard]] Vec3 point(const Vec3& p) const;
    [[nodiscard]] Vec3 direction(const Vec3& d) const; // w=0, not normalized
    [[nodiscard]] std::optional<Mat4> inverse() const; // nullopt if singular
    [[nodiscard]] double determinant3() const;
};
// Local matrix honouring pivot: T(pos) * T(pivot) * R * S * T(-pivot),
// so rotation/scale happen about the pivot point (tilt/pan axes).
Mat4 localMatrix(const Transform& t, const Vec3& pivot);
// Decompose (no shear assumed; negative determinant folds into scale.x).
std::optional<Transform> decompose(const Mat4& m);
Aabb transformAabb(const Mat4& m, const Aabb& box); // 8-corner exact

// ---------- hierarchy ----------
struct HierarchyResult {
    bool ok = false;
    std::vector<std::string> errors;
    std::vector<Mat4> world; // parallel to parts when ok
};
HierarchyResult resolveWorld(const std::vector<GeometryPart>& parts);
std::optional<Mat4> worldMatrix(const std::vector<GeometryPart>& parts, const std::string& id);
Aabb worldBounds(const std::vector<GeometryPart>& parts); // pivot/rotation aware
std::vector<std::string> childrenOf(const std::vector<GeometryPart>& parts, const std::string& id);
std::vector<std::string> subtreeIds(const std::vector<GeometryPart>& parts, const std::string& rootId);
int depthOf(const std::vector<GeometryPart>& parts, const std::string& id); // -1 missing/cycle
// Reparent keeping world placement (decomposed back to TRS; pivot reset to 0
// because the pivot offset is baked in). Fails on cycle/missing/singular.
bool reparentPreservingWorld(std::vector<GeometryPart>& parts, const std::string& id,
                             const std::string& newParentId, std::string* error = nullptr);

// ---------- gizmos / snapping / mirror ----------
enum class Axis { X, Y, Z, XY, XZ, YZ, Uniform };
enum class GizmoMode { Move, Rotate, Scale };
Vec3 axisVector(Axis a); // unit for X/Y/Z, zero otherwise
double snapValue(double v, double step);            // step<=0 => v unchanged
Vec3 snapVec(const Vec3& v, double step);
double snapAngleDeg(double deg, double stepDeg);
double normalizeAngleDeg(double deg);               // (-180,180]
// Apply a gizmo drag delta to a transform. Move: delta metres (axis/plane
// constrained, snapped). Rotate: delta.x = degrees about `axis` (X/Y/Z only),
// snapped, normalized. Scale: delta.x = multiplicative factor (Uniform or
// single axis; plane scales both), snapped factor, clamped to [minScale, 100],
// never flips sign through zero.
Transform applyGizmo(const Transform& t, GizmoMode mode, Axis axis, const Vec3& delta,
                     double snapStep = 0, double minScale = 0.001);
// Multi-select: centroid of positions = shared gizmo pivot.
Vec3 selectionCentroid(const std::vector<GeometryPart>& parts,
                       const std::vector<std::string>& ids);
// Mirror a part subtree across a world plane (axis X/Y/Z at `offset`):
// returns renamed copies (id+suffix), parents remapped inside the copy,
// positions reflected, mirror-axis scale negated. Originals untouched.
std::vector<GeometryPart> mirrorSubtree(const std::vector<GeometryPart>& parts,
                                        const std::string& rootId, Axis planeAxis,
                                        double offset = 0, const std::string& suffix = "-mir");
// Align parts: set selected positions' axis coordinate to min/center/max of selection.
enum class AlignMode { Min, Center, Max };
void alignParts(std::vector<GeometryPart>& parts, const std::vector<std::string>& ids,
                Axis axis, AlignMode mode);
// Rest on floor: shift root parts so world bounds min.y == floorY. Returns shift.
double restOnFloor(std::vector<GeometryPart>& parts, double floorY = 0);

} // namespace lumen::fstudio
