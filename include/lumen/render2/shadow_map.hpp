#pragma once
// LUMEN render2 — CPU shadow maps. Rasterizes triangle soup into a depth
// buffer from the light's point of view; PCF / PCSS-approx / VSM sampling.
// Visualization approximation only, demo mode.
#include "lumen/modules/common.hpp"
#include <array>
#include <optional>
#include <vector>

namespace lumen::render2 {
using modules::Aabb;
using modules::Vec3;

struct Triangle {
    Vec3 a, b, c;
    double opacity = 1.0; // <1: translucent caster (scrim/gel), partial shadow
};
// Caster helpers (world space, metres).
std::vector<Triangle> boxTriangles(Vec3 center, Vec3 size, double rotYDeg = 0,
                                   double opacity = 1.0);
std::vector<Triangle> quadTriangles(Vec3 center, Vec3 uAxis, Vec3 vAxis,
                                    double widthM, double heightM,
                                    double opacity = 1.0);
std::vector<Triangle> cylinderTriangles(Vec3 baseCenter, double radiusM,
                                        double heightM, int segments = 12,
                                        double opacity = 1.0);
void appendTriangles(std::vector<Triangle>& dst, const std::vector<Triangle>& src);

enum class ShadowProjection { Perspective, Orthographic };
struct ShadowCamera {
    Vec3 position{};
    Vec3 direction{0, -1, 0};          // light aim (perspective) / light dir (ortho)
    ShadowProjection projection = ShadowProjection::Perspective;
    double fovDeg = 60.0;              // perspective, square map
    double orthoHalfExtentM = 8.0;     // orthographic half width/height
    double nearM = 0.1, farM = 40.0;
};

struct ShadowMap {
    int size = 0;                      // square, texels per side
    std::vector<float> depth;          // nearest caster depth (m along forward), farM = empty
    std::vector<float> depth2;         // E[d^2] when variance enabled, else empty
    std::vector<float> opacity;        // opacity of nearest caster per texel
    ShadowCamera cam;
    Vec3 right{1, 0, 0}, up{0, 1, 0}, forward{0, 0, -1};
    bool variance = false;
    int trianglesSubmitted = 0, trianglesRasterized = 0, trianglesClipped = 0;
    [[nodiscard]] bool valid() const { return size > 0 && (int)depth.size() == size * size; }
    float depthAt(int x, int y) const;
    double coverageFraction() const;   // texels with a caster
    double texelWorldSizeAt(double distM) const;
};

// Triangles with any vertex behind the near plane are clipped out whole
// (documented simplification; keep nearM small). Degenerate tris skipped.
ShadowMap buildShadowMap(const ShadowCamera& cam,
                         const std::vector<Triangle>& casters, int size = 512,
                         bool variance = false);

struct ShadowSampleParams {
    double biasM = 0.02;               // constant depth bias
    double slopeBias = 0.05;           // extra bias at grazing incidence (m)
    int pcfRadiusTexels = 1;           // 0 = hard, 1 = 3x3, 2 = 5x5
};
// Visibility 0..1 (1 = fully lit). Outside the map / behind near = lit.
double sampleVisibility(const ShadowMap& map, Vec3 point, Vec3 normal,
                        const ShadowSampleParams& p = {});
// PCSS approximation: blocker search sets penumbra radius from light size.
double sampleVisibilityPcss(const ShadowMap& map, Vec3 point, Vec3 normal,
                            double lightRadiusM = 0.15,
                            const ShadowSampleParams& p = {});
// Variance shadow mapping (Chebyshev upper bound). Needs variance map;
// falls back to PCF sampling otherwise.
double sampleVisibilityVsm(const ShadowMap& map, Vec3 point, Vec3 normal,
                           double minVariance = 1e-4,
                           const ShadowSampleParams& p = {});
// Project a world point into map space: uv in 0..1, depth along forward.
struct ShadowProjectionResult { double u = 0, v = 0, depthM = 0; bool inside = false; };
ShadowProjectionResult projectToShadowMap(const ShadowMap& map, Vec3 point);

// Static/dynamic split: bake static casters once, merge a dynamic overlay
// per frame (nearest depth wins). Requires identical size + camera.
std::optional<ShadowMap> mergeShadowMaps(const ShadowMap& base,
                                         const ShadowMap& overlay);

// Point-light cube shadow: six perspective faces.
struct CubeShadow {
    std::array<ShadowMap, 6> faces;
    Vec3 position{};
    double farM = 30.0;
    bool valid() const;
};
CubeShadow buildCubeShadow(Vec3 position, const std::vector<Triangle>& casters,
                           int faceSize = 256, double farM = 30.0);
double sampleCubeVisibility(const CubeShadow& cube, Vec3 point, Vec3 normal,
                            const ShadowSampleParams& p = {});

// Directional cascades (orthographic, increasing extent around a centre).
struct CascadeSet {
    std::vector<ShadowMap> maps;
    std::vector<double> splitDistancesM; // view distance where each cascade ends
    Vec3 lightDirection{0, -1, 0};
};
CascadeSet buildCascades(Vec3 lightDirection, Vec3 center,
                         const std::vector<double>& orthoHalfExtentsM,
                         const std::vector<Triangle>& casters, int size = 512);
double sampleCascadeVisibility(const CascadeSet& set, Vec3 point, Vec3 normal,
                               double viewDistanceM,
                               const ShadowSampleParams& p = {});

} // namespace lumen::render2
