#pragma once
// LUMEN color19 — scenic cork & bark: fissure-depth shading, moisture
// darkening, sun bleaching, deterministic granule variation, matte gloss.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry. Distinct from color16 wood stain (grain/stain) and
// color18 foliage; cork/bark is fissured and porous.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color19 {
using color::Srgb;
struct CorkPreset { const char* name; Srgb base; double fissure01; double porosity01; };
std::vector<CorkPreset> corkPresets();
std::optional<CorkPreset> corkByName(const std::string& name);
struct CorkMatch { CorkPreset cork; double deltaE = 0; double runnerUpDeltaE = 0; };
CorkMatch nearestCork(const Srgb& baseColor);
// Fissure depth in [0,1]: factor 1-0.5*fissure*depth. Inverse may
// exceed [0,1] (unreachable); +inf for fissure-free cork, factor != 1.
double fissureShadingFactor(const CorkPreset& cork, double depth01);
double fissureDepthForFactor(const CorkPreset& cork, double factor);
Srgb corkFissureColor(const CorkPreset& cork, double depth01);
// Moisture darkening: 1-exp(-0.25*(0.3+porosity)*hoursWet);
// inverse hours (+inf at fraction 1).
double corkMoistureFraction(const CorkPreset& cork, double hoursWet);
double hoursForCorkMoisture(const CorkPreset& cork, double fraction01);
Srgb wetCorkColor(const CorkPreset& cork, double hoursWet);
// Sun bleaching: 1-exp(-0.08*(0.2+exposure)*years); inverse (+inf at 1).
double corkBleachFraction(double years, double exposure01);
double yearsForCorkBleach(double fraction01, double exposure01);
Srgb bleachedCorkColor(const CorkPreset& cork, double years, double exposure01);
// Deterministic per-granule variation, factor in [1-amount,1+amount].
double corkGranuleFactor(int granuleIndex, double amount01);
Srgb corkGranuleColor(const CorkPreset& cork, int granuleIndex, double amount01);
double corkGlossWidthDeg(const CorkPreset& cork);
Srgb corkHighlightColor(const CorkPreset& cork, double angleFromSpecularDeg);
std::string explainCork(const CorkPreset& cork);
} // namespace lumen::color19
