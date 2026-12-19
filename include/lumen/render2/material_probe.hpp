#pragma once
// LUMEN render2 — materials (GGX PBR approx) and spherical-harmonics
// irradiance light probes, CPU. Visualization approximation, demo mode.
#include "lumen/modules/common.hpp"
#include <array>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::render2 {
using modules::ColorRgb;
using modules::Vec3;

struct Material {
    std::string name = "default";
    ColorRgb albedo{0.5, 0.5, 0.5};
    double roughness = 0.6;            // 0 mirror .. 1 matte
    double metallic = 0.0;             // 0 dielectric .. 1 metal
    ColorRgb emissive{0, 0, 0};
    double emissiveIntensity = 0.0;
    double opacity = 1.0;
    double ior = 1.5;
    double specularIntensity = 1.0;    // dielectric F0 scale
};
Material sanitizeMaterial(Material m);                 // clamp to sane ranges
std::vector<std::string> validateMaterial(const Material& m); // warnings, empty = ok
std::vector<Material> materialPresets();               // stage materials
std::optional<Material> findMaterialPreset(const std::string& name);

// BRDF pieces (exposed for tests / reuse).
double ggxDistribution(double nDotH, double roughness);
double geometrySmith(double nDotV, double nDotL, double roughness);
ColorRgb fresnelSchlick(double cosTheta, ColorRgb f0);
ColorRgb materialF0(const Material& m);
// Full BRDF f(l,v) (diffuse + specular), no cosine/attenuation applied.
ColorRgb evaluateBrdf(const Material& m, Vec3 normal, Vec3 viewDir, Vec3 lightDir);

struct DirectLight {
    enum class Type { Point, Spot, Directional } type = Type::Point;
    Vec3 position{};
    Vec3 direction{0, -1, 0};          // spot aim / directional travel dir
    ColorRgb color{1, 1, 1};
    double intensity = 10.0;           // relative radiance at 1 m (point/spot)
    double spotHalfAngleDeg = 20.0;
    double spotSoftness = 0.35;        // 0 hard edge .. 1 very soft
};
// Outgoing radiance at a point: direct lights + ambient irradiance + emissive.
ColorRgb shadePoint(const Material& m, Vec3 point, Vec3 normal, Vec3 viewPos,
                    const std::vector<DirectLight>& lights,
                    ColorRgb ambientIrradiance = {0, 0, 0});

// ------------------------------------------------------------- SH probes
// L2 real spherical harmonics, 9 coefficients per channel.
std::array<double, 9> shBasis(Vec3 dir);               // dir normalized inside
std::vector<Vec3> fibonacciDirections(int count);

struct IrradianceProbe {
    Vec3 position{};
    std::array<ColorRgb, 9> coeff{};   // projected radiance
    double influenceRadiusM = 6.0;
    ColorRgb irradiance(Vec3 normal) const;            // clamped >= 0
    Vec3 dominantDirection() const;                    // from L1 band
    ColorRgb averageRadiance() const;
};
// Project arbitrary directional radiance samples (dir = toward the light /
// environment feature, weight = solid angle share; weights need not sum to 1
// if radiance already folds solid angle in — documented at call sites).
IrradianceProbe bakeProbeFromSamples(
    Vec3 position,
    const std::vector<std::pair<Vec3, ColorRgb>>& samples,
    const std::vector<double>& weights = {});
// Bake from analytic lights + constant ambient radiance.
IrradianceProbe bakeProbeFromLights(Vec3 position,
                                    const std::vector<DirectLight>& lights,
                                    ColorRgb ambientRadiance = {0.05, 0.05, 0.06});

struct ProbeGrid {
    Vec3 origin{};                     // min corner
    Vec3 spacing{2, 2, 2};
    int nx = 0, ny = 0, nz = 0;
    std::vector<IrradianceProbe> probes; // x fastest
    bool valid() const;
    const IrradianceProbe* nearestProbe(Vec3 pos) const;
    // Trilinear blend of coefficients, then irradiance along normal.
    ColorRgb sampleIrradiance(Vec3 pos, Vec3 normal) const;
    IrradianceProbe sampleProbe(Vec3 pos) const;
};
ProbeGrid buildProbeGrid(Vec3 boundsMin, Vec3 boundsMax, double spacingM,
                         const std::vector<DirectLight>& lights,
                         ColorRgb ambientRadiance = {0.05, 0.05, 0.06});
// Shade using a probe for ambient/indirect instead of a flat term.
ColorRgb shadePointWithProbe(const Material& m, Vec3 point, Vec3 normal,
                             Vec3 viewPos,
                             const std::vector<DirectLight>& lights,
                             const IrradianceProbe& probe);
std::string describeProbe(const IrradianceProbe& p);   // AI explain hook

} // namespace lumen::render2
