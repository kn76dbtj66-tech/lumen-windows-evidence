// LUMEN render2 — materials + SH light probes (see header).
#include "lumen/render2/material_probe.hpp"
#include "lumen/modules/common.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::render2 {
namespace {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
using modules::kPi;
ColorRgb mul(ColorRgb a, ColorRgb b) { return {a.r * b.r, a.g * b.g, a.b * b.b}; }
ColorRgb addScaled(ColorRgb a, ColorRgb b, double s) {
    return {a.r + b.r * s, a.g + b.g * s, a.b + b.b * s};
}
} // namespace

Material sanitizeMaterial(Material m) {
    m.albedo = {clamp01(m.albedo.r), clamp01(m.albedo.g), clamp01(m.albedo.b)};
    m.roughness = clampd(m.roughness, 0.03, 1.0);
    m.metallic = clamp01(m.metallic);
    m.opacity = clamp01(m.opacity);
    m.ior = clampd(m.ior, 1.0, 2.5);
    m.emissiveIntensity = std::max(0.0, m.emissiveIntensity);
    m.specularIntensity = clampd(m.specularIntensity, 0.0, 2.0);
    return m;
}
std::vector<std::string> validateMaterial(const Material& m) {
    std::vector<std::string> w;
    if (m.name.empty()) w.push_back("material has no name");
    if (m.roughness < 0.03 || m.roughness > 1) w.push_back("roughness out of 0.03..1");
    if (m.metallic < 0 || m.metallic > 1) w.push_back("metallic out of 0..1");
    if (m.opacity < 0 || m.opacity > 1) w.push_back("opacity out of 0..1");
    if (m.ior < 1 || m.ior > 2.5) w.push_back("ior out of 1..2.5");
    if (m.albedo.r < 0 || m.albedo.r > 1 || m.albedo.g < 0 || m.albedo.g > 1 ||
        m.albedo.b < 0 || m.albedo.b > 1) w.push_back("albedo channel out of 0..1");
    if (m.metallic > 0.9 && m.roughness > 0.9)
        w.push_back("rough metal will look like dark diffuse; check intent");
    if (m.emissiveIntensity > 0 && m.emissive.r == 0 && m.emissive.g == 0 &&
        m.emissive.b == 0) w.push_back("emissive intensity set but emissive colour is black");
    return w;
}

std::vector<Material> materialPresets() {
    auto make = [](const char* name, ColorRgb albedo, double rough,
                   double metal, double opacity = 1.0) {
        Material m; m.name = name; m.albedo = albedo; m.roughness = rough;
        m.metallic = metal; m.opacity = opacity; return m;
    };
    std::vector<Material> out = {
        make("stage-floor-matte", {0.08, 0.08, 0.09}, 0.85, 0.0),
        make("stage-floor-gloss", {0.10, 0.10, 0.12}, 0.25, 0.0),
        make("truss-aluminium", {0.62, 0.64, 0.68}, 0.35, 1.0),
        make("fixture-black-metal", {0.05, 0.05, 0.06}, 0.45, 0.8),
        make("curtain-velvet", {0.22, 0.03, 0.05}, 0.95, 0.0),
        make("backdrop-white", {0.85, 0.85, 0.86}, 0.9, 0.0),
        make("scrim-translucent", {0.7, 0.7, 0.72}, 0.9, 0.0, 0.45),
        make("led-screen", {0.02, 0.02, 0.03}, 0.4, 0.0),
        make("mirror-ball", {0.9, 0.9, 0.92}, 0.05, 1.0),
        make("plywood-pedana", {0.45, 0.33, 0.20}, 0.8, 0.0),
        make("haze-volume", {0.8, 0.85, 0.95}, 1.0, 0.0, 0.15),
        make("skin-tone-approx", {0.62, 0.42, 0.32}, 0.55, 0.0),
    };
    for (auto& m : out)
        if (m.name == "led-screen") { m.emissive = {0.4, 0.6, 1.0}; m.emissiveIntensity = 1.2; }
    return out;
}
std::optional<Material> findMaterialPreset(const std::string& name) {
    std::string want = modules::toLower(name);
    for (auto& m : materialPresets())
        if (modules::toLower(m.name) == want) return m;
    return std::nullopt;
}

double ggxDistribution(double nDotH, double roughness) {
    double a = std::max(0.001, roughness * roughness);
    double a2 = a * a;
    double d = nDotH * nDotH * (a2 - 1) + 1;
    return a2 / std::max(1e-12, kPi * d * d);
}
double geometrySmith(double nDotV, double nDotL, double roughness) {
    double k = (roughness + 1) * (roughness + 1) / 8.0;
    auto g1 = [&](double x) { return x / std::max(1e-12, x * (1 - k) + k); };
    return g1(std::max(0.0, nDotV)) * g1(std::max(0.0, nDotL));
}
ColorRgb fresnelSchlick(double cosTheta, ColorRgb f0) {
    double m = std::pow(1.0 - clamp01(cosTheta), 5.0);
    return {f0.r + (1 - f0.r) * m, f0.g + (1 - f0.g) * m,
            f0.b + (1 - f0.b) * m};
}
ColorRgb materialF0(const Material& m) {
    double f = (m.ior - 1) / (m.ior + 1);
    double dielectric = f * f * m.specularIntensity;
    ColorRgb base{dielectric, dielectric, dielectric};
    double t = clamp01(m.metallic);
    return {base.r + (m.albedo.r - base.r) * t,
            base.g + (m.albedo.g - base.g) * t,
            base.b + (m.albedo.b - base.b) * t};
}

ColorRgb evaluateBrdf(const Material& mat, Vec3 normal, Vec3 viewDir,
                      Vec3 lightDir) {
    Material m = sanitizeMaterial(mat);
    Vec3 n = normal.normalized(), v = viewDir.normalized(), l = lightDir.normalized();
    double nDotL = n.dot(l), nDotV = n.dot(v);
    if (nDotL <= 0 || nDotV <= 0) return {0, 0, 0};
    Vec3 h = (v + l).normalized();
    double nDotH = std::max(0.0, n.dot(h));
    double vDotH = std::max(0.0, v.dot(h));
    double D = ggxDistribution(nDotH, m.roughness);
    double G = geometrySmith(nDotV, nDotL, m.roughness);
    ColorRgb F = fresnelSchlick(vDotH, materialF0(m));
    double denom = std::max(1e-9, 4.0 * nDotV * nDotL);
    ColorRgb spec = F * (D * G / denom);
    ColorRgb diffuse = m.albedo * ((1.0 - clamp01(m.metallic)) / kPi);
    // Energy split: diffuse scaled by (1-F) approximately via luminance of F.
    double fLum = clamp01(0.2126 * F.r + 0.7152 * F.g + 0.0722 * F.b);
    return diffuse * (1.0 - fLum) + spec;
}

namespace {
ColorRgb directContribution(const Material& m, Vec3 point, Vec3 normal,
                            Vec3 viewPos, const DirectLight& light) {
    Vec3 n = normal.normalized();
    Vec3 v = (viewPos - point).normalized();
    Vec3 l; double attenuation = 1.0;
    if (light.type == DirectLight::Type::Directional) {
        l = (light.direction * -1.0).normalized();
        attenuation = light.intensity;
    } else {
        Vec3 toLight = light.position - point;
        double dist = std::max(0.1, toLight.length());
        l = toLight * (1.0 / dist);
        attenuation = light.intensity / (dist * dist);
        if (light.type == DirectLight::Type::Spot) {
            Vec3 aim = light.direction.normalized();
            double cosAng = clampd((point - light.position).normalized().dot(aim), -1, 1);
            double cosOuter = std::cos(deg2rad(std::max(0.1, light.spotHalfAngleDeg)));
            double soft = clamp01(light.spotSoftness);
            double cosInner = std::cos(deg2rad(
                std::max(0.0, light.spotHalfAngleDeg * (1.0 - soft))));
            double t = clamp01((cosAng - cosOuter) /
                               std::max(1e-9, cosInner - cosOuter));
            attenuation *= t * t * (3 - 2 * t);
        }
    }
    double nDotL = n.dot(l);
    if (nDotL <= 0 || attenuation <= 0) return {0, 0, 0};
    ColorRgb brdf = evaluateBrdf(m, n, v, l);
    return mul(brdf, light.color) * (attenuation * nDotL);
}
} // namespace

ColorRgb shadePoint(const Material& mat, Vec3 point, Vec3 normal, Vec3 viewPos,
                    const std::vector<DirectLight>& lights,
                    ColorRgb ambientIrradiance) {
    Material m = sanitizeMaterial(mat);
    ColorRgb out = mul(m.albedo, ambientIrradiance) *
                   ((1.0 - clamp01(m.metallic)) / kPi);
    for (auto& light : lights)
        out = out + directContribution(m, point, normal, viewPos, light);
    out = out + m.emissive * m.emissiveIntensity;
    return out;
}

// ------------------------------------------------------------------ SH
std::array<double, 9> shBasis(Vec3 dir) {
    Vec3 d = dir.normalized();
    double x = d.x, y = d.y, z = d.z;
    // Real SH, y-up convention (l=1 ordered y,z,x as in common renderers).
    return {
        0.28209479177387814,                       // Y00
        0.4886025119029199 * y,                    // Y1-1
        0.4886025119029199 * z,                    // Y10
        0.4886025119029199 * x,                    // Y11
        1.0925484305920792 * x * y,                // Y2-2
        1.0925484305920792 * y * z,                // Y2-1
        0.31539156525252005 * (3 * z * z - 1),     // Y20
        1.0925484305920792 * x * z,                // Y21
        0.5462742152960396 * (x * x - y * y),      // Y22
    };
}
std::vector<Vec3> fibonacciDirections(int count) {
    std::vector<Vec3> out;
    count = std::max(1, count);
    double golden = kPi * (3.0 - std::sqrt(5.0));
    for (int i = 0; i < count; ++i) {
        double y = 1.0 - (i + 0.5) * 2.0 / count;
        double r = std::sqrt(std::max(0.0, 1 - y * y));
        double theta = golden * i;
        out.push_back({std::cos(theta) * r, y, std::sin(theta) * r});
    }
    return out;
}

ColorRgb IrradianceProbe::irradiance(Vec3 normal) const {
    auto basis = shBasis(normal);
    // Cosine-lobe convolution factors per band (Ramamoorthi & Hanrahan).
    static const double A[9] = {kPi, 2 * kPi / 3, 2 * kPi / 3, 2 * kPi / 3,
                                kPi / 4, kPi / 4, kPi / 4, kPi / 4, kPi / 4};
    ColorRgb out{};
    for (int i = 0; i < 9; ++i)
        out = addScaled(out, coeff[i], basis[i] * A[i]);
    return {std::max(0.0, out.r), std::max(0.0, out.g), std::max(0.0, out.b)};
}
Vec3 IrradianceProbe::dominantDirection() const {
    // L1 coefficients encode the average light direction (y,z,x order).
    auto lum = [](ColorRgb c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; };
    Vec3 d{lum(coeff[3]), lum(coeff[1]), lum(coeff[2])};
    return d.length() < 1e-12 ? Vec3{0, 1, 0} : d.normalized();
}
ColorRgb IrradianceProbe::averageRadiance() const {
    // coeff0 = integral L*Y00 = avg(L) * sqrt(4pi)
    double s = 1.0 / std::sqrt(4 * kPi);
    return coeff[0] * s;
}

IrradianceProbe bakeProbeFromSamples(
    Vec3 position, const std::vector<std::pair<Vec3, ColorRgb>>& samples,
    const std::vector<double>& weights) {
    IrradianceProbe probe;
    probe.position = position;
    for (size_t i = 0; i < samples.size(); ++i) {
        double w = i < weights.size() ? weights[i] : 1.0;
        auto basis = shBasis(samples[i].first);
        for (int k = 0; k < 9; ++k)
            probe.coeff[k] = addScaled(probe.coeff[k], samples[i].second,
                                       basis[k] * w);
    }
    return probe;
}

IrradianceProbe bakeProbeFromLights(Vec3 position,
                                    const std::vector<DirectLight>& lights,
                                    ColorRgb ambientRadiance) {
    std::vector<std::pair<Vec3, ColorRgb>> samples;
    // Constant ambient: coeff0 = L * sqrt(4pi), handled as a sample weight.
    IrradianceProbe probe;
    probe.position = position;
    probe.coeff[0] = ambientRadiance * std::sqrt(4 * kPi);
    for (auto& light : lights) {
        Vec3 dirToLight; double scale = 0;
        if (light.type == DirectLight::Type::Directional) {
            dirToLight = (light.direction * -1.0).normalized();
            scale = light.intensity;
        } else {
            Vec3 to = light.position - position;
            double dist = std::max(0.25, to.length());
            dirToLight = to * (1.0 / dist);
            scale = light.intensity / (dist * dist);
            if (light.type == DirectLight::Type::Spot) {
                Vec3 aim = light.direction.normalized();
                double cosAng = (position - light.position).normalized().dot(aim);
                double cosOuter = std::cos(deg2rad(light.spotHalfAngleDeg));
                if (cosAng < cosOuter) scale = 0;
            }
        }
        if (scale <= 0 || dirToLight.length() < 1e-9) continue;
        // Directional delta: coeff += L * Y(dir). Fold 1/pi so irradiance
        // magnitude is comparable to shadePoint's direct term.
        auto basis = shBasis(dirToLight);
        ColorRgb radiance = light.color * (scale / kPi);
        for (int k = 0; k < 9; ++k)
            probe.coeff[k] = addScaled(probe.coeff[k], radiance, basis[k]);
    }
    return probe;
}

bool ProbeGrid::valid() const {
    return nx > 0 && ny > 0 && nz > 0 &&
           (int)probes.size() == nx * ny * nz;
}
const IrradianceProbe* ProbeGrid::nearestProbe(Vec3 pos) const {
    if (!valid()) return nullptr;
    const IrradianceProbe* best = nullptr;
    double bestDist = 1e30;
    for (auto& p : probes) {
        double d = (p.position - pos).length();
        if (d < bestDist) { bestDist = d; best = &p; }
    }
    return best;
}
IrradianceProbe ProbeGrid::sampleProbe(Vec3 pos) const {
    IrradianceProbe out;
    out.position = pos;
    if (!valid()) return out;
    auto axis = [](double p, double origin, double spacing, int count,
                   int& i0, int& i1, double& t) {
        double f = count <= 1 ? 0
            : clampd((p - origin) / std::max(1e-9, spacing), 0, count - 1);
        i0 = std::min(count - 1, (int)std::floor(f));
        i1 = std::min(count - 1, i0 + 1);
        t = f - i0;
    };
    int x0, x1, y0, y1, z0, z1; double tx, ty, tz;
    axis(pos.x, origin.x, spacing.x, nx, x0, x1, tx);
    axis(pos.y, origin.y, spacing.y, ny, y0, y1, ty);
    axis(pos.z, origin.z, spacing.z, nz, z0, z1, tz);
    auto at = [&](int x, int y, int z) -> const IrradianceProbe& {
        return probes[((size_t)z * ny + y) * nx + x];
    };
    for (int dz = 0; dz <= 1; ++dz)
        for (int dy = 0; dy <= 1; ++dy)
            for (int dx = 0; dx <= 1; ++dx) {
                double w = (dx ? tx : 1 - tx) * (dy ? ty : 1 - ty) *
                           (dz ? tz : 1 - tz);
                if (w <= 0) continue;
                const auto& p = at(dx ? x1 : x0, dy ? y1 : y0, dz ? z1 : z0);
                for (int k = 0; k < 9; ++k)
                    out.coeff[k] = addScaled(out.coeff[k], p.coeff[k], w);
            }
    return out;
}
ColorRgb ProbeGrid::sampleIrradiance(Vec3 pos, Vec3 normal) const {
    return sampleProbe(pos).irradiance(normal);
}

ProbeGrid buildProbeGrid(Vec3 boundsMin, Vec3 boundsMax, double spacingM,
                         const std::vector<DirectLight>& lights,
                         ColorRgb ambientRadiance) {
    ProbeGrid grid;
    double s = std::max(0.25, spacingM);
    grid.origin = boundsMin;
    grid.spacing = {s, s, s};
    auto count = [&](double lo, double hi) {
        return std::max(1, (int)std::floor((hi - lo) / s) + 1);
    };
    grid.nx = count(boundsMin.x, boundsMax.x);
    grid.ny = count(boundsMin.y, boundsMax.y);
    grid.nz = count(boundsMin.z, boundsMax.z);
    for (int z = 0; z < grid.nz; ++z)
        for (int y = 0; y < grid.ny; ++y)
            for (int x = 0; x < grid.nx; ++x) {
                Vec3 pos{boundsMin.x + x * s, boundsMin.y + y * s,
                         boundsMin.z + z * s};
                grid.probes.push_back(
                    bakeProbeFromLights(pos, lights, ambientRadiance));
            }
    return grid;
}

ColorRgb shadePointWithProbe(const Material& m, Vec3 point, Vec3 normal,
                             Vec3 viewPos,
                             const std::vector<DirectLight>& lights,
                             const IrradianceProbe& probe) {
    return shadePoint(m, point, normal, viewPos, lights,
                      probe.irradiance(normal));
}

std::string describeProbe(const IrradianceProbe& p) {
    Vec3 d = p.dominantDirection();
    ColorRgb avg = p.averageRadiance();
    ColorRgb up = p.irradiance({0, 1, 0});
    char buf[320];
    std::snprintf(buf, sizeof(buf),
        "probe at (%.2f,%.2f,%.2f) avgRadiance=(%.3f,%.3f,%.3f) "
        "dominantDir=(%.2f,%.2f,%.2f) irradianceUp=(%.3f,%.3f,%.3f)",
        p.position.x, p.position.y, p.position.z, avg.r, avg.g, avg.b,
        d.x, d.y, d.z, up.r, up.g, up.b);
    return buf;
}

} // namespace lumen::render2
