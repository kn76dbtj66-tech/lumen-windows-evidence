// LUMEN color20 — scenic bamboo culm model. Virtual, not calibrated.
#include "lumen/color20/bamboo.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>
namespace lumen::color20 {
namespace {
using color::clamp01;
using color::LinearRgb;
constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
Srgb blend(const Srgb& a, const Srgb& b, double t) {
    t = clamp01(t);
    return Srgb::fromLinear(a.toLinear() * (1.0 - t) + b.toLinear() * t);
}
Srgb scaled(const Srgb& c, double f) { return Srgb::fromLinear(c.toLinear() * f); }
double expFrac(double rate, double t) { return t > 0.0 ? 1.0 - std::exp(-rate * t) : 0.0; }
double expInv(double rate, double f) {
    if (f <= 0.0) return 0.0;
    if (f >= 1.0) return kInf;
    return -std::log(1.0 - f) / rate;
}
double hash01(int i) { // deterministic, stable across runs/platforms
    double v = std::sin(static_cast<double>(i) * 127.1 + 311.7) * 43758.5453;
    return v - std::floor(v);
}
Srgb highlight(const Srgb& base, double width, double amount, double angle) {
    const double fall = std::exp(-std::pow(angle / width, 2.0));
    const double a = amount * fall;
    return Srgb::fromLinear(base.toLinear() + base.toLinear() * a +
                            LinearRgb{1, 1, 1} * (0.25 * a));
}
} // namespace

std::vector<BambooPreset> bambooPresets() { return {
    {"fresh green culm", {0.36,0.52,0.24}, 0.55, 0.80},
    {"straw dried culm", {0.78,0.66,0.40}, 0.60, 0.45},
    {"golden moso", {0.72,0.56,0.30}, 0.50, 0.60},
    {"black bamboo", {0.16,0.14,0.12}, 0.65, 0.70},
    {"tortoiseshell bamboo", {0.55,0.38,0.20}, 0.95, 0.55},
    {"pale bleached culm", {0.84,0.76,0.58}, 0.45, 0.35},
    {"smoked bamboo", {0.40,0.26,0.16}, 0.55, 0.40},
    {"variegated culm", {0.62,0.66,0.34}, 0.50, 0.75}}; }
std::optional<BambooPreset> bambooByName(const std::string& n) {
    for (const auto& p : bambooPresets()) if (n == p.name) return p;
    return std::nullopt; }
BambooMatch nearestBamboo(const Srgb& c) {
    BambooMatch best{bambooPresets().front(), kInf, kInf};
    for (const auto& p : bambooPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.bamboo = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double bambooNodeFactor(const BambooPreset& b, double phase01) {
    const double p = clamp01(phase01);
    const double d = std::min(p, 1.0 - p);
    const double g = std::exp(-std::pow(d / 0.06, 2.0));
    return 1.0 - 0.35 * clamp01(b.node01) * g; }
double bambooNodeDistanceForFactor(const BambooPreset& b, double factor) {
    const double swing = 0.35 * clamp01(b.node01);
    if (swing <= 0.0) return factor == 1.0 ? 0.0 : kNaN;
    const double ratio = (1.0 - factor) / swing;
    if (ratio < 0.0 || ratio > 1.0) return kNaN;
    return 0.06 * std::sqrt(-std::log(ratio)); }
Srgb bambooNodeColor(const BambooPreset& b, double p) { return scaled(b.base, bambooNodeFactor(b, p)); }
double bambooYellowFraction(double y, double e) { return expFrac(0.12 * (0.3 + clamp01(e)), y); }
double yearsForBambooYellow(double f, double e) { return expInv(0.12 * (0.3 + clamp01(e)), f); }
Srgb yellowedBambooColor(const BambooPreset& b, double y, double e) {
    return blend(b.base, {0.80,0.68,0.42}, 0.7 * bambooYellowFraction(y, e)); }
double bambooSoakFraction(const BambooPreset& b, double h) {
    return expFrac(0.18 * (1.1 - clamp01(b.silica01)), h); }
double hoursForBambooSoak(const BambooPreset& b, double f) {
    return expInv(0.18 * (1.1 - clamp01(b.silica01)), f); }
Srgb soakedBambooColor(const BambooPreset& b, double h) {
    return blend(b.base, scaled(b.base, 0.55), 0.8 * bambooSoakFraction(b, h)); }
double bambooCulmFactor(int i, double amount01) {
    return 1.0 + clamp01(amount01) * (2.0 * hash01(i) - 1.0); }
Srgb bambooCulmColor(const BambooPreset& b, int i, double a) { return scaled(b.base, bambooCulmFactor(i, a)); }
double bambooGlossWidthDeg(const BambooPreset& b) { return 45.0 - 28.0 * clamp01(b.silica01); }
Srgb bambooHighlightColor(const BambooPreset& b, double angle) {
    return highlight(b.base, bambooGlossWidthDeg(b), 0.35, angle); }
std::string explainBamboo(const BambooPreset& b) {
    std::ostringstream os;
    os << b.name << ": scenic bamboo culm, node prominence "
       << static_cast<int>(std::lround(clamp01(b.node01) * 100.0))
       << "%; nodes band it, age yellows green to straw, soaking darkens. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color20
