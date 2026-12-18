#pragma once
// LUMEN color19 — scenic tile mosaic: grout area fraction from tile /
// grout geometry, average colour, deterministic per-tile variation,
// grout staining, glaze gloss. Virtual/parametric scenic planning
// only: not calibrated, not photometry. Distinct from color15 ceramic
// glaze (single glazed surface) — here grout geometry dominates.
#include "lumen/color/color.hpp"
#include <optional>
#include <string>
#include <vector>
namespace lumen::color19 {
using color::Srgb;
struct MosaicPreset { const char* name; Srgb base; double glaze01; double variation01; };
std::vector<MosaicPreset> mosaicPresets();
std::optional<MosaicPreset> mosaicByName(const std::string& name);
struct MosaicMatch { MosaicPreset mosaic; double deltaE = 0; double runnerUpDeltaE = 0; };
MosaicMatch nearestMosaic(const Srgb& baseColor);
// Square tiles: grout fraction 1-(tile/(tile+grout))^2. Inverse grout
// width (+inf at fraction 1, 0 at/below 0).
double groutFraction(double tileMm, double groutMm);
double groutWidthForFraction(double tileMm, double fraction01);
Srgb mosaicAverageColor(const MosaicPreset& mosaic, double tileMm,
                        double groutMm, const Srgb& groutColor);
// Deterministic per-tile variation scaled by the preset variation.
double mosaicTileFactor(const MosaicPreset& mosaic, int tileIndex);
Srgb mosaicTileColor(const MosaicPreset& mosaic, int tileIndex);
// Grout staining: 1-exp(-0.04*(0.25+exposure)*months); inverse (+inf at 1).
double groutStainFraction(double months, double exposure01);
double monthsForGroutStain(double fraction01, double exposure01);
Srgb stainedGroutColor(const Srgb& groutColor, double months, double exposure01);
Srgb stainedMosaicColor(const MosaicPreset& mosaic, double tileMm, double groutMm,
                        const Srgb& groutColor, double months, double exposure01);
// Missing/damaged tiles darken the average toward the substrate.
Srgb damagedMosaicColor(const MosaicPreset& mosaic, double tileMm, double groutMm,
                        const Srgb& groutColor, double missing01,
                        const Srgb& substrateColor);
double mosaicGlossWidthDeg(const MosaicPreset& mosaic);
Srgb mosaicHighlightColor(const MosaicPreset& mosaic, double angleFromSpecularDeg);
std::string explainMosaic(const MosaicPreset& mosaic);
} // namespace lumen::color19
