// LUMEN color19 — scenic cork & bark model. Virtual, not calibrated.
#include "lumen/color19/cork.hpp"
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

std::vector<CorkPreset> corkPresets() { return {
    {"natural cork sheet", {0.72,0.55,0.36}, 0.35, 0.60},
    {"dark toasted cork", {0.42,0.28,0.16}, 0.45, 0.55},
    {"oak bark", {0.38,0.28,0.18}, 0.90, 0.70},
    {"pine bark plates", {0.48,0.30,0.18}, 0.85, 0.65},
    {"birch bark", {0.85,0.82,0.74}, 0.55, 0.40},
    {"charred bark", {0.12,0.10,0.09}, 0.80, 0.75},
    {"mossy bark", {0.34,0.42,0.24}, 0.75, 0.85},
    {"bleached drift cork", {0.80,0.70,0.54}, 0.40, 0.50}}; }
std::optional<CorkPreset> corkByName(const std::string& n) {
    for (const auto& p : corkPresets()) if (n == p.name) return p;
    return std::nullopt; }
CorkMatch nearestCork(const Srgb& c) {
    CorkMatch best{corkPresets().front(), kInf, kInf};
    for (const auto& p : corkPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.cork = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double fissureShadingFactor(const CorkPreset& c, double depth01) {
    return 1.0 - 0.5 * clamp01(c.fissure01) * clamp01(depth01); }
double fissureDepthForFactor(const CorkPreset& c, double factor) {
    const double swing = 0.5 * clamp01(c.fissure01);
    if (swing <= 0.0) return factor == 1.0 ? 0.0 : kInf;
    return (1.0 - factor) / swing; }
Srgb corkFissureColor(const CorkPreset& c, double d) { return scaled(c.base, fissureShadingFactor(c, d)); }
double corkMoistureFraction(const CorkPreset& c, double h) { return expFrac(0.25 * (0.3 + clamp01(c.porosity01)), h); }
double hoursForCorkMoisture(const CorkPreset& c, double f) { return expInv(0.25 * (0.3 + clamp01(c.porosity01)), f); }
Srgb wetCorkColor(const CorkPreset& c, double h) {
    return blend(c.base, scaled(c.base, 0.5), 0.8 * corkMoistureFraction(c, h)); }
double corkBleachFraction(double y, double e) { return expFrac(0.08 * (0.2 + clamp01(e)), y); }
double yearsForCorkBleach(double f, double e) { return expInv(0.08 * (0.2 + clamp01(e)), f); }
Srgb bleachedCorkColor(const CorkPreset& c, double y, double e) {
    return blend(c.base, {0.82,0.74,0.60}, 0.55 * corkBleachFraction(y, e)); }
double corkGranuleFactor(int i, double amount01) {
    return 1.0 + clamp01(amount01) * (2.0 * hash01(i) - 1.0); }
Srgb corkGranuleColor(const CorkPreset& c, int i, double a) { return scaled(c.base, corkGranuleFactor(i, a)); }
double corkGlossWidthDeg(const CorkPreset& c) { return 55.0 + 35.0 * clamp01(c.porosity01); }
Srgb corkHighlightColor(const CorkPreset& c, double angle) {
    return highlight(c.base, corkGlossWidthDeg(c), 0.10, angle); }
std::string explainCork(const CorkPreset& c) {
    std::ostringstream os;
    os << c.name << ": scenic cork/bark, fissure "
       << static_cast<int>(std::lround(clamp01(c.fissure01) * 100.0))
       << "%; fissures shade it, moisture darkens, sun bleaches. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color19
