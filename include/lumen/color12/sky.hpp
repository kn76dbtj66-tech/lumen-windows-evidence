#pragma once
// LUMEN color12 — sky & twilight colour: Rayleigh-scattering solar-disc
// reddening, zenith/horizon sky colour versus solar elevation, twilight
// phases (golden/blue hour, civil/nautical/astronomical), relative sky
// brightness and its inverse. For outdoor-look simulation, LED-wall sky
// gradients and cue timing. Fog/haze extinction in air lives in color8;
// this layer is the sky dome itself. Keyframe colours and the brightness
// curve are original planning approximations, not measured sky radiance.
// Virtual colours only; no physical output.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color12 {

using color::LinearRgb;
using color::Srgb;

enum class TwilightPhase {
    Day,                  // sun well up (> 10 deg)
    GoldenHour,           // 0..10 deg: warm low sun
    Sunset,               // -0.833..0 deg: disc crossing the horizon
    CivilTwilight,        // -6..-0.833 deg: blue hour core
    NauticalTwilight,     // -12..-6 deg
    AstronomicalTwilight, // -18..-12 deg
    Night                 // below -18 deg
};
const char* twilightPhaseName(TwilightPhase phase);
TwilightPhase twilightPhaseForElevation(double solarElevationDeg);
// Golden hour spans roughly -4..+6 deg, blue hour -6..-4 and +0..-6
// after sunset; these helpers use the common photographic windows.
bool isGoldenHour(double solarElevationDeg); // -4 .. +6
bool isBlueHour(double solarElevationDeg);   // -6 .. -4 or -4..0 dim side

// Relative optical air mass (Kasten-Young). ~1 overhead, ~38 at the
// horizon; +inf at/below -1 deg where the formula stops meaning anything.
double airMass(double solarElevationDeg);
// Rayleigh transmittance exp(-tau * m), tau ~ (550/lambda)^4 scaled by
// turbidity (1 = clean air, 3 = hazy). Wavelength clamped to 380..780.
double rayleighTransmittance(double wavelengthNm, double solarElevationDeg,
                             double turbidity = 1.0);
// Colour of the solar disc itself: near-white high, deep red at sunset.
// Black once the disc is below -0.833 deg.
Srgb solarDiscColor(double solarElevationDeg, double turbidity = 1.0);
// Red/blue linear ratio of the disc (>1 once reddening dominates).
double solarRedBlueRatio(double solarElevationDeg, double turbidity = 1.0);

// Sky colours from elevation keyframes (linear-light interpolation).
Srgb skyZenithColor(double solarElevationDeg);
Srgb skyHorizonColor(double solarElevationDeg);
// Full dome sample: viewElevationDeg 0=horizon..90=zenith,
// azimuthFromSunDeg 0=toward the sun (forward-scattering glow added
// near the horizon around sunset), 180=antisolar.
Srgb skyColorAt(double solarElevationDeg, double viewElevationDeg,
                double azimuthFromSunDeg = 180.0);
// Horizon-to-zenith gradient stops (n >= 2; first = horizon).
std::vector<Srgb> skyGradientStops(double solarElevationDeg, int stops);

// Relative sky brightness: 1 at high sun, ~1e-2 at civil-twilight end,
// ~1e-6 in full night. Monotonic in elevation.
double skyBrightnessRelative(double solarElevationDeg);
// Inverse by bisection; clamps to [-18, 60] deg outside the range.
double elevationForBrightness(double relativeBrightness);
// Stops of brightness lost between two elevations (positive = darker).
double brightnessStopsBetween(double fromElevationDeg, double toElevationDeg);

std::string explainSky(double solarElevationDeg, double turbidity = 1.0);

} // namespace lumen::color12
