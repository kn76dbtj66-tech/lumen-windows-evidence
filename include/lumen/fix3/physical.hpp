#pragma once
// Physical data (lumen::fix3): plausibility validation, completeness,
// derived metrics (volume, efficacy, beam throw) and optics-vs-channels
// consistency. Unknown stays unknown: derived values are optional and
// never invented from defaults.
#include <array>
#include <optional>
#include <string>

#include "lumen/fix2/common.hpp"
#include "lumen/fixtures/fixture.hpp"

namespace lumen::fix3 {

using fixtures::FixtureDefinition;
using fixtures::Optics;
using fixtures::Physical;

// Field-level plausibility + cross-field checks (lens vs beam, efficacy).
[[nodiscard]] fix2::Issues validatePhysicalData(const Physical& physical,
                                                const Optics& optics);
// Definition-level: optics flags/ranges vs. the channels actually present,
// category vs. capability (e.g. "Moving Head" without Pan/Tilt).
[[nodiscard]] fix2::Issues validateOpticsConsistency(const FixtureDefinition& def);

// 0..100: share of the tracked physical fields that are present.
[[nodiscard]] double physicalCompletenessPercent(const Physical& physical);

struct PhysicalDerived {
    std::optional<double> volumeLitres;
    std::optional<double> footprintAreaM2;   // width x depth
    std::optional<std::array<double, 3>> dimensionsInch;
    std::optional<double> weightLb;
    std::optional<double> efficacyLmPerW;    // lumens / power
    std::optional<double> powerPerKg;
    std::optional<int> connectorPins;        // from dmxConnector text
};
[[nodiscard]] PhysicalDerived derivePhysical(const Physical& physical);
[[nodiscard]] std::optional<int> connectorPinCount(const std::string& connector);
[[nodiscard]] bool isKnownConnector(const std::string& connector);
[[nodiscard]] bool isKnownBulbType(const std::string& bulbType);

// Beam geometry (uniform-cone approximation, labelled as such in UI).
[[nodiscard]] std::optional<double> beamDiameterM(double distanceM, double beamDeg);
[[nodiscard]] std::optional<double> beamAreaM2(double distanceM, double beamDeg);
[[nodiscard]] std::optional<double> illuminanceLux(double lumens, double distanceM,
                                                   double beamDeg);
// Inverse: distance at which `lumens` in `beamDeg` yields `lux`.
[[nodiscard]] std::optional<double> throwDistanceM(double lumens, double lux,
                                                   double beamDeg);

[[nodiscard]] double mmToInch(double mm);
[[nodiscard]] double inchToMm(double inch);
[[nodiscard]] double kgToLb(double kg);
[[nodiscard]] double lbToKg(double lb);

} // namespace lumen::fix3
