#pragma once
// LUMEN color2 — palette generation depth: OKLab/OKLCh colorimetry,
// harmony/tonal/sequential/diverging/categorical/temperature/gel palettes,
// contrast-accessible adjustment, color-vision-deficiency simulation,
// median-cut palette extraction from pixels, analysis, naming and
// CSS/JSON/GPL/hex import-export. Deterministic; offline; original names.
#include "lumen/color/color.hpp"
#include "lumen/color/gel.hpp"
#include "lumen/color/palette.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace lumen::color2 {

using color::GelCategory;
using color::LinearRgb;
using color::Srgb;

// ---------------------------------------------------------- OKLab / OKLCh
struct OkLab { double l = 0, a = 0, b = 0; };        // L 0..1
struct OkLch { double l = 0, c = 0, hDeg = 0; };     // h in [0,360)

OkLab linearSrgbToOkLab(const LinearRgb& lin);
LinearRgb okLabToLinearSrgb(const OkLab& lab);       // may leave 0..1
OkLab srgbToOkLab(const Srgb& c);
Srgb okLabToSrgb(const OkLab& lab);                  // chroma-reduced to gamut
OkLch okLabToOkLch(const OkLab& lab);
OkLab okLchToOkLab(const OkLch& lch);
double deltaEOk(const OkLab& a, const OkLab& b);     // euclidean * 100

// ---------------------------------------------------------- generators
// Harmony hues in OKLCh with a gentle lightness arc so members stay distinct.
std::vector<Srgb> harmonyPaletteOk(const Srgb& base, color::Harmony harmony,
                                   std::size_t count = 0);
// Shades/tints of one hue: OKLCh lightness ramp, chroma tapered at extremes.
std::vector<Srgb> tonalScale(const Srgb& base, std::size_t steps = 9,
                             double minL = 0.15, double maxL = 0.95);
// Perceptually even ramps in OKLab.
std::vector<Srgb> sequentialPalette(const Srgb& from, const Srgb& to,
                                    std::size_t steps);
std::vector<Srgb> divergingPalette(const Srgb& low, const Srgb& mid,
                                   const Srgb& high, std::size_t steps);
std::vector<Srgb> multiStopGradient(const std::vector<Srgb>& stops,
                                    std::size_t steps,
                                    color::Easing easing = color::Easing::Linear);
// Greedy maximin categorical palette in OKLab over a deterministic candidate
// grid; same seed -> same palette.
std::vector<Srgb> categoricalPalette(std::size_t count, std::uint64_t seed = 42,
                                     double minL = 0.35, double maxL = 0.85);
// Black-body ramp (e.g. 1800K candle -> 6500K daylight).
std::vector<Srgb> temperaturePalette(double fromKelvin, double toKelvin,
                                     std::size_t steps);
// Evenly spaced preview colors from one gel category.
std::vector<Srgb> gelPalette(GelCategory category, std::size_t count,
                             double sourceKelvin = 3200.0);

// ---------------------------------------------------------- accessibility / CVD
struct AccessibleResult {
    std::vector<Srgb> colors;
    std::vector<double> contrasts;   // WCAG ratio vs background, per color
    bool allPass = false;
};
// Move each color's OKLCh lightness (hue/chroma kept) until it meets
// minContrast against background; best effort + allPass=false if impossible.
AccessibleResult makeAccessible(const std::vector<Srgb>& colors,
                                const Srgb& background,
                                double minContrast = 4.5);

enum class CvdType { Protanopia, Deuteranopia, Tritanopia, Achromatopsia };
const char* cvdTypeName(CvdType t);
// Simulation matrices (Machado-style, severity 1 = full dichromacy),
// applied in linear sRGB. Approximation for palette checking, not diagnosis.
Srgb simulateCvd(const Srgb& c, CvdType type, double severity = 1.0);
// Minimum pairwise CIEDE2000 after simulating `type` (large = distinguishable).
double paletteCvdScore(const std::vector<Srgb>& colors, CvdType type);
// True when every CVD type keeps all pairs >= minDeltaE apart.
bool paletteDistinguishable(const std::vector<Srgb>& colors,
                            double minDeltaE = 8.0);

// ---------------------------------------------------------- from pixels
struct WeightedColor {
    Srgb color{};
    double weight = 0;               // fraction of pixels, sums to ~1
};
// Median-cut quantization in sRGB, optional deterministic k-means refinement
// in OKLab (iterations = 0 skips it). Sorted by weight descending.
std::vector<WeightedColor> paletteFromPixels(const std::vector<Srgb>& pixels,
                                             std::size_t count,
                                             int kmeansIterations = 8);

// ---------------------------------------------------------- analysis / editing
struct PaletteAnalysis {
    std::size_t count = 0;
    double minDeltaE = 0, meanDeltaE = 0;
    double hueSpreadDeg = 0;         // circular spread of OKLCh hues
    double meanLightness = 0;        // OKLab L
    double meanChroma = 0;           // OKLCh C
    double warmth = 0;               // -1 cool .. +1 warm (hue-weighted)
    std::vector<std::pair<std::size_t, std::size_t>> nearDuplicates;
};
PaletteAnalysis analyzePalette(const std::vector<Srgb>& colors,
                               double duplicateThreshold = 2.3);

enum class PaletteSortKey { Hue, Lightness, Chroma, Warmth };
std::vector<Srgb> sortPalette(std::vector<Srgb> colors, PaletteSortKey key);
// Drop colors closer than minDeltaE to an earlier kept color.
std::vector<Srgb> deduplicatePalette(const std::vector<Srgb>& colors,
                                     double minDeltaE = 2.3);

// Nearest basic color name (original ~28-name list, CIEDE2000 nearest).
std::string nearestColorName(const Srgb& c);
// Names for a palette, duplicates suffixed " 2", " 3", …
std::vector<std::string> namePalette(const std::vector<Srgb>& colors);

enum class BlendMode { Normal, Multiply, Screen, Overlay, Additive, Subtractive };
// Blend in linear light; alpha mixes the blend result over `a`.
Srgb blendColors(const Srgb& a, const Srgb& b, BlendMode mode, double alpha = 1.0);

// ---------------------------------------------------------- import / export
std::string paletteToCss(const std::vector<Srgb>& colors,
                         const std::string& prefix = "lumen");
std::string paletteToJson(const std::vector<Srgb>& colors,
                          const std::string& name = "LUMEN palette");
std::string paletteToGpl(const std::vector<Srgb>& colors,
                         const std::string& name = "LUMEN palette");
std::string paletteToHexList(const std::vector<Srgb>& colors); // one per line
// Extract every #RGB/#RRGGBB token from arbitrary text (CSS, JSON, notes).
std::vector<Srgb> parseHexPalette(const std::string& text);

} // namespace lumen::color2
