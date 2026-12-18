#pragma once
// LUMEN media16 — photometric stereo & shape-from-shading: per-pixel
// normals/albedo from >=3 differently-lit virtual frames, robust outlier
// rejection, relighting, normal-map encode/decode and height integration.
// No camera, capture, decoder/encoder or display/LED/DMX/network output —
// inputs are caller-supplied virtual frames and plans are suggest-only.
#include "lumen/ledvideo/frame.hpp"
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media16 {

struct Vec3d {
    double x = 0, y = 0, z = 1;
    bool operator==(const Vec3d&) const = default;
    [[nodiscard]] double length() const;
    [[nodiscard]] Vec3d normalized() const;  // zero vector -> {0,0,1}
    [[nodiscard]] double dot(const Vec3d& o) const {
        return x * o.x + y * o.y + z * o.z;
    }
};
// Light direction pointing FROM the surface TOWARD the light, camera looks
// along -z, x right, y down (image coordinates).
using LightDir = Vec3d;
// Evenly spread lights on the camera-facing hemisphere (Fibonacci).
std::vector<LightDir> suggestLights(int count, double maxTiltDeg = 55.0);
// 0..1: how well-conditioned a light set is (determinant of L^T L based).
double lightCoverageScore(const std::vector<LightDir>& lights);

struct PhotometricResult {
    bool ok = false;
    int width = 0, height = 0;
    ledvideo::Frame albedo;                  // diffuse colour estimate
    std::vector<Vec3d> normals;              // per pixel, unit length
    std::vector<double> confidence;          // per pixel 0..1
    double residualMean = 0;                 // mean |observed - model|
    int lightsUsed = 0;
    std::vector<std::string> issues;
    [[nodiscard]] bool valid() const {
        return ok && width > 0 && height > 0 &&
               normals.size() == std::size_t(width) * std::size_t(height);
    }
    [[nodiscard]] std::optional<Vec3d> normalAt(int x, int y) const;
};
struct PhotometricOptions {
    bool robust = true;        // drop the worst light per pixel if >3 lights
    double minAlbedo = 1e-4;   // below this the normal is unreliable
    bool operator==(const PhotometricOptions&) const = default;
};
// Least-squares photometric stereo. All frames must share dimensions and
// match lights.size() (>=3, non-coplanar). Failures return ok=false with
// issues, never a partial result.
PhotometricResult estimatePhotometric(const std::vector<ledvideo::Frame>& images,
                                      const std::vector<LightDir>& lights,
                                      const PhotometricOptions& o = {});

// Relight an estimate under a new light: Lambert + optional Blinn-Phong.
struct RelightOptions {
    double ambient = 0.08;          // 0..1 ambient fraction
    double specular = 0.0;          // 0..1 specular strength
    double shininess = 32.0;
    ledvideo::Pixel lightColor{255, 255, 255, 255};
    bool operator==(const RelightOptions&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
};
ledvideo::Frame relight(const PhotometricResult& est, LightDir light,
                        const RelightOptions& o = {});

// Normal map (tangent space, +y down to match image coordinates).
ledvideo::Frame encodeNormalMap(const PhotometricResult& est);
std::vector<Vec3d> decodeNormalMap(const ledvideo::Frame& map);

// Integrate normals to a height field (Jacobi Poisson solve, mean-zero).
// Returns empty on malformed input. Heights are in pixel units.
std::vector<double> integrateHeight(const std::vector<Vec3d>& normals, int w,
                                    int h, int iterations = 200);
struct HeightStats {
    double minH = 0, maxH = 0, meanH = 0, stdH = 0, meanSlope = 0;
    bool valid = false;
};
HeightStats heightStats(const std::vector<double>& height, int w, int h);
// Shade a height field with a light (diagnostic render, virtual only).
ledvideo::Frame shadeHeightField(const std::vector<double>& height, int w,
                                 int h, LightDir light, double heightScale = 1.0);

// Synthetic lit sphere — a known-geometry test/demo subject. Background is
// black with alpha 0; sphere pixels carry the analytic normal shading.
ledvideo::Frame renderLitSphere(int w, int h, double radiusPx,
                                ledvideo::Pixel albedo, LightDir light);
std::vector<Vec3d> sphereNormals(int w, int h, double radiusPx);

// Suggest-only plan.
struct PhotometricPlan {
    int lightCount = 6;
    double maxTiltDeg = 55.0;
    bool robust = true;
    double coverageScore = 0;
    std::string rationale;
    bool operator==(const PhotometricPlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<PhotometricPlan> parse(const std::string& text);
};
PhotometricPlan suggestPhotometricPlan(int availableLights, bool noisyScene);

}  // namespace lumen::media16
