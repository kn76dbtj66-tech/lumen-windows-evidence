// LUMEN media16 — photometric stereo implementation.
#include "lumen/media16/photometric.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace lumen::media16 {
namespace {
constexpr double kPi = 3.141592653589793;
bool finite(double v) { return std::isfinite(v); }
std::uint8_t clampByte(double v) {
    return std::uint8_t(std::clamp(std::lround(v), 0L, 255L));
}
using Mat3 = std::array<std::array<double, 3>, 3>;
double det3(const Mat3& m) {
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
           m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}
std::optional<Mat3> inverse3(const Mat3& m) {
    double d = det3(m);
    if (std::abs(d) < 1e-12) return std::nullopt;
    Mat3 inv;
    inv[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) / d;
    inv[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / d;
    inv[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / d;
    inv[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) / d;
    inv[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / d;
    inv[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / d;
    inv[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) / d;
    inv[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / d;
    inv[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / d;
    return inv;
}
// Pseudo-inverse rows for a light subset: g = P * I.
struct Solver {
    std::vector<int> lights;                 // indices into the full set
    std::vector<std::array<double, 3>> pinv; // 3 x k, stored per light
    bool ok = false;
};
Solver makeSolver(const std::vector<LightDir>& lights,
                  const std::vector<int>& subset) {
    Solver s;
    s.lights = subset;
    Mat3 ltl{};
    for (int idx : subset) {
        Vec3d l = lights[std::size_t(idx)].normalized();
        std::array<double, 3> row{l.x, l.y, l.z};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) ltl[i][j] += row[i] * row[j];
    }
    auto inv = inverse3(ltl);
    if (!inv) return s;
    for (int idx : subset) {
        Vec3d l = lights[std::size_t(idx)].normalized();
        std::array<double, 3> col{};
        for (int i = 0; i < 3; ++i)
            col[i] = (*inv)[i][0] * l.x + (*inv)[i][1] * l.y + (*inv)[i][2] * l.z;
        s.pinv.push_back(col);
    }
    s.ok = true;
    return s;
}
}  // namespace

double Vec3d::length() const { return std::sqrt(x * x + y * y + z * z); }
Vec3d Vec3d::normalized() const {
    double l = length();
    if (l < 1e-12 || !finite(l)) return {0, 0, 1};
    return {x / l, y / l, z / l};
}

std::vector<LightDir> suggestLights(int count, double maxTiltDeg) {
    std::vector<LightDir> out;
    if (count < 1) return out;
    double maxTilt = std::clamp(maxTiltDeg, 5.0, 85.0) * kPi / 180.0;
    const double golden = kPi * (3.0 - std::sqrt(5.0));
    for (int i = 0; i < count; ++i) {
        double t = count == 1 ? 0.0 : double(i) / double(count - 1);
        double tilt = maxTilt * std::sqrt(t);  // denser near centre
        double az = golden * i;
        out.push_back({std::sin(tilt) * std::cos(az),
                       std::sin(tilt) * std::sin(az), std::cos(tilt)});
    }
    return out;
}
double lightCoverageScore(const std::vector<LightDir>& lights) {
    if (lights.size() < 3) return 0;
    Mat3 ltl{};
    for (auto l0 : lights) {
        Vec3d l = l0.normalized();
        std::array<double, 3> row{l.x, l.y, l.z};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) ltl[i][j] += row[i] * row[j];
    }
    double n = double(lights.size());
    // Isotropic reference: det = (n/3)^3. Hemisphere lights score lower.
    double iso = std::pow(n / 3.0, 3);
    return std::clamp(std::cbrt(std::abs(det3(ltl)) / iso), 0.0, 1.0);
}

std::optional<Vec3d> PhotometricResult::normalAt(int x, int y) const {
    if (!valid() || x < 0 || y < 0 || x >= width || y >= height)
        return std::nullopt;
    return normals[std::size_t(y * width + x)];
}

PhotometricResult estimatePhotometric(
    const std::vector<ledvideo::Frame>& images,
    const std::vector<LightDir>& lights, const PhotometricOptions& o) {
    PhotometricResult res;
    if (images.size() != lights.size() || images.size() < 3) {
        res.issues.push_back("need >=3 images with one light each");
        return res;
    }
    int w = images[0].width(), h = images[0].height();
    for (auto& im : images)
        if (!im.valid() || im.width() != w || im.height() != h) {
            res.issues.push_back("all images must share valid dimensions");
            return res;
        }
    for (auto l : lights)
        if (!finite(l.x) || !finite(l.y) || !finite(l.z) || l.length() < 1e-9) {
            res.issues.push_back("invalid light direction");
            return res;
        }
    std::vector<int> all(lights.size());
    for (std::size_t i = 0; i < all.size(); ++i) all[i] = int(i);
    std::vector<Solver> solvers;
    solvers.push_back(makeSolver(lights, all));
    if (!solvers[0].ok) {
        res.issues.push_back("lights are coplanar/degenerate");
        return res;
    }
    if (o.robust && lights.size() > 3)
        for (std::size_t drop = 0; drop < lights.size(); ++drop) {
            std::vector<int> subset;
            for (std::size_t i = 0; i < lights.size(); ++i)
                if (i != drop) subset.push_back(int(i));
            Solver s = makeSolver(lights, subset);
            if (s.ok) solvers.push_back(std::move(s));
        }

    res.width = w;
    res.height = h;
    res.lightsUsed = int(lights.size());
    res.albedo = ledvideo::Frame(w, h);
    res.normals.assign(std::size_t(w * h), {0, 0, 1});
    res.confidence.assign(std::size_t(w * h), 0);
    double residualSum = 0;

    for (std::size_t px = 0; px < std::size_t(w * h); ++px) {
        // Observed intensities per light/channel, 0..1.
        std::vector<std::array<double, 3>> obs(lights.size());
        for (std::size_t i = 0; i < lights.size(); ++i) {
            auto p = images[i].pixels()[px];
            obs[i] = {p.r / 255.0, p.g / 255.0, p.b / 255.0};
        }
        double bestResidual = 1e18;
        std::array<Vec3d, 3> bestG{Vec3d{0,0,0}, Vec3d{0,0,0}, Vec3d{0,0,0}};
        for (auto& solver : solvers) {
            std::array<Vec3d, 3> g{Vec3d{0,0,0}, Vec3d{0,0,0}, Vec3d{0,0,0}};
            for (std::size_t k = 0; k < solver.lights.size(); ++k) {
                auto& o3 = obs[std::size_t(solver.lights[k])];
                for (int c = 0; c < 3; ++c) {
                    g[c].x += solver.pinv[k][0] * o3[c];
                    g[c].y += solver.pinv[k][1] * o3[c];
                    g[c].z += solver.pinv[k][2] * o3[c];
                }
            }
            // Residual over the solver's lights (robust subsets judged on
            // the lights they kept, so one specular outlier can be dropped).
            double residual = 0;
            for (int idx : solver.lights) {
                Vec3d l = lights[std::size_t(idx)].normalized();
                for (int c = 0; c < 3; ++c)
                    residual += std::abs(obs[std::size_t(idx)][c] - g[c].dot(l));
            }
            residual /= double(solver.lights.size() * 3);
            if (residual < bestResidual) {
                bestResidual = residual;
                bestG = g;
            }
        }
        residualSum += bestResidual;
        // Direction: albedo-weighted average of per-channel g vectors.
        Vec3d dir{0, 0, 0};
        std::array<double, 3> albedo{};
        for (int c = 0; c < 3; ++c) {
            albedo[c] = bestG[c].length();
            dir.x += bestG[c].x;
            dir.y += bestG[c].y;
            dir.z += bestG[c].z;
        }
        double meanAlbedo = (albedo[0] + albedo[1] + albedo[2]) / 3.0;
        if (meanAlbedo < o.minAlbedo || dir.length() < 1e-9) {
            res.normals[px] = {0, 0, 1};
            res.confidence[px] = 0;
        } else {
            Vec3d n = dir.normalized();
            if (n.z < 0) n = {-n.x, -n.y, -n.z};  // face the camera
            res.normals[px] = n;
            // Recompute albedo along the shared normal for consistency.
            for (int c = 0; c < 3; ++c)
                albedo[c] = std::max(0.0, bestG[c].dot(n));
            res.confidence[px] =
                std::clamp(1.0 - bestResidual * 4.0, 0.0, 1.0) *
                std::clamp(meanAlbedo * 4.0, 0.0, 1.0);
        }
        res.albedo.pixels()[px] = {clampByte(albedo[0] * 255),
                                   clampByte(albedo[1] * 255),
                                   clampByte(albedo[2] * 255), 255};
    }
    res.residualMean = residualSum / double(w * h);
    res.ok = true;
    return res;
}

std::vector<std::string> RelightOptions::validate() const {
    std::vector<std::string> e;
    if (!finite(ambient) || ambient < 0 || ambient > 1)
        e.push_back("ambient 0..1");
    if (!finite(specular) || specular < 0 || specular > 1)
        e.push_back("specular 0..1");
    if (!finite(shininess) || shininess < 1 || shininess > 1024)
        e.push_back("shininess 1..1024");
    return e;
}
ledvideo::Frame relight(const PhotometricResult& est, LightDir light,
                        const RelightOptions& o) {
    if (!est.valid() || !o.validate().empty()) return {};
    Vec3d l = light.normalized();
    Vec3d view{0, 0, 1};
    Vec3d half = Vec3d{l.x + view.x, l.y + view.y, l.z + view.z}.normalized();
    ledvideo::Frame out(est.width, est.height);
    for (std::size_t i = 0; i < est.normals.size(); ++i) {
        Vec3d n = est.normals[i];
        double diff = std::max(0.0, n.dot(l));
        double spec = o.specular *
                      std::pow(std::max(0.0, n.dot(half)), o.shininess);
        auto alb = est.albedo.pixels()[i];
        auto shade = [&](std::uint8_t a, std::uint8_t lc) {
            double v = a * (o.ambient + (1 - o.ambient) * diff) *
                           (lc / 255.0) +
                       spec * lc;
            return clampByte(v);
        };
        out.pixels()[i] = {shade(alb.r, o.lightColor.r),
                           shade(alb.g, o.lightColor.g),
                           shade(alb.b, o.lightColor.b), 255};
    }
    return out;
}

ledvideo::Frame encodeNormalMap(const PhotometricResult& est) {
    if (!est.valid()) return {};
    ledvideo::Frame out(est.width, est.height);
    for (std::size_t i = 0; i < est.normals.size(); ++i) {
        Vec3d n = est.normals[i].normalized();
        out.pixels()[i] = {clampByte((n.x * 0.5 + 0.5) * 255),
                           clampByte((n.y * 0.5 + 0.5) * 255),
                           clampByte((n.z * 0.5 + 0.5) * 255), 255};
    }
    return out;
}
std::vector<Vec3d> decodeNormalMap(const ledvideo::Frame& map) {
    std::vector<Vec3d> out;
    if (!map.valid()) return out;
    out.reserve(map.pixelCount());
    for (auto p : map.pixels())
        out.push_back(Vec3d{p.r / 255.0 * 2 - 1, p.g / 255.0 * 2 - 1,
                            p.b / 255.0 * 2 - 1}
                          .normalized());
    return out;
}

std::vector<double> integrateHeight(const std::vector<Vec3d>& normals, int w,
                                    int h, int iterations) {
    if (w <= 0 || h <= 0 || normals.size() != std::size_t(w) * std::size_t(h) ||
        iterations < 1 || iterations > 100000)
        return {};
    std::vector<double> p(normals.size()), q(normals.size());
    for (std::size_t i = 0; i < normals.size(); ++i) {
        Vec3d n = normals[i].normalized();
        double z = std::max(0.05, n.z);
        p[i] = -n.x / z;
        q[i] = -n.y / z;
    }
    // rhs = dp/dx + dq/dy (central differences, clamped borders)
    std::vector<double> rhs(normals.size(), 0), height(normals.size(), 0),
        next(normals.size(), 0);
    auto at = [&](const std::vector<double>& v, int x, int y) {
        return v[std::size_t(std::clamp(y, 0, h - 1) * w +
                             std::clamp(x, 0, w - 1))];
    };
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            rhs[std::size_t(y * w + x)] =
                (at(p, x + 1, y) - at(p, x - 1, y)) / 2.0 +
                (at(q, x, y + 1) - at(q, x, y - 1)) / 2.0;
    for (int it = 0; it < iterations; ++it) {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double lap = at(height, x - 1, y) + at(height, x + 1, y) +
                             at(height, x, y - 1) + at(height, x, y + 1);
                next[std::size_t(y * w + x)] =
                    (lap - rhs[std::size_t(y * w + x)]) / 4.0;
            }
        height.swap(next);
        if (it % 50 == 49) {  // pin the mean to zero (Neumann null space)
            double mean = 0;
            for (double v : height) mean += v;
            mean /= double(height.size());
            for (double& v : height) v -= mean;
        }
    }
    double mean = 0;
    for (double v : height) mean += v;
    mean /= double(height.size());
    for (double& v : height) v -= mean;
    return height;
}
HeightStats heightStats(const std::vector<double>& height, int w, int h) {
    HeightStats st;
    if (w <= 0 || h <= 0 || height.size() != std::size_t(w) * std::size_t(h))
        return st;
    st.minH = *std::min_element(height.begin(), height.end());
    st.maxH = *std::max_element(height.begin(), height.end());
    double mean = 0;
    for (double v : height) mean += v;
    st.meanH = mean / double(height.size());
    double var = 0, slope = 0;
    int sn = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double v = height[std::size_t(y * w + x)];
            var += (v - st.meanH) * (v - st.meanH);
            if (x + 1 < w) {
                slope += std::abs(height[std::size_t(y * w + x + 1)] - v);
                ++sn;
            }
            if (y + 1 < h) {
                slope += std::abs(height[std::size_t((y + 1) * w + x)] - v);
                ++sn;
            }
        }
    st.stdH = std::sqrt(var / double(height.size()));
    st.meanSlope = sn ? slope / sn : 0;
    st.valid = true;
    return st;
}
ledvideo::Frame shadeHeightField(const std::vector<double>& height, int w,
                                 int h, LightDir light, double heightScale) {
    if (w <= 0 || h <= 0 || height.size() != std::size_t(w) * std::size_t(h) ||
        !finite(heightScale))
        return {};
    Vec3d l = light.normalized();
    auto at = [&](int x, int y) {
        return height[std::size_t(std::clamp(y, 0, h - 1) * w +
                                  std::clamp(x, 0, w - 1))];
    };
    ledvideo::Frame out(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double dhx = (at(x + 1, y) - at(x - 1, y)) / 2.0 * heightScale;
            double dhy = (at(x, y + 1) - at(x, y - 1)) / 2.0 * heightScale;
            Vec3d n = Vec3d{-dhx, -dhy, 1}.normalized();
            double v = 0.1 + 0.9 * std::max(0.0, n.dot(l));
            std::uint8_t g = clampByte(v * 255);
            out.pixels()[std::size_t(y * w + x)] = {g, g, g, 255};
        }
    return out;
}

std::vector<Vec3d> sphereNormals(int w, int h, double radiusPx) {
    std::vector<Vec3d> out;
    if (w <= 0 || h <= 0 || !finite(radiusPx) || radiusPx <= 0) return out;
    out.assign(std::size_t(w * h), {0, 0, 1});
    double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double dx = (x - cx) / radiusPx, dy = (y - cy) / radiusPx;
            double r2 = dx * dx + dy * dy;
            if (r2 <= 1)
                out[std::size_t(y * w + x)] =
                    Vec3d{dx, dy, std::sqrt(1 - r2)}.normalized();
        }
    return out;
}
ledvideo::Frame renderLitSphere(int w, int h, double radiusPx,
                                ledvideo::Pixel albedo, LightDir light) {
    if (w <= 0 || h <= 0 || !finite(radiusPx) || radiusPx <= 0) return {};
    auto normals = sphereNormals(w, h, radiusPx);
    Vec3d l = light.normalized();
    double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    ledvideo::Frame out(w, h, {0, 0, 0, 0});
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            double dx = (x - cx) / radiusPx, dy = (y - cy) / radiusPx;
            if (dx * dx + dy * dy > 1) continue;
            double diff = std::max(
                0.0, normals[std::size_t(y * w + x)].dot(l));
            out.pixels()[std::size_t(y * w + x)] = {
                clampByte(albedo.r * diff), clampByte(albedo.g * diff),
                clampByte(albedo.b * diff), 255};
        }
    return out;
}

// ---- plan -------------------------------------------------------------------------
std::vector<std::string> PhotometricPlan::validate() const {
    std::vector<std::string> e;
    if (lightCount < 3 || lightCount > 64) e.push_back("lightCount 3..64");
    if (!finite(maxTiltDeg) || maxTiltDeg < 5 || maxTiltDeg > 85)
        e.push_back("maxTiltDeg 5..85");
    return e;
}
std::string PhotometricPlan::serialize() const {
    std::ostringstream os;
    os << "media16-photometric-plan/1 lights=" << lightCount
       << " tilt=" << maxTiltDeg << " robust=" << (robust ? 1 : 0)
       << " coverage=" << coverageScore;
    return os.str();
}
std::optional<PhotometricPlan> PhotometricPlan::parse(const std::string& text) {
    if (text.rfind("media16-photometric-plan/1", 0) != 0) return std::nullopt;
    PhotometricPlan p;
    std::istringstream is(text);
    std::string tok;
    is >> tok;
    try {
        while (is >> tok) {
            auto eq = tok.find('=');
            if (eq == std::string::npos) return std::nullopt;
            std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
            if (k == "lights") p.lightCount = std::stoi(v);
            else if (k == "tilt") p.maxTiltDeg = std::stod(v);
            else if (k == "robust") p.robust = v == "1";
            else if (k == "coverage") p.coverageScore = std::stod(v);
            else return std::nullopt;
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!p.validate().empty()) return std::nullopt;
    return p;
}
PhotometricPlan suggestPhotometricPlan(int availableLights, bool noisyScene) {
    PhotometricPlan p;
    p.lightCount = std::clamp(availableLights, 3, 16);
    if (noisyScene) p.lightCount = std::max(p.lightCount, 8);
    p.maxTiltDeg = noisyScene ? 60.0 : 50.0;
    p.robust = true;
    p.coverageScore = lightCoverageScore(suggestLights(p.lightCount, p.maxTiltDeg));
    p.rationale = noisyScene
        ? "noisy/specular scene: more lights + robust outlier rejection"
        : "clean diffuse scene: fewer lights suffice, robust still on";
    return p;
}

}  // namespace lumen::media16
