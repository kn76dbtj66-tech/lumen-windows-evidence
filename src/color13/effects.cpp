// LUMEN color13 — psychophysical hue/colourfulness effects (parametric
// planning models with documented invariants). Virtual colours only.
#include "lumen/color13/effects.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::color13 {
namespace {
constexpr double kPi = 3.14159265358979323846;
// Zero at invariant hues 60 (yellow) and 240 (blue), peak midway.
double invariantWave(double hueDeg) {
    return std::sin(2.0 * kPi * (color::normalizeHueDeg(hueDeg) - 60.0) / 360.0);
}
Srgb rotateHue(const Srgb& c, double shiftDeg) {
    color::Hsv hsv = color::srgbToHsv(c);
    if (hsv.s <= 1e-9) return c; // greys have no hue to shift
    hsv.hDeg = color::normalizeHueDeg(hsv.hDeg + shiftDeg);
    return color::hsvToSrgb(hsv);
}
} // namespace

double bezoldBruckeShiftDeg(double hueDeg, double intensityRatio) {
    if (!(intensityRatio > 0.0)) return 0.0;
    const double decades = color::clampd(std::log10(intensityRatio), -2.0, 2.0);
    // Brighter: reds move toward yellow, greens toward yellow/blue away
    // from the invariant hues; sign set by the invariant wave.
    return -12.0 * decades * invariantWave(hueDeg);
}

Srgb bezoldBruckeAppearance(const Srgb& color, double intensityRatio) {
    const double hue = color::srgbToHsv(color).hDeg;
    return rotateHue(color, bezoldBruckeShiftDeg(hue, intensityRatio));
}

double abneyShiftDeg(double hueDeg, double desaturation) {
    const double d = color::clamp01(desaturation);
    return 18.0 * d * invariantWave(hueDeg);
}

Srgb abneyAppearance(const Srgb& color, double desaturation) {
    const double d = color::clamp01(desaturation);
    const double hue = color::srgbToHsv(color).hDeg;
    const Srgb shifted = rotateHue(color, abneyShiftDeg(hue, d));
    const LinearRgb lin = shifted.toLinear() * (1.0 - d) +
                          LinearRgb{1, 1, 1} * d;
    return Srgb::fromLinear(lin);
}

double huntColourfulnessFactor(double luminance, double referenceLuminance) {
    const double l = std::max(luminance, 0.0);
    const double ref = std::max(referenceLuminance, 1e-9);
    return color::clampd(std::pow((l + 5.0) / (ref + 5.0), 0.3), 0.3, 2.0);
}

double chromaForConstantColourfulness(double referenceChroma, double luminance,
                                      double referenceLuminance) {
    return referenceChroma /
           huntColourfulnessFactor(luminance, referenceLuminance);
}

Srgb huntAppearance(const Srgb& color, double luminance,
                    double referenceLuminance) {
    Lab lab = color::srgbToLab(color);
    const double f = huntColourfulnessFactor(luminance, referenceLuminance);
    lab.a *= f;
    lab.b *= f;
    return color::labToSrgb(lab);
}

double helmholtzKohlrauschFactor(const Srgb& color) {
    const color::Lch lch = color::labToLch(color::srgbToLab(color));
    // Strongest for saturated blue/violet, weakest for yellow-green.
    const double hueBoost =
        0.7 + 0.3 * std::cos((lch.hDeg - 270.0) * kPi / 180.0);
    return color::clampd(1.0 + 0.012 * lch.c * hueBoost, 1.0, 1.65);
}

double equivalentGreyLuminance(const Srgb& color, double luminance) {
    return luminance * helmholtzKohlrauschFactor(color);
}

Lab simultaneousContrastLab(const Lab& patch, const Lab& surround, double strength) {
    const double s = color::clamp01(strength);
    Lab out = patch;
    out.l += 0.10 * s * (patch.l - surround.l);
    out.a += 0.35 * s * (patch.a - surround.a);
    out.b += 0.35 * s * (patch.b - surround.b);
    return out;
}

Srgb simultaneousContrastAppearance(const Srgb& patch, const Srgb& surround,
                                    double strength) {
    return color::labToSrgb(simultaneousContrastLab(
        color::srgbToLab(patch), color::srgbToLab(surround), strength));
}

double inducedHueDeg(double surroundHueDeg) {
    return color::normalizeHueDeg(surroundHueDeg + 180.0);
}

double crispeningFactor(double patchLightness, double backgroundLightness) {
    const double d = (patchLightness - backgroundLightness) / 15.0;
    return 1.0 + 0.8 * std::exp(-d * d);
}

double perceivedLightnessDifference(double l1, double l2, double backgroundL) {
    return std::abs(l1 - l2) * crispeningFactor(0.5 * (l1 + l2), backgroundL);
}

std::string explainEffects(const Srgb& color, double intensityRatio,
                           double luminance) {
    std::ostringstream os;
    const double hue = color::srgbToHsv(color).hDeg;
    os << color.toHex() << " at " << intensityRatio << "x intensity shifts hue by "
       << bezoldBruckeShiftDeg(hue, intensityRatio)
       << " deg (Bezold-Bruecke); at luminance " << luminance
       << " colourfulness factor " << huntColourfulnessFactor(luminance)
       << " (Hunt); saturated-brightness factor "
       << helmholtzKohlrauschFactor(color)
       << " (Helmholtz-Kohlrausch). Parametric planning model.";
    return os.str();
}

} // namespace lumen::color13
