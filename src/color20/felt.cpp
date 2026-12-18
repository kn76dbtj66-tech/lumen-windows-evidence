// LUMEN color20 — wool felt model. Virtual, not calibrated.
#include "lumen/color20/felt.hpp"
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
double fadeRate(const FeltPreset& f, double e) {
    return 0.06 * (0.2 + clamp01(e)) * (1.2 - clamp01(f.dyeFastness01)); }
} // namespace

std::vector<FeltPreset> feltPresets() { return {
    {"charcoal felt", {0.20,0.20,0.22}, 0.55, 0.80},
    {"crimson felt", {0.58,0.12,0.16}, 0.60, 0.45},
    {"billiard green felt", {0.10,0.38,0.22}, 0.35, 0.70},
    {"royal blue felt", {0.14,0.22,0.55}, 0.55, 0.60},
    {"mustard felt", {0.78,0.58,0.16}, 0.65, 0.40},
    {"natural undyed felt", {0.76,0.70,0.60}, 0.85, 0.95},
    {"magenta craft felt", {0.72,0.20,0.48}, 0.50, 0.30},
    {"slate grey felt", {0.42,0.46,0.50}, 0.60, 0.75}}; }
std::optional<FeltPreset> feltByName(const std::string& n) {
    for (const auto& p : feltPresets()) if (n == p.name) return p;
    return std::nullopt; }
FeltMatch nearestFelt(const Srgb& c) {
    FeltMatch best{feltPresets().front(), kInf, kInf};
    for (const auto& p : feltPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.felt = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double feltCompressionFactor(const FeltPreset& f, double pressure01) {
    return 1.0 + 0.3 * clamp01(pressure01) * (1.0 - 0.5 * clamp01(f.loft01)); }
double feltPressureForFactor(const FeltPreset& f, double factor) {
    return (factor - 1.0) / (0.3 * (1.0 - 0.5 * clamp01(f.loft01))); }
Srgb compressedFeltColor(const FeltPreset& f, double p) {
    return scaled(f.base, feltCompressionFactor(f, p)); }
double feltFadeFraction(const FeltPreset& f, double y, double e) { return expFrac(fadeRate(f, e), y); }
double yearsForFeltFade(const FeltPreset& f, double frac, double e) { return expInv(fadeRate(f, e), frac); }
Srgb fadedFeltColor(const FeltPreset& f, double y, double e) {
    return blend(f.base, {0.84,0.82,0.78}, 0.65 * feltFadeFraction(f, y, e)); }
double feltPillFraction(const FeltPreset& f, double h) {
    return expFrac(0.02 * (0.4 + clamp01(f.loft01)), h); }
double hoursForFeltPill(const FeltPreset& f, double frac) {
    return expInv(0.02 * (0.4 + clamp01(f.loft01)), frac); }
Srgb pilledFeltColor(const FeltPreset& f, double h) {
    return blend(f.base, {0.62,0.62,0.60}, 0.5 * feltPillFraction(f, h)); }
double feltMottleFactor(int i, double amount01) {
    return 1.0 + clamp01(amount01) * (2.0 * hash01(i) - 1.0); }
Srgb feltMottleColor(const FeltPreset& f, int i, double a) { return scaled(f.base, feltMottleFactor(i, a)); }
double feltGlossWidthDeg(const FeltPreset& f) { return 65.0 + 25.0 * clamp01(f.loft01); }
Srgb feltHighlightColor(const FeltPreset& f, double angle) {
    return highlight(f.base, feltGlossWidthDeg(f), 0.06, angle); }
std::string explainFelt(const FeltPreset& f) {
    std::ostringstream os;
    os << f.name << ": wool felt, loft "
       << static_cast<int>(std::lround(clamp01(f.loft01) * 100.0))
       << "%; compression sheens it, light fades the dye, wear pills it. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color20
