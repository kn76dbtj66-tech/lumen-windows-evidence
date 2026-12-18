// LUMEN color18 — cast scenic resin model. Virtual, not calibrated.
#include "lumen/color18/resin.hpp"

#include <algorithm>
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
double absorptionK(const ResinPreset& resin) {
    return 0.01 + 0.35 * (1.0 - clamp01(resin.clarity01));
}
} // namespace

std::vector<ResinPreset> resinPresets() {
    return {
        {"crystal clear epoxy", {0.94, 0.96, 0.96}, 0.97, 0.10},
        {"uv-stable clear resin", {0.93, 0.95, 0.96}, 0.96, 0.02},
        {"amber cast resin", {0.82, 0.55, 0.18}, 0.85, 0.06},
        {"ruby translucent resin", {0.68, 0.10, 0.16}, 0.80, 0.05},
        {"emerald translucent resin", {0.10, 0.52, 0.34}, 0.80, 0.05},
        {"sapphire translucent resin", {0.14, 0.28, 0.72}, 0.80, 0.05},
        {"milky opal resin", {0.92, 0.91, 0.88}, 0.35, 0.08},
        {"smoked grey resin", {0.32, 0.34, 0.38}, 0.70, 0.04},
    };
}
std::optional<ResinPreset> resinByName(const std::string& name) {
    for (const auto& p : resinPresets())
        if (name == p.name) return p;
    return std::nullopt;
}
ResinMatch nearestResin(const Srgb& baseColor) {
    ResinMatch best{resinPresets().front(), kInf, kInf};
    for (const auto& p : resinPresets()) {
        const double d = color::deltaE2000Srgb(baseColor, p.base);
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.resin = p;
            best.deltaE = d;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

double resinTransmission(const ResinPreset& resin, double thicknessMm) {
    if (!(thicknessMm > 0.0)) return 1.0;
    return std::exp(-absorptionK(resin) * thicknessMm);
}
double thicknessForTransmission(const ResinPreset& resin,
                                double targetTransmission01) {
    if (targetTransmission01 >= 1.0) return 0.0;
    if (!(targetTransmission01 > 0.0)) return kInf;
    return -std::log(targetTransmission01) / absorptionK(resin);
}
Srgb resinColorOver(const ResinPreset& resin, double thicknessMm,
                    const Srgb& background) {
    if (!(thicknessMm > 0.0)) return background.clamped();
    const LinearRgb bg = background.toLinear();
    const LinearRgb tint = resin.base.toLinear();
    const double depth = thicknessMm / 10.0; // reference cast 10 mm
    auto absorb = [&](double bgC, double tintC) {
        return bgC * std::pow(std::max(tintC, 1e-4), depth);
    };
    const Srgb transmitted = Srgb::fromLinear(
        {absorb(bg.r, tint.r), absorb(bg.g, tint.g), absorb(bg.b, tint.b)});
    // Low-clarity resin also scatters its own colour back to the viewer.
    const double scatter = (1.0 - clamp01(resin.clarity01)) *
                           (1.0 - std::exp(-0.15 * thicknessMm));
    return blend(transmitted, resin.base, scatter);
}

double bubbleScatterFraction(double bubbleDensity01) {
    const double d = clamp01(bubbleDensity01);
    if (d <= 0.0) return 0.0;
    return 1.0 - std::exp(-2.5 * d);
}
double bubbleDensityForScatter(double fraction01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) / 2.5;
}
Srgb bubbledResinColor(const ResinPreset& resin, double bubbleDensity01) {
    return blend(resin.base, {0.96, 0.96, 0.95},
                 0.75 * bubbleScatterFraction(bubbleDensity01));
}

double resinYellowingFraction(const ResinPreset& resin, double years,
                              double uv01) {
    if (!(years > 0.0) || !(resin.yellowingRate > 0.0)) return 0.0;
    return 1.0 - std::exp(-resin.yellowingRate * (0.25 + clamp01(uv01)) *
                          years);
}
double yearsForResinYellowing(const ResinPreset& resin, double fraction01,
                              double uv01) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0 || !(resin.yellowingRate > 0.0)) return kInf;
    return -std::log(1.0 - fraction01) /
           (resin.yellowingRate * (0.25 + clamp01(uv01)));
}
Srgb yellowedResinColor(const ResinPreset& resin, double years, double uv01) {
    return blend(resin.base, {0.85, 0.65, 0.25},
                 0.7 * resinYellowingFraction(resin, years, uv01));
}

namespace {
double cureRate(double tempC) {
    return 0.08 * std::pow(2.0, (tempC - 20.0) / 10.0);
}
} // namespace
double resinCureFraction(double hours, double tempC) {
    if (!(hours > 0.0)) return 0.0;
    return 1.0 - std::exp(-cureRate(tempC) * hours);
}
double hoursForResinCure(double fraction01, double tempC) {
    if (fraction01 <= 0.0) return 0.0;
    if (fraction01 >= 1.0) return kInf;
    return -std::log(1.0 - fraction01) / cureRate(tempC);
}

double resinGlossWidthDeg(double polish01) {
    return 8.0 + (1.0 - clamp01(polish01)) * 55.0;
}
Srgb resinHighlightColor(const ResinPreset& resin, double polish01,
                         double angleFromSpecularDeg) {
    const double width = resinGlossWidthDeg(polish01);
    const double fall =
        std::exp(-std::pow(angleFromSpecularDeg / width, 2.0));
    const double amount = (0.15 + 0.55 * clamp01(polish01)) * fall;
    return Srgb::fromLinear(resin.base.toLinear() +
                            LinearRgb{1, 1, 1} * amount);
}

std::string explainResin(const ResinPreset& resin) {
    std::ostringstream os;
    os << resin.name << ": cast resin, clarity "
       << static_cast<int>(std::lround(clamp01(resin.clarity01) * 100.0))
       << "%; tint deepens with cast thickness, bubbles scatter white, "
          "UV yellows it. Virtual/parametric, not calibrated.";
    return os.str();
}

} // namespace lumen::color18
