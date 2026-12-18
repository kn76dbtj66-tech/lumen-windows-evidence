#pragma once
// LUMEN color20 — wool felt (nonwoven): compression sheen, dye fade,
// pilling, deterministic fibre mottle, very matte gloss.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry. Distinct from color15 woven textile (warp/weft) and
// color18 velour (pile); felt is matted fibre with no weave or pile.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color20 {
using color::Srgb;
struct FeltPreset { const char* name; Srgb base; double loft01; double dyeFastness01; };
std::vector<FeltPreset> feltPresets();
std::optional<FeltPreset> feltByName(const std::string& name);
struct FeltMatch { FeltPreset felt; double deltaE = 0; double runnerUpDeltaE = 0; };
FeltMatch nearestFelt(const Srgb& baseColor);
// Compression flattens loft and raises sheen:
// factor = 1 + 0.3*pressure01*(1-0.5*loft). Inverse pressure may
// exceed [0,1] (unreachable, honestly reported).
double feltCompressionFactor(const FeltPreset& felt, double pressure01);
double feltPressureForFactor(const FeltPreset& felt, double factor);
Srgb compressedFeltColor(const FeltPreset& felt, double pressure01);
// Dye fade: 1-exp(-0.06*(0.2+exposure)*(1.2-fastness)*years);
// inverse years (+inf at fraction 1).
double feltFadeFraction(const FeltPreset& felt, double years, double exposure01);
double yearsForFeltFade(const FeltPreset& felt, double fraction01, double exposure01);
Srgb fadedFeltColor(const FeltPreset& felt, double years, double exposure01);
// Pilling under wear: 1-exp(-0.02*(0.4+loft)*hoursWear);
// inverse hours (+inf at fraction 1).
double feltPillFraction(const FeltPreset& felt, double hoursWear);
double hoursForFeltPill(const FeltPreset& felt, double fraction01);
Srgb pilledFeltColor(const FeltPreset& felt, double hoursWear);
// Deterministic fibre mottle, factor in [1-amount,1+amount].
double feltMottleFactor(int patchIndex, double amount01);
Srgb feltMottleColor(const FeltPreset& felt, int patchIndex, double amount01);
double feltGlossWidthDeg(const FeltPreset& felt);
Srgb feltHighlightColor(const FeltPreset& felt, double angleFromSpecularDeg);
std::string explainFelt(const FeltPreset& felt);
} // namespace lumen::color20
