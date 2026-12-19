// LUMEN render2 — CPU beam volumetrics approximation (see header).
#include "lumen/render2/volumetric.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace lumen::render2 {
namespace {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double smoothstep(double e0, double e1, double x) {
    double t = clamp01((x - e0) / std::max(1e-12, e1 - e0));
    return t * t * (3 - 2 * t);
}
std::uint32_t hash3(int x, int y, int z, std::uint32_t seed) {
    std::uint32_t h = seed * 2654435761u;
    h ^= (std::uint32_t)(x * 374761393); h = (h << 13) | (h >> 19);
    h ^= (std::uint32_t)(y * 668265263); h = (h << 11) | (h >> 21);
    h ^= (std::uint32_t)(z * 2246822519u);
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
    return h;
}
double lattice(int x, int y, int z, std::uint32_t seed) {
    return (hash3(x, y, z, seed) & 0xFFFFFFu) / double(0x1000000u);
}
} // namespace

double valueNoise3(Vec3 p, std::uint32_t seed) {
    int xi = (int)std::floor(p.x), yi = (int)std::floor(p.y), zi = (int)std::floor(p.z);
    double fx = p.x - xi, fy = p.y - yi, fz = p.z - zi;
    auto fade = [](double t) { return t * t * (3 - 2 * t); };
    double u = fade(fx), v = fade(fy), w = fade(fz);
    auto L = [&](int dx, int dy, int dz) { return lattice(xi + dx, yi + dy, zi + dz, seed); };
    double x00 = L(0,0,0) + u * (L(1,0,0) - L(0,0,0));
    double x10 = L(0,1,0) + u * (L(1,1,0) - L(0,1,0));
    double x01 = L(0,0,1) + u * (L(1,0,1) - L(0,0,1));
    double x11 = L(0,1,1) + u * (L(1,1,1) - L(0,1,1));
    double y0 = x00 + v * (x10 - x00), y1 = x01 + v * (x11 - x01);
    return clamp01(y0 + w * (y1 - y0));
}

double beamRadiusAt(const BeamCone& b, double axialDistM) {
    double d = std::max(0.0, axialDistM);
    return b.startRadiusM + d * std::tan(deg2rad(std::max(0.0, b.fieldHalfAngleDeg)));
}
double beamCoreRadiusAt(const BeamCone& b, double axialDistM) {
    double d = std::max(0.0, axialDistM);
    return b.startRadiusM + d * std::tan(deg2rad(std::max(0.0, b.beamHalfAngleDeg)));
}

double beamShapeAt(const BeamCone& b, Vec3 point, double timeSec) {
    Vec3 axis = b.direction.normalized();
    if (axis.length() < 1e-9 || b.lengthM <= 0) return 0;
    Vec3 rel = point - b.apex;
    double axial = rel.dot(axis);
    if (axial < 0 || axial > b.lengthM) return 0;
    Vec3 radialVec = rel - axis * axial;
    double radial = radialVec.length();
    double rField = beamRadiusAt(b, axial);
    double rCore = std::min(beamCoreRadiusAt(b, axial), rField);
    if (radial >= rField) return 0;
    double radialShape = radial <= rCore
        ? 1.0
        : 1.0 - smoothstep(rCore, rField, radial);
    // Axial: soft inverse-square-ish near the lens plus end taper so the
    // cone does not pop at its truncation plane.
    double t = axial / b.lengthM;
    double taper = std::pow(std::max(0.0, 1.0 - t), std::max(0.0, b.axialFalloff) * 0.35);
    double invSq = 1.0 / (1.0 + 0.015 * axial * axial);
    double shape = radialShape * (0.25 + 0.75 * taper) * (0.35 + 0.65 * invSq);
    // Normalize so on-axis at the lens is ~1.
    shape /= 1.0;
    double noiseAmt = clamp01(b.noiseAmount);
    if (noiseAmt > 0) {
        Vec3 np = point * std::max(0.001, b.noiseScale);
        np.y += timeSec * 0.05; // slow haze drift
        double n = valueNoise3(np, b.seed);
        shape *= (1.0 - noiseAmt) + noiseAmt * (0.35 + 1.3 * n);
    }
    return clamp01(shape);
}
double beamDensityAt(const BeamCone& b, Vec3 point, double timeSec) {
    return beamShapeAt(b, point, timeSec) * std::max(0.0, b.intensity);
}

RayConeHit rayConeIntersect(Vec3 origin, Vec3 dir, const BeamCone& b) {
    RayConeHit out;
    Vec3 axis = b.direction.normalized();
    double dirLen = dir.length();
    if (axis.length() < 1e-9 || dirLen < 1e-12 || b.lengthM <= 0) return out;
    Vec3 d = dir * (1.0 / dirLen);
    // Shift the mathematical apex back so the cone surface matches
    // beamRadiusAt (which includes the lens start radius).
    double tanField = std::tan(deg2rad(clampd(b.fieldHalfAngleDeg, 0.1, 89.0)));
    Vec3 effApex = b.apex - axis * (std::max(0.0, b.startRadiusM) / tanField);
    Vec3 rel0 = origin - effApex;
    double cosT = std::cos(deg2rad(clampd(b.fieldHalfAngleDeg, 0.0, 89.0)));
    double cos2 = cosT * cosT;
    // f(t) = axial(t)^2 - cos^2 |rel(t)|^2 >= 0  <=> inside infinite cone.
    double da = d.dot(axis), ra = rel0.dot(axis);
    double A = da * da - cos2;
    double B = 2.0 * (da * ra - cos2 * d.dot(rel0));
    double C = ra * ra - cos2 * rel0.dot(rel0);
    double lo = 0.0, hi = 1e30;
    if (std::abs(A) < 1e-12) {
        if (std::abs(B) < 1e-12) { if (C < 0) return out; }
        else {
            double t = -C / B;
            if (B > 0) lo = std::max(lo, t); else hi = std::min(hi, t);
        }
    } else {
        double disc = B * B - 4 * A * C;
        if (disc < 0) return out;
        double sq = std::sqrt(disc);
        double t1 = (-B - sq) / (2 * A), t2 = (-B + sq) / (2 * A);
        if (t1 > t2) std::swap(t1, t2);
        if (A > 0) { // f>=0 outside [t1,t2]: two lobes; keep the forward one
            // handled by axial>=0 clip below: try [t2,inf), else [0,t1]
            if (t2 > 0 && ra + da * t2 >= -1e-9) lo = std::max(lo, t2);
            else hi = std::min(hi, t1);
        } else { lo = std::max(lo, t1); hi = std::min(hi, t2); }
    }
    // Clip by axial range [0, length] from the real apex (ra is measured
    // from the shifted mathematical apex).
    double axialOffset = std::max(0.0, b.startRadiusM) / tanField;
    if (std::abs(da) < 1e-12) {
        if (ra < axialOffset || ra > axialOffset + b.lengthM) return out;
    } else {
        double tA = (axialOffset - ra) / da;
        double tB = (axialOffset + b.lengthM - ra) / da;
        if (tA > tB) std::swap(tA, tB);
        lo = std::max(lo, tA); hi = std::min(hi, tB);
    }
    if (hi <= lo || hi <= 0) {
        // Tangent / starting exactly on the boundary still counts as a touch
        // only if it has positive length; otherwise no hit.
        return out;
    }
    out.hit = true;
    out.tEnter = lo; out.tExit = hi;
    out.startsInside = lo <= 1e-9 && beamShapeAt(b, origin) > 0;
    return out;
}

VolumetricResult integrateBeams(Vec3 origin, Vec3 dir, double maxDistM,
                                const std::vector<BeamCone>& beams,
                                const VolumetricParams& p,
                                const std::vector<stage2::Occluder>& occluders) {
    VolumetricResult r;
    Vec3 d = dir.normalized();
    if (d.length() < 1e-9 || maxDistM <= 0 || beams.empty()) return r;
    struct Span { double lo, hi; size_t idx; };
    std::vector<Span> spans;
    double spanLo = 1e30, spanHi = 0;
    for (size_t i = 0; i < beams.size(); ++i) {
        if (beams[i].intensity <= 0) continue;
        auto hit = rayConeIntersect(origin, d, beams[i]);
        if (!hit.hit) continue;
        double lo = std::max(0.0, hit.tEnter), hi = std::min(maxDistM, hit.tExit);
        if (hi <= lo) continue;
        spans.push_back({lo, hi, i});
        spanLo = std::min(spanLo, lo); spanHi = std::max(spanHi, hi);
    }
    r.beamsHit = (int)spans.size();
    if (spans.empty()) return r;
    int steps = std::max(1, p.maxSteps);
    double ds = (spanHi - spanLo) / steps;
    double jitter = 0.5;
    if (p.useJitter) {
        std::uint32_t h = hash3((int)std::lround(origin.x * 100),
                                (int)std::lround(d.y * 1000), (int)p.jitterSeed,
                                p.jitterSeed);
        jitter = (h & 0xFFFFu) / 65536.0;
    }
    stage2::HazeParams haze;
    haze.density01 = clamp01(p.hazeDensity01);
    haze.anisotropyG = clampd(p.anisotropyG, -0.9, 0.9);
    double sigmaHaze = stage2::hazeSigma(haze) * 0.25; // ambient part only
    double T = 1.0;
    ColorRgb inscatter{};
    for (int s = 0; s < steps; ++s) {
        double t = spanLo + (s + jitter) * ds;
        Vec3 pos = origin + d * t;
        double mu = sigmaHaze;
        ColorRgb source{};
        for (const auto& sp : spans) {
            if (t < sp.lo || t > sp.hi) continue;
            const BeamCone& b = beams[sp.idx];
            double shape = beamShapeAt(b, pos, p.timeSec);
            if (shape <= 0) continue;
            double muI = std::max(0.0, p.sigma) * shape;
            mu += muI;
            Vec3 beamDir = b.direction.normalized();
            double cosTheta = clampd(beamDir.dot(d * -1.0), -1, 1);
            double phase = stage2::phaseHG(cosTheta, haze.anisotropyG);
            // phaseHG is normalized around ~1/(4pi)-ish scale in stage2;
            // rescale so an isotropic beam contributes order-unity.
            double radiance = std::max(0.0, b.intensity) * phase * 4.0 * modules::kPi;
            if (p.shadowed && !occluders.empty())
                radiance *= stage2::shadowTransmittance(b.apex, pos, occluders);
            source = source + b.color * (muI * radiance);
        }
        inscatter = inscatter + source * (T * ds);
        double stepTau = mu * ds;
        r.opticalDepth += stepTau;
        T *= std::exp(-stepTau);
        r.stepsUsed = s + 1;
        if (T < p.earlyTransmittance) { r.earlyTerminated = true; break; }
    }
    r.inscatter = inscatter;
    r.transmittance = T;
    return r;
}

double beamImportance(const BeamCone& b, Vec3 cameraPos) {
    Vec3 mid = b.apex + b.direction.normalized() * (b.lengthM * 0.5);
    double dist = std::max(0.5, (mid - cameraPos).length());
    double radius = beamRadiusAt(b, b.lengthM * 0.5);
    double solidAngleApprox = (radius * radius) / (dist * dist);
    return std::max(0.0, b.intensity) * solidAngleApprox;
}
std::vector<size_t> selectTopBeams(const std::vector<BeamCone>& beams,
                                   Vec3 cameraPos, size_t maxCount) {
    std::vector<size_t> idx(beams.size());
    std::iota(idx.begin(), idx.end(), size_t{0});
    std::sort(idx.begin(), idx.end(), [&](size_t a, size_t c) {
        return beamImportance(beams[a], cameraPos) >
               beamImportance(beams[c], cameraPos);
    });
    if (idx.size() > maxCount) idx.resize(maxCount);
    return idx;
}

double viewFadeFactor(const BeamCone& b, Vec3 surfacePoint, Vec3 cameraPos) {
    Vec3 axis = b.direction.normalized();
    Vec3 rel = surfacePoint - b.apex;
    double axial = rel.dot(axis);
    Vec3 radial = rel - axis * axial;
    if (radial.length() < 1e-9) return 0.25;
    Vec3 normal = radial.normalized();
    Vec3 view = (cameraPos - surfacePoint).normalized();
    double ndv = std::abs(normal.dot(view));
    // Silhouette (ndv->0) is where the additive cone path is longest.
    return clamp01(0.15 + 0.85 * std::pow(1.0 - ndv, 1.5));
}

BeamMesh buildBeamMesh(const BeamCone& b, int segments, int rings,
                       Vec3 cameraPos) {
    BeamMesh mesh;
    segments = std::max(3, segments); rings = std::max(2, rings);
    mesh.segments = segments; mesh.rings = rings;
    Vec3 axis = b.direction.normalized();
    if (axis.length() < 1e-9) axis = {0, -1, 0};
    Vec3 helper = std::abs(axis.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
    Vec3 u = cross(axis, helper).normalized();
    Vec3 v = cross(axis, u).normalized();
    for (int ring = 0; ring < rings; ++ring) {
        double t = rings == 1 ? 0 : double(ring) / (rings - 1);
        double axial = t * b.lengthM;
        double radius = beamRadiusAt(b, axial);
        Vec3 centre = b.apex + axis * axial;
        double axialAlpha = std::pow(1.0 - t, 0.6 + 0.4 * std::max(0.0, b.axialFalloff));
        for (int s = 0; s < segments; ++s) {
            double ang = 2 * modules::kPi * s / segments;
            Vec3 pos = centre + (u * std::cos(ang) + v * std::sin(ang)) * radius;
            double alpha = clamp01(b.intensity) * axialAlpha *
                           viewFadeFactor(b, pos, cameraPos);
            mesh.vertices.push_back({pos, alpha, double(s) / segments, t});
        }
    }
    for (int ring = 0; ring + 1 < rings; ++ring)
        for (int s = 0; s < segments; ++s) {
            std::uint32_t a = ring * segments + s;
            std::uint32_t c = ring * segments + (s + 1) % segments;
            std::uint32_t e = a + segments, f = c + segments;
            mesh.indices.insert(mesh.indices.end(), {a, e, c, c, e, f});
        }
    return mesh;
}

std::vector<double> axialProfile(const BeamCone& b, int slices, double timeSec) {
    std::vector<double> out;
    slices = std::max(1, slices);
    Vec3 axis = b.direction.normalized();
    for (int i = 0; i < slices; ++i) {
        double t = (i + 0.5) / slices;
        out.push_back(beamDensityAt(b, b.apex + axis * (t * b.lengthM), timeSec));
    }
    return out;
}

BeamCone beamConeFromSource(const stage2::BeamSource& s, double lengthM) {
    BeamCone b;
    b.apex = s.position; b.direction = s.direction;
    b.beamHalfAngleDeg = std::max(0.1, s.beamAngleDeg * 0.5);
    b.fieldHalfAngleDeg = std::max(b.beamHalfAngleDeg, s.fieldAngleDeg * 0.5);
    b.lengthM = lengthM; b.intensity = s.intensity; b.color = s.color;
    return b;
}

} // namespace lumen::render2
