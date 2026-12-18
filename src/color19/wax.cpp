// LUMEN color19 — faux candle wax model. Virtual, not calibrated.
#include "lumen/color19/wax.hpp"
#include <cmath>
#include <limits>
#include <sstream>
namespace lumen::color19 {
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
Srgb highlight(const Srgb& base, double width, double amount, double angle) {
    const double fall = std::exp(-std::pow(angle / width, 2.0));
    const double a = amount * fall;
    return Srgb::fromLinear(base.toLinear() + base.toLinear() * a +
                            LinearRgb{1, 1, 1} * (0.25 * a));
}
} // namespace

std::vector<WaxPreset> waxPresets() { return {
    {"ivory pillar wax", {0.92,0.88,0.78}, 0.75, 58.0, 0.45},
    {"white taper wax", {0.96,0.94,0.90}, 0.65, 55.0, 0.55},
    {"beeswax amber", {0.82,0.60,0.26}, 0.80, 62.0, 0.40},
    {"red altar wax", {0.62,0.10,0.12}, 0.55, 56.0, 0.60},
    {"black wax", {0.10,0.09,0.10}, 0.15, 57.0, 0.65},
    {"translucent gel wax", {0.88,0.90,0.92}, 0.95, 45.0, 0.85},
    {"soy cream wax", {0.90,0.84,0.72}, 0.60, 48.0, 0.30},
    {"blue wax", {0.22,0.34,0.66}, 0.50, 56.0, 0.55}}; }
std::optional<WaxPreset> waxByName(const std::string& n) {
    for (const auto& p : waxPresets()) if (n == p.name) return p;
    return std::nullopt; }
WaxMatch nearestWax(const Srgb& c) {
    WaxMatch best{waxPresets().front(), kInf, kInf};
    for (const auto& p : waxPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.wax = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double waxGlowFraction(const WaxPreset& w, double mm) {
    if (!(mm > 0.0)) return clamp01(w.translucency01);
    return clamp01(w.translucency01) * std::exp(-mm / 6.0); }
double thicknessForWaxGlow(const WaxPreset& w, double f) {
    const double tr = clamp01(w.translucency01);
    if (f <= 0.0) return kInf;
    if (f >= tr) return 0.0;
    return -6.0 * std::log(f / tr); }
Srgb backlitWaxColor(const WaxPreset& w, double mm) {
    const Srgb glow = scaled(blend(w.base, {1.0,0.72,0.38}, 0.45), 1.5);
    return blend(scaled(w.base, 0.55), glow, waxGlowFraction(w, mm)); }
double meltPoolFraction(const WaxPreset& w, double t) {
    return 1.0 / (1.0 + std::exp(-(t - w.meltPointC) / 3.0)); }
double temperatureForMeltPool(const WaxPreset& w, double f) {
    if (f <= 0.0) return -kInf;
    if (f >= 1.0) return kInf;
    return w.meltPointC + 3.0 * std::log(f / (1.0 - f)); }
Srgb moltenWaxColor(const WaxPreset& w, double t) {
    return blend(w.base, scaled(w.base, 1.25), 0.7 * meltPoolFraction(w, t)); }
double waxSootFraction(double h, double d) { return expFrac(0.04 * (0.3 + clamp01(d)), h); }
double hoursForWaxSoot(double f, double d) { return expInv(0.04 * (0.3 + clamp01(d)), f); }
Srgb sootyWaxColor(const WaxPreset& w, double h, double d) {
    return blend(w.base, {0.16,0.15,0.14}, 0.65 * waxSootFraction(h, d)); }
double waxDripCoverage(double density) { return expFrac(0.8, density); }
double dripsForWaxCoverage(double f) { return expInv(0.8, f); }
Srgb waxDripColor(const WaxPreset& w, double density) {
    return blend(w.base, scaled(w.base, 1.18), 0.6 * waxDripCoverage(density)); }
double waxGlossWidthDeg(const WaxPreset& w) { return 60.0 - 42.0 * clamp01(w.gloss01); }
Srgb waxHighlightColor(const WaxPreset& w, double angle) {
    return highlight(w.base, waxGlossWidthDeg(w), 0.10 + 0.40 * clamp01(w.gloss01), angle); }
std::string explainWax(const WaxPreset& w) {
    std::ostringstream os;
    os << w.name << ": faux candle wax, translucency "
       << static_cast<int>(std::lround(clamp01(w.translucency01) * 100.0))
       << "%; backlit glow fades with thickness, melt pool is a "
          "parametric logistic, soot darkens. Virtual/parametric, "
          "not calibrated.";
    return os.str(); }

} // namespace lumen::color19
