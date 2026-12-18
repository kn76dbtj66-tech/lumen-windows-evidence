// LUMEN color18 — stage velour drape model. Virtual, not calibrated.
#include "lumen/color18/velour.hpp"

#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color18 {
namespace {
using color::clamp01;
using color::LinearRgb;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kPi = 3.14159265358979323846;
Srgb blend(const Srgb& a, const Srgb& b, double t) {
    t = clamp01(t);
    return Srgb::fromLinear(a.toLinear() * (1.0 - t) + b.toLinear() * t);
}
Srgb scaled(const Srgb& c, double factor) {
    return Srgb::fromLinear(c.toLinear() * factor);
}
} // namespace

std::vector<VelourPreset> velourPresets() {
    return {
        {"black stage velour", {0.06, 0.06, 0.07}, 0.90, 0.55},
        {"burgundy velour", {0.38, 0.08, 0.14}, 0.85, 0.80},
        {"royal blue velour", {0.10, 0.16, 0.48}, 0.85, 0.80},
        {"emerald velour", {0.06, 0.34, 0.24}, 0.85, 0.75},
        {"gold velour", {0.72, 0.52, 0.16}, 0.70, 0.90},
        {"silver grey velour", {0.58, 0.60, 0.64}, 0.75, 0.85},
        {"magenta velour", {0.62, 0.12, 0.42}, 0.80, 0.80},
        {"ivory velour", {0.92, 0.88, 0.80}, 0.70, 0.65},
    };
}
std::optional<VelourPreset> velourByName(const std::string& name) {
    for (const auto& p : velourPresets())
        if (name == p.name) return p;
    return std::nullopt;
}
VelourMatch nearestVelour(const Srgb& baseColor) {
    VelourMatch best{velourPresets().front(), kInf, kInf};
    for (const auto& p : velourPresets()) {
        const double d = color::deltaE2000Srgb(baseColor, p.base);
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.velour = p;
            best.deltaE = d;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

double pileShadingFactor(const VelourPreset& velour, double pileDirection) {
    const double dir = color::clampd(pileDirection, -1.0, 1.0);
    return 1.0 + 0.35 * clamp01(velour.sheen01) * dir;
}
double pileDirectionForFactor(const VelourPreset& velour, double factor) {
    const double swing = 0.35 * clamp01(velour.sheen01);
    if (swing <= 0.0) return factor == 1.0 ? 0.0 : kInf;
    // May exceed [-1,1]: that honestly reports an unreachable factor.
    return (factor - 1.0) / swing;
}
Srgb velourPileColor(const VelourPreset& velour, double pileDirection) {
    return scaled(velour.base, pileShadingFactor(velour, pileDirection));
}

double foldShadingFactor(double x01, double foldCount, double depth01) {
    if (!(foldCount > 0.0)) return 1.0;
    const double phase = 2.0 * kPi * foldCount * clamp01(x01);
    return 1.0 - clamp01(depth01) * 0.45 * (0.5 - 0.5 * std::cos(phase));
}
Srgb velourFoldColor(const VelourPreset& velour, double x01,
                     double foldCount, double depth01, double pileDirection) {
    return scaled(velourPileColor(velour, pileDirection),
                  foldShadingFactor(x01, foldCount, depth01));
}

double velourDustFraction(double months, double exposure01) {
    if (!(months > 0.0)) return 0.0;
    return 1.0 - std::exp(-0.03 * (0.3 + clamp01(exposure01)) * months);
}
double monthsForVelourDust(double fraction01, double exposure01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) / (0.03 * (0.3 + clamp01(exposure01)));
}
Srgb dustyVelourColor(const VelourPreset& velour, double months,
                      double exposure01) {
    return blend(velour.base, {0.55, 0.53, 0.50},
                 0.6 * velourDustFraction(months, exposure01));
}

double pileRecoveryFraction(double hours) {
    if (!(hours > 0.0)) return 0.0;
    return 1.0 - std::exp(-hours / 18.0);
}
double hoursForPileRecovery(double fraction01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) * 18.0;
}
Srgb crushedVelourColor(const VelourPreset& velour, double crush01,
                        double hoursSinceCrush) {
    const double effective =
        clamp01(crush01) * (1.0 - pileRecoveryFraction(hoursSinceCrush));
    return blend(velour.base, scaled(velour.base, 1.6), 0.5 * effective);
}

double velourGlossWidthDeg(const VelourPreset& velour) {
    return 25.0 + 55.0 * clamp01(velour.pile01);
}
Srgb velourHighlightColor(const VelourPreset& velour,
                          double angleFromSpecularDeg) {
    const double width = velourGlossWidthDeg(velour);
    const double fall =
        std::exp(-std::pow(angleFromSpecularDeg / width, 2.0));
    const double amount = (0.08 + 0.35 * clamp01(velour.sheen01)) * fall;
    return Srgb::fromLinear(velour.base.toLinear() +
                            velour.base.toLinear() * amount +
                            LinearRgb{1, 1, 1} * (0.25 * amount));
}

std::string explainVelour(const VelourPreset& velour) {
    std::ostringstream os;
    os << velour.name << ": stage velour, pile "
       << static_cast<int>(std::lround(clamp01(velour.pile01) * 100.0))
       << "%; colour swings with pile direction and folds, dust greys "
          "it, crushed pile recovers. Virtual/parametric, "
          "not calibrated.";
    return os.str();
}

} // namespace lumen::color18
