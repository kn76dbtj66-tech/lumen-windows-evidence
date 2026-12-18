// LUMEN color14 — bioluminescence. See header. Demo mode only.
#include "lumen/color14/bioluminescence.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

namespace lumen::color14 {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clampd(double v, double lo, double hi) {
    return std::min(hi, std::max(lo, v));
}
} // namespace

BioPreset bioPreset(BioKind kind) {
    switch (kind) {
    case BioKind::Firefly:
        return {kind, "firefly", 560, 60, 0.35, 2.5, 1.0, false};
    case BioKind::Dinoflagellate:
        return {kind, "dinoflagellate", 474, 45, 0.12, 1.0, 0.35, true};
    case BioKind::JellyfishGfp:
        return {kind, "jellyfish-gfp", 509, 35, 1.0, 1.0, 0.6, true};
    case BioKind::Anglerfish:
        return {kind, "anglerfish", 490, 55, 4.0, 5.0, 0.8, true};
    case BioKind::Fungal:
        return {kind, "fungal", 530, 70, 60.0, 60.0, 0.12, false};
    case BioKind::Krill:
        return {kind, "krill", 470, 50, 0.8, 2.0, 0.5, true};
    }
    return {kind, "unknown", 500, 50, 1, 1, 0, false};
}

std::vector<BioKind> allBioKinds() {
    return {BioKind::Firefly, BioKind::Dinoflagellate, BioKind::JellyfishGfp,
            BioKind::Anglerfish, BioKind::Fungal, BioKind::Krill};
}
const char* bioKindName(BioKind kind) { return bioPreset(kind).name; }

Srgb wavelengthPreview(double nm, double desaturate) {
    // Bruton-style piecewise spectral approximation (public-domain style
    // algorithm), with edge falloff outside 420..700 nm.
    const double w = clampd(nm, 380.0, 780.0);
    double r = 0, g = 0, b = 0;
    if (w < 440) { r = (440 - w) / 60; b = 1; }
    else if (w < 490) { g = (w - 440) / 50; b = 1; }
    else if (w < 510) { g = 1; b = (510 - w) / 20; }
    else if (w < 580) { r = (w - 510) / 70; g = 1; }
    else if (w < 645) { r = 1; g = (645 - w) / 65; }
    else { r = 1; }
    double fall = 1.0;
    if (w < 420) fall = 0.35 + 0.65 * (w - 380) / 40;
    else if (w > 700) fall = 0.35 + 0.65 * (780 - w) / 80;
    r *= fall; g *= fall; b *= fall;
    const double d = clampd(desaturate, 0.0, 1.0);
    const double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    return {clampd(r + (lum - r) * d, 0, 1), clampd(g + (lum - g) * d, 0, 1),
            clampd(b + (lum - b) * d, 0, 1)};
}

Srgb emissionColor(BioKind kind) {
    const BioPreset p = bioPreset(kind);
    return wavelengthPreview(p.peakNm, clampd(p.fwhmNm / 320.0, 0.0, 0.5));
}

double emissionAt(BioKind kind, double nm) {
    const BioPreset p = bioPreset(kind);
    const double sigma = p.fwhmNm / 2.3548200450309493; // FWHM -> sigma
    const double z = (nm - p.peakNm) / sigma;
    return std::exp(-0.5 * z * z);
}

double flashFactor(BioKind kind, double tSeconds) {
    const BioPreset p = bioPreset(kind);
    if (p.flashDurationS >= p.periodS) // continuous: gentle breathing
        return 0.92 + 0.08 * std::sin(2 * kPi * tSeconds / 17.0);
    double phase = std::fmod(tSeconds, p.periodS);
    if (phase < 0) phase += p.periodS;
    if (phase >= p.flashDurationS) return 0.0;
    const double s = std::sin(kPi * phase / p.flashDurationS);
    return s * s;
}

double dutyCycle(BioKind kind) {
    const BioPreset p = bioPreset(kind);
    return clampd(p.flashDurationS / p.periodS, 0.0, 1.0);
}
double flashesPerMinute(BioKind kind) {
    const BioPreset p = bioPreset(kind);
    if (p.flashDurationS >= p.periodS) return 0.0;
    return 60.0 / p.periodS;
}
double meanFlashFactor(BioKind kind) {
    const BioPreset p = bioPreset(kind);
    const int n = 4000;
    double sum = 0;
    for (int i = 0; i < n; ++i)
        sum += flashFactor(kind, p.periodS * (i + 0.5) / n);
    return sum / n;
}
double synchronyFactor(double phaseSpreadRad) {
    const double s = std::abs(phaseSpreadRad);
    return std::exp(-0.5 * s * s);
}
SwarmBrightness swarmBrightness(BioKind kind, double count,
                                double phaseSpreadRad) {
    const BioPreset p = bioPreset(kind);
    const double n = std::max(0.0, count);
    const double mean = n * p.relativeBrightness * meanFlashFactor(kind);
    // Synchronised peak interpolates between the incoherent mean and the
    // all-at-once peak by the coherence factor.
    const double peakAll = n * p.relativeBrightness;
    const double coh = synchronyFactor(phaseSpreadRad);
    return {mean + (peakAll - mean) * coh, mean};
}

double waterAttenuationPerM(double nm) {
    // Clear-water window: minimum ~0.02 /m near 490 nm, red absorbed
    // roughly an order of magnitude faster, violet moderately.
    const double d = (nm - 490.0) / 180.0;
    const double redBoost = nm > 490 ? 0.35 : 0.06;
    return 0.02 + redBoost * d * d;
}
double waterTransmittance(double nm, double distanceM) {
    return std::exp(-waterAttenuationPerM(nm) * std::max(0.0, distanceM));
}
Srgb colorThroughWater(BioKind kind, double distanceM) {
    const Srgb c = emissionColor(kind);
    LinearRgb lin = c.toLinear();
    lin.r *= waterTransmittance(610, distanceM);
    lin.g *= waterTransmittance(540, distanceM);
    lin.b *= waterTransmittance(460, distanceM);
    const double peak = std::max({lin.r, lin.g, lin.b});
    if (peak <= 0) return {0, 0, 0};
    const double origPeak = std::max({c.toLinear().r, c.toLinear().g,
                                      c.toLinear().b});
    const double scale = origPeak / peak;
    return Srgb::fromLinear({lin.r * scale, lin.g * scale, lin.b * scale});
}
double receivedBrightness(BioKind kind, double distanceM) {
    const BioPreset p = bioPreset(kind);
    const double d = std::max(0.05, distanceM);
    double v = p.relativeBrightness / (d * d);
    if (p.aquatic) v *= waterTransmittance(p.peakNm, d);
    return v;
}
double visibilityDistanceM(BioKind kind, double threshold) {
    if (threshold <= 0) return std::numeric_limits<double>::infinity();
    if (receivedBrightness(kind, 0.1) < threshold) return 0.0;
    double lo = 0.1, hi = 10000.0;
    if (receivedBrightness(kind, hi) >= threshold) return hi;
    for (int i = 0; i < 80; ++i) {
        const double mid = 0.5 * (lo + hi);
        if (receivedBrightness(kind, mid) >= threshold) lo = mid;
        else hi = mid;
    }
    return lo;
}
double contrastVsAmbient(BioKind kind, double distanceM, double ambient) {
    if (ambient <= 0) return std::numeric_limits<double>::infinity();
    return receivedBrightness(kind, distanceM) / ambient;
}

std::string explainBioluminescence(BioKind kind) {
    const BioPreset p = bioPreset(kind);
    std::ostringstream os;
    os << p.name << ": peak " << p.peakNm << " nm (FWHM " << p.fwhmNm
       << " nm), " << (p.aquatic ? "aquatic" : "terrestrial") << ", ";
    if (flashesPerMinute(kind) > 0)
        os << flashesPerMinute(kind) << " flashes/min, duty "
           << dutyCycle(kind) << ", mean factor " << meanFlashFactor(kind);
    else
        os << "continuous glow";
    os << "; visibility to threshold 0.001 at "
       << visibilityDistanceM(kind, 0.001) << " m (virtual planning model)";
    return os.str();
}

} // namespace lumen::color14
