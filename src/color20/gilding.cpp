// LUMEN color20 — metal-leaf gilding model. Virtual, not calibrated.
#include "lumen/color20/gilding.hpp"
#include <cmath>
#include <limits>
#include <sstream>
namespace lumen::color20 {
namespace {
using color::clamp01;
using color::LinearRgb;
constexpr double kInf = std::numeric_limits<double>::infinity();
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
double hash01(int i) {
    double v = std::sin(static_cast<double>(i) * 127.1 + 311.7) * 43758.5453;
    return v - std::floor(v);
}
Srgb highlight(const Srgb& base, double width, double amount, double angle) {
    const double fall = std::exp(-std::pow(angle / width, 2.0));
    const double a = amount * fall;
    return Srgb::fromLinear(base.toLinear() + base.toLinear() * a +
                            LinearRgb{1, 1, 1} * (0.25 * a));
}
double tarnishRate(const GildingPreset& g, double h) {
    return 0.03 * (0.1 + clamp01(g.imitation01)) * (0.3 + clamp01(h)); }
const Srgb kBole{0.45, 0.16, 0.10}; // red bole ground under the leaf
} // namespace

std::vector<GildingPreset> gildingPresets() { return {
    {"24k gold leaf", {0.83,0.65,0.20}, 0.90, 0.0},
    {"23k gold leaf", {0.82,0.62,0.18}, 0.85, 0.05},
    {"white gold leaf", {0.80,0.78,0.68}, 0.85, 0.10},
    {"silver leaf", {0.78,0.79,0.82}, 0.80, 0.35},
    {"copper leaf", {0.72,0.40,0.24}, 0.70, 0.55},
    {"imitation gold leaf", {0.78,0.58,0.16}, 0.55, 1.0},
    {"matte water gilding", {0.76,0.60,0.24}, 0.25, 0.05},
    {"antique gold leaf", {0.64,0.48,0.20}, 0.45, 0.30}}; }
std::optional<GildingPreset> gildingByName(const std::string& n) {
    for (const auto& p : gildingPresets()) if (n == p.name) return p;
    return std::nullopt; }
GildingMatch nearestGilding(const Srgb& c) {
    GildingMatch best{gildingPresets().front(), kInf, kInf};
    for (const auto& p : gildingPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.gilding = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double gildingBoleFraction(double wear01) { return expFrac(2.2, clamp01(wear01)); }
double wearForGildingBole(double f) { return expInv(2.2, f); }
Srgb wornGildingColor(const GildingPreset& g, double w) {
    return blend(g.base, kBole, 0.85 * gildingBoleFraction(w)); }
double gildingTarnishFraction(const GildingPreset& g, double mo, double h) {
    return expFrac(tarnishRate(g, h), mo); }
double monthsForGildingTarnish(const GildingPreset& g, double f, double h) {
    return expInv(tarnishRate(g, h), f); }
Srgb tarnishedGildingColor(const GildingPreset& g, double mo, double h) {
    return blend(g.base, {0.38,0.34,0.22}, 0.75 * gildingTarnishFraction(g, mo, h)); }
double gildingCrackleFraction(const GildingPreset& g, double cycles) {
    return expFrac(0.001 * (0.3 + clamp01(g.burnish01)), cycles); }
double cyclesForGildingCrackle(const GildingPreset& g, double f) {
    return expInv(0.001 * (0.3 + clamp01(g.burnish01)), f); }
Srgb crackledGildingColor(const GildingPreset& g, double cycles) {
    return blend(g.base, scaled(kBole, 0.7), 0.55 * gildingCrackleFraction(g, cycles)); }
double gildingLeafFactor(int i, double amount01) {
    return 1.0 + clamp01(amount01) * (2.0 * hash01(i) - 1.0); }
Srgb gildingLeafColor(const GildingPreset& g, int i, double a) { return scaled(g.base, gildingLeafFactor(i, a)); }
double gildingGlossWidthDeg(const GildingPreset& g) { return 8.0 + 40.0 * (1.0 - clamp01(g.burnish01)); }
Srgb gildingHighlightColor(const GildingPreset& g, double angle) {
    return highlight(g.base, gildingGlossWidthDeg(g), 0.8, angle); }
std::string explainGilding(const GildingPreset& g) {
    std::ostringstream os;
    os << g.name << ": metal-leaf gilding, burnish "
       << static_cast<int>(std::lround(clamp01(g.burnish01) * 100.0))
       << "%; wear shows the red bole, imitation leaf tarnishes, flexing crackles. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color20
