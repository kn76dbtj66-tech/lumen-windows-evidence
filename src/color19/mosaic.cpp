// LUMEN color19 — scenic tile mosaic model. Virtual, not calibrated.
#include "lumen/color19/mosaic.hpp"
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

std::vector<MosaicPreset> mosaicPresets() { return {
    {"cobalt glass mosaic", {0.10,0.22,0.62}, 0.90, 0.25},
    {"turquoise mosaic", {0.14,0.62,0.60}, 0.85, 0.30},
    {"gold smalti mosaic", {0.78,0.58,0.18}, 0.70, 0.35},
    {"terracotta mosaic", {0.66,0.34,0.22}, 0.25, 0.30},
    {"marble white mosaic", {0.90,0.88,0.84}, 0.55, 0.15},
    {"slate mosaic", {0.30,0.34,0.38}, 0.20, 0.20},
    {"emerald mosaic", {0.08,0.46,0.30}, 0.88, 0.28},
    {"rose mosaic", {0.82,0.48,0.52}, 0.80, 0.22}}; }
std::optional<MosaicPreset> mosaicByName(const std::string& n) {
    for (const auto& p : mosaicPresets()) if (n == p.name) return p;
    return std::nullopt; }
MosaicMatch nearestMosaic(const Srgb& c) {
    MosaicMatch best{mosaicPresets().front(), kInf, kInf};
    for (const auto& p : mosaicPresets()) {
        const double d = color::deltaE2000Srgb(c, p.base);
        if (d < best.deltaE) { best.runnerUpDeltaE = best.deltaE; best.mosaic = p; best.deltaE = d; }
        else if (d < best.runnerUpDeltaE) best.runnerUpDeltaE = d; }
    return best; }
double groutFraction(double tileMm, double groutMm) {
    if (!(tileMm > 0.0)) return 1.0;
    if (!(groutMm > 0.0)) return 0.0;
    const double r = tileMm / (tileMm + groutMm);
    return 1.0 - r * r; }
double groutWidthForFraction(double tileMm, double f) {
    if (f <= 0.0) return 0.0;
    if (f >= 1.0 || !(tileMm > 0.0)) return kInf;
    return tileMm * (1.0 / std::sqrt(1.0 - f) - 1.0); }
Srgb mosaicAverageColor(const MosaicPreset& m, double tile, double grout, const Srgb& g) {
    return blend(m.base, g, groutFraction(tile, grout)); }
double mosaicTileFactor(const MosaicPreset& m, int i) {
    return 1.0 + clamp01(m.variation01) * (2.0 * hash01(i + 7919) - 1.0); }
Srgb mosaicTileColor(const MosaicPreset& m, int i) { return scaled(m.base, mosaicTileFactor(m, i)); }
double groutStainFraction(double months, double e) { return expFrac(0.04 * (0.25 + clamp01(e)), months); }
double monthsForGroutStain(double f, double e) { return expInv(0.04 * (0.25 + clamp01(e)), f); }
Srgb stainedGroutColor(const Srgb& g, double months, double e) {
    return blend(g, {0.42,0.36,0.28}, 0.7 * groutStainFraction(months, e)); }
Srgb stainedMosaicColor(const MosaicPreset& m, double tile, double grout,
                        const Srgb& g, double months, double e) {
    return mosaicAverageColor(m, tile, grout, stainedGroutColor(g, months, e)); }
Srgb damagedMosaicColor(const MosaicPreset& m, double tile, double grout,
                        const Srgb& g, double missing01, const Srgb& substrate) {
    return blend(mosaicAverageColor(m, tile, grout, g), substrate, clamp01(missing01)); }
double mosaicGlossWidthDeg(const MosaicPreset& m) { return 65.0 - 50.0 * clamp01(m.glaze01); }
Srgb mosaicHighlightColor(const MosaicPreset& m, double angle) {
    return highlight(m.base, mosaicGlossWidthDeg(m), 0.06 + 0.45 * clamp01(m.glaze01), angle); }
std::string explainMosaic(const MosaicPreset& m) {
    std::ostringstream os;
    os << m.name << ": scenic tile mosaic, glaze "
       << static_cast<int>(std::lround(clamp01(m.glaze01) * 100.0))
       << "%; grout fraction follows tile geometry, tiles vary, "
          "grout stains. Virtual/parametric, not calibrated.";
    return os.str(); }

} // namespace lumen::color19
