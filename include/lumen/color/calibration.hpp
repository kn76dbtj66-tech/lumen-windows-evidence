#pragma once
// LUMEN color science — fixture color calibration.
// Measured-primary profiles, per-emitter gain trim, white-point trim,
// temperature / aging drift compensation, verification reports and a
// human-readable text serialization. Demo mode only: virtual drives.
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color {

struct CalibrationProfile {
    std::string fixtureId;
    std::vector<double> emitterGains;   // multiplies requested drives
    double referenceKelvin = 6500.0;    // white point the profile targets
    double referenceAmbientC = 25.0;
    double tempCoeffPerC = -0.0015;     // output change per °C above reference
    double agingRatePer1000h = -0.01;   // output change per 1000 h
    double measuredAtHours = 0.0;
    bool valid = false;
};

// Build a profile from full-drive measurements of each emitter: gain trims
// each emitter so its luminance matches the ideal set, preserving headroom
// by normalizing the largest gain to 1 when `preserveHeadroom` is set.
CalibrationProfile calibrateFromMeasurements(const std::string& fixtureId,
                                             const EmitterSet& ideal,
                                             const std::vector<Xyz>& measuredFullDrive,
                                             bool preserveHeadroom = true);
// Emitter set whose primaries are the measured ones (for accurate solving).
EmitterSet measuredEmitterSet(const EmitterSet& ideal,
                              const std::vector<Xyz>& measuredFullDrive);

// Apply gains + drift compensation for current ambient / lamp hours.
std::vector<double> applyCalibration(const std::vector<double>& drives,
                                     const CalibrationProfile& profile,
                                     double ambientC = 25.0, double lampHours = 0.0);
double driftFactor(const CalibrationProfile& profile, double ambientC, double lampHours);

// Drives that produce neutral white at kelvin, normalized so max drive = 1
// (or scaled to `intensity` of that). Empty if the set cannot make white.
std::vector<double> whiteTrimDrives(const EmitterSet& set, double kelvin,
                                    double intensity = 1.0);

struct VerificationEntry {
    std::string name;
    Xyz target{};
    Xyz achieved{};
    double deltaE = 0;
};
struct VerificationReport {
    std::vector<VerificationEntry> entries;
    double meanDeltaE = 0, maxDeltaE = 0;
    double threshold = 3.0;
    bool pass = false;
    [[nodiscard]] std::string summary() const;
};
// Solve each test color on `set` (optionally through a profile) and score it.
VerificationReport verifyCalibration(const EmitterSet& set,
                                     const std::vector<std::pair<std::string, Xyz>>& tests,
                                     const CalibrationProfile* profile = nullptr,
                                     double threshold = 3.0);
// Standard test palette: white points + primaries + pastels (sRGB based).
std::vector<std::pair<std::string, Xyz>> standardTestColors(double intensity = 0.8);

// Text serialization (key=value lines, stable, diff-friendly).
std::string profileToText(const CalibrationProfile& profile);
std::optional<CalibrationProfile> profileFromText(const std::string& text);

} // namespace lumen::color
