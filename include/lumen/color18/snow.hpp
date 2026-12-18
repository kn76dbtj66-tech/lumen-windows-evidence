#pragma once
// LUMEN color18 — scenic snow/frost dressing (real-look and artificial
// flock/paper snow): depth coverage over ground, compaction and
// footprint blue-shadow, melt clock vs temperature, crystal glint.
// Virtual/parametric scenic planning only: not calibrated, not
// photometry. Distinct from color11 memory colours (snow as a familiar
// colour) and color12 sparkle (sequins/glitter); here a dressed layer
// covers, compacts and melts.
#include "lumen/color/color.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color18 {

using color::Srgb;

struct SnowPreset {
    const char* name;
    Srgb base;
    double density01;       // 0 fresh powder, 1 icy crust
    double crystalGlint01;  // 0 matte flock, 1 glittering crystals
};
std::vector<SnowPreset> snowPresets();
std::optional<SnowPreset> snowByName(const std::string& name);

struct SnowMatch {
    SnowPreset snow;
    double deltaE = 0;
    double runnerUpDeltaE = 0;
};
SnowMatch nearestSnow(const Srgb& baseColor);

// Ground coverage vs dressed depth: 1-exp(-depth/scale), scale grows
// with density (powder covers fast). Inverse depth (+inf at coverage 1).
double snowCoverage(const SnowPreset& snow, double depthMm);
double depthForSnowCoverage(const SnowPreset& snow, double coverage01);
Srgb snowColorOver(const SnowPreset& snow, double depthMm,
                   const Srgb& ground);

// Compaction darkens and blue-greys the layer.
Srgb compactedSnowColor(const SnowPreset& snow, double compaction01);

// Footprint compression under load; inverse load (+inf at fraction 1).
// The print itself reads as a blue shadow hollow.
double footprintCompaction(const SnowPreset& snow, double loadKg);
double loadForFootprintCompaction(const SnowPreset& snow, double fraction01);
Srgb footprintSnowColor(const SnowPreset& snow, double compaction01);

// Melt clock: no melt at/below 0 C; above, 1-exp(-0.015*temp*hours).
// Inverse hours (+inf at fraction 1, or above 0 fraction at/below 0 C).
double snowMeltFraction(double hours, double tempC);
double hoursForSnowMelt(double fraction01, double tempC);
// Melted layer: wet-darkened remainder over the ground showing through.
Srgb meltedSnowColor(const SnowPreset& snow, double hours, double tempC,
                     const Srgb& ground);

// Crystal glint highlight; glittering snow has the narrower band.
double snowGlintWidthDeg(const SnowPreset& snow);
Srgb snowGlintColor(const SnowPreset& snow, double angleFromSpecularDeg);

std::string explainSnow(const SnowPreset& snow);

} // namespace lumen::color18
