#pragma once
// LUMEN fixture depth-8: pan/tilt axis calibration (lumen::fix8).
//
// A calibration axis maps commanded position (normalised 0..1 across the
// channel's travel, coarse+fine combined) to measured physical angle in
// degrees, from points an operator measured on the real rig. Forward
// prediction and inverse correction are piecewise-linear through those
// points; a least-squares gain/offset fit quantifies how non-linear the
// axis really is. Extrapolation beyond the measured span is never silent:
// it is clamped-and-flagged or refused (unknown), per caller policy.
// Soft travel limits clamp with a flag, never wrap. Demo mode only:
// calibration is data for preview/planning; nothing here emits DMX or
// enables physical output. Unknown stays unknown and is named as such.
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix8 {

struct CalPoint {
    double commanded = 0.0;   // normalised 0..1
    double measuredDeg = 0.0; // physical angle at that command
};

struct AxisCalibration {
    std::string attribute; // e.g. "Pan", "Tilt"
    std::vector<CalPoint> points; // any order on input; sorted by use
    // Soft travel limits in commanded units; absent = full 0..1 travel.
    std::optional<double> softMin;
    std::optional<double> softMax;
    // Home (index) position in commanded units, if measured.
    std::optional<double> homeCommanded;
    std::string note; // free-form provenance, e.g. "measured 2026-12-16"
};

struct CalIssue {
    std::string code;   // stable: too-few-points, commanded-out-of-range,
                        // duplicate-commanded, non-monotonic-measured,
                        // non-finite, bad-soft-limits, home-outside-soft-limits,
                        // zero-span
    std::string detail; // human-readable, names the offending point
    bool fatal = true;  // fatal: axis unusable for correction
};

// Structural validation. An inverted axis (measured decreasing as commanded
// rises) is legitimate and not an issue; a direction *change* is.
[[nodiscard]] std::vector<CalIssue> validateAxis(const AxisCalibration& axis);
[[nodiscard]] bool axisUsable(const AxisCalibration& axis);

// Points sorted by commanded ascending (input order is not trusted).
[[nodiscard]] std::vector<CalPoint> sortedPoints(const AxisCalibration& axis);
[[nodiscard]] bool axisInverted(const AxisCalibration& axis); // usable axes only

enum class Extrapolation { Clamp, Refuse };
[[nodiscard]] const char* toString(Extrapolation policy);

struct CalResult {
    std::optional<double> value; // absent = unknown/refused, never guessed
    bool clamped = false;        // value was clamped (span or soft limits)
    std::string code;            // "" ok; else outside-measured-span,
                                 // soft-limit, axis-unusable, non-finite-input
};

// Forward: commanded 0..1 -> predicted measured degrees.
[[nodiscard]] CalResult measuredForCommanded(const AxisCalibration& axis,
                                             double commanded,
                                             Extrapolation policy = Extrapolation::Refuse);
// Inverse: desired degrees -> commanded 0..1 to send (soft limits applied).
[[nodiscard]] CalResult commandedForMeasured(const AxisCalibration& axis,
                                             double desiredDeg,
                                             Extrapolation policy = Extrapolation::Refuse);

// Least-squares fit measured = gain*commanded + offsetDeg over the points,
// plus how far reality sits from that line and from the ideal end-to-end
// line. All fields absent when the axis is unusable.
struct AxisFit {
    std::optional<double> gainDegPerUnit;
    std::optional<double> offsetDeg;
    std::optional<double> rmsResidualDeg;
    std::optional<double> maxResidualDeg;
    std::optional<double> rSquared; // 1 = perfectly linear
    // Max |measured - ideal| where ideal is the straight line between the
    // first and last measured points: the pointing error an uncalibrated
    // (purely linear) console would make, worst case.
    std::optional<double> maxLinearityErrorDeg;
    int pointCount = 0;
};
[[nodiscard]] AxisFit fitAxis(const AxisCalibration& axis);

// Commanded span actually covered by measurements, and degree span.
struct AxisSpan {
    std::optional<double> commandedMin, commandedMax;
    std::optional<double> measuredMinDeg, measuredMaxDeg;
    // Fraction of 0..1 travel covered by measurements (0..1).
    std::optional<double> coverage;
};
[[nodiscard]] AxisSpan axisSpan(const AxisCalibration& axis);

// ------------------------------------------------------------- two axes
struct PanTiltCalibration {
    std::optional<AxisCalibration> pan;  // absent = uncalibrated, unknown
    std::optional<AxisCalibration> tilt;
};

struct PointingResult {
    std::optional<double> panCommanded, tiltCommanded; // to send
    std::optional<double> predictedPanDeg, predictedTiltDeg;
    // Planar approximation sqrt(dPan^2 + dTilt^2) between desired and
    // predicted; absent if either axis is unknown. Named as approximate:
    // it is not a true spherical separation.
    std::optional<double> approxErrorDeg;
    bool clamped = false;
    std::vector<std::string> unknownAxes; // "Pan"/"Tilt" that could not answer
};

// Correct a desired (panDeg, tiltDeg) target through both axes.
[[nodiscard]] PointingResult pointAt(const PanTiltCalibration& cal,
                                     double panDeg, double tiltDeg,
                                     Extrapolation policy = Extrapolation::Refuse);

// ------------------------------------------------- multi-fixture alignment
struct FixtureCalibration {
    std::string id; // fixture instance id, e.g. "LX12"
    PanTiltCalibration cal;
};

struct AlignmentEntry {
    std::string id;
    PointingResult result;
};
struct AlignmentReport {
    std::vector<AlignmentEntry> entries; // input order
    // Spread (max-min) of predicted positions across fixtures that could
    // answer; absent with fewer than two answers. This is the residual
    // misalignment after correction -- the number alignment exists to shrink.
    std::optional<double> panSpreadDeg, tiltSpreadDeg;
    std::vector<std::string> unknownIds; // fixtures missing an answer
};
[[nodiscard]] AlignmentReport alignFixtures(const std::vector<FixtureCalibration>& fixtures,
                                            double panDeg, double tiltDeg,
                                            Extrapolation policy = Extrapolation::Refuse);

// ------------------------------------------------------------- text form
// Deterministic line format ("lumen-cal/1") for storing a calibration with
// a show file. Round-trips exactly for finite values; parse errors are
// named per line and never partially applied.
[[nodiscard]] std::string exportCalibrationText(const PanTiltCalibration& cal);
struct CalibrationImport {
    std::optional<PanTiltCalibration> cal; // absent on any error
    std::vector<std::string> errors;
    [[nodiscard]] bool ok() const { return cal.has_value(); }
};
[[nodiscard]] CalibrationImport importCalibrationText(const std::string& text);

} // namespace lumen::fix8
