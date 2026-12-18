#pragma once
// LUMEN color19 — scenic paper / cardboard: corrugated-flute shading,
// humidity cockling (warp), yellowing, foxing spots, exposed edge
// core, matte gloss. Virtual/parametric scenic planning only: not
// calibrated, not photometry. Distinct from color15 weave, color16
// scrim and color18 snow paper-flock.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color19 {
using color::Srgb;
struct PaperPreset { const char* name; Srgb base; double flute01; double absorbency01; };
std::vector<PaperPreset> paperPresets();
std::optional<PaperPreset> paperByName(const std::string& name);
struct PaperMatch { PaperPreset paper; double deltaE = 0; double runnerUpDeltaE = 0; };
PaperMatch nearestPaper(const Srgb& baseColor);
// Corrugated flutes across x01: 1-flute*0.35*(0.5-0.5*cos(2*pi*n*x));
// crests at flute boundaries are 1, troughs darkest. Flat paper = 1.
double fluteShadingFactor(const PaperPreset& paper, double x01, double flutesAcross);
Srgb flutedPaperColor(const PaperPreset& paper, double x01, double flutesAcross);
// Humidity warp: rh^2*(1-exp(-hours*(0.3+absorbency)/12)). Inverse
// hours: +inf when the target meets/exceeds the rh^2 ceiling (or rh=0).
double paperWarpFraction(const PaperPreset& paper, double humidity01, double hours);
double hoursForPaperWarp(const PaperPreset& paper, double humidity01, double fraction01);
Srgb cockledPaperColor(const PaperPreset& paper, double humidity01, double hours);
// Yellowing: 1-exp(-0.06*(0.15+light)*years); inverse (+inf at 1).
double paperYellowingFraction(double years, double light01);
double yearsForPaperYellowing(double fraction01, double light01);
Srgb yellowedPaperColor(const PaperPreset& paper, double years, double light01);
// Foxing: 1-exp(-0.03*(0.2+humidity)*years); inverse (+inf at 1).
double paperFoxingFraction(double years, double humidity01);
double yearsForPaperFoxing(double fraction01, double humidity01);
Srgb foxedPaperColor(const PaperPreset& paper, double years, double humidity01);
// Cut edge exposes the kraft core as core01 goes 0 (face) to 1 (core).
Srgb paperEdgeColor(const PaperPreset& paper, double core01);
double paperGlossWidthDeg(const PaperPreset& paper);
Srgb paperHighlightColor(const PaperPreset& paper, double angleFromSpecularDeg);
std::string explainPaper(const PaperPreset& paper);
} // namespace lumen::color19
