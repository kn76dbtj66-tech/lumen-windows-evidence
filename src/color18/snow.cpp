// LUMEN color18 — scenic snow dressing model. Virtual, not calibrated.
#include "lumen/color18/snow.hpp"

#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color18 {
namespace {
using color::clamp01;
using color::LinearRgb;
constexpr double kInf = std::numeric_limits<double>::infinity();
Srgb blend(const Srgb& a, const Srgb& b, double t) {
    t = clamp01(t);
    return Srgb::fromLinear(a.toLinear() * (1.0 - t) + b.toLinear() * t);
}
double coverageScaleMm(const SnowPreset& snow) {
    return 8.0 + 30.0 * clamp01(snow.density01);
}
} // namespace

std::vector<SnowPreset> snowPresets() {
    return {
        {"fresh powder snow", {0.97, 0.98, 1.00}, 0.10, 0.80},
        {"packed snow", {0.93, 0.95, 0.98}, 0.55, 0.40},
        {"icy crust snow", {0.88, 0.92, 0.97}, 0.90, 0.65},
        {"blue shadow snow", {0.78, 0.85, 0.96}, 0.35, 0.50},
        {"artificial flock snow", {0.96, 0.96, 0.95}, 0.25, 0.15},
        {"paper biodegradable snow", {0.94, 0.93, 0.90}, 0.20, 0.05},
        {"glitter snow dressing", {0.96, 0.97, 0.99}, 0.30, 1.00},
        {"dirty slush", {0.62, 0.63, 0.64}, 0.75, 0.10},
    };
}
std::optional<SnowPreset> snowByName(const std::string& name) {
    for (const auto& p : snowPresets())
        if (name == p.name) return p;
    return std::nullopt;
}
SnowMatch nearestSnow(const Srgb& baseColor) {
    SnowMatch best{snowPresets().front(), kInf, kInf};
    for (const auto& p : snowPresets()) {
        const double d = color::deltaE2000Srgb(baseColor, p.base);
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.snow = p;
            best.deltaE = d;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

double snowCoverage(const SnowPreset& snow, double depthMm) {
    if (!(depthMm > 0.0)) return 0.0;
    return 1.0 - std::exp(-depthMm / coverageScaleMm(snow));
}
double depthForSnowCoverage(const SnowPreset& snow, double coverage01) {
    if (coverage01 <= 0.0) return 0.0;
    if (coverage01 >= 1.0) return kInf;
    return -std::log(1.0 - coverage01) * coverageScaleMm(snow);
}
Srgb snowColorOver(const SnowPreset& snow, double depthMm,
                   const Srgb& ground) {
    return blend(ground, snow.base, snowCoverage(snow, depthMm));
}

Srgb compactedSnowColor(const SnowPreset& snow, double compaction01) {
    return blend(snow.base, {0.78, 0.83, 0.90},
                 0.55 * clamp01(compaction01));
}

double footprintCompaction(const SnowPreset& snow, double loadKg) {
    if (!(loadKg > 0.0)) return 0.0;
    return 1.0 - std::exp(-loadKg / (40.0 + 120.0 * clamp01(snow.density01)));
}
double loadForFootprintCompaction(const SnowPreset& snow, double fraction01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) *
           (40.0 + 120.0 * clamp01(snow.density01));
}
Srgb footprintSnowColor(const SnowPreset& snow, double compaction01) {
    return blend(snow.base, {0.62, 0.70, 0.85},
                 0.5 * clamp01(compaction01));
}

double snowMeltFraction(double hours, double tempC) {
    if (!(hours > 0.0) || !(tempC > 0.0)) return 0.0;
    return 1.0 - std::exp(-0.015 * tempC * hours);
}
double hoursForSnowMelt(double fraction01, double tempC) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0 || !(tempC > 0.0)) return kInf;
    return -std::log(1.0 - fraction01) / (0.015 * tempC);
}
Srgb meltedSnowColor(const SnowPreset& snow, double hours, double tempC,
                     const Srgb& ground) {
    const double melt = snowMeltFraction(hours, tempC);
    const Srgb wet = blend(snow.base, {0.72, 0.78, 0.86}, 0.35 * melt);
    return blend(ground, wet, 0.95 * (1.0 - melt));
}

double snowGlintWidthDeg(const SnowPreset& snow) {
    return 4.0 + 8.0 * (1.0 - clamp01(snow.crystalGlint01));
}
Srgb snowGlintColor(const SnowPreset& snow, double angleFromSpecularDeg) {
    const double width = snowGlintWidthDeg(snow);
    const double fall =
        std::exp(-std::pow(angleFromSpecularDeg / width, 2.0));
    const double amount = 0.5 * clamp01(snow.crystalGlint01) * fall;
    return Srgb::fromLinear(snow.base.toLinear() +
                            LinearRgb{1, 1, 1} * amount);
}

std::string explainSnow(const SnowPreset& snow) {
    std::ostringstream os;
    os << snow.name << ": scenic snow dressing, density "
       << static_cast<int>(std::lround(clamp01(snow.density01) * 100.0))
       << "%; depth covers the ground, compaction and footprints read "
          "blue-grey, warmth melts it through. Virtual/parametric, "
          "not calibrated.";
    return os.str();
}

} // namespace lumen::color18
