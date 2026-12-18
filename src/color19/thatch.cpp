// LUMEN color19 — scenic thatch / straw model. Virtual, not calibrated.
#include "lumen/color19/thatch.hpp"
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

std::vector<ThatchPreset> thatchPresets() { return {
    {"fresh wheat straw", {0.82,0.68,0.34}, 0.85, 0.45},
    {"golden reed thatch", {0.72,0.56,0.28}, 0.90, 0.60},
    {"weathered grey thatch", {0.52,0.48,0.40}, 0.70, 0.65},
    {"dark heather thatch", {0.40,0.30,0.22}, 0.55, 0.90},
    {"palm leaf thatch", {0.55,0.52,0.28}, 0.80, 0.75},
    {"bamboo thatch", {0.68,0.60,0.36}, 0.95, 0.50},
    {"mossy old thatch", {0.42,0.46,0.30}, 0.60, 0.85},
    {"bleached raffia", {0.86,0.76,0.52}, 0.75, 0.35}}; }
std::optional<ThatchPreset> thatchByName(const std::string& n) {
    for (const auto& p : thatchPresets()) if (n == p.name) return p;
    return std::nullopt; }
ThatchMatch nearestThatch(const Srgb& c) {
    ThatchMatch best{thatchPresets().front(), kInf, kInf};
    for (const auto& p : thatchPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.thatch = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double strandShadingFactor(const ThatchPreset& t, double angleDeg) {
    const double rad = angleDeg * 3.14159265358979323846 / 180.0;
    return 1.0 + 0.28 * clamp01(t.strand01) * std::cos(2.0 * rad); }
double strandAngleForFactor(const ThatchPreset& t, double factor) {
    const double swing = 0.28 * clamp01(t.strand01);
    if (swing <= 0.0) return std::numeric_limits<double>::quiet_NaN();
    const double c = (factor - 1.0) / swing;
    if (c < -1.0 || c > 1.0) return std::numeric_limits<double>::quiet_NaN();
    return 0.5 * std::acos(c) * 180.0 / 3.14159265358979323846; }
Srgb thatchStrandColor(const ThatchPreset& t, double a) { return scaled(t.base, strandShadingFactor(t, a)); }
double thatchWeatheringFraction(double y, double e) { return expFrac(0.12 * (0.25 + clamp01(e)), y); }
double yearsForThatchWeathering(double f, double e) { return expInv(0.12 * (0.25 + clamp01(e)), f); }
Srgb weatheredThatchColor(const ThatchPreset& t, double y, double e) {
    return blend(t.base, {0.50,0.47,0.41}, 0.7 * thatchWeatheringFraction(y, e)); }
double thatchSaturationFraction(const ThatchPreset& t, double mm) {
    return expFrac((0.5 + clamp01(t.coarseness01)) / 8.0, mm); }
double rainForThatchSaturation(const ThatchPreset& t, double f) {
    return expInv((0.5 + clamp01(t.coarseness01)) / 8.0, f); }
Srgb wetThatchColor(const ThatchPreset& t, double mm) {
    return blend(t.base, scaled(t.base, 0.45), 0.85 * thatchSaturationFraction(t, mm)); }
double thatchDryingFraction(double h, double s) { return expFrac(0.1 + 0.3 * clamp01(s), h); }
double hoursForThatchDrying(double f, double s) { return expInv(0.1 + 0.3 * clamp01(s), f); }
Srgb dryingThatchColor(const ThatchPreset& t, double mm, double h, double s) {
    return blend(wetThatchColor(t, mm), t.base, thatchDryingFraction(h, s)); }
double thatchMossFraction(double m, double sh) { return expFrac(0.05 * (0.2 + clamp01(sh)), m); }
double monthsForThatchMoss(double f, double sh) { return expInv(0.05 * (0.2 + clamp01(sh)), f); }
Srgb mossyThatchColor(const ThatchPreset& t, double m, double sh) {
    return blend(t.base, {0.28,0.42,0.20}, 0.85 * thatchMossFraction(m, sh)); }
double thatchGlossWidthDeg(const ThatchPreset& t) { return 30.0 + 45.0 * clamp01(t.coarseness01); }
Srgb thatchHighlightColor(const ThatchPreset& t, double angle) {
    return highlight(t.base, thatchGlossWidthDeg(t), 0.08 + 0.18 * clamp01(t.strand01), angle); }
std::string explainThatch(const ThatchPreset& t) {
    std::ostringstream os;
    os << t.name << ": scenic thatch, strand alignment "
       << static_cast<int>(std::lround(clamp01(t.strand01) * 100.0))
       << "%; weathers grey, rain darkens then dries, moss greens it. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color19
