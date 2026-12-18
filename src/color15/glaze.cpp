#include "lumen/color15/glaze.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color15 {
namespace {

Srgb mixLin(const Srgb& a, const Srgb& b, double t) {
    t = color::clamp01(t);
    const LinearRgb la = a.toLinear(), lb = b.toLinear();
    return Srgb::fromLinear({la.r + (lb.r - la.r) * t,
                             la.g + (lb.g - la.g) * t,
                             la.b + (lb.b - la.b) * t});
}
constexpr double kPi = 3.141592653589793;

} // namespace

std::vector<GlazePreset> glazePresets() {
    return {
        {"celadon", {0.72, 0.82, 0.70}, {0.35, 0.58, 0.45}, 0.8, 1280, 0.75},
        {"tenmoku", {0.35, 0.22, 0.15}, {0.08, 0.06, 0.06}, 0.6, 1300, 0.85},
        {"cobalt blue", {0.45, 0.58, 0.85}, {0.08, 0.18, 0.62}, 0.5, 1260,
         0.80},
        {"copper red", {0.85, 0.55, 0.48}, {0.55, 0.08, 0.10}, 0.7, 1280,
         0.70},
        {"matte white", {0.94, 0.93, 0.90}, {0.88, 0.86, 0.82}, 1.0, 1240,
         0.15},
        {"ash green", {0.62, 0.68, 0.50}, {0.32, 0.42, 0.25}, 1.2, 1270,
         0.45},
        {"shino", {0.92, 0.82, 0.72}, {0.78, 0.45, 0.30}, 0.9, 1250, 0.30},
        {"clear over iron", {0.80, 0.72, 0.62}, {0.40, 0.28, 0.18}, 0.6, 1260,
         0.90},
    };
}

std::optional<GlazePreset> glazeByName(const std::string& name) {
    for (const auto& g : glazePresets())
        if (name == g.name) return g;
    return std::nullopt;
}

double poolFraction(const GlazePreset& glaze, double thicknessMm) {
    if (thicknessMm <= 0 || glaze.poolScaleMm <= 0) return 0.0;
    return 1.0 - std::exp(-thicknessMm / glaze.poolScaleMm);
}

double thicknessForPoolFraction(const GlazePreset& glaze, double fraction) {
    if (fraction <= 0) return 0.0;
    if (fraction >= 1) return std::numeric_limits<double>::infinity();
    return -glaze.poolScaleMm * std::log(1.0 - fraction);
}

Srgb glazeColor(const GlazePreset& glaze, double thicknessMm) {
    return mixLin(glaze.thin, glaze.pooled, poolFraction(glaze, thicknessMm));
}

Srgb firedColor(const GlazePreset& glaze, double thicknessMm, double tempC) {
    const Srgb base = glazeColor(glaze, thicknessMm);
    const double shift = std::tanh((tempC - glaze.optimumTempC) / 80.0);
    if (shift >= 0) {
        // Over-fired: darken toward brown-grey.
        return mixLin(base, {0.30, 0.24, 0.20}, 0.55 * shift);
    }
    // Under-fired: pale and milky.
    return mixLin(base, {0.93, 0.92, 0.89}, 0.55 * (-shift));
}

double firingDeltaE(const GlazePreset& glaze, double thicknessMm,
                    double tempC) {
    return color::deltaE2000Srgb(firedColor(glaze, thicknessMm, tempC),
                                 glazeColor(glaze, thicknessMm));
}

FiringWindow firingWindow(const GlazePreset& glaze, double thicknessMm,
                          double toleranceDeltaE) {
    FiringWindow out{glaze.optimumTempC, glaze.optimumTempC};
    if (toleranceDeltaE <= 0) return out;
    auto side = [&](double sign) {
        double lo = 0.0, hi = 400.0; // offset from optimum
        if (firingDeltaE(glaze, thicknessMm,
                         glaze.optimumTempC + sign * hi) <= toleranceDeltaE)
            return glaze.optimumTempC + sign * hi;
        for (int i = 0; i < 60; ++i) {
            const double mid = (lo + hi) / 2.0;
            if (firingDeltaE(glaze, thicknessMm,
                             glaze.optimumTempC + sign * mid) <=
                toleranceDeltaE)
                lo = mid;
            else
                hi = mid;
        }
        return glaze.optimumTempC + sign * lo;
    };
    out.lowC = side(-1.0);
    out.highC = side(+1.0);
    return out;
}

double heatworkEquivalentTempC(double tempC, double holdMinutes) {
    if (holdMinutes <= 1.0) return tempC;
    return tempC + 25.0 * std::log10(holdMinutes);
}

double holdMinutesForHeatwork(double tempC, double targetEquivalentTempC) {
    if (tempC >= targetEquivalentTempC) return 0.0;
    return std::pow(10.0, (targetEquivalentTempC - tempC) / 25.0);
}

double glazeSpecular(const GlazePreset& glaze, double halfAngleDeg,
                     double viewAngleDeg) {
    const double gloss = color::clamp01(glaze.gloss01);
    const double viewCos =
        std::cos(color::clampd(viewAngleDeg, 0.0, 90.0) * kPi / 180.0);
    const double fresnel = 0.04 + 0.96 * std::pow(1.0 - viewCos, 5.0);
    // Lobe width: matte spreads wide and weak, gloss is tight and strong.
    const double widthDeg = 60.0 - 52.0 * gloss; // 60 .. 8 degrees
    const double lobe = std::exp(-std::pow(halfAngleDeg / widthDeg, 2.0));
    const double strength = 0.25 + 0.75 * gloss;
    return fresnel * lobe * strength;
}

double glazeDiffuseShare(const GlazePreset& glaze) {
    return (1.0 - 0.04) * (1.0 - 0.5 * color::clamp01(glaze.gloss01));
}

double crackleDensity(double coolingRate, double expansionMismatch) {
    const double drive = std::max(0.0, coolingRate) *
                         std::max(0.0, expansionMismatch);
    return 1.0 - std::exp(-drive);
}

Srgb crackleColor(const Srgb& glaze, const Srgb& stain, double density,
                  double lineCoverage01) {
    return mixLin(glaze, stain,
                  color::clamp01(density) * color::clamp01(lineCoverage01));
}

GlazeMatch nearestGlaze(const Srgb& color, double thicknessMm) {
    GlazeMatch best{};
    best.deltaE = std::numeric_limits<double>::max();
    best.runnerUpDeltaE = std::numeric_limits<double>::max();
    for (const auto& g : glazePresets()) {
        const double d =
            color::deltaE2000Srgb(color, glazeColor(g, thicknessMm));
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.deltaE = d;
            best.glaze = g;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

std::string explainGlaze(const GlazePreset& glaze) {
    std::ostringstream os;
    os << glaze.name << ": pools from its thin edge colour to its deep "
       << "pooled colour over ~" << glaze.poolScaleMm
       << " mm, optimum firing " << glaze.optimumTempC << " C, gloss "
       << glaze.gloss01 << " (parametric prop model, not calibrated).";
    return os.str();
}

} // namespace lumen::color15
