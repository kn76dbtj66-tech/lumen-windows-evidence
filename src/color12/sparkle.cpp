#include "lumen/color12/sparkle.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace lumen::color12 {
namespace {
double sane(double v, double fb = 0.0) { return std::isfinite(v) ? v : fb; }
} // namespace

const char* sparkleSurfaceName(SparkleSurface s) {
    switch (s) {
        case SparkleSurface::MirrorBall: return "mirror-ball";
        case SparkleSurface::SequinFabric: return "sequin-fabric";
        case SparkleSurface::Glitter: return "glitter";
        case SparkleSurface::CrystalBead: return "crystal-bead";
        case SparkleSurface::MetalFlakePaint: return "metal-flake-paint";
    }
    return "glitter";
}
std::optional<SparkleSurface> sparkleSurfaceFromName(const std::string& name) {
    for (auto s : {SparkleSurface::MirrorBall, SparkleSurface::SequinFabric,
                   SparkleSurface::Glitter, SparkleSurface::CrystalBead,
                   SparkleSurface::MetalFlakePaint})
        if (name == sparkleSurfaceName(s)) return s;
    return std::nullopt;
}
SparklePreset sparklePreset(SparkleSurface s) {
    switch (s) {
        case SparkleSurface::MirrorBall: return {10, 0.95, 55, 0.0, 0.02};
        case SparkleSurface::SequinFabric: return {6, 0.85, 35, 0.15, 0.08};
        case SparkleSurface::Glitter: return {0.4, 0.80, 70, 0.5, 0.15};
        case SparkleSurface::CrystalBead: return {8, 0.90, 25, 0.9, 0.04};
        case SparkleSurface::MetalFlakePaint: return {0.15, 0.75, 60, 0.3, 0.20};
    }
    return {};
}

double glintProbability(SparkleSurface s, double acceptanceDeg) {
    const double a = std::max(0.0, sane(acceptanceDeg, 1));
    const double sigma = sparklePreset(s).orientationSpreadDeg / 4.0;
    return (a * a) / (a * a + sigma * sigma);
}
double expectedGlints(SparkleSurface s, double facetCount, double acc) {
    return std::max(0.0, sane(facetCount)) * glintProbability(s, acc);
}
double glintCountStdDev(SparkleSurface s, double facetCount, double acc) {
    const double n = std::max(0.0, sane(facetCount));
    const double p = glintProbability(s, acc);
    return std::sqrt(n * p * (1 - p));
}
double probabilityAtLeastOneGlint(SparkleSurface s, double facetCount, double acc) {
    const double n = std::max(0.0, sane(facetCount));
    const double p = glintProbability(s, acc);
    if (n == 0 || p <= 0) return 0;
    return 1.0 - std::exp(n * std::log1p(-std::min(p, 0.999999)));
}
double facetCountForGlints(SparkleSurface s, double targetGlints, double acc) {
    const double p = glintProbability(s, acc);
    return p > 0 ? std::max(0.0, sane(targetGlints)) / p : 0;
}
double facetCountForCoverage(SparkleSurface s, double areaM2, double coverage) {
    const double facetM = sparklePreset(s).facetSizeMm / 1000.0;
    return std::max(0.0, sane(areaM2)) * color::clamp01(sane(coverage, 0.8)) /
           (facetM * facetM);
}

double facetAngularSizeArcmin(SparkleSurface s, double distanceM) {
    const double d = std::max(0.01, sane(distanceM, 1));
    return (sparklePreset(s).facetSizeMm / 1000.0) / d * 3437.75;
}
bool facetResolvable(SparkleSurface s, double distanceM) {
    return facetAngularSizeArcmin(s, distanceM) >= 1.0;
}
double resolutionDistanceM(SparkleSurface s) {
    return sparklePreset(s).facetSizeMm / 1000.0 * 3437.75;
}
double glintContrastRatio(SparkleSurface s) {
    const auto p = sparklePreset(s);
    return p.reflectance / std::max(p.diffuseBase, 1e-6);
}
double glintContrastStops(SparkleSurface s) {
    return std::log2(glintContrastRatio(s));
}
Srgb glintColor(SparkleSurface s, const Srgb& light, double facetTiltDeg) {
    const auto p = sparklePreset(s);
    color::Hsv hsv = color::srgbToHsv(light.clamped());
    hsv.hDeg = color::normalizeHueDeg(
        hsv.hDeg + p.iridescence * color::clampd(sane(facetTiltDeg), -60, 60));
    hsv.v *= 0.35 + 0.65 * p.reflectance;
    return color::hsvToSrgb(hsv);
}

SparkleField simulateSparkleField(SparkleSurface s, int facetCount,
                                  const Srgb& light, std::uint32_t seed,
                                  double acceptanceDeg) {
    SparkleField out;
    const int n = std::clamp(facetCount, 0, 1000000);
    const auto preset = sparklePreset(s);
    const double p = glintProbability(s, acceptanceDeg);
    std::uint32_t state = seed ? seed : 1;
    auto next01 = [&] {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>((state >> 8) & 0xFFFFFFu) / 16777216.0;
    };
    out.intensities.reserve(static_cast<std::size_t>(n));
    out.colors.reserve(static_cast<std::size_t>(n));
    double sum = 0;
    std::size_t bright = 0;
    for (int i = 0; i < n; ++i) {
        const double u = next01();
        const double v = next01();
        const double tilt = (next01() - 0.5) * 2 * preset.orientationSpreadDeg;
        const double intensity =
            u < p ? preset.reflectance * (0.4 + 0.6 * v) : 0.0;
        out.intensities.push_back(intensity);
        out.colors.push_back(glintColor(s, light, tilt));
        sum += intensity;
        out.maxIntensity = std::max(out.maxIntensity, intensity);
        if (intensity > 0.5) ++bright;
    }
    if (n > 0) {
        out.meanIntensity = sum / n;
        out.brightFraction = static_cast<double>(bright) / n;
    }
    return out;
}

std::string explainSparkle(SparkleSurface s, double distanceM) {
    std::ostringstream os;
    os << std::fixed << std::setprecision(3) << sparkleSurfaceName(s)
       << ": glint probability " << glintProbability(s)
       << " per facet, contrast " << glintContrastStops(s)
       << " stops over its diffuse base; facets subtend "
       << facetAngularSizeArcmin(s, distanceM) << " arcmin at "
       << sane(distanceM) << " m ("
       << (facetResolvable(s, distanceM) ? "resolved shapes" : "point sparkles")
       << "; resolution distance " << resolutionDistanceM(s) << " m).";
    return os.str();
}
} // namespace lumen::color12
