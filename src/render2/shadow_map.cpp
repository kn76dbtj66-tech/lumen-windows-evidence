// LUMEN render2 — CPU shadow maps (see header).
#include "lumen/render2/shadow_map.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace lumen::render2 {
namespace {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
void basisFromForward(Vec3 forward, Vec3& right, Vec3& up) {
    Vec3 helper = std::abs(forward.y) < 0.95 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    right = cross(forward, helper).normalized();
    if (right.length() < 1e-9) right = {1, 0, 0};
    up = cross(right, forward).normalized();
}
double edge(Vec3 a, Vec3 b, double x, double y) {
    return (x - a.x) * (b.y - a.y) - (y - a.y) * (b.x - a.x);
}
} // namespace

void appendTriangles(std::vector<Triangle>& dst, const std::vector<Triangle>& src) {
    dst.insert(dst.end(), src.begin(), src.end());
}

std::vector<Triangle> boxTriangles(Vec3 center, Vec3 size, double rotYDeg,
                                   double opacity) {
    double hx = size.x / 2, hy = size.y / 2, hz = size.z / 2;
    Vec3 c[8] = {{-hx,-hy,-hz},{hx,-hy,-hz},{hx,hy,-hz},{-hx,hy,-hz},
                 {-hx,-hy,hz},{hx,-hy,hz},{hx,hy,hz},{-hx,hy,hz}};
    double cs = std::cos(deg2rad(rotYDeg)), sn = std::sin(deg2rad(rotYDeg));
    for (auto& p : c) {
        Vec3 r{p.x * cs + p.z * sn, p.y, -p.x * sn + p.z * cs};
        p = center + r;
    }
    static const int faces[6][4] = {{0,1,2,3},{5,4,7,6},{4,0,3,7},
                                    {1,5,6,2},{3,2,6,7},{4,5,1,0}};
    std::vector<Triangle> out;
    for (auto& f : faces) {
        out.push_back({c[f[0]], c[f[1]], c[f[2]], opacity});
        out.push_back({c[f[0]], c[f[2]], c[f[3]], opacity});
    }
    return out;
}

std::vector<Triangle> quadTriangles(Vec3 center, Vec3 uAxis, Vec3 vAxis,
                                    double widthM, double heightM, double opacity) {
    Vec3 u = uAxis.normalized() * (widthM / 2);
    Vec3 v = vAxis.normalized() * (heightM / 2);
    Vec3 p00 = center - u - v, p10 = center + u - v;
    Vec3 p11 = center + u + v, p01 = center - u + v;
    return {{p00, p10, p11, opacity}, {p00, p11, p01, opacity}};
}

std::vector<Triangle> cylinderTriangles(Vec3 baseCenter, double radiusM,
                                        double heightM, int segments,
                                        double opacity) {
    segments = std::max(3, segments);
    std::vector<Triangle> out;
    for (int i = 0; i < segments; ++i) {
        double a0 = 2 * modules::kPi * i / segments;
        double a1 = 2 * modules::kPi * (i + 1) / segments;
        Vec3 b0 = baseCenter + Vec3{std::cos(a0) * radiusM, 0, std::sin(a0) * radiusM};
        Vec3 b1 = baseCenter + Vec3{std::cos(a1) * radiusM, 0, std::sin(a1) * radiusM};
        Vec3 t0 = b0 + Vec3{0, heightM, 0}, t1 = b1 + Vec3{0, heightM, 0};
        out.push_back({b0, b1, t1, opacity});
        out.push_back({b0, t1, t0, opacity});
        Vec3 topC = baseCenter + Vec3{0, heightM, 0};
        out.push_back({topC, t0, t1, opacity});
    }
    return out;
}

float ShadowMap::depthAt(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= size || y >= size)
        return (float)cam.farM;
    return depth[(size_t)y * size + x];
}
double ShadowMap::coverageFraction() const {
    if (!valid()) return 0;
    size_t covered = 0;
    for (float d : depth) if (d < (float)cam.farM - 1e-6f) ++covered;
    return double(covered) / depth.size();
}
double ShadowMap::texelWorldSizeAt(double distM) const {
    if (size <= 0) return 0;
    if (cam.projection == ShadowProjection::Orthographic)
        return 2 * cam.orthoHalfExtentM / size;
    return 2 * std::max(0.0, distM) *
           std::tan(deg2rad(cam.fovDeg * 0.5)) / size;
}

ShadowMap buildShadowMap(const ShadowCamera& cam,
                         const std::vector<Triangle>& casters, int size,
                         bool variance) {
    ShadowMap map;
    map.size = std::clamp(size, 8, 4096);
    map.cam = cam;
    map.variance = variance;
    map.forward = cam.direction.normalized();
    if (map.forward.length() < 1e-9) map.forward = {0, -1, 0};
    basisFromForward(map.forward, map.right, map.up);
    size_t n = (size_t)map.size * map.size;
    map.depth.assign(n, (float)cam.farM);
    map.opacity.assign(n, 0.0f);
    if (variance) map.depth2.assign(n, (float)(cam.farM * cam.farM));
    map.trianglesSubmitted = (int)casters.size();
    double tanHalf = std::tan(deg2rad(clampd(cam.fovDeg, 1, 179) * 0.5));
    bool persp = cam.projection == ShadowProjection::Perspective;

    auto project = [&](Vec3 p, double& sx, double& sy, double& z) {
        Vec3 rel = p - cam.position;
        double x = rel.dot(map.right), y = rel.dot(map.up);
        z = rel.dot(map.forward);
        double ndcX, ndcY;
        if (persp) {
            double denom = std::max(1e-9, z * tanHalf);
            ndcX = x / denom; ndcY = y / denom;
        } else {
            ndcX = x / std::max(1e-9, cam.orthoHalfExtentM);
            ndcY = y / std::max(1e-9, cam.orthoHalfExtentM);
        }
        sx = (ndcX * 0.5 + 0.5) * map.size;
        sy = (0.5 - ndcY * 0.5) * map.size;
    };

    for (const Triangle& tri : casters) {
        double sx[3], sy[3], z[3];
        Vec3 pts[3] = {tri.a, tri.b, tri.c};
        bool behind = false;
        for (int i = 0; i < 3; ++i) {
            project(pts[i], sx[i], sy[i], z[i]);
            if (z[i] < cam.nearM) behind = true;
        }
        if (behind) { ++map.trianglesClipped; continue; }
        double area = edge({sx[0], sy[0], 0}, {sx[1], sy[1], 0}, sx[2], sy[2]);
        if (std::abs(area) < 1e-9) { ++map.trianglesClipped; continue; }
        int x0 = std::max(0, (int)std::floor(std::min({sx[0], sx[1], sx[2]})));
        int x1 = std::min(map.size - 1, (int)std::ceil(std::max({sx[0], sx[1], sx[2]})));
        int y0 = std::max(0, (int)std::floor(std::min({sy[0], sy[1], sy[2]})));
        int y1 = std::min(map.size - 1, (int)std::ceil(std::max({sy[0], sy[1], sy[2]})));
        if (x1 < x0 || y1 < y0) { ++map.trianglesClipped; continue; }
        ++map.trianglesRasterized;
        double op = clamp01(tri.opacity);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                double px = x + 0.5, py = y + 0.5;
                double w0 = edge({sx[1], sy[1], 0}, {sx[2], sy[2], 0}, px, py) / area;
                double w1 = edge({sx[2], sy[2], 0}, {sx[0], sy[0], 0}, px, py) / area;
                double w2 = 1.0 - w0 - w1;
                if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9) continue;
                double depth;
                if (persp) {
                    double inv = w0 / z[0] + w1 / z[1] + w2 / z[2];
                    depth = inv > 1e-12 ? 1.0 / inv : cam.farM;
                } else depth = w0 * z[0] + w1 * z[1] + w2 * z[2];
                if (depth < cam.nearM || depth > cam.farM) continue;
                size_t idx = (size_t)y * map.size + x;
                if (depth < map.depth[idx]) {
                    map.depth[idx] = (float)depth;
                    map.opacity[idx] = (float)op;
                    if (variance) map.depth2[idx] = (float)(depth * depth);
                }
            }
    }
    return map;
}

ShadowProjectionResult projectToShadowMap(const ShadowMap& map, Vec3 point) {
    ShadowProjectionResult r;
    if (!map.valid()) return r;
    Vec3 rel = point - map.cam.position;
    double x = rel.dot(map.right), y = rel.dot(map.up);
    r.depthM = rel.dot(map.forward);
    if (map.cam.projection == ShadowProjection::Perspective) {
        if (r.depthM < map.cam.nearM) return r;
        double denom = r.depthM *
            std::tan(deg2rad(clampd(map.cam.fovDeg, 1, 179) * 0.5));
        r.u = x / denom * 0.5 + 0.5;
        r.v = 0.5 - y / denom * 0.5;
    } else {
        r.u = x / map.cam.orthoHalfExtentM * 0.5 + 0.5;
        r.v = 0.5 - y / map.cam.orthoHalfExtentM * 0.5;
    }
    r.inside = r.u >= 0 && r.u <= 1 && r.v >= 0 && r.v <= 1 &&
               r.depthM >= map.cam.nearM && r.depthM <= map.cam.farM;
    return r;
}

namespace {
double biasFor(const ShadowMap& map, Vec3 normal, const ShadowSampleParams& p) {
    Vec3 n = normal.normalized();
    double nDotL = n.length() < 1e-9 ? 1.0
        : clamp01(n.dot(map.forward * -1.0));
    return p.biasM + p.slopeBias * (1.0 - nDotL);
}
} // namespace

double sampleVisibility(const ShadowMap& map, Vec3 point, Vec3 normal,
                        const ShadowSampleParams& p) {
    auto pr = projectToShadowMap(map, point);
    if (!pr.inside) return 1.0;
    double bias = biasFor(map, normal, p);
    int cx = std::clamp((int)(pr.u * map.size), 0, map.size - 1);
    int cy = std::clamp((int)(pr.v * map.size), 0, map.size - 1);
    int radius = std::clamp(p.pcfRadiusTexels, 0, 8);
    double lit = 0, total = 0;
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx) {
            int x = std::clamp(cx + dx, 0, map.size - 1);
            int y = std::clamp(cy + dy, 0, map.size - 1);
            size_t idx = (size_t)y * map.size + x;
            double occluderDepth = map.depth[idx];
            double vis = 1.0;
            if (pr.depthM - bias > occluderDepth)
                vis = 1.0 - clamp01(map.opacity[idx]);
            lit += vis; total += 1;
        }
    return total > 0 ? clamp01(lit / total) : 1.0;
}

double sampleVisibilityPcss(const ShadowMap& map, Vec3 point, Vec3 normal,
                            double lightRadiusM, const ShadowSampleParams& p) {
    auto pr = projectToShadowMap(map, point);
    if (!pr.inside) return 1.0;
    double bias = biasFor(map, normal, p);
    int cx = std::clamp((int)(pr.u * map.size), 0, map.size - 1);
    int cy = std::clamp((int)(pr.v * map.size), 0, map.size - 1);
    // Blocker search in a fixed window.
    const int search = 4;
    double blockerSum = 0; int blockers = 0;
    for (int dy = -search; dy <= search; ++dy)
        for (int dx = -search; dx <= search; ++dx) {
            int x = std::clamp(cx + dx, 0, map.size - 1);
            int y = std::clamp(cy + dy, 0, map.size - 1);
            double d = map.depth[(size_t)y * map.size + x];
            if (pr.depthM - bias > d && d < map.cam.farM) {
                blockerSum += d; ++blockers;
            }
        }
    if (blockers == 0) return 1.0;
    double avgBlocker = blockerSum / blockers;
    double penumbraM = std::max(0.0, lightRadiusM) *
        std::max(0.0, pr.depthM - avgBlocker) / std::max(0.1, avgBlocker);
    double texel = std::max(1e-6, map.texelWorldSizeAt(pr.depthM));
    int radius = std::clamp((int)std::lround(penumbraM / texel), 0, 8);
    ShadowSampleParams q = p;
    q.pcfRadiusTexels = std::max(p.pcfRadiusTexels, radius);
    return sampleVisibility(map, point, normal, q);
}

double sampleVisibilityVsm(const ShadowMap& map, Vec3 point, Vec3 normal,
                           double minVariance, const ShadowSampleParams& p) {
    if (!map.variance || map.depth2.empty())
        return sampleVisibility(map, point, normal, p);
    auto pr = projectToShadowMap(map, point);
    if (!pr.inside) return 1.0;
    int cx = std::clamp((int)(pr.u * map.size), 0, map.size - 1);
    int cy = std::clamp((int)(pr.v * map.size), 0, map.size - 1);
    int radius = std::max(1, p.pcfRadiusTexels);
    double mean = 0, mean2 = 0, count = 0;
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx) {
            int x = std::clamp(cx + dx, 0, map.size - 1);
            int y = std::clamp(cy + dy, 0, map.size - 1);
            size_t idx = (size_t)y * map.size + x;
            mean += map.depth[idx]; mean2 += map.depth2[idx]; ++count;
        }
    mean /= count; mean2 /= count;
    double t = pr.depthM - biasFor(map, normal, p);
    if (t <= mean) return 1.0;
    double variance = std::max(minVariance, mean2 - mean * mean);
    double d = t - mean;
    return clamp01(variance / (variance + d * d));
}

std::optional<ShadowMap> mergeShadowMaps(const ShadowMap& base,
                                         const ShadowMap& overlay) {
    if (!base.valid() || !overlay.valid() || base.size != overlay.size)
        return std::nullopt;
    if ((base.cam.position - overlay.cam.position).length() > 1e-9 ||
        (base.forward - overlay.forward).length() > 1e-9)
        return std::nullopt;
    ShadowMap out = base;
    for (size_t i = 0; i < out.depth.size(); ++i)
        if (overlay.depth[i] < out.depth[i]) {
            out.depth[i] = overlay.depth[i];
            out.opacity[i] = overlay.opacity[i];
            if (!out.depth2.empty() && !overlay.depth2.empty())
                out.depth2[i] = overlay.depth2[i];
        }
    out.trianglesRasterized += overlay.trianglesRasterized;
    return out;
}

bool CubeShadow::valid() const {
    for (auto& f : faces) if (!f.valid()) return false;
    return true;
}
CubeShadow buildCubeShadow(Vec3 position, const std::vector<Triangle>& casters,
                           int faceSize, double farM) {
    CubeShadow cube;
    cube.position = position; cube.farM = farM;
    const Vec3 dirs[6] = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for (int i = 0; i < 6; ++i) {
        ShadowCamera cam;
        cam.position = position; cam.direction = dirs[i];
        cam.fovDeg = 90; cam.nearM = 0.05; cam.farM = farM;
        cube.faces[i] = buildShadowMap(cam, casters, faceSize);
    }
    return cube;
}
double sampleCubeVisibility(const CubeShadow& cube, Vec3 point, Vec3 normal,
                            const ShadowSampleParams& p) {
    if (!cube.valid()) return 1.0;
    Vec3 rel = point - cube.position;
    double ax = std::abs(rel.x), ay = std::abs(rel.y), az = std::abs(rel.z);
    int face = 0;
    if (ax >= ay && ax >= az) face = rel.x >= 0 ? 0 : 1;
    else if (ay >= az) face = rel.y >= 0 ? 2 : 3;
    else face = rel.z >= 0 ? 4 : 5;
    return sampleVisibility(cube.faces[face], point, normal, p);
}

CascadeSet buildCascades(Vec3 lightDirection, Vec3 center,
                         const std::vector<double>& orthoHalfExtentsM,
                         const std::vector<Triangle>& casters, int size) {
    CascadeSet set;
    set.lightDirection = lightDirection.normalized();
    if (set.lightDirection.length() < 1e-9) set.lightDirection = {0, -1, 0};
    for (double extent : orthoHalfExtentsM) {
        ShadowCamera cam;
        cam.projection = ShadowProjection::Orthographic;
        cam.direction = set.lightDirection;
        cam.position = center - set.lightDirection * (extent * 2 + 10);
        cam.orthoHalfExtentM = std::max(0.5, extent);
        cam.nearM = 0.1;
        cam.farM = extent * 4 + 20;
        set.maps.push_back(buildShadowMap(cam, casters, size));
        set.splitDistancesM.push_back(extent * 2.5);
    }
    return set;
}
double sampleCascadeVisibility(const CascadeSet& set, Vec3 point, Vec3 normal,
                               double viewDistanceM,
                               const ShadowSampleParams& p) {
    if (set.maps.empty()) return 1.0;
    size_t idx = set.maps.size() - 1;
    for (size_t i = 0; i < set.splitDistancesM.size(); ++i)
        if (viewDistanceM <= set.splitDistancesM[i]) { idx = i; break; }
    return sampleVisibility(set.maps[idx], point, normal, p);
}

} // namespace lumen::render2
