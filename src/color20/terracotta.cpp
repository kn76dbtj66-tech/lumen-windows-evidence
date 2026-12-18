// LUMEN color20 — unglazed terracotta model. Virtual, not calibrated.
#include "lumen/color20/terracotta.hpp"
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
} // namespace

std::vector<TerracottaPreset> terracottaPresets() { return {
    {"classic red clay", {0.66,0.34,0.22}, 0.65, 0.80},
    {"pale buff clay", {0.78,0.58,0.40}, 0.70, 0.35},
    {"dark iron clay", {0.44,0.24,0.16}, 0.55, 0.95},
    {"rose terracotta", {0.72,0.44,0.34}, 0.60, 0.55},
    {"grey stoneware clay", {0.52,0.48,0.44}, 0.35, 0.25},
    {"white earthenware", {0.86,0.80,0.72}, 0.75, 0.10},
    {"chocolate clay", {0.36,0.22,0.15}, 0.50, 0.70},
    {"sandy grog clay", {0.70,0.52,0.36}, 0.80, 0.45}}; }
std::optional<TerracottaPreset> terracottaByName(const std::string& n) {
    for (const auto& p : terracottaPresets()) if (n == p.name) return p;
    return std::nullopt; }
TerracottaMatch nearestTerracotta(const Srgb& c) {
    TerracottaMatch best{terracottaPresets().front(), kInf, kInf};
    for (const auto& p : terracottaPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.terracotta = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double terracottaKilnFraction(double tempC) {
    return 1.0 / (1.0 + std::exp(-(tempC - 1000.0) / 60.0)); }
double tempForTerracottaKiln(double f) {
    if (f <= 0.0) return -kInf;
    if (f >= 1.0) return kInf;
    return 1000.0 + 60.0 * std::log(f / (1.0 - f)); }
Srgb firedTerracottaColor(const TerracottaPreset& t, double tempC) {
    const double f = terracottaKilnFraction(tempC);
    const Srgb pale = blend(t.base, {0.88,0.78,0.66}, 0.65);
    const Srgb dark = blend(t.base, {0.30,0.16,0.11}, 0.35 + 0.4 * clamp01(t.iron01));
    return f < 0.5 ? blend(pale, t.base, f * 2.0) : blend(t.base, dark, (f - 0.5) * 2.0); }
double terracottaAbsorbFraction(const TerracottaPreset& t, double m) {
    return expFrac(0.08 * (0.2 + clamp01(t.porosity01)), m); }
double minutesForTerracottaAbsorb(const TerracottaPreset& t, double f) {
    return expInv(0.08 * (0.2 + clamp01(t.porosity01)), f); }
Srgb wetTerracottaColor(const TerracottaPreset& t, double m) {
    return blend(t.base, scaled(t.base, 0.5), 0.85 * terracottaAbsorbFraction(t, m)); }
double terracottaEfflorescenceFraction(const TerracottaPreset& t, double mo) {
    return expFrac(0.05 * (0.3 + clamp01(t.porosity01)), mo); }
double monthsForTerracottaEfflorescence(const TerracottaPreset& t, double f) {
    return expInv(0.05 * (0.3 + clamp01(t.porosity01)), f); }
Srgb efflorescedTerracottaColor(const TerracottaPreset& t, double mo) {
    return blend(t.base, {0.92,0.90,0.86}, 0.6 * terracottaEfflorescenceFraction(t, mo)); }
double terracottaChipFactor(double depth01) { return 1.0 + 0.3 * clamp01(depth01); }
double terracottaChipDepthForFactor(double factor) { return (factor - 1.0) / 0.3; }
Srgb chippedTerracottaColor(const TerracottaPreset& t, double d) {
    return blend(t.base, {0.84,0.68,0.52}, 0.7 * clamp01(d)); }
double terracottaSpeckleFactor(int i, double amount01) {
    return 1.0 + clamp01(amount01) * (2.0 * hash01(i) - 1.0); }
Srgb terracottaSpeckleColor(const TerracottaPreset& t, int i, double a) {
    return scaled(t.base, terracottaSpeckleFactor(i, a)); }
double terracottaGlossWidthDeg(const TerracottaPreset& t) { return 50.0 + 35.0 * clamp01(t.porosity01); }
Srgb terracottaHighlightColor(const TerracottaPreset& t, double angle) {
    return highlight(t.base, terracottaGlossWidthDeg(t), 0.10, angle); }
std::string explainTerracotta(const TerracottaPreset& t) {
    std::ostringstream os;
    os << t.name << ": unglazed terracotta, porosity "
       << static_cast<int>(std::lround(clamp01(t.porosity01) * 100.0))
       << "%; kiln heat deepens it, water darkens, salts bloom white. "
          "Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color20
