#pragma once
// LUMEN fixture depth-16: position-feedback planning (lumen::fix16).
//
// Declared arithmetic only, from caller-entered encoder counts, stepper
// geometry, backlash deadband, homing index offsets and measured
// repeatability residuals: quantisation bins and their error bound,
// step size / step rate through microstepping and gearing, the output
// offset a gear deadband leaves depending on approach direction (and
// the compensation that cancels it), homing-offset correction and
// drift between home checks, and repeatability statistics judged
// against a caller-declared tolerance. No encoder, motor, gear train
// or homing sensor behaviour is built in or claimed: every figure is
// only as real as the numbers entered.
//
// Demo mode only: angles, counts and verdicts are data; nothing homes,
// moves or polls a fixture, emits DMX or enables physical output.
// Unknown values stay unknown and are named as such, never counted as
// zero error, on-target or within tolerance.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix16 {

struct EncoderIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value
};

// Normalise to [0,360). Non-finite input is returned unchanged so the
// caller can detect it instead of receiving a plausible-looking angle.
[[nodiscard]] double normalizeDeg360(double deg);
// Signed shortest rotation from->to in (-180,180]; +180 (not -180) for
// exactly opposite, so direction is deterministic.
[[nodiscard]] double shortestDeltaDeg(double fromDeg, double toDeg);

// ------------------------------------------------------------- encoder
// One count covers a bin of 360/countsPerRev degrees; count k covers
// [k*step, (k+1)*step) of the normalised angle and its representative
// angle is the bin centre. That convention is declared here, not a
// claim about any real encoder's index alignment.
[[nodiscard]] std::optional<double> degPerCount(int countsPerRev);
// Count whose bin contains `angleDeg` (any finite angle, wrapped).
// Nullopt on invalid countsPerRev or non-finite angle.
[[nodiscard]] std::optional<int> countForAngleDeg(double angleDeg, int countsPerRev);
// Bin-centre angle of `count` in [0, countsPerRev). Nullopt outside.
[[nodiscard]] std::optional<double> angleForCountDeg(int count, int countsPerRev);
// Angle the encoder would report for a true angle: its bin centre.
[[nodiscard]] std::optional<double> quantisedAngleDeg(double angleDeg, int countsPerRev);
// Signed reporting error quantised - true, in [-step/2, step/2).
[[nodiscard]] std::optional<double> quantisationErrorDeg(double angleDeg, int countsPerRev);
// Worst-case magnitude of that error: half a count. A resolution
// figure, not an accuracy claim (mounting, eccentricity and index
// alignment are not modelled).
[[nodiscard]] std::optional<double> quantisationErrorBoundDeg(int countsPerRev);
// Counts needed so the error bound is at most `maxErrorDeg` (> 0):
// ceil(180 / maxErrorDeg), at least 1.
[[nodiscard]] std::optional<int> countsForErrorBoundDeg(double maxErrorDeg);

// ------------------------------------------------------------- stepper
struct StepperSpec {
    int fullStepsPerRev = 0;   // motor full steps per motor revolution
    int microsteps = 1;        // microsteps per full step, >= 1
    double gearRatio = 1.0;    // motor revolutions per output revolution, > 0
};
[[nodiscard]] std::vector<EncoderIssue> validateStepper(const StepperSpec& spec);
// Output degrees per microstep: 360 / (fullSteps * microsteps * gear).
[[nodiscard]] std::optional<double> outputDegPerStep(const StepperSpec& spec);

struct StepMove {
    long long steps = 0;          // signed microsteps commanded
    double achievedDeg = 0.0;     // steps * outputDegPerStep
    double errorDeg = 0.0;        // achieved - requested
};
// Nearest whole microsteps for a requested output move (ties away
// from zero, matching std::llround). Open-loop arithmetic only: a
// stepper that stalls or loses steps is outside this model.
[[nodiscard]] std::optional<StepMove> stepsForMoveDeg(double moveDeg, const StepperSpec& spec);
// Microstep rate a slew speed needs, and its inverse. Speeds are
// magnitudes (>= 0); direction is the caller's business.
[[nodiscard]] std::optional<double> stepRateHz(double slewDegPerSec, const StepperSpec& spec);
[[nodiscard]] std::optional<double> maxSlewDegPerSec(double stepRateLimitHz,
                                                     const StepperSpec& spec);

// ------------------------------------------------------------ backlash
// Declared deadband model: total gear play `deadbandDeg` (>= 0). When
// the axis last approached from direction +1 (moving positive) the
// output rests deadband/2 behind the commanded angle; from -1 it
// rests deadband/2 ahead. Direction 0 (approach unknown) makes the
// resting output unknown too -- nullopt, unless the deadband is 0,
// when there is nothing to be uncertain about.
[[nodiscard]] std::optional<double> restingOutputDeg(double commandedDeg, int approachDirection,
                                                     double deadbandDeg);
// Commanded angle that lands the output on `desiredDeg` when the
// final approach is from `approachDirection` (+1/-1): desired plus
// direction * deadband/2. Direction 0 cannot compensate: nullopt
// (unless deadband is 0).
[[nodiscard]] std::optional<double> compensatedCommandDeg(double desiredDeg, int approachDirection,
                                                          double deadbandDeg);
// Output travel produced by a commanded travel that starts with a
// direction reversal: the first `deadbandDeg` of command takes up
// the play and moves nothing. Both inputs >= 0 (magnitudes).
[[nodiscard]] std::optional<double> outputTravelAfterReversalDeg(double commandedTravelDeg,
                                                                  double deadbandDeg);
// Commanded travel needed for a wanted output travel across a
// reversal: wanted + deadband. Wanted 0 still needs the play taken
// up if contact on the new side is required -- that is the declared
// reading, so it returns the deadband, not 0.
[[nodiscard]] std::optional<double> commandTravelForOutputDeg(double wantedOutputTravelDeg,
                                                               double deadbandDeg);

// -------------------------------------------------------------- homing
// A homing index found at raw angle `indexOffsetDeg` defines corrected
// zero there: corrected = normalise(raw - offset), and inverse.
[[nodiscard]] std::optional<double> correctedAngleDeg(double rawDeg, double indexOffsetDeg);
[[nodiscard]] std::optional<double> rawAngleDeg(double correctedDeg, double indexOffsetDeg);
// Signed residual of a measured index position against the declared
// one, shortest-path, in (-180,180].
[[nodiscard]] std::optional<double> homeResidualDeg(double measuredIndexDeg,
                                                    double declaredIndexDeg);
// Drift rate between two home checks: shortest-path residual change
// over the elapsed time (t2 > t1, seconds). Residuals near the
// +-180 wrap are read the short way, as homeResidualDeg reports them.
[[nodiscard]] std::optional<double> driftRateDegPerHour(double residual1Deg, double t1Sec,
                                                        double residual2Deg, double t2Sec);
// Residual projected `hoursAhead` (>= 0) at a constant entered rate.
// A projection of entered numbers, not a prediction about hardware.
[[nodiscard]] std::optional<double> projectedResidualDeg(double residualDeg,
                                                         double rateDegPerHour, double hoursAhead);
// Hours until |residual| first reaches `limitDeg` (> 0) at a constant
// rate. Already at/past the limit is a real 0. Nullopt when the rate
// never takes it there (including a zero rate inside the limit).
[[nodiscard]] std::optional<double> hoursToDriftLimit(double residualDeg, double rateDegPerHour,
                                                      double limitDeg);

// -------------------------------------------------------- repeatability
struct Repeatability {
    std::size_t count = 0;
    double meanDeg = 0.0;                 // systematic offset
    double rmsDeg = 0.0;                  // about zero, not about mean
    double maxAbsDeg = 0.0;               // worst single landing
    double rangeDeg = 0.0;                // max - min residual
    std::optional<double> sampleStdDevDeg; // nullopt below 2 samples
};
// Statistics of entered landing residuals (signed degrees from
// target, however measured). Empty input is unknown, not perfect:
// nullopt. Any non-finite residual invalidates the whole set.
[[nodiscard]] std::optional<Repeatability> repeatabilityOf(const std::vector<double>& residualsDeg);

enum class RepeatVerdict { Pass, Fail, Unknown, Invalid };
struct RepeatEntry {
    std::string id;
    // Absent = never measured. Present-but-empty is also unmeasured.
    std::optional<std::vector<double>> residualsDeg;
};
struct RepeatResult {
    std::string id;
    RepeatVerdict verdict = RepeatVerdict::Unknown;
    std::optional<Repeatability> stats; // present only when measured
    std::vector<EncoderIssue> issues;
};
struct RepeatReport {
    std::vector<RepeatResult> entries; // input order
    RepeatVerdict verdict = RepeatVerdict::Unknown;
    std::size_t pass = 0, fail = 0, unknown = 0, invalid = 0;
    // Worst measured fixture by maxAbsDeg; absent when none measured.
    std::optional<std::string> worstId;
    std::optional<double> worstMaxAbsDeg;
    std::vector<EncoderIssue> issues;
};
// Judge a fleet against a caller-declared tolerance (> 0): Pass when
// every measured landing is within it (boundary passes). Overall:
// Invalid if any entry/tolerance is invalid, else Fail if any fail,
// else Unknown if any unmeasured (or the fleet is empty), else Pass.
// An unmeasured fixture never lets the fleet claim Pass.
[[nodiscard]] RepeatReport repeatabilityReport(const std::vector<RepeatEntry>& entries,
                                               double toleranceDeg);

} // namespace lumen::fix16
