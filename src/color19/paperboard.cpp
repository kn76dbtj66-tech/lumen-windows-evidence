// LUMEN color19 — scenic paper / cardboard model. Virtual, not calibrated.
#include "lumen/color19/paperboard.hpp"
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

std::vector<PaperPreset> paperPresets() { return {
    {"kraft cardboard", {0.62,0.46,0.30}, 0.85, 0.80},
    {"corrugated board", {0.68,0.52,0.34}, 1.00, 0.85},
    {"white card stock", {0.94,0.93,0.90}, 0.00, 0.55},
    {"newsprint", {0.82,0.80,0.74}, 0.00, 0.90},
    {"grey chipboard", {0.52,0.50,0.48}, 0.15, 0.70},
    {"black mount board", {0.10,0.10,0.11}, 0.00, 0.45},
    {"manila folder board", {0.76,0.62,0.40}, 0.05, 0.65},
    {"blue backdrop paper", {0.30,0.44,0.70}, 0.00, 0.60}}; }
std::optional<PaperPreset> paperByName(const std::string& n) {
    for (const auto& p : paperPresets()) if (n == p.name) return p;
    return std::nullopt; }
PaperMatch nearestPaper(const Srgb& c) {
    PaperMatch best{paperPresets().front(), kInf, kInf};
    for (const auto& p : paperPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.paper = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double fluteShadingFactor(const PaperPreset& p, double x01, double flutesAcross) {
    if (!(flutesAcross > 0.0)) return 1.0;
    const double phase = 2.0 * 3.14159265358979323846 * flutesAcross * clamp01(x01);
    return 1.0 - clamp01(p.flute01) * 0.35 * (0.5 - 0.5 * std::cos(phase)); }
Srgb flutedPaperColor(const PaperPreset& p, double x, double n) {
    return scaled(p.base, fluteShadingFactor(p, x, n)); }
double paperWarpFraction(const PaperPreset& p, double humidity01, double hours) {
    const double rh = clamp01(humidity01);
    return rh * rh * expFrac((0.3 + clamp01(p.absorbency01)) / 12.0, hours); }
double hoursForPaperWarp(const PaperPreset& p, double humidity01, double f) {
    const double rh = clamp01(humidity01);
    if (f <= 0.0) return 0.0;
    if (rh <= 0.0) return kInf;
    return expInv((0.3 + clamp01(p.absorbency01)) / 12.0, f / (rh * rh)); }
Srgb cockledPaperColor(const PaperPreset& p, double humidity01, double hours) {
    return blend(p.base, scaled(p.base, 0.72), 0.55 * paperWarpFraction(p, humidity01, hours)); }
double paperYellowingFraction(double y, double l) { return expFrac(0.06 * (0.15 + clamp01(l)), y); }
double yearsForPaperYellowing(double f, double l) { return expInv(0.06 * (0.15 + clamp01(l)), f); }
Srgb yellowedPaperColor(const PaperPreset& p, double y, double l) {
    return blend(p.base, {0.84,0.68,0.38}, 0.6 * paperYellowingFraction(y, l)); }
double paperFoxingFraction(double y, double h) { return expFrac(0.03 * (0.2 + clamp01(h)), y); }
double yearsForPaperFoxing(double f, double h) { return expInv(0.03 * (0.2 + clamp01(h)), f); }
Srgb foxedPaperColor(const PaperPreset& p, double y, double h) {
    return blend(p.base, {0.48,0.32,0.18}, 0.5 * paperFoxingFraction(y, h)); }
Srgb paperEdgeColor(const PaperPreset& p, double core01) {
    return blend(p.base, {0.62,0.48,0.32}, clamp01(core01)); }
double paperGlossWidthDeg(const PaperPreset& p) { return 70.0 - 20.0 * clamp01(p.flute01); }
Srgb paperHighlightColor(const PaperPreset& p, double angle) {
    return highlight(p.base, paperGlossWidthDeg(p), 0.07, angle); }
std::string explainPaper(const PaperPreset& p) {
    std::ostringstream os;
    os << p.name << ": scenic paper/cardboard, flute "
       << static_cast<int>(std::lround(clamp01(p.flute01) * 100.0))
       << "%; humidity cockles it, age yellows and foxes it, cut "
          "edges show the core. Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color19
