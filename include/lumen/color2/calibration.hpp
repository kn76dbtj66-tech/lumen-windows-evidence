#pragma once
// LUMEN color2 — calibration depth: multi-point response curves (gamma fit +
// monotone LUT), 3x3 matrix correction, power-aware white balance,
// inter-fixture matching, thermal/aging drift models, recalibration advice
// and LUT CSV import/export. Demo mode only: virtual drives.
#include "lumen/color/calibration.hpp"
#include "lumen/color/color.hpp"
#include "lumen/color/mixing.hpp"
#include "lumen/color2/gamut.hpp"

#include <optional>
#include <string>
#include <vector>

namespace lumen::color2 {

using color::CalibrationProfile;
using color::Matrix3;

// ---------------------------------------------------------- response curves
struct ResponseSample {
    double drive = 0;    // requested drive 0..1
    double output = 0;   // measured output, normalized (1 = full drive ideal)
};

struct ResponseCurve {
    double gamma = 1.0;       // fitted power law output ~= black + gain*d^gamma
    double gain = 1.0;
    double blackLevel = 0.0;  // measured output at drive 0 (leakage)
    std::vector<ResponseSample> lut; // monotone samples, if built
    double rmsResidual = 0.0;        // fit vs samples
    double maxResidual = 0.0;
    bool valid = false;
    // LUT interpolation when a LUT exists, else the analytic power law.
    [[nodiscard]] double predict(double drive) const;
    // Inverse: drive needed for a desired normalized output (clamped).
    [[nodiscard]] double driveForOutput(double desired) const;
};

// Fit from measured samples. Samples are sorted, duplicate drives averaged,
// output forced monotone for the LUT. Needs >= 2 distinct drives to be valid.
ResponseCurve fitResponseCurve(std::vector<ResponseSample> samples,
                               bool buildLut = true);
// Human-readable problems with a measurement set (empty = clean): non-finite,
// out-of-range, non-monotonic, duplicate drives, saturated top end, too few.
std::vector<std::string> validateMeasurements(
    const std::vector<ResponseSample>& samples);

// CSV "drive,output" lines (header included on export, tolerated on import).
std::string responseCurveToCsv(const ResponseCurve& curve, int steps = 17);
std::optional<ResponseCurve> responseCurveFromCsv(const std::string& text);

// ---------------------------------------------------------- matrix correction
struct MatrixCorrection {
    Matrix3 matrix{};         // apply to measured XYZ to estimate true XYZ
    double meanDeltaE = 0.0;  // over the fitting pairs, after correction
    double maxDeltaE = 0.0;
    bool valid = false;
    [[nodiscard]] Xyz apply(const Xyz& measured) const;
};
// Least-squares 3x3 mapping measured -> target (needs >= 3 independent pairs).
MatrixCorrection fitMatrixCorrection(const std::vector<Xyz>& measured,
                                     const std::vector<Xyz>& target);

// ---------------------------------------------------------- white balance
struct WhiteBalanceResult {
    std::vector<double> drives;
    Xy achievedXy{};
    double deltaUv = 0.0;      // CIE 1960 uv distance to target white
    double achievedY = 0.0;
    double powerWatts = 0.0;
    bool feasible = false;     // deltaUv < 0.002 and Y reached within 1%
};
// NNLS white solve; powerPenalty > 0 adds a total-power penalty term
// (values around 1 are already strong; chromaticity error is reported in
// deltaUv, luminance is renormalized to targetY afterwards).
WhiteBalanceResult solveWhiteBalanceXy(const EmitterSet& set, Xy targetWhite,
                                       double targetY = 0.8,
                                       double powerPenalty = 0.0);
WhiteBalanceResult solveWhiteBalance(const EmitterSet& set, double kelvin,
                                     double targetY = 0.8,
                                     double powerPenalty = 0.0);

// ---------------------------------------------------------- fixture calibration
struct FixtureCalibration {
    std::string fixtureId;
    EmitterSet measured;                    // primaries as measured
    std::vector<ResponseCurve> curves;      // per emitter, may be empty
    MatrixCorrection matrix;                // optional XYZ correction
    double referenceKelvin = 6500.0;
    bool valid = false;
};
// measuredFullDrive: XYZ of each emitter alone at drive 1 (same order as
// ideal.emitters). samplesPerEmitter may be empty (identity curves).
FixtureCalibration buildFixtureCalibration(
    const std::string& fixtureId, const EmitterSet& ideal,
    const std::vector<Xyz>& measuredFullDrive,
    const std::vector<std::vector<ResponseSample>>& samplesPerEmitter = {},
    double referenceKelvin = 6500.0);
// Virtual drives for a target: mix solved on measured primaries, then each
// drive pre-distorted through its inverse response curve (linearization).
std::vector<double> drivesForTarget(const FixtureCalibration& cal,
                                    const Xyz& target);

// ---------------------------------------------------------- inter-fixture
struct FixtureMatchReport {
    std::vector<std::string> fixtureIds;
    std::vector<double> perFixtureMeanDeltaE; // vs the cross-fixture mean color
    double meanPairwiseDeltaE = 0.0;
    double maxPairwiseDeltaE = 0.0;
    double tolerance = 3.0;
    bool withinTolerance = false;
    [[nodiscard]] std::string summary() const;
};
// Achieved color of every fixture for every test color, pairwise CIEDE2000.
FixtureMatchReport matchFixtures(const std::vector<FixtureCalibration>& fixtures,
                                 const std::vector<Xyz>& testColors,
                                 double tolerance = 3.0);
// Chromaticity gamut every fixture can reach (intersection of hulls).
GamutPolygon commonGamut(const std::vector<EmitterSet>& sets);

// ---------------------------------------------------------- drift models
struct ThermalModel {
    double ambientC = 25.0;
    double steadyStateRiseC = 35.0;   // junction rise above ambient at full
    double timeConstantMin = 20.0;    // exponential approach to steady state
    double tempCoeffPerC = -0.0015;   // output change per degC of junction
    [[nodiscard]] double junctionTempAt(double minutesOn) const;
    // Output factor relative to cold start at ambient (1.0 at t=0).
    [[nodiscard]] double outputFactorAt(double minutesOn) const;
    [[nodiscard]] double steadyStateFactor() const;
};
// Hours until aging alone drops output to `fraction` (e.g. 0.9 = L90).
// +infinity when the rate is not negative.
double hoursToOutputFraction(double agingRatePer1000h, double fraction);

struct RecalibrationAdvice {
    bool due = false;
    double predictedDeltaE = 0.0;   // heuristic drift -> deltaE estimate
    double hoursUntilDue = 0.0;     // 0 when already due, +inf if never
    std::string reason;
};
// Heuristic: predictedDeltaE ~= 30 * |1 - driftFactor| (documented estimate,
// not a measurement). Due when it reaches `thresholdDeltaE`.
RecalibrationAdvice adviseRecalibration(const CalibrationProfile& profile,
                                        double currentLampHours,
                                        double ambientC = 25.0,
                                        double thresholdDeltaE = 3.0);

// Letter grade from verification errors: A <=1, B <=2, C <=3.5, D <=6, else F
// (maxDeltaE must also be <= 2x the mean threshold, else one grade worse).
char calibrationGrade(double meanDeltaE, double maxDeltaE);

} // namespace lumen::color2
