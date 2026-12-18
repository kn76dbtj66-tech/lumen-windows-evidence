#pragma once
// LUMEN fixture depth-19: suspended-fixture pendulum sway planning
// (lumen::fix19). fix10 planned span statics and explicitly left
// "dynamics" unmodelled; fix13 planned outdoor wind load/stability
// and fix17 mount mislevel, but neither plans the swing of a fixture
// hanging from a point. This layer does, and nothing earlier does.
//
// Declared pendulum arithmetic only, from caller-entered pivot-to-
// centre-of-mass length, swing angle, mass and gravity: small-angle
// period 2*pi*sqrt(L/g) (a declared approximation -- the true period
// grows with amplitude and that growth is not modelled or hidden),
// exact geometric/energy figures at the entered angle (horizontal
// displacement, rise, speed and tension factor at the bottom),
// amplitude decay under a caller-declared per-cycle retention factor
// and the settle time to a declared angle, and the inverses (length
// for a target period, angle a declared clearance gap allows). No
// clearance, damping, period or tension limit is built in: those are
// caller-declared, and clearing a declared gap is not a claim that a
// real hang is safe. Cable stretch, pivot friction, air damping
// beyond the declared retention factor, torsion and coupled
// multi-fixture motion are not modelled.
//
// Demo mode only: periods, displacements and verdicts are data;
// nothing suspends, swings or powers a fixture or enables physical
// output. Unknown length, angle or gap stay unknown and are named
// as such, never counted as clearing.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix19 {

inline constexpr const char* kSwayDisclaimer =
    "PLANNING ESTIMATE ONLY - declared pendulum arithmetic from "
    "entered length/angle/gravity (small-angle period); NOT a "
    "rigging design and not a claim that a real hang clears or is "
    "safe. Verify with a qualified rigger before suspending anything.";

struct SwayIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value
};

// One hanging fixture as entered. Angle is the swing amplitude from
// vertical, in the declared planning domain [0, 90] degrees; beyond
// horizontal is refused, not extrapolated. gravityMps2 defaults to
// the conventional standard gravity; the caller may enter another.
struct SwayCase {
    double lengthM = 0.0;         // > 0, pivot to centre of mass
    double angleDeg = 0.0;        // [0, 90]
    double massKg = 0.0;          // > 0 (only tension figures need it)
    double gravityMps2 = 9.80665; // > 0
};
[[nodiscard]] std::vector<SwayIssue> validateSwayCase(const SwayCase& c);
[[nodiscard]] bool isValidSwayCase(const SwayCase& c);

// Small-angle period 2*pi*sqrt(L/g), s. Independent of angle and
// mass under the declared approximation.
[[nodiscard]] std::optional<double> swayPeriodS(const SwayCase& c);
[[nodiscard]] std::optional<double> swayFrequencyHz(const SwayCase& c);
// Horizontal displacement of the centre of mass at full swing,
// L*sin(angle), m. Zero angle is honestly 0.
[[nodiscard]] std::optional<double> horizontalDisplacementM(const SwayCase& c);
// Rise of the centre of mass at full swing, L*(1-cos(angle)), m.
[[nodiscard]] std::optional<double> riseM(const SwayCase& c);
// Speed at the bottom from energy, sqrt(2*g*L*(1-cos(angle))), m/s.
[[nodiscard]] std::optional<double> bottomSpeedMps(const SwayCase& c);
// Tension at the bottom as a multiple of weight, 3 - 2*cos(angle)
// (1 at rest, 3 released from horizontal).
[[nodiscard]] std::optional<double> bottomTensionFactor(const SwayCase& c);
[[nodiscard]] std::optional<double> bottomTensionN(const SwayCase& c);
// Signed clearance margin gap - displacement, m (negative = the
// swing reaches past the declared gap). Gap must be >= 0.
[[nodiscard]] std::optional<double> clearanceMarginM(const SwayCase& c, double gapM);

// Inverse: length whose small-angle period equals a target, m.
// Gravity is caller-declared. Target period must be > 0.
[[nodiscard]] std::optional<double> lengthForPeriodM(double periodS, double gravityMps2);
// Inverse: largest swing angle whose displacement fits a declared
// gap, degrees. A gap at or beyond the length admits the whole
// declared domain, so the honest answer caps at 90, never beyond.
[[nodiscard]] std::optional<double> maxAngleForGapDeg(double lengthM, double gapM);

// Amplitude after `cycles` (>= 0, may be fractional) under a
// caller-declared per-cycle retention factor in (0, 1]:
// angle * retention^cycles. Retention 1 means no decay, honestly.
[[nodiscard]] std::optional<double> amplitudeAfterCyclesDeg(double angleDeg, double retention,
                                                            double cycles);
// Cycles until the amplitude decays to a declared target angle.
// Already at/below target is 0. Nullopt when it never gets there:
// retention 1 with target below the start, or target 0 with a
// nonzero start (exponential decay approaches, never reaches).
[[nodiscard]] std::optional<double> cyclesToSettle(double angleDeg, double retention,
                                                   double targetDeg);
// Settle time cycles*period under the same declared decay, s.
[[nodiscard]] std::optional<double> settleTimeS(const SwayCase& c, double retention,
                                                double targetDeg);

// ---------------------------------------------------------------- fleet
struct SwayEntry {
    std::string name;
    std::optional<SwayCase> sway; // unknown if absent
    std::optional<double> gapM;   // unknown if absent, >= 0
};
enum class SwayVerdict { ClearsGap, ExceedsGap, Unknown, Invalid };
[[nodiscard]] const char* toString(SwayVerdict v);

struct SwayFleetReport {
    SwayVerdict verdict = SwayVerdict::Unknown;
    std::size_t knownCount = 0; // entries with case + gap
    std::vector<std::string> unknownNames;
    std::vector<std::string> exceedsNames; // displacement > gap (touching passes)
    std::string worstName;                 // smallest clearance margin among known
    std::optional<double> worstMarginM;    // gap - displacement, m
    std::vector<SwayIssue> issues;
    std::string disclaimer = kSwayDisclaimer;
};
// Precedence Invalid > ExceedsGap > Unknown > ClearsGap: a known
// clash is never masked by an unknown neighbour, and an unknown
// never lets the fleet pass. Empty fleet is Unknown, not a pass. A
// present-but-invalid field is Invalid even if its partner is absent.
// Boundary: displacement exactly equal to the gap passes (touching).
[[nodiscard]] SwayFleetReport swayFleetReport(const std::vector<SwayEntry>& entries);

} // namespace lumen::fix19
