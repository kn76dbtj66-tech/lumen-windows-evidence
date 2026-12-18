#pragma once
// LUMEN color12 — aurora colour: emission-line layers (green 557.7 nm
// oxygen, red 630 nm oxygen tops, purple/blue nitrogen fringe), colour
// versus altitude and geomagnetic activity (Kp), brightness and its
// inverse, latitude/Kp visibility planning, moonlight washout and
// curtain banding. For night-sky looks and LED-wall content. Line
// weights and the Kp/latitude table are original planning
// approximations, not space-weather forecasts. Virtual only.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color12 {

using color::Srgb;

struct AuroraLine {
    const char* name;
    double wavelengthNm;
    double peakAltitudeKm;
    double relativeIntensity; // at Kp 5, green = 1
};
// The four planning lines, strongest first.
std::vector<AuroraLine> auroraLines();

// Colour of the aurora at an altitude (80..400 km) and activity Kp
// (0..9): purple fringe low, green body, red tops growing with Kp.
// Returns near-black outside the emitting layer.
Srgb auroraColorAtAltitude(double altitudeKm, double kp);
// Vertical profile: `stops` colours evenly spaced 80..400 km.
std::vector<Srgb> auroraColumnProfile(double kp, int stops);
// Intensity-weighted dominant wavelength of the whole column (nm).
double auroraDominantWavelengthNm(double kp);
// Red/green linear ratio of the column: rises sharply in big storms.
double auroraRedGreenRatio(double kp);

// Total brightness relative to a quiet Kp=2 arc (= 1). Roughly
// exponential in Kp; a Kp 9 storm is orders of magnitude brighter.
double auroraBrightnessRelative(double kp);
double kpForBrightness(double relativeBrightness); // inverse, clamped 0..9

// Planning table: minimum Kp for the oval to reach a geomagnetic
// latitude (degrees, either hemisphere). 10 = effectively never.
double minKpForLatitude(double geomagneticLatitudeDeg);
bool auroraVisibleAt(double geomagneticLatitudeDeg, double kp);
// Contrast left after moonlight/skyglow washout: 1 = dark site, toward
// 0 as sky brightness (relative units, full moon ~ 50) swamps the arc.
double auroraContrast(double kp, double skyBrightnessRelative);

// Curtain ray banding: brightness multiplier 0..1 across the curtain
// (x01 across, timeSec animates the rays) at a given Kp.
double curtainBrightness(double x01, double timeSec, double kp);

std::string explainAurora(double kp, double geomagneticLatitudeDeg);

} // namespace lumen::color12
