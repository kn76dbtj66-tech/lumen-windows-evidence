#pragma once
// LUMEN color science — correlated color temperature (CCT), Planckian locus,
// Duv, mired shifts and CTO/CTB-style correction. The locus is a published-
// value table interpolated in reciprocal temperature (mired); accuracy is
// ~0.001 in xy over 1000–25000 K, ample for console preview / gel work.
#include "lumen/color/color.hpp"

namespace lumen::color {

inline constexpr double kMinKelvin = 1000.0;
inline constexpr double kMaxKelvin = 25000.0;

// Planckian (black-body) chromaticity at kelvin (clamped to supported range).
Xy planckianXy(double kelvin);
bool kelvinInRange(double kelvin);
Xyz kelvinToXyz(double kelvin, double luminanceY = 1.0);
// Linear sRGB of a black body, scaled so the brightest channel is 1
// (chromaticity preserved; channels may be negative below ~1900 K in sRGB).
LinearRgb kelvinToLinearRgb(double kelvin);
Srgb kelvinToSrgb(double kelvin); // clamped preview color

// Nearest point on the Planckian locus (CIE 1960 uv distance).
double cctFromXy(Xy xy);  // kelvin
double duvFromXy(Xy xy);  // signed: + above locus (greenish), - below (pinkish)
struct CctDuv { double kelvin = 0, duv = 0; };
CctDuv cctDuvFromXy(Xy xy);
CctDuv cctDuvFromXyz(const Xyz& xyz); // black -> {0,0}
// McCamy's cubic approximation (fast path, valid ~2856–6500 K).
double cctMcCamy(Xy xy);

double kelvinToMired(double kelvin);       // 1e6 / K
double miredToKelvin(double mired);
double shiftKelvinByMired(double kelvin, double deltaMired); // + warms (CTO)

// Ratio-method temperature correction: re-balance a linear color shot /
// emitted under `fromKelvin` so it reads neutral under `toKelvin`.
LinearRgb correctTemperature(const LinearRgb& lin, double fromKelvin, double toKelvin);
// CTO (warm, +mired) / CTB (cool, -mired) gel strength helpers.
double ctoMiredForStrength(double strength01); // full CTO ~= +159 mired
double ctbMiredForStrength(double strength01); // full CTB ~= -137 mired

} // namespace lumen::color
