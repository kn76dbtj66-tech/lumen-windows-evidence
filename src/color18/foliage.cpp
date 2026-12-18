// LUMEN color18 — scenic foliage model. Virtual, not calibrated.
#include "lumen/color18/foliage.hpp"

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
} // namespace

std::vector<FoliagePreset> foliagePresets() {
    return {
        {"holly dark green foliage", {0.08, 0.30, 0.16}, 0.35, 0.80},
        {"ivy foliage", {0.14, 0.38, 0.20}, 0.45, 0.55},
        {"fern foliage", {0.20, 0.50, 0.26}, 0.60, 0.25},
        {"spring birch foliage", {0.45, 0.68, 0.32}, 0.70, 0.20},
        {"pine needle foliage", {0.10, 0.32, 0.24}, 0.25, 0.40},
        {"eucalyptus sage foliage", {0.52, 0.64, 0.58}, 0.40, 0.30},
        {"autumn maple foliage", {0.72, 0.22, 0.10}, 0.55, 0.35},
        {"autumn oak foliage", {0.68, 0.44, 0.16}, 0.45, 0.25},
    };
}
std::optional<FoliagePreset> foliageByName(const std::string& name) {
    for (const auto& p : foliagePresets())
        if (name == p.name) return p;
    return std::nullopt;
}
FoliageMatch nearestFoliage(const Srgb& baseColor) {
    FoliageMatch best{foliagePresets().front(), kInf, kInf};
    for (const auto& p : foliagePresets()) {
        const double d = color::deltaE2000Srgb(baseColor, p.base);
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.foliage = p;
            best.deltaE = d;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

double foliageCoverage(double leavesPerM2, double leafAreaCm2) {
    if (!(leavesPerM2 > 0.0) || !(leafAreaCm2 > 0.0)) return 0.0;
    return 1.0 - std::exp(-1.4 * leavesPerM2 * leafAreaCm2 / 10000.0);
}
double leavesForFoliageCoverage(double leafAreaCm2, double coverage01) {
    if (coverage01 <= 0.0) return 0.0;
    if (coverage01 >= 1.0 || !(leafAreaCm2 > 0.0)) return kInf;
    return -std::log(1.0 - coverage01) * 10000.0 / (1.4 * leafAreaCm2);
}
Srgb foliageColorOver(const FoliagePreset& foliage, double leavesPerM2,
                      double leafAreaCm2, const Srgb& backing) {
    return blend(backing, foliage.base,
                 foliageCoverage(leavesPerM2, leafAreaCm2));
}

Srgb backlitLeafColor(const FoliagePreset& foliage, double backlight01) {
    const double glow =
        clamp01(backlight01) * clamp01(foliage.translucency01) * 0.8;
    return Srgb::fromLinear(foliage.base.toLinear() +
                            foliage.base.toLinear() * glow);
}

double autumnShiftFraction(double days, double cold01) {
    if (!(days > 0.0)) return 0.0;
    return 1.0 - std::exp(-0.02 * (0.3 + clamp01(cold01)) * days);
}
double daysForAutumnShift(double fraction01, double cold01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) / (0.02 * (0.3 + clamp01(cold01)));
}
Srgb autumnLeafColor(const FoliagePreset& foliage, double days,
                     double cold01) {
    return blend(foliage.base, {0.80, 0.35, 0.10},
                 0.85 * autumnShiftFraction(days, cold01));
}

double foliageFadeFraction(double months, double uv01) {
    if (!(months > 0.0)) return 0.0;
    return 1.0 - std::exp(-0.04 * (0.2 + clamp01(uv01)) * months);
}
double monthsForFoliageFade(double fraction01, double uv01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) / (0.04 * (0.2 + clamp01(uv01)));
}
Srgb fadedFoliageColor(const FoliagePreset& foliage, double months,
                       double uv01) {
    return blend(foliage.base, {0.45, 0.55, 0.50},
                 0.65 * foliageFadeFraction(months, uv01));
}

double leafVariationFactor(double seed01) {
    // Deterministic hash: fractional part of a large sine product.
    const double s = std::sin(clamp01(seed01) * 127.1 + 311.7) * 43758.5453;
    const double frac = s - std::floor(s);
    return 0.85 + 0.30 * frac;
}
Srgb leafVariationColor(const FoliagePreset& foliage, double seed01) {
    return Srgb::fromLinear(foliage.base.toLinear() *
                            leafVariationFactor(seed01));
}

double foliageGlossWidthDeg(const FoliagePreset& foliage) {
    return 12.0 + (1.0 - clamp01(foliage.gloss01)) * 50.0;
}
Srgb foliageHighlightColor(const FoliagePreset& foliage,
                           double angleFromSpecularDeg) {
    const double width = foliageGlossWidthDeg(foliage);
    const double fall =
        std::exp(-std::pow(angleFromSpecularDeg / width, 2.0));
    const double amount = (0.05 + 0.45 * clamp01(foliage.gloss01)) * fall;
    return Srgb::fromLinear(foliage.base.toLinear() +
                            LinearRgb{1, 1, 1} * amount);
}

std::string explainFoliage(const FoliagePreset& foliage) {
    std::ostringstream os;
    os << foliage.name << ": scenic foliage, translucency "
       << static_cast<int>(
              std::lround(clamp01(foliage.translucency01) * 100.0))
       << "%; leaf density covers the backing, backlight glows "
          "through, UV fades artificial leaves. Virtual/parametric, "
          "not calibrated.";
    return os.str();
}

} // namespace lumen::color18
