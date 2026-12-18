// LUMEN color20 — scenic cast concrete model. Virtual, not calibrated.
#include "lumen/color20/concrete.hpp"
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
double carbonationK(const ConcretePreset& c) { return 0.18 * (0.4 + clamp01(c.porosity01)); }
} // namespace

std::vector<ConcretePreset> concretePresets() { return {
    {"fair-faced grey", {0.62,0.62,0.60}, 0.30, 0.45},
    {"dark basalt concrete", {0.34,0.34,0.36}, 0.55, 0.40},
    {"white cement concrete", {0.84,0.83,0.80}, 0.25, 0.50},
    {"warm sand concrete", {0.72,0.64,0.52}, 0.60, 0.55},
    {"board-formed concrete", {0.56,0.54,0.50}, 0.35, 0.60},
    {"polished aggregate concrete", {0.58,0.56,0.54}, 0.90, 0.25},
    {"weathered brutalist grey", {0.50,0.50,0.48}, 0.40, 0.75},
    {"pigmented terracotta concrete", {0.66,0.42,0.30}, 0.45, 0.50}}; }
std::optional<ConcretePreset> concreteByName(const std::string& n) {
    for (const auto& p : concretePresets()) if (n == p.name) return p;
    return std::nullopt; }
ConcreteMatch nearestConcrete(const Srgb& c) {
    ConcreteMatch best{concretePresets().front(), kInf, kInf};
    for (const auto& p : concretePresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.concrete = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double concreteCureFraction(double days) { return expFrac(0.12, days); }
double daysForConcreteCure(double f) { return expInv(0.12, f); }
Srgb curedConcreteColor(const ConcretePreset& c, double days) {
    return blend(scaled(c.base, 0.55), c.base, concreteCureFraction(days)); }
double concreteCarbonationFraction(const ConcretePreset& c, double years) {
    if (years <= 0.0) return 0.0;
    return std::min(1.0, carbonationK(c) * std::sqrt(years)); }
double yearsForConcreteCarbonation(const ConcretePreset& c, double f) {
    if (f <= 0.0) return 0.0;
    if (f > 1.0) return kNaN;
    const double r = f / carbonationK(c);
    return r * r; }
Srgb carbonatedConcreteColor(const ConcretePreset& c, double years) {
    return blend(c.base, {0.78,0.74,0.66}, 0.45 * concreteCarbonationFraction(c, years)); }
double concreteRustFraction(double mo, double e) { return expFrac(0.04 * (0.2 + clamp01(e)), mo); }
double monthsForConcreteRust(double f, double e) { return expInv(0.04 * (0.2 + clamp01(e)), f); }
Srgb rustStainedConcreteColor(const ConcretePreset& c, double mo, double e) {
    return blend(c.base, {0.58,0.30,0.14}, 0.7 * concreteRustFraction(mo, e)); }
Srgb groundConcreteColor(const ConcretePreset& c, double grind01) {
    return blend(c.base, {0.48,0.44,0.40}, clamp01(grind01) * clamp01(c.aggregate01)); }
double concreteStoneFactor(int i, double amount01) {
    return 1.0 + clamp01(amount01) * (2.0 * hash01(i) - 1.0); }
Srgb concreteStoneColor(const ConcretePreset& c, int i, double a) {
    return scaled(c.base, concreteStoneFactor(i, a)); }
double concreteGlossWidthDeg(const ConcretePreset& c) { return 45.0 + 35.0 * clamp01(c.porosity01); }
Srgb concreteHighlightColor(const ConcretePreset& c, double angle) {
    return highlight(c.base, concreteGlossWidthDeg(c), 0.12, angle); }
std::string explainConcrete(const ConcretePreset& c) {
    std::ostringstream os;
    os << c.name << ": scenic cast concrete, aggregate "
       << static_cast<int>(std::lround(clamp01(c.aggregate01) * 100.0))
       << "%; curing lightens it, carbonation creeps with sqrt(time), steel rust-stains. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color20
