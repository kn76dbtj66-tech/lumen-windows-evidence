#pragma once
// LUMEN color18 — flat scenic mirror (glass/acrylic, tinted, antique,
// two-way): tinted reflection, grazing-angle reflectivity rise,
// silvering foxing, two-way front/back luminance balance and highlight
// width. Virtual/parametric scenic planning only: not calibrated, not
// photometry. Distinct from color12 sparkle (mirror balls/sequins) and
// color8 generic material; here a flat sheet reflects a scene colour.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color18 {

using color::Srgb;

struct MirrorPreset {
    const char* name;
    Srgb tint;              // reflection tint (silver ~ neutral)
    double reflectivity01;  // at normal incidence
    double roughness01;     // 0 polished, 1 satin/etched
};
std::vector<MirrorPreset> mirrorPresets();
std::optional<MirrorPreset> mirrorByName(const std::string& name);

struct MirrorMatch {
    MirrorPreset mirror;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
MirrorMatch nearestMirror(const Srgb& tintColor);

// Reflected scene colour: tint ratios applied per channel, scaled by
// normal-incidence reflectivity (silver darkens neutrally, gold/bronze
// suppress blue most).
Srgb reflectedMirrorColor(const MirrorPreset& mirror, const Srgb& scene);

// Reflectivity rises toward 1 at grazing angles (Schlick-style
// (1-cos)^5). Inverse angle in degrees: 0 at/below normal reflectivity,
// 90 at target >= 1 (the grazing limit).
double mirrorReflectivityAtAngle(const MirrorPreset& mirror,
                                 double angleDeg);
double angleForMirrorReflectivity(const MirrorPreset& mirror,
                                  double targetReflectivity01);

// Silvering foxing (dark spots/creep) with years and humidity:
// 1-exp(-0.05*(0.2+humidity)*years); inverse years (+inf at fraction 1).
double mirrorFoxingFraction(double years, double humidity01);
double yearsForMirrorFoxing(double fraction01, double humidity01);
Srgb foxedMirrorColor(const MirrorPreset& mirror, const Srgb& scene,
                      double years, double humidity01);

// Two-way (half-silvered) mirror: how visible the back scene is from
// the front, from front/back luminances: back/(front+back), 0 if both
// are 0. Inverse back luminance for a target visibility (+inf at 1).
double twoWayVisibility(double frontLuminance, double backLuminance);
double backLuminanceForVisibility(double frontLuminance,
                                  double targetVisibility01);
Srgb twoWayMirrorColor(const MirrorPreset& mirror, const Srgb& frontScene,
                       const Srgb& backScene, double frontLuminance,
                       double backLuminance);

// Highlight band widens with roughness (etched/satin mirrors).
double mirrorGlossWidthDeg(const MirrorPreset& mirror);
Srgb mirrorHighlightColor(const MirrorPreset& mirror, const Srgb& scene,
                          double angleFromSpecularDeg);

std::string explainMirror(const MirrorPreset& mirror);

} // namespace lumen::color18
