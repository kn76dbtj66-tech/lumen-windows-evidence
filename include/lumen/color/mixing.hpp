#pragma once
// LUMEN color science — additive emitter mixing (RGB / RGBW / RGBAW…),
// subtractive CMY dichroic mixing, gamut tests and gamut mapping,
// dimmer curves and DMX quantization. Demo mode only: drives are virtual.
#include "lumen/color/color.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lumen::color {

// ------------------------------------------------------------- emitters
struct Emitter {
    std::string name;
    Xyz xyzPerUnit{};      // XYZ produced at drive = 1 (Y ~ relative output)
    double maxDrive = 1.0; // thermal / electrical cap, 0..1 nominal
    double powerWatts = 0; // at drive = 1, for power-aware solving/reporting
    [[nodiscard]] Xy chromaticity() const { return xyzToXy(xyzPerUnit).value_or(Xy{}); }
};

struct EmitterSet {
    std::vector<Emitter> emitters;
    // Typical LED primaries (original approximations of common die colors).
    static EmitterSet rgb();
    static EmitterSet rgbw(double whiteKelvin = 4000.0);
    static EmitterSet rgbaw(double whiteKelvin = 4000.0);   // + amber
    static EmitterSet rgbwac(double whiteKelvin = 4000.0);  // + amber + cyan
    [[nodiscard]] Xyz combined(const std::vector<double>& drives) const;
    [[nodiscard]] double totalPowerWatts(const std::vector<double>& drives) const;
    [[nodiscard]] int indexOf(const std::string& name) const; // -1 if absent
};

enum class WhiteStrategy {
    SolverOptimal,  // plain NNLS: best colorimetric fit
    MaximizeWhite,  // prefer the white emitter (efficiency / pastel quality)
    MinimizeWhite,  // prefer saturated primaries (punch)
    BalancedWhite,  // white carries whiteFraction of the white component
};

struct MixOptions {
    WhiteStrategy whiteStrategy = WhiteStrategy::SolverOptimal;
    double whiteFraction = 0.5;   // BalancedWhite only, 0..1
    double penaltyWeight = 0.35;  // strength of white preference in NNLS
    bool clampToMaxDrive = true;  // rescale whole mix if any drive > maxDrive
};

struct MixResult {
    std::vector<double> drives; // 0..maxDrive per emitter
    Xyz achieved{};
    double deltaE = 0;          // CIEDE2000 vs target (D65 Lab)
    bool exact = false;         // deltaE < 0.5 and no rescale was needed
    bool rescaled = false;      // target brighter than fixture can reach
    double powerWatts = 0;
};

// Non-negative least squares color mixing: drives >= 0 minimizing XYZ error.
MixResult solveMix(const EmitterSet& set, const Xyz& target, const MixOptions& opts = {});
MixResult solveMixSrgb(const EmitterSet& set, const Srgb& target, double intensity = 1.0,
                       const MixOptions& opts = {});

// Generic NNLS (Lawson–Hanson): min ||A x - b||, x >= 0. A is rows x cols.
std::vector<double> nnls(const std::vector<std::vector<double>>& a,
                         const std::vector<double>& b);

// ------------------------------------------------------------- CMY
struct Cmy { double c = 0, m = 0, y = 0; }; // dichroic flags inserted 0..1
// Subtractive model with dichroic leakage floor (real flags never reach 0).
LinearRgb cmyToLinearRgb(const Cmy& cmy, const LinearRgb& source = {1, 1, 1},
                         double leakage = 0.02);
Cmy linearRgbToCmy(const LinearRgb& target, const LinearRgb& source = {1, 1, 1},
                   double leakage = 0.02);
Xyz cmyToXyz(const Cmy& cmy, double intensity = 1.0, double sourceKelvin = 3200.0);

// ------------------------------------------------------------- gamut
bool xyInTriangle(Xy p, Xy a, Xy b, Xy c, double eps = 1e-9);
double triangleAreaXy(Xy a, Xy b, Xy c);
Xy closestPointInTriangle(Xy p, Xy a, Xy b, Xy c);
// Chromaticity gamut of a 3-emitter set / RGB space vs sRGB coverage %.
double gamutCoverageVsSrgb(Xy r, Xy g, Xy b);
double gamutCoverageVsSrgb(const EmitterSet& set); // uses R,G,B emitters if present

enum class GamutMapStrategy {
    Clip,           // clamp linear RGB channels (fast, hue shifts)
    CompressToWhite,// pull chromaticity toward white until inside (keeps Y)
    PreserveHue,    // reduce LCh chroma at constant L,h until inside sRGB
};
LinearRgb gamutMap(const LinearRgb& lin, GamutMapStrategy strategy,
                   const RgbSpace& space = srgbSpace());
Srgb gamutMapXyzToSrgb(const Xyz& xyz, GamutMapStrategy strategy);

// ------------------------------------------------------------- dimming / DMX
double dimmerCurve(double level01, double exponent = 2.2); // perceptual-ish
double inverseDimmerCurve(double level01, double exponent = 2.2);
std::uint8_t driveToDmx8(double drive01);
std::uint16_t driveToDmx16(double drive01);
double dmx8ToDrive(std::uint8_t v);
double dmx16ToDrive(std::uint16_t v);
// 16-bit split coarse/fine as patched on consoles.
struct Dmx16Pair { std::uint8_t coarse = 0, fine = 0; };
Dmx16Pair driveToDmx16Pair(double drive01);

} // namespace lumen::color
