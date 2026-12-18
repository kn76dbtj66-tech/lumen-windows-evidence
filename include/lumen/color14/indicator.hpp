#pragma once
// LUMEN color14 — pH indicator colour: Henderson-Hasselbalch acid/base
// fraction, indicator presets (methyl orange, bromothymol blue, litmus,
// phenolphthalein, ...), universal-indicator rainbow across pH 0..14,
// pH estimation back from an observed colour, and best-indicator choice
// for a target endpoint. Virtual solutions for prop/lab-scene planning;
// pKa values are the standard published ones, colours are approximations.
#include "lumen/color/color.hpp"

#include <string>
#include <vector>

namespace lumen::color14 {

using color::LinearRgb;
using color::Srgb;

struct Indicator {
    const char* name;
    double pKa;
    Srgb acidColor; // fully protonated form
    Srgb baseColor; // fully deprotonated form
};

std::vector<Indicator> indicatorPresets();

// Fraction in the base (deprotonated) form: 1 / (1 + 10^(pKa - pH)).
// Exactly 0.5 at pH == pKa, ~0.09 / ~0.91 one pH unit either side.
double baseFraction(double ph, double pKa);
// Colour at a pH: linear-light blend of acid/base colours by fraction.
Srgb indicatorColor(const Indicator& ind, double ph);
// Visible transition range: pKa +/- 1 (fraction ~0.09..0.91).
struct PhRange { double low = 0, high = 0; };
PhRange transitionRange(const Indicator& ind);
bool inTransition(const Indicator& ind, double ph);
// Colour sensitivity d(fraction)/d(pH); maximum ln(10)/4 at pH == pKa.
double fractionSensitivity(double ph, double pKa);
// CIEDE2000 colour change per pH unit at a pH (finite difference).
double deltaEPerPh(const Indicator& ind, double ph);

// Universal indicator: rainbow gradient across pH 0 (red) .. 7 (green)
// .. 14 (violet), clamped outside 0..14.
Srgb universalColor(double ph);
// Estimate pH from an observed universal-indicator colour by scanning
// the gradient for the nearest CIEDE2000 match.
struct PhEstimate {
    double ph = 7;
    double deltaE = 0;   // match quality; large = colour is off-gradient
    bool reliable = false; // deltaE within a plausible reading tolerance
};
PhEstimate estimatePhUniversal(const Srgb& observed);
// Same, for a single indicator (scans pKa +/- 3).
PhEstimate estimatePh(const Indicator& ind, const Srgb& observed);

// Indicator whose pKa is closest to a target endpoint pH, with whether
// it is actually suitable (|pKa - target| <= 1).
struct IndicatorChoice {
    Indicator indicator;
    double pKaDistance = 0;
    bool suitable = false;
};
IndicatorChoice bestIndicatorForPh(double targetPh);

// Colours of an indicator sampled across a titration sweep.
std::vector<Srgb> titrationSweep(const Indicator& ind, double phFrom,
                                 double phTo, int steps);
// Largest single-step colour jump in a sweep and where it happens —
// the visible endpoint sharpness.
struct EndpointJump {
    double deltaE = 0;
    double atPh = 0;
};
EndpointJump sharpestEndpoint(const Indicator& ind, double phFrom,
                              double phTo, int steps = 140);

std::string explainIndicator(const Indicator& ind, double ph);

} // namespace lumen::color14
