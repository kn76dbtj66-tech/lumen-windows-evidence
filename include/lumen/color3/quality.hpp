#pragma once
// LUMEN color3 — light-quality metrics from spectra and chromaticities.
// IMPORTANT honesty note: fidelity/gamut scores here use an ORIGINAL set of
// synthetic reflectance samples and a blackbody reference at the same CCT.
// They are console-preview heuristics in the spirit of CRI/TM-30, NOT CIE
// CRI Ra or IES TM-30 Rf/Rg values, and must never be sold as such.
// Demo mode only.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"
#include "lumen/color/temperature.hpp"
#include "lumen/color3/spectral.hpp"

#include <string>
#include <vector>

namespace lumen::color3 {

using color::EmitterSet;
using color::Srgb;
using color::Xy;
using color::Xyz;

// Synthetic reflectance samples (smooth original curves, 16 hues + neutrals).
std::vector<Spd> syntheticReflectances(); // values 0..1 per wavelength
std::vector<std::string> syntheticReflectanceNames();
// XYZ of a reflectance under an illuminant, white-normalized (perfect
// diffuser -> Y=1 under that illuminant).
Xyz reflectanceXyz(const Spd& illuminant, const Spd& reflectance);

struct QualityReport {
    double kelvin = 0;          // CCT of the source
    double duv = 0;             // signed distance from Planckian locus
    double fidelity = 0;        // 0..100 synthetic fidelity (see header note)
    double gamutIndex = 100;    // ~100 neutral, >100 more saturated than ref
    double meanDeltaE = 0;      // mean CIEDE2000 over samples vs reference
    double maxDeltaE = 0;
    std::string worstSample;    // name of the worst-rendered sample
    double luminousEfficacy = 0; // lm/W of radiation
    double dominantNm = 0;      // 0 for near-white/complementary
    double purity = 0;          // excitation purity vs D65
    // Mean signed chroma shift per hue sextant (red,yellow,green,cyan,blue,magenta).
    std::array<double, 6> hueChromaShift{};
    std::string grade;          // "A".."F" from fidelity+duv, preview only
};
QualityReport analyzeLightQuality(const Spd& spd);
// Convenience: phosphor LED / RGB LED at a kelvin / drive mix.
QualityReport analyzePhosphorLed(double kelvin);
QualityReport analyzeRgbLedWhite(double kelvin); // RGB mix solved to that white

// SDCM (MacAdam steps) approximation: distance in CIE 1960 uv from a target
// chromaticity, scaled so 1 step ~= 0.0011 uv (typical ellipse size; real
// ellipses vary with position/orientation — documented approximation).
double sdcmFromXy(Xy xy, Xy target);
double sdcmFromKelvin(Xy xy, double kelvin); // vs Planckian point at kelvin
// ANSI-style bin check: inside a quadrangle around the Planckian locus?
// Simplified: |Duv| <= 0.006 and CCT within +-10% of nominal.
bool inWhiteBin(Xy xy, double nominalKelvin, double duvTolerance = 0.006);

// Chromaticity shift model over dimming: many fixtures shift as they dim
// (LED junction / phosphor / filament cooling). Returns xy at `level01`
// given xy at full and a shift vector at zero (in xy units, scaled by
// (1-level)^exponent). Filament preset: cools toward ~1800 K at low level.
Xy chromaticityAtDimLevel(Xy fullXy, Xy shiftAtZero, double level01, double exponent = 1.0);
double filamentKelvinAtDimLevel(double fullKelvin, double level01);
Srgb filamentColorAtDimLevel(double fullKelvin, double level01);

// Gamut volume in CIELAB (deterministic Halton sampling of the RGB cube
// boundary mapped to Lab; relative units, comparable across spaces).
double labGamutVolume(const color::RgbSpace& space, int samples = 20000);
// Emitter-set gamut volume: Lab hull volume approximated by sampling drive
// combinations on the convex hull faces (relative units).
double emitterLabGamutVolume(const EmitterSet& set, int samples = 20000);

// White-point deviation report for a fixture at a target white.
struct WhiteReport {
    Xy achieved{};
    double kelvin = 0, duv = 0, sdcm = 0;
    double deltaE = 0;      // vs target white colour at same Y
    bool inBin = false;
};
WhiteReport whiteReport(const EmitterSet& set, const std::vector<double>& drives,
                        double targetKelvin);

// Batch: analyse many SPDs, return reports sorted best-fidelity first.
std::vector<QualityReport> rankByFidelity(std::vector<Spd> spds);

} // namespace lumen::color3
