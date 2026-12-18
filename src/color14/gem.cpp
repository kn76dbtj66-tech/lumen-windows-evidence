// LUMEN color14 — gemstone colour. See header. Demo mode only.
#include "lumen/color14/gem.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color14 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clampd(double v, double lo, double hi) {
    return std::min(hi, std::max(lo, v));
}
Srgb mixLinear(const std::array<Srgb, 3>& colors,
               const std::array<double, 3>& weights) {
    LinearRgb acc{0, 0, 0};
    double total = 0;
    for (int i = 0; i < 3; ++i) {
        const LinearRgb l = colors[i].toLinear();
        acc.r += l.r * weights[i];
        acc.g += l.g * weights[i];
        acc.b += l.b * weights[i];
        total += weights[i];
    }
    if (total <= 0) return colors[0];
    return Srgb::fromLinear({acc.r / total, acc.g / total, acc.b / total});
}
double luminance(const Srgb& c) { return color::relativeLuminance(c); }
} // namespace

std::vector<Gem> gemPresets() {
    // name, axis colours, trichroic, n, dispersion, Mohs, absorption/mm
    return {
        {"ruby", {{{0.75, 0.05, 0.12}, {0.90, 0.25, 0.10}, {0.90, 0.25, 0.10}}},
         false, 1.77, 0.018, 9.0, 0.55},
        {"sapphire", {{{0.08, 0.20, 0.75}, {0.15, 0.45, 0.65}, {0.15, 0.45, 0.65}}},
         false, 1.77, 0.018, 9.0, 0.45},
        {"emerald", {{{0.05, 0.60, 0.30}, {0.10, 0.70, 0.45}, {0.10, 0.70, 0.45}}},
         false, 1.58, 0.014, 7.5, 0.40},
        {"amethyst", {{{0.55, 0.30, 0.80}, {0.70, 0.45, 0.85}, {0.70, 0.45, 0.85}}},
         false, 1.55, 0.013, 7.0, 0.30},
        {"aquamarine", {{{0.45, 0.75, 0.85}, {0.65, 0.85, 0.90}, {0.65, 0.85, 0.90}}},
         false, 1.58, 0.014, 7.5, 0.18},
        {"peridot", {{{0.55, 0.75, 0.20}, {0.70, 0.80, 0.35}, {0.70, 0.80, 0.35}}},
         false, 1.67, 0.020, 6.5, 0.28},
        {"garnet", {{{0.60, 0.08, 0.12}, {0.60, 0.08, 0.12}, {0.60, 0.08, 0.12}}},
         false, 1.79, 0.027, 7.0, 0.65}, // cubic: no pleochroism
        {"tanzanite", {{{0.15, 0.25, 0.85}, {0.50, 0.25, 0.75}, {0.55, 0.15, 0.30}}},
         true, 1.69, 0.021, 6.5, 0.42},
        {"iolite", {{{0.20, 0.30, 0.80}, {0.75, 0.80, 0.85}, {0.55, 0.60, 0.45}}},
         true, 1.55, 0.017, 7.0, 0.35}, // famous strong trichroism
        {"diamond", {{{0.97, 0.97, 0.98}, {0.97, 0.97, 0.98}, {0.97, 0.97, 0.98}}},
         false, 2.42, 0.044, 10.0, 0.02},
    };
}

std::optional<Gem> gemByName(const std::string& name) {
    for (const Gem& g : gemPresets())
        if (name == g.name) return g;
    return std::nullopt;
}

Srgb pleochroicColor(const Gem& gem, double polarizerAngleDeg) {
    const double a = polarizerAngleDeg * kPi / 180.0;
    const double co = std::cos(a), si = std::sin(a);
    return mixLinear(gem.axisColors, {co * co, si * si, 0.0});
}

Srgb trichroicColor(const Gem& gem, double azimuthDeg, double elevationDeg) {
    const double az = azimuthDeg * kPi / 180.0;
    const double el = clampd(elevationDeg, -90.0, 90.0) * kPi / 180.0;
    // Direction cosines of the viewing direction.
    const double dx = std::cos(el) * std::cos(az);
    const double dy = std::cos(el) * std::sin(az);
    const double dz = std::sin(el);
    if (!gem.trichroic)
        return mixLinear(gem.axisColors, {dx * dx + dz * dz, dy * dy, 0.0});
    return mixLinear(gem.axisColors, {dx * dx, dy * dy, dz * dz});
}

double pleochroismDeltaE(const Gem& gem) {
    double worst = 0;
    const int axes = gem.trichroic ? 3 : 2;
    for (int i = 0; i < axes; ++i)
        for (int j = i + 1; j < axes; ++j)
            worst = std::max(worst, color::deltaE2000Srgb(gem.axisColors[i],
                                                          gem.axisColors[j]));
    return worst;
}

Srgb colorThroughPath(const Gem& gem, double pathMm) {
    const LinearRgb base = gem.axisColors[0].toLinear();
    const double exponent = gem.absorptionPerMm * std::max(0.0, pathMm);
    auto channel = [&](double t) {
        return std::pow(clampd(t, 0.0, 1.0), exponent);
    };
    return Srgb::fromLinear(
        {channel(base.r), channel(base.g), channel(base.b)});
}

double pathForLuminance(const Gem& gem, double targetLuminance) {
    if (targetLuminance <= 0)
        return std::numeric_limits<double>::infinity();
    if (targetLuminance >= luminance(colorThroughPath(gem, 0.0))) return 0.0;
    double lo = 0.0, hi = 1000.0;
    if (luminance(colorThroughPath(gem, hi)) > targetLuminance)
        return std::numeric_limits<double>::infinity();
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (luminance(colorThroughPath(gem, mid)) > targetLuminance) lo = mid;
        else hi = mid;
    }
    return 0.5 * (lo + hi);
}

double criticalAngleDeg(const Gem& gem) {
    return std::asin(clampd(1.0 / gem.refractiveIndex, 0.0, 1.0)) * 180.0 /
           kPi;
}
double lightReturnProxy(const Gem& gem) {
    const double c = std::cos(criticalAngleDeg(gem) * kPi / 180.0);
    return c * c;
}
double fireSpreadDeg(const Gem& gem, double facetFactor) {
    // Planning model calibrated so diamond (dispersion 0.044, n 2.42)
    // spreads ~2.5 degrees at factor 1; low-dispersion stones far less.
    return gem.dispersion * 57.2958 * std::max(0.0, facetFactor);
}
double fireScore(const Gem& gem) {
    const Gem diamond = *gemByName("diamond");
    return fireSpreadDeg(gem) / fireSpreadDeg(diamond);
}

GemMatch nearestGem(const Srgb& color) {
    GemMatch best{};
    best.deltaE = std::numeric_limits<double>::infinity();
    best.runnerUpDeltaE = std::numeric_limits<double>::infinity();
    for (const Gem& g : gemPresets()) {
        const double d = color::deltaE2000Srgb(color, g.axisColors[0]);
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.deltaE = d;
            best.gem = g;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

std::string explainGem(const Gem& gem) {
    std::ostringstream os;
    os << gem.name << ": n=" << gem.refractiveIndex << ", dispersion "
       << gem.dispersion << " (fire score " << fireScore(gem)
       << " vs diamond), Mohs " << gem.hardnessMohs << ", "
       << (gem.trichroic ? "trichroic" : "dichroic")
       << " pleochroism deltaE " << pleochroismDeltaE(gem)
       << ", critical angle " << criticalAngleDeg(gem) << " deg";
    return os.str();
}

} // namespace lumen::color14
