#include "lumen/color15/stainedglass.hpp"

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

std::vector<GlassPreset> glassPresets() {
    return {
        {"ruby red", {0.72, 0.06, 0.10}, 0.10},
        {"cobalt blue", {0.08, 0.20, 0.72}, 0.10},
        {"amber", {0.92, 0.58, 0.10}, 0.15},
        {"emerald", {0.08, 0.55, 0.30}, 0.12},
        {"violet", {0.42, 0.20, 0.65}, 0.15},
        {"pale straw", {0.95, 0.88, 0.62}, 0.20},
        {"opalescent white", {0.92, 0.93, 0.94}, 0.90},
        {"opalescent pink", {0.94, 0.70, 0.78}, 0.85},
        {"clear cathedral", {0.96, 0.97, 0.96}, 0.05},
        {"smoke grey", {0.45, 0.47, 0.50}, 0.25},
    };
}

std::optional<GlassPreset> glassByName(const std::string& name) {
    for (const auto& g : glassPresets())
        if (name == g.name) return g;
    return std::nullopt;
}

Srgb paneColor(const GlassPreset& glass, const Srgb& backlight,
               double thicknessMm) {
    const double exponent = std::max(0.0, thicknessMm) / 3.0;
    const LinearRgb bl = backlight.toLinear();
    const LinearRgb tint = glass.tint.toLinear();
    auto chan = [exponent](double light, double t) {
        return light * std::pow(std::max(t, 0.0), exponent);
    };
    Srgb clear = Srgb::fromLinear(
        {chan(bl.r, tint.r), chan(bl.g, tint.g), chan(bl.b, tint.b)});
    const double diffusion = color::clamp01(glass.diffusion01);
    if (diffusion == 0) return clear;
    // Milky scatter: wash toward the backlight colour, lose some light.
    Srgb washed = mixLin(clear, backlight, 0.65 * diffusion);
    const LinearRgb w = washed.toLinear();
    const double loss = 1.0 - 0.25 * diffusion;
    return Srgb::fromLinear({w.r * loss, w.g * loss, w.b * loss});
}

double backlightScaleForLuminance(const GlassPreset& glass,
                                  const Srgb& backlight, double thicknessMm,
                                  double targetLuminance) {
    if (targetLuminance <= 0) return 0.0;
    const double lum =
        color::relativeLuminance(paneColor(glass, backlight, thicknessMm));
    if (lum <= 1e-12) return std::numeric_limits<double>::infinity();
    return targetLuminance / lum;
}

double leadCoverage(double widthMm, double heightMm, int cols, int rows,
                    double cameWidthMm) {
    if (widthMm <= 0 || heightMm <= 0 || cols <= 0 || rows <= 0 ||
        cameWidthMm <= 0)
        return 0.0;
    // Glass area left after (cols+1) vertical and (rows+1) horizontal
    // came strips (border included); the rest is lead.
    const double glassW = widthMm - (cols + 1) * cameWidthMm;
    const double glassH = heightMm - (rows + 1) * cameWidthMm;
    if (glassW <= 0 || glassH <= 0) return 1.0;
    return color::clamp01(1.0 - (glassW * glassH) / (widthMm * heightMm));
}

namespace {
struct WeightedPane {
    Srgb color;
    double weight;
};
std::vector<WeightedPane> weightedPanes(
    const std::vector<GlassPanel>& panels, const Srgb& backlight) {
    std::vector<WeightedPane> out;
    double sum = 0;
    for (const auto& p : panels) {
        if (p.areaFraction <= 0) continue;
        out.push_back(
            {paneColor(p.glass, backlight, p.thicknessMm), p.areaFraction});
        sum += p.areaFraction;
    }
    if (sum > 0)
        for (auto& w : out) w.weight /= sum;
    return out;
}
} // namespace

Srgb windowAverageColor(const std::vector<GlassPanel>& panels,
                        const Srgb& backlight, double leadCoverage01,
                        const Srgb& leadColor) {
    const auto panes = weightedPanes(panels, backlight);
    if (panes.empty()) return leadColor.clamped();
    LinearRgb acc{0, 0, 0};
    for (const auto& p : panes) {
        const LinearRgb l = p.color.toLinear();
        acc.r += p.weight * l.r;
        acc.g += p.weight * l.g;
        acc.b += p.weight * l.b;
    }
    return mixLin(Srgb::fromLinear(acc), leadColor,
                  color::clamp01(leadCoverage01));
}

double windowVarianceDeltaE(const std::vector<GlassPanel>& panels,
                            const Srgb& backlight) {
    const auto panes = weightedPanes(panels, backlight);
    if (panes.size() < 2) return 0.0;
    const Srgb avg = windowAverageColor(panels, backlight, 0.0);
    double acc = 0;
    for (const auto& p : panes)
        acc += p.weight * color::deltaE2000Srgb(p.color, avg);
    return acc;
}

Srgb grisailleColor(const Srgb& pane, double paintCoverage01) {
    return mixLin(pane, {0.30, 0.22, 0.16}, color::clamp01(paintCoverage01));
}

double daylightStrength(double hourOfDay) {
    double h = std::fmod(hourOfDay, 24.0);
    if (h < 0) h += 24.0;
    if (h <= 6.0 || h >= 18.0) return 0.0;
    const double x = (h - 6.0) / 12.0; // 0 dawn .. 1 dusk
    return std::pow(std::sin(kPi * x), 1.5);
}

Srgb daylightBacklight(double hourOfDay) {
    double h = std::fmod(hourOfDay, 24.0);
    if (h < 0) h += 24.0;
    const Srgb night{0.10, 0.14, 0.30}, dawn{0.98, 0.55, 0.28},
        noon{0.98, 0.97, 0.94}, dusk{0.95, 0.45, 0.25};
    if (h < 5.0) return night;
    if (h < 7.0) return mixLin(night, dawn, (h - 5.0) / 2.0);
    if (h < 10.0) return mixLin(dawn, noon, (h - 7.0) / 3.0);
    if (h < 15.0) return noon;
    if (h < 18.0) return mixLin(noon, dusk, (h - 15.0) / 3.0);
    if (h < 20.0) return mixLin(dusk, night, (h - 18.0) / 2.0);
    return night;
}

GlassMatch nearestGlass(const Srgb& color) {
    GlassMatch best{};
    best.deltaE = std::numeric_limits<double>::max();
    best.runnerUpDeltaE = std::numeric_limits<double>::max();
    for (const auto& g : glassPresets()) {
        const double d = color::deltaE2000Srgb(
            color, paneColor(g, {1, 1, 1}, 3.0));
        if (d < best.deltaE) {
            best.runnerUpDeltaE = best.deltaE;
            best.deltaE = d;
            best.glass = g;
        } else if (d < best.runnerUpDeltaE) {
            best.runnerUpDeltaE = d;
        }
    }
    return best;
}

std::string explainGlass(const GlassPreset& glass) {
    std::ostringstream os;
    os << glass.name << ": diffusion " << glass.diffusion01
       << (glass.diffusion01 > 0.6 ? " (opalescent, milky scatter)"
                                   : " (cathedral, mostly clear)")
       << "; relative backlight units only, not calibrated/photometry.";
    return os.str();
}

} // namespace lumen::color15
