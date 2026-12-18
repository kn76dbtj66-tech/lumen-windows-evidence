#pragma once
// LUMEN color14 — bioluminescence colour planning: living-light presets
// (firefly, dinoflagellate, jellyfish GFP, anglerfish, fungal glow, krill),
// Gaussian emission bands, flash timing/duty, synchrony coherence, water
// attenuation (blue-green window) and visibility vs ambient. Virtual
// organisms only; nothing here drives a real source. Peak wavelengths are
// widely published approximate values; brightness/flash figures are
// original planning approximations, not measurements.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color14 {

using color::LinearRgb;
using color::Srgb;

enum class BioKind {
    Firefly,        // ~560 nm yellow-green, air, pulsed
    Dinoflagellate, // ~474 nm blue, sea sparkle, brief flashes
    JellyfishGfp,   // ~509 nm green fluorescent protein emission
    Anglerfish,     // ~490 nm blue-green lure, steady-ish glow
    Fungal,         // ~530 nm green, continuous faint glow
    Krill,          // ~470 nm blue photophores
};

struct BioPreset {
    BioKind kind;
    const char* name;
    double peakNm;
    double fwhmNm;            // emission bandwidth
    double flashDurationS;    // one pulse; >= period means continuous
    double periodS;           // pulse repetition period
    double relativeBrightness; // arbitrary planning units at 1 m
    bool aquatic;
};

BioPreset bioPreset(BioKind kind);
std::vector<BioKind> allBioKinds();
const char* bioKindName(BioKind kind);

// Approximate preview colour of a monochromatic wavelength (380..780 nm,
// clamped), desaturated toward white by `desaturate` 0..1 (broad bands
// look paler than spectral colours).
Srgb wavelengthPreview(double nm, double desaturate = 0.0);
// Emission preview: peak colour desaturated by bandwidth (FWHM 0 -> pure,
// FWHM >= 160 nm -> strongly washed out).
Srgb emissionColor(BioKind kind);
// Normalised Gaussian emission density at a wavelength (peak = 1).
double emissionAt(BioKind kind, double nm);

// Flash envelope 0..1 at time t (seconds): sin^2 pulse of flashDurationS
// every periodS; continuous emitters (fungal) sit near 1 with a slow
// breathing ripple. Deterministic.
double flashFactor(BioKind kind, double tSeconds);
double dutyCycle(BioKind kind);        // flashDuration / period, <= 1
double flashesPerMinute(BioKind kind); // 0 for continuous emitters
// Time-averaged flash factor over one period (numeric integral).
double meanFlashFactor(BioKind kind);
// Coherence of a synchronised swarm whose flash phases are Gaussian with
// standard deviation `phaseSpreadRad`: exp(-sigma^2 / 2), 1 = perfect.
double synchronyFactor(double phaseSpreadRad);
// Effective swarm brightness: N emitters, synchrony-weighted peak vs the
// incoherent mean. Returns {peak, mean} in planning units at 1 m.
struct SwarmBrightness { double peak = 0, mean = 0; };
SwarmBrightness swarmBrightness(BioKind kind, double count,
                                double phaseSpreadRad);

// Clear-water attenuation coefficient (1/m) vs wavelength: minimum in the
// blue-green window (~490 nm), rising steeply into the red.
double waterAttenuationPerM(double nm);
// Fraction of light surviving `distanceM` of clear water at `nm`.
double waterTransmittance(double nm, double distanceM);
// Emission colour after travelling through water: per-channel attenuation
// at representative channel wavelengths, renormalised to the same peak so
// the *hue shift* (red dies first) is visible; use the transmittance
// functions for absolute level.
Srgb colorThroughWater(BioKind kind, double distanceM);
// Received brightness at distance (inverse square + water attenuation when
// aquatic; air attenuation neglected).
double receivedBrightness(BioKind kind, double distanceM);
// Distance at which received brightness falls to `threshold` (bisection).
// 0 if already below threshold at 0.1 m.
double visibilityDistanceM(BioKind kind, double threshold);
// Contrast of the glow against ambient light (planning units): received /
// ambient; > 1 means the glow dominates its background.
double contrastVsAmbient(BioKind kind, double distanceM, double ambient);

std::string explainBioluminescence(BioKind kind);

} // namespace lumen::color14
