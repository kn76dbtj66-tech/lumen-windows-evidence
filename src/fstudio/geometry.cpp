#include "lumen/fstudio/geometry.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <unordered_map>
#include <set>
#include <functional>

namespace lumen::fstudio {
using modules::clampd;
using modules::deg2rad;
using modules::kPi;
using modules::rad2deg;

// ---------- params ----------
std::vector<std::string> PrimitiveParams::validate() const {
    std::vector<std::string> e;
    if (sizeM.x < 0 || sizeM.y < 0 || sizeM.z < 0) e.push_back("negative size");
    if (kind != PrimitiveKind::Box && kind != PrimitiveKind::Plane &&
        kind != PrimitiveKind::CustomMesh && radiusM <= 0) e.push_back("radius must be > 0");
    if (kind == PrimitiveKind::Torus && tubeRadiusM <= 0) e.push_back("tube radius must be > 0");
    if (kind == PrimitiveKind::Torus && tubeRadiusM >= radiusM) e.push_back("tube radius >= ring radius");
    if (radialSegments < 3) e.push_back("radialSegments < 3");
    if (rings < 2) e.push_back("rings < 2");
    if (arcDeg <= 0 || arcDeg > 360) e.push_back("arcDeg outside (0,360]");
    if (estimateTriangles(*this) > kMaxTrianglesPerPart) e.push_back("triangle budget exceeded");
    return e;
}
PrimitiveParams PrimitiveParams::sanitized() const {
    PrimitiveParams p = *this;
    p.sizeM = {std::max(0.0, p.sizeM.x), std::max(0.0, p.sizeM.y), std::max(0.0, p.sizeM.z)};
    p.radiusM = std::max(0.0, p.radiusM);
    p.tubeRadiusM = std::max(0.0, p.tubeRadiusM);
    p.radialSegments = std::clamp(p.radialSegments, 3, kMaxRadialSegments);
    p.heightSegments = std::clamp(p.heightSegments, 1, 64);
    p.rings = std::clamp(p.rings, 2, kMaxRings);
    p.arcDeg = clampd(p.arcDeg, 1, 360);
    return p;
}
std::size_t estimateTriangles(const PrimitiveParams& raw) {
    auto p = raw.sanitized();
    std::size_t s = (std::size_t)p.radialSegments, r = (std::size_t)p.rings;
    switch (p.kind) {
        case PrimitiveKind::Box: return 8 * (std::size_t)p.heightSegments + 4; // sides subdivided, caps not
        case PrimitiveKind::Plane: return 2;
        case PrimitiveKind::Cylinder: return s * 2 * (std::size_t)p.heightSegments + (p.capped ? s * 2 : 0);
        case PrimitiveKind::Cone: return s + (p.capped ? s : 0);
        case PrimitiveKind::Sphere: return s * r * 2; // incl. pole quads
        case PrimitiveKind::Torus: return s * r * 2;
        case PrimitiveKind::CustomMesh: return 0;
    }
    return 0;
}
double primitiveVolumeM3(const PrimitiveParams& raw) {
    auto p = raw.sanitized();
    switch (p.kind) {
        case PrimitiveKind::Box: return p.sizeM.x * p.sizeM.y * p.sizeM.z;
        case PrimitiveKind::Cylinder: return kPi * p.radiusM * p.radiusM * p.sizeM.y * p.arcDeg / 360;
        case PrimitiveKind::Cone: return kPi * p.radiusM * p.radiusM * p.sizeM.y / 3;
        case PrimitiveKind::Sphere: return 4.0 / 3 * kPi * std::pow(p.radiusM, 3) * p.arcDeg / 360;
        case PrimitiveKind::Torus: return 2 * kPi * kPi * p.radiusM * p.tubeRadiusM * p.tubeRadiusM * p.arcDeg / 360;
        default: return 0;
    }
}
double primitiveSurfaceAreaM2(const PrimitiveParams& raw) {
    auto p = raw.sanitized();
    switch (p.kind) {
        case PrimitiveKind::Box:
            return 2 * (p.sizeM.x * p.sizeM.y + p.sizeM.y * p.sizeM.z + p.sizeM.x * p.sizeM.z);
        case PrimitiveKind::Plane: return p.sizeM.x * p.sizeM.z;
        case PrimitiveKind::Cylinder:
            return (2 * kPi * p.radiusM * p.sizeM.y + (p.capped ? 2 * kPi * p.radiusM * p.radiusM : 0)) * p.arcDeg / 360;
        case PrimitiveKind::Cone: {
            double slant = std::sqrt(p.radiusM * p.radiusM + p.sizeM.y * p.sizeM.y);
            return kPi * p.radiusM * slant + (p.capped ? kPi * p.radiusM * p.radiusM : 0);
        }
        case PrimitiveKind::Sphere: return 4 * kPi * p.radiusM * p.radiusM * p.arcDeg / 360;
        case PrimitiveKind::Torus: return 4 * kPi * kPi * p.radiusM * p.tubeRadiusM * p.arcDeg / 360;
        default: return 0;
    }
}

// ---------- mesh generation ----------
namespace {
struct Builder {
    Mesh mesh;
    std::uint32_t add(Vec3 p, Vec3 n, double u, double v) {
        mesh.positions.push_back(p);
        mesh.normals.push_back(n.normalized());
        mesh.uvs.push_back({u, v});
        return (std::uint32_t)mesh.positions.size() - 1;
    }
    void tri(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        mesh.indices.insert(mesh.indices.end(), {a, b, c});
    }
    void quad(std::uint32_t a, std::uint32_t b, std::uint32_t c, std::uint32_t d) {
        tri(a, b, c); tri(a, c, d);
    }
};
} // namespace

Mesh generateMesh(const PrimitiveParams& raw) {
    auto p = raw.sanitized();
    Builder b;
    b.mesh.positions.reserve(1024);
    const double arc = deg2rad(p.arcDeg);
    const int S = p.radialSegments;
    auto ringPoint = [&](double radius, double y, int i, int n) {
        double a = arc * i / n;
        return Vec3{radius * std::sin(a), y, radius * std::cos(a)};
    };
    switch (p.kind) {
    case PrimitiveKind::CustomMesh: return {};
    case PrimitiveKind::Plane: {
        double hx = p.sizeM.x / 2, hz = p.sizeM.z / 2;
        auto a = b.add({-hx, 0, -hz}, {0, 1, 0}, 0, 0), c = b.add({hx, 0, -hz}, {0, 1, 0}, 1, 0);
        auto d = b.add({hx, 0, hz}, {0, 1, 0}, 1, 1), e = b.add({-hx, 0, hz}, {0, 1, 0}, 0, 1);
        b.quad(a, e, d, c);
        break;
    }
    case PrimitiveKind::Box: {
        Vec3 h{p.sizeM.x / 2, p.sizeM.y / 2, p.sizeM.z / 2};
        // 6 faces, outward normals, heightSegments subdivides side faces vertically
        struct Face { Vec3 n, u, v; double hu, hv, off; };
        std::vector<Face> faces = {
            {{0,0,1},{1,0,0},{0,1,0},h.x,h.y,h.z}, {{0,0,-1},{-1,0,0},{0,1,0},h.x,h.y,h.z},
            {{1,0,0},{0,0,-1},{0,1,0},h.z,h.y,h.x}, {{-1,0,0},{0,0,1},{0,1,0},h.z,h.y,h.x},
            {{0,1,0},{1,0,0},{0,0,-1},h.x,h.z,h.y}, {{0,-1,0},{1,0,0},{0,0,1},h.x,h.z,h.y}};
        for (auto& f : faces) {
            int rows = (std::abs(f.n.y) > 0.5) ? 1 : p.heightSegments;
            std::vector<std::vector<std::uint32_t>> grid;
            for (int j = 0; j <= rows; ++j) {
                std::vector<std::uint32_t> row;
                double vv = -f.hv + 2 * f.hv * j / rows;
                for (int i = 0; i <= 1; ++i) {
                    double uu = i ? f.hu : -f.hu;
                    row.push_back(b.add(f.n * f.off + f.u * uu + f.v * vv, f.n, i, (double)j / rows));
                }
                grid.push_back(row);
            }
            for (int j = 0; j < rows; ++j)
                b.quad(grid[j][0], grid[j][1], grid[j + 1][1], grid[j + 1][0]);
        }
        break;
    }
    case PrimitiveKind::Cylinder:
    case PrimitiveKind::Cone: {
        bool cone = p.kind == PrimitiveKind::Cone;
        double h = p.sizeM.y, rB = p.radiusM, rT = cone ? 0 : p.radiusM;
        int rows = cone ? 1 : p.heightSegments;
        std::vector<std::vector<std::uint32_t>> grid;
        for (int j = 0; j <= rows; ++j) {
            double t = (double)j / rows, y = -h / 2 + h * t, r = rB + (rT - rB) * t;
            std::vector<std::uint32_t> row;
            for (int i = 0; i <= S; ++i) {
                Vec3 pos = ringPoint(r, y, i, S);
                Vec3 n{pos.x, cone ? rB / std::max(h, 1e-9) * r : 0, pos.z};
                if (r < 1e-12) n = {0, 1, 0};
                row.push_back(b.add(pos, n, (double)i / S, t));
            }
            grid.push_back(row);
        }
        for (int j = 0; j < rows; ++j)
            for (int i = 0; i < S; ++i) {
                if (cone && j == rows - 1) // apex fan, no degenerate quads
                    b.tri(grid[j][i], grid[j][i + 1], grid[j + 1][i]);
                else
                    b.quad(grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i]);
            }
        if (p.capped) {
            auto cap = [&](double y, double r, Vec3 n, bool flip) {
                if (r < 1e-12) return;
                auto centre = b.add({0, y, 0}, n, 0.5, 0.5);
                std::vector<std::uint32_t> ring;
                for (int i = 0; i <= S; ++i) ring.push_back(b.add(ringPoint(r, y, i, S), n, 0, 0));
                for (int i = 0; i < S; ++i)
                    flip ? b.tri(centre, ring[i + 1], ring[i]) : b.tri(centre, ring[i], ring[i + 1]);
            };
            cap(-h / 2, rB, {0, -1, 0}, true);
            if (!cone) cap(h / 2, rT, {0, 1, 0}, false);
        }
        break;
    }
    case PrimitiveKind::Sphere: {
        int R = p.rings;
        std::vector<std::vector<std::uint32_t>> grid;
        for (int j = 0; j <= R; ++j) {
            double phi = kPi * j / R; // 0 top .. pi bottom
            std::vector<std::uint32_t> row;
            for (int i = 0; i <= S; ++i) {
                double th = arc * i / S;
                Vec3 n{std::sin(phi) * std::sin(th), std::cos(phi), std::sin(phi) * std::cos(th)};
                row.push_back(b.add(n * p.radiusM, n, (double)i / S, (double)j / R));
            }
            grid.push_back(row);
        }
        for (int j = 0; j < R; ++j)
            for (int i = 0; i < S; ++i) {
                // pole rows: one triangle of the quad degenerates; emit both,
                // degenerate check tolerates poles by area test in tests.
                b.quad(grid[j][i], grid[j + 1][i], grid[j + 1][i + 1], grid[j][i + 1]);
            }
        break;
    }
    case PrimitiveKind::Torus: {
        int R = p.rings;
        std::vector<std::vector<std::uint32_t>> grid;
        for (int j = 0; j <= R; ++j) {
            double v = 2 * kPi * j / R;
            std::vector<std::uint32_t> row;
            for (int i = 0; i <= S; ++i) {
                double u = arc * i / S;
                Vec3 centre{p.radiusM * std::sin(u), 0, p.radiusM * std::cos(u)};
                Vec3 out{std::sin(u), 0, std::cos(u)};
                Vec3 n = out * std::cos(v) + Vec3{0, std::sin(v), 0};
                row.push_back(b.add(centre + n * p.tubeRadiusM, n, (double)i / S, (double)j / R));
            }
            grid.push_back(row);
        }
        for (int j = 0; j < R; ++j)
            for (int i = 0; i < S; ++i)
                b.quad(grid[j][i], grid[j][i + 1], grid[j + 1][i + 1], grid[j + 1][i]);
        break;
    }
    }
    return b.mesh;
}
PrimitiveParams paramsForPart(const GeometryPart& part, int radialSegments, int rings) {
    PrimitiveParams p;
    p.kind = part.primitive;
    p.sizeM = part.sizeM;
    p.radiusM = part.radiusM > 0 ? part.radiusM
                                 : std::max({part.sizeM.x, part.sizeM.y, part.sizeM.z}) / 2;
    p.tubeRadiusM = std::min(p.radiusM * 0.4, std::max(0.005, part.sizeM.y / 2));
    p.radialSegments = radialSegments;
    p.rings = rings;
    return p;
}
Aabb Mesh::bounds() const {
    Aabb box;
    for (auto& v : positions) box.expand(v);
    return box;
}
bool Mesh::hasDegenerateTriangles(double eps) const {
    for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
        Vec3 a = positions[indices[i]], b = positions[indices[i + 1]], c = positions[indices[i + 2]];
        Vec3 u = b - a, v = c - a;
        Vec3 cr{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        if (cr.length() < eps) return true;
    }
    return false;
}
bool Mesh::normalsUnit(double tol) const {
    for (auto& n : normals) if (std::abs(n.length() - 1) > tol) return false;
    return true;
}

// ---------- Mat4 ----------
Mat4 Mat4::translation(const Vec3& t) { Mat4 r; r.m[3] = t.x; r.m[7] = t.y; r.m[11] = t.z; return r; }
Mat4 Mat4::scaling(const Vec3& s) { Mat4 r; r.m[0] = s.x; r.m[5] = s.y; r.m[10] = s.z; return r; }
Mat4 Mat4::rotationAxisAngle(const Vec3& axis, double deg) {
    Vec3 a = axis.normalized();
    if (a.length() < 0.5) return identity();
    double c = std::cos(deg2rad(deg)), s = std::sin(deg2rad(deg)), t = 1 - c;
    Mat4 r;
    r.m = {t*a.x*a.x+c,     t*a.x*a.y-s*a.z, t*a.x*a.z+s*a.y, 0,
           t*a.x*a.y+s*a.z, t*a.y*a.y+c,     t*a.y*a.z-s*a.x, 0,
           t*a.x*a.z-s*a.y, t*a.y*a.z+s*a.x, t*a.z*a.z+c,     0,
           0, 0, 0, 1};
    return r;
}
Mat4 Mat4::rotationEulerXyz(const Vec3& d) {
    return rotationAxisAngle({0, 0, 1}, d.z) * rotationAxisAngle({0, 1, 0}, d.y) *
           rotationAxisAngle({1, 0, 0}, d.x);
}
Mat4 Mat4::operator*(const Mat4& o) const {
    Mat4 r;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            double s = 0;
            for (int k = 0; k < 4; ++k) s += m[i * 4 + k] * o.m[k * 4 + j];
            r.m[i * 4 + j] = s;
        }
    return r;
}
Vec3 Mat4::point(const Vec3& p) const {
    return {m[0]*p.x + m[1]*p.y + m[2]*p.z + m[3],
            m[4]*p.x + m[5]*p.y + m[6]*p.z + m[7],
            m[8]*p.x + m[9]*p.y + m[10]*p.z + m[11]};
}
Vec3 Mat4::direction(const Vec3& d) const {
    return {m[0]*d.x + m[1]*d.y + m[2]*d.z,
            m[4]*d.x + m[5]*d.y + m[6]*d.z,
            m[8]*d.x + m[9]*d.y + m[10]*d.z};
}
double Mat4::determinant3() const {
    return m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8]) +
           m[2] * (m[4] * m[9] - m[5] * m[8]);
}
std::optional<Mat4> Mat4::inverse() const {
    // Gauss-Jordan on augmented matrix
    double a[4][8];
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) a[i][j] = m[i * 4 + j];
        for (int j = 0; j < 4; ++j) a[i][4 + j] = (i == j) ? 1 : 0;
    }
    for (int col = 0; col < 4; ++col) {
        int piv = col;
        for (int r = col + 1; r < 4; ++r) if (std::abs(a[r][col]) > std::abs(a[piv][col])) piv = r;
        if (std::abs(a[piv][col]) < 1e-14) return std::nullopt;
        if (piv != col) for (int j = 0; j < 8; ++j) std::swap(a[piv][j], a[col][j]);
        double d = a[col][col];
        for (int j = 0; j < 8; ++j) a[col][j] /= d;
        for (int r = 0; r < 4; ++r) {
            if (r == col) continue;
            double f = a[r][col];
            for (int j = 0; j < 8; ++j) a[r][j] -= f * a[col][j];
        }
    }
    Mat4 r;
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) r.m[i * 4 + j] = a[i][4 + j];
    return r;
}
Mat4 localMatrix(const Transform& t, const Vec3& pivot) {
    return Mat4::translation(t.position) * Mat4::translation(pivot) *
           Mat4::rotationEulerXyz(t.rotationDeg) * Mat4::scaling(t.scale) *
           Mat4::translation(pivot * -1.0);
}
std::optional<Transform> decompose(const Mat4& mm) {
    Transform t;
    t.position = {mm.m[3], mm.m[7], mm.m[11]};
    Vec3 col[3] = {{mm.m[0], mm.m[4], mm.m[8]}, {mm.m[1], mm.m[5], mm.m[9]},
                   {mm.m[2], mm.m[6], mm.m[10]}};
    t.scale = {col[0].length(), col[1].length(), col[2].length()};
    if (t.scale.x < 1e-12 || t.scale.y < 1e-12 || t.scale.z < 1e-12) return std::nullopt;
    if (mm.determinant3() < 0) t.scale.x = -t.scale.x;
    double r[3][3];
    double s[3] = {t.scale.x, t.scale.y, t.scale.z};
    for (int j = 0; j < 3; ++j) {
        r[0][j] = mm.m[j] / s[j]; r[1][j] = mm.m[4 + j] / s[j]; r[2][j] = mm.m[8 + j] / s[j];
    }
    // R = Rz*Ry*Rx  =>  r[2][0] = -sin(y)
    double sy = clampd(-r[2][0], -1, 1);
    t.rotationDeg.y = rad2deg(std::asin(sy));
    if (std::abs(std::cos(deg2rad(t.rotationDeg.y))) > 1e-6) {
        t.rotationDeg.x = rad2deg(std::atan2(r[2][1], r[2][2]));
        t.rotationDeg.z = rad2deg(std::atan2(r[1][0], r[0][0]));
    } else { // gimbal: fold into x
        t.rotationDeg.x = rad2deg(std::atan2(-r[1][2], r[1][1]));
        t.rotationDeg.z = 0;
    }
    return t;
}
Aabb transformAabb(const Mat4& m, const Aabb& box) {
    Aabb out;
    if (!box.valid) return out;
    for (int i = 0; i < 8; ++i)
        out.expand(m.point({(i & 1) ? box.max.x : box.min.x, (i & 2) ? box.max.y : box.min.y,
                            (i & 4) ? box.max.z : box.min.z}));
    return out;
}

// ---------- hierarchy ----------
HierarchyResult resolveWorld(const std::vector<GeometryPart>& parts) {
    HierarchyResult res;
    std::unordered_map<std::string, std::size_t> idx;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (!idx.emplace(parts[i].id, i).second) res.errors.push_back("duplicate part id: " + parts[i].id);
    }
    res.world.assign(parts.size(), Mat4::identity());
    std::vector<int> state(parts.size(), 0); // 0 todo 1 visiting 2 done
    std::function<bool(std::size_t)> solve = [&](std::size_t i) -> bool {
        if (state[i] == 2) return true;
        if (state[i] == 1) { res.errors.push_back("hierarchy cycle at " + parts[i].id); return false; }
        state[i] = 1;
        Mat4 local = localMatrix(parts[i].transform, parts[i].pivot);
        if (parts[i].parentId.empty()) {
            res.world[i] = local;
        } else {
            auto it = idx.find(parts[i].parentId);
            if (it == idx.end()) {
                res.errors.push_back("part " + parts[i].id + " parent missing: " + parts[i].parentId);
                state[i] = 2; return false;
            }
            if (!solve(it->second)) { state[i] = 2; return false; }
            res.world[i] = res.world[it->second] * local;
        }
        state[i] = 2;
        return true;
    };
    bool ok = res.errors.empty();
    for (std::size_t i = 0; i < parts.size(); ++i) ok = solve(i) && ok;
    res.ok = ok && res.errors.empty();
    return res;
}
std::optional<Mat4> worldMatrix(const std::vector<GeometryPart>& parts, const std::string& id) {
    auto r = resolveWorld(parts);
    if (!r.ok) return std::nullopt;
    for (std::size_t i = 0; i < parts.size(); ++i) if (parts[i].id == id) return r.world[i];
    return std::nullopt;
}
Aabb worldBounds(const std::vector<GeometryPart>& parts) {
    Aabb out;
    auto r = resolveWorld(parts);
    if (!r.ok) return out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        // local primitive bounds around origin (GeometryPart::localBounds is
        // positioned; rebuild centred box from size/radius)
        GeometryPart centred = parts[i];
        centred.transform = Transform{};
        out.expand(transformAabb(r.world[i], centred.localBounds()));
    }
    return out;
}
std::vector<std::string> childrenOf(const std::vector<GeometryPart>& parts, const std::string& id) {
    std::vector<std::string> out;
    for (auto& p : parts) if (p.parentId == id) out.push_back(p.id);
    return out;
}
std::vector<std::string> subtreeIds(const std::vector<GeometryPart>& parts, const std::string& rootId) {
    std::vector<std::string> out, stack{rootId};
    std::set<std::string> seen;
    while (!stack.empty()) {
        std::string cur = stack.back(); stack.pop_back();
        if (!seen.insert(cur).second) continue;
        bool exists = false;
        for (auto& p : parts) if (p.id == cur) exists = true;
        if (!exists) continue;
        out.push_back(cur);
        for (auto& c : childrenOf(parts, cur)) stack.push_back(c);
    }
    return out;
}
int depthOf(const std::vector<GeometryPart>& parts, const std::string& id) {
    std::map<std::string, const GeometryPart*> byId;
    for (auto& p : parts) byId[p.id] = &p;
    int d = 0;
    std::set<std::string> seen;
    std::string cur = id;
    while (true) {
        auto it = byId.find(cur);
        if (it == byId.end()) return -1;
        if (!seen.insert(cur).second) return -1;
        if (it->second->parentId.empty()) return d;
        cur = it->second->parentId;
        ++d;
    }
}
bool reparentPreservingWorld(std::vector<GeometryPart>& parts, const std::string& id,
                             const std::string& newParentId, std::string* error) {
    auto fail = [&](const std::string& e) { if (error) *error = e; return false; };
    GeometryPart* part = nullptr;
    for (auto& p : parts) if (p.id == id) part = &p;
    if (!part) return fail("part missing: " + id);
    if (!newParentId.empty()) {
        auto sub = subtreeIds(parts, id);
        if (std::find(sub.begin(), sub.end(), newParentId) != sub.end())
            return fail("reparent would create cycle");
    }
    auto world = worldMatrix(parts, id);
    if (!world) return fail("hierarchy invalid");
    Mat4 parentWorld = Mat4::identity();
    if (!newParentId.empty()) {
        auto pw = worldMatrix(parts, newParentId);
        if (!pw) return fail("new parent missing: " + newParentId);
        parentWorld = *pw;
    }
    auto inv = parentWorld.inverse();
    if (!inv) return fail("parent transform singular");
    auto local = decompose(*inv * *world);
    if (!local) return fail("cannot decompose local transform");
    part->parentId = newParentId;
    part->transform = *local;
    part->pivot = {}; // baked into decomposed transform
    return true;
}

// ---------- gizmos ----------
Vec3 axisVector(Axis a) {
    switch (a) {
        case Axis::X: return {1, 0, 0};
        case Axis::Y: return {0, 1, 0};
        case Axis::Z: return {0, 0, 1};
        default: return {};
    }
}
double snapValue(double v, double step) {
    return step > 0 ? std::round(v / step) * step : v;
}
Vec3 snapVec(const Vec3& v, double step) {
    return {snapValue(v.x, step), snapValue(v.y, step), snapValue(v.z, step)};
}
double normalizeAngleDeg(double deg) {
    double d = std::fmod(deg + 180, 360);
    if (d <= 0) d += 360;
    return d - 180;
}
double snapAngleDeg(double deg, double stepDeg) {
    return normalizeAngleDeg(snapValue(deg, stepDeg));
}
Transform applyGizmo(const Transform& t, GizmoMode mode, Axis axis, const Vec3& delta,
                     double snapStep, double minScale) {
    Transform out = t;
    auto constrained = [&](Vec3 d) {
        switch (axis) {
            case Axis::X: return Vec3{d.x, 0, 0};
            case Axis::Y: return Vec3{0, d.y, 0};
            case Axis::Z: return Vec3{0, 0, d.z};
            case Axis::XY: return Vec3{d.x, d.y, 0};
            case Axis::XZ: return Vec3{d.x, 0, d.z};
            case Axis::YZ: return Vec3{0, d.y, d.z};
            case Axis::Uniform: return d;
        }
        return d;
    };
    if (mode == GizmoMode::Move) {
        out.position = snapVec(t.position + constrained(delta), snapStep);
    } else if (mode == GizmoMode::Rotate) {
        Vec3 r = t.rotationDeg;
        double ang = snapStep > 0 ? snapValue(delta.x, snapStep) : delta.x;
        if (axis == Axis::X) r.x += ang;
        else if (axis == Axis::Y) r.y += ang;
        else if (axis == Axis::Z) r.z += ang;
        out.rotationDeg = {normalizeAngleDeg(r.x), normalizeAngleDeg(r.y), normalizeAngleDeg(r.z)};
    } else { // Scale: delta.x multiplicative
        double f = snapStep > 0 ? snapValue(delta.x, snapStep) : delta.x;
        if (f <= 0) f = minScale; // never flip through zero via gizmo
        Vec3 s = t.scale;
        auto apply = [&](double v) {
            double nv = v * f;
            double sign = v < 0 ? -1 : 1;
            return sign * clampd(std::abs(nv), minScale, 100);
        };
        switch (axis) {
            case Axis::X: s.x = apply(s.x); break;
            case Axis::Y: s.y = apply(s.y); break;
            case Axis::Z: s.z = apply(s.z); break;
            case Axis::XY: s.x = apply(s.x); s.y = apply(s.y); break;
            case Axis::XZ: s.x = apply(s.x); s.z = apply(s.z); break;
            case Axis::YZ: s.y = apply(s.y); s.z = apply(s.z); break;
            case Axis::Uniform: s = {apply(s.x), apply(s.y), apply(s.z)}; break;
        }
        out.scale = s;
    }
    return out;
}
Vec3 selectionCentroid(const std::vector<GeometryPart>& parts,
                       const std::vector<std::string>& ids) {
    Vec3 sum{}; int n = 0;
    auto r = resolveWorld(parts);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (std::find(ids.begin(), ids.end(), parts[i].id) == ids.end()) continue;
        sum = sum + (r.ok ? r.world[i].point({}) : parts[i].transform.position);
        ++n;
    }
    return n ? sum * (1.0 / n) : Vec3{};
}
std::vector<GeometryPart> mirrorSubtree(const std::vector<GeometryPart>& parts,
                                        const std::string& rootId, Axis planeAxis,
                                        double offset, const std::string& suffix) {
    auto ids = subtreeIds(parts, rootId);
    std::set<std::string> in(ids.begin(), ids.end());
    std::vector<GeometryPart> out;
    for (auto& p : parts) {
        if (!in.count(p.id)) continue;
        GeometryPart c = p;
        c.id = p.id + suffix;
        c.parentId = in.count(p.parentId) ? p.parentId + suffix : p.parentId;
        // Root of the copy reflects in world-ish local coords of its parent;
        // children keep local offsets except mirror-axis position/scale flip
        // on the root only (children inherit through hierarchy).
        if (p.id == rootId) {
            if (planeAxis == Axis::X) { c.transform.position.x = 2 * offset - p.transform.position.x; c.transform.scale.x = -p.transform.scale.x; }
            if (planeAxis == Axis::Y) { c.transform.position.y = 2 * offset - p.transform.position.y; c.transform.scale.y = -p.transform.scale.y; }
            if (planeAxis == Axis::Z) { c.transform.position.z = 2 * offset - p.transform.position.z; c.transform.scale.z = -p.transform.scale.z; }
        }
        out.push_back(c);
    }
    return out;
}
void alignParts(std::vector<GeometryPart>& parts, const std::vector<std::string>& ids,
                Axis axis, AlignMode mode) {
    auto get = [&](const Vec3& v) { return axis == Axis::X ? v.x : axis == Axis::Y ? v.y : v.z; };
    auto set = [&](Vec3& v, double val) {
        if (axis == Axis::X) v.x = val; else if (axis == Axis::Y) v.y = val; else v.z = val;
    };
    bool first = true; double target = 0, sum = 0; int n = 0;
    for (auto& p : parts) {
        if (std::find(ids.begin(), ids.end(), p.id) == ids.end()) continue;
        double v = get(p.transform.position);
        sum += v; ++n;
        if (first) { target = v; first = false; }
        else target = mode == AlignMode::Min ? std::min(target, v) : std::max(target, v);
    }
    if (!n) return;
    if (mode == AlignMode::Center) target = sum / n;
    for (auto& p : parts)
        if (std::find(ids.begin(), ids.end(), p.id) != ids.end())
            set(p.transform.position, target);
}
double restOnFloor(std::vector<GeometryPart>& parts, double floorY) {
    Aabb b = worldBounds(parts);
    if (!b.valid) return 0;
    double shift = floorY - b.min.y;
    for (auto& p : parts) if (p.parentId.empty()) p.transform.position.y += shift;
    return shift;
}

} // namespace lumen::fstudio
