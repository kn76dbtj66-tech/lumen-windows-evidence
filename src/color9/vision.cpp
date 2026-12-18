// LUMEN color9 — human vision & luminance adaptation (see vision.hpp).
#include "lumen/color9/vision.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::color9 {
namespace {

double sane(double v, double fallback = 0.0) { return std::isfinite(v) ? v : fallback; }
double clamp(double v, double lo, double hi) { return std::min(hi, std::max(lo, v)); }

// Asymmetric Gaussian: narrower on the short-wave side, as in real V(lambda).
double asymGauss(double x, double peak, double sigmaLo, double sigmaHi) {
    if (x < 360.0 || x > 830.0) return 0.0;
    const double s = x < peak ? sigmaLo : sigmaHi;
    const double d = (x - peak) / s;
    return std::exp(-0.5 * d * d);
}

} // namespace

const char* adaptationRegimeName(AdaptationRegime r) {
    switch (r) {
        case AdaptationRegime::Scotopic: return "scotopic";
        case AdaptationRegime::Mesopic: return "mesopic";
        case AdaptationRegime::Photopic: return "photopic";
    }
    return "photopic";
}

AdaptationRegime regimeForLuminance(double luminanceCdM2) {
    const double l = std::max(0.0, sane(luminanceCdM2));
    if (l < 0.005) return AdaptationRegime::Scotopic;
    if (l <= 5.0) return AdaptationRegime::Mesopic;
    return AdaptationRegime::Photopic;
}

double photopicEfficiency(double wavelengthNm) {
    return asymGauss(sane(wavelengthNm), 555.0, 42.0, 48.0);
}
double scotopicEfficiency(double wavelengthNm) {
    return asymGauss(sane(wavelengthNm), 507.0, 38.0, 44.0);
}

double mesopicCoefficient(double adaptationLuminanceCdM2) {
    const double l = std::max(1e-9, sane(adaptationLuminanceCdM2, 1e-9));
    // CIE 191: m = 0.7670 + 0.3334 * log10(Lmes), clamped to [0,1].
    return clamp(0.7670 + 0.3334 * std::log10(l), 0.0, 1.0);
}

double mesopicEfficiency(double wavelengthNm, double adaptationLuminanceCdM2) {
    const double m = mesopicCoefficient(adaptationLuminanceCdM2);
    return m * photopicEfficiency(wavelengthNm) +
           (1.0 - m) * scotopicEfficiency(wavelengthNm);
}

double peakSensitivityNm(double adaptationLuminanceCdM2) {
    const double m = mesopicCoefficient(adaptationLuminanceCdM2);
    return 507.0 + m * (555.0 - 507.0);
}

double purkinjeGain(double wavelengthNm, double adaptationLuminanceCdM2) {
    const double phot = photopicEfficiency(wavelengthNm);
    if (phot <= 1e-12) return 1.0;
    return mesopicEfficiency(wavelengthNm, adaptationLuminanceCdM2) / phot;
}

double pupilDiameterMm(double luminanceCdM2, double ageYears) {
    const double l = std::max(1e-6, sane(luminanceCdM2, 1e-6));
    // Moon-Spencer form: d = 4.9 - 3*tanh(0.4*log10(L)).
    double d = 4.9 - 3.0 * std::tanh(0.4 * std::log10(l));
    const double age = clamp(sane(ageYears, 30.0), 5.0, 100.0);
    if (age > 20.0) d -= (age - 20.0) * 0.012; // senile miosis
    return clamp(d, 2.0, 8.0);
}

double retinalIlluminanceTd(double luminanceCdM2, double pupilMm) {
    const double d = clamp(sane(pupilMm), 0.0, 12.0);
    const double area = 3.141592653589793 * d * d / 4.0;
    return std::max(0.0, sane(luminanceCdM2)) * area;
}

double trolandsForLuminance(double luminanceCdM2, double ageYears) {
    return retinalIlluminanceTd(luminanceCdM2,
                                pupilDiameterMm(luminanceCdM2, ageYears));
}

double darkAdaptationFraction(double minutes) {
    const double t = std::max(0.0, sane(minutes));
    // Cone branch saturates in ~5-8 min at ~35% of total gain; the rod
    // branch carries the rest over ~30-40 min.
    const double cone = 0.35 * (1.0 - std::exp(-t / 1.8));
    const double rod = 0.65 * (1.0 - std::exp(-std::max(0.0, t - 4.0) / 9.0));
    return clamp(cone + rod, 0.0, 1.0);
}

double darkAdaptationThresholdCdM2(double minutes, double fullyAdaptedCdM2,
                                   double lightAdaptedCdM2) {
    const double lo = std::max(1e-12, sane(fullyAdaptedCdM2, 1e-6));
    const double hi = std::max(lo, sane(lightAdaptedCdM2, 1e-2));
    const double f = darkAdaptationFraction(minutes);
    return std::exp(std::log(hi) + f * (std::log(lo) - std::log(hi)));
}

double lightAdaptationFraction(double seconds) {
    const double t = std::max(0.0, sane(seconds));
    return clamp(1.0 - std::exp(-t / 12.0), 0.0, 1.0); // ~1 min to settle
}

double darkAdaptationGainStops(double minutes) {
    const double thr = darkAdaptationThresholdCdM2(minutes);
    return std::log2(1e-2 / thr);
}

double criticalFlickerFusionHz(double luminanceCdM2, double eccentricityDeg) {
    const double l = std::max(0.0, sane(luminanceCdM2));
    double cff = 15.0 + 12.0 * std::log10(1.0 + l); // Ferry-Porter
    const double ecc = clamp(sane(eccentricityDeg), 0.0, 90.0);
    cff += 10.0 * std::sin(ecc * 3.141592653589793 / 180.0); // peripheral bonus
    return clamp(cff, 5.0, 95.0);
}

double contrastSensitivity(double cyclesPerDeg, double luminanceCdM2) {
    const double f = std::max(0.0, sane(cyclesPerDeg));
    if (f == 0.0) return 0.0;
    // Mannos-Sakrison CSF shape, normalised so its peak is ~1.
    const double a = 2.6 * (0.0192 + 0.114 * f) *
                     std::exp(-std::pow(0.114 * f, 1.1));
    const double l = std::max(1e-6, sane(luminanceCdM2, 100.0));
    const double lumScale = clamp(std::sqrt(l / 100.0), 0.02, 1.2);
    return a * lumScale;
}

double peakSensitivityCpd(double luminanceCdM2) {
    double bestF = 0.0, best = -1.0;
    for (double f = 0.25; f <= 40.0; f += 0.25) {
        const double s = contrastSensitivity(f, luminanceCdM2);
        if (s > best) { best = s; bestF = f; }
    }
    return bestF;
}

double visualAcuityArcmin(double luminanceCdM2) {
    const double l = std::max(1e-6, sane(luminanceCdM2, 1e-6));
    // ~1 arcmin photopic, degrading roughly with log luminance below.
    return clamp(1.0 + 2.2 * std::max(0.0, 1.0 - std::log10(l)), 0.8, 12.0);
}

double weberFraction(double luminanceCdM2) {
    const double l = std::max(1e-9, sane(luminanceCdM2, 1e-9));
    // de Vries-Rose (sqrt) term + Weber plateau, combined in quadrature.
    const double rose = 0.012 / std::sqrt(l);
    return clamp(std::sqrt(rose * rose + 0.015 * 0.015), 0.005, 1.0);
}

double jndLuminanceStep(double luminanceCdM2) {
    const double l = std::max(0.0, sane(luminanceCdM2));
    return l * weberFraction(l);
}

double stevensBrightness(double luminanceCdM2, double surroundLuminanceCdM2) {
    const double l = std::max(0.0, sane(luminanceCdM2));
    const double s = std::max(1e-6, sane(surroundLuminanceCdM2, 100.0));
    // Exponent ~0.33 on a bright surround, up to ~0.5 in the dark.
    const double exponent = clamp(0.5 - 0.085 * std::log10(s), 0.25, 0.55);
    return std::pow(l / 100.0, exponent);
}

Srgb afterimageColor(const Srgb& adapting, double strength) {
    const double k = clamp(sane(strength, 1.0), 0.0, 1.0);
    const auto lin = adapting.clamped().toLinear();
    const double mid = 0.18; // mid grey in linear light
    color::LinearRgb out{clamp(mid - k * (lin.r - mid), 0.0, 1.0),
                         clamp(mid - k * (lin.g - mid), 0.0, 1.0),
                         clamp(mid - k * (lin.b - mid), 0.0, 1.0)};
    return Srgb::fromLinear(out);
}

double afterimageStrength(double secondsSince, double adaptingLuminanceCdM2) {
    const double t = std::max(0.0, sane(secondsSince));
    const double l = std::max(0.0, sane(adaptingLuminanceCdM2, 100.0));
    const double initial = clamp(0.35 + 0.22 * std::log10(1.0 + l), 0.0, 1.0);
    return initial * std::exp(-t / 6.0);
}

double brocaSulzerFactor(double durationMs) {
    const double d = clamp(sane(durationMs, 100.0), 1.0, 5000.0);
    // Log-Gaussian bump peaking at 100 ms, +35% at the peak.
    const double x = std::log(d / 100.0);
    return 1.0 + 0.35 * std::exp(-0.5 * x * x / 0.45);
}

std::string explainVision(double luminanceCdM2) {
    const double l = std::max(0.0, sane(luminanceCdM2));
    char buf[384];
    std::snprintf(buf, sizeof(buf),
                  "At %.4g cd/m^2 vision is %s: peak sensitivity %.0f nm, "
                  "pupil %.1f mm (%.4g Td), flicker fusion ~%.0f Hz, "
                  "acuity ~%.1f arcmin, Weber fraction %.3f.",
                  l, adaptationRegimeName(regimeForLuminance(l)),
                  peakSensitivityNm(l), pupilDiameterMm(l),
                  trolandsForLuminance(l), criticalFlickerFusionHz(l),
                  visualAcuityArcmin(l), weberFraction(l));
    return buf;
}

} // namespace lumen::color9
