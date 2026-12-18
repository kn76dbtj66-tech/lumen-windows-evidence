#pragma once
// LUMEN fixture depth-20: single-degree-of-freedom resonance /
// vibration-isolation planning (lumen::fix20). fix19 planned the
// pendulum sway of a hanging fixture and static span deflection;
// neither plans elastic vibration of a fixture on its mount/truss:
// natural frequency from stiffness or static deflection, damping
// from a declared decay, transmissibility at a forcing frequency
// (fan, motor, bass), and separation from resonance. This does.
//
// Declared linear SDOF arithmetic only, from caller-entered mass
// and stiffness and/or static deflection and damping ratio. If both
// stiffness and deflection are entered, stiffness governs the
// frequency (declared precedence) and their consistency is exposed,
// never silently averaged. Unknown stiffness AND deflection leaves
// frequency unknown; unknown damping leaves transmissibility
// unknown (an undamped value is never substituted). At exact
// resonance with zero damping the response is unbounded: nullopt,
// never a faked huge number. No mount, material, forcing source or
// separation limit is built in. Multi-mode truss behaviour, rocking,
// nonlinearity, amplitude-dependent damping and fatigue are not
// modelled; separation from a declared ratio is not a safety claim.
//
// Demo mode only: frequencies, ratios and verdicts are data;
// nothing vibrates, mounts or powers a fixture or enables output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix20 {

inline constexpr const char* kResonanceDisclaimer =
    "PLANNING ESTIMATE ONLY - linear SDOF arithmetic from entered "
    "mass/stiffness/deflection/damping; NOT a vibration design and "
    "not a claim that a real mount is safe or quiet. Measure the "
    "installed system before relying on separation.";

struct ResonanceIssue {
    std::string code;
    std::string detail;
};

// One fixture-on-mount as entered. stiffness / staticDeflection /
// dampingRatio absent = unknown, never defaulted. At least one of
// stiffness/deflection is needed for any frequency figure; neither
// present is valid-but-unknown, not invalid.
struct ResonanceCase {
    double massKg = 0.0;                          // > 0
    std::optional<double> stiffnessNPerM;         // > 0 if present
    std::optional<double> staticDeflectionM;      // > 0 if present
    std::optional<double> dampingRatio;           // >= 0 if present (zeta)
    double gravityMps2 = 9.80665;                 // > 0
};
[[nodiscard]] std::vector<ResonanceIssue> validateResonanceCase(const ResonanceCase& c);
[[nodiscard]] bool isValidResonanceCase(const ResonanceCase& c);

// Effective stiffness, N/m: entered stiffness, else m*g/deflection.
// Nullopt when both unknown. Effective static deflection likewise:
// entered deflection, else m*g/stiffness.
[[nodiscard]] std::optional<double> effectiveStiffnessNPerM(const ResonanceCase& c);
[[nodiscard]] std::optional<double> effectiveStaticDeflectionM(const ResonanceCase& c);
// When both stiffness and deflection are entered: |k - m*g/delta|
// relative to m*g/delta. Nullopt unless both present. Exposed so a
// caller can judge the declared stiffness-governs precedence.
[[nodiscard]] std::optional<double> stiffnessConsistencyRelDiff(const ResonanceCase& c);

// Natural frequency (1/2pi)*sqrt(k/m), Hz, and period, s. Nullopt
// when stiffness and deflection are both unknown.
[[nodiscard]] std::optional<double> naturalFrequencyHz(const ResonanceCase& c);
[[nodiscard]] std::optional<double> naturalPeriodS(const ResonanceCase& c);
// Damped frequency f*sqrt(1-zeta^2), Hz. Nullopt when zeta unknown
// or zeta >= 1 (critically/over-damped: no oscillation frequency,
// refused rather than returned as 0 or imaginary).
[[nodiscard]] std::optional<double> dampedFrequencyHz(const ResonanceCase& c);
// Critical damping coefficient 2*sqrt(k*m), N*s/m, and the entered
// damping coefficient zeta*that (nullopt when zeta unknown).
[[nodiscard]] std::optional<double> criticalDampingCoeffNsPerM(const ResonanceCase& c);
[[nodiscard]] std::optional<double> dampingCoeffNsPerM(const ResonanceCase& c);

// Damping from a declared free-decay measurement: log decrement
// ln(x1/x2) of successive same-sign peaks (x1 > x2 > 0; equal peaks
// honestly 0, growing peaks refused), and zeta = delta /
// sqrt(4*pi^2 + delta^2). Inverse delta = 2*pi*zeta/sqrt(1-zeta^2),
// nullopt for zeta >= 1.
[[nodiscard]] std::optional<double> logDecrement(double peak1, double peak2);
[[nodiscard]] std::optional<double> dampingRatioFromLogDecrement(double delta);
[[nodiscard]] std::optional<double> logDecrementFromDampingRatio(double zeta);

// Forcing side. Forcing frequency >= 0 (0 = static, honestly ratio
// 0 and transmissibility 1). Frequency ratio r = f_forcing / f_n.
[[nodiscard]] std::optional<double> frequencyRatio(const ResonanceCase& c,
                                                   double forcingHz);
// Force/base-acceleration transmissibility magnitude
// sqrt((1+(2*zeta*r)^2) / ((1-r^2)^2 + (2*zeta*r)^2)) and dynamic
// amplification 1/sqrt((1-r^2)^2 + (2*zeta*r)^2). Nullopt when
// zeta or frequency unknown, and at r = 1 with zeta = 0 (unbounded).
[[nodiscard]] std::optional<double> transmissibility(const ResonanceCase& c,
                                                     double forcingHz);
[[nodiscard]] std::optional<double> dynamicAmplification(const ResonanceCase& c,
                                                         double forcingHz);
// True when r > sqrt(2): the isolation region, where transmissibility
// is below 1 for any zeta. At r = sqrt(2) exactly, false (T = 1).
[[nodiscard]] std::optional<bool> isIsolating(const ResonanceCase& c, double forcingHz);
// Separation |r - 1| (0 at exact resonance).
[[nodiscard]] std::optional<double> separationRatio(const ResonanceCase& c,
                                                    double forcingHz);

// Inverses for a target natural frequency > 0: stiffness m*(2pi f)^2,
// static deflection g/(2pi f)^2 (mass-independent), and the mass a
// given stiffness puts on target, k/(2pi f)^2.
[[nodiscard]] std::optional<double> stiffnessForFrequencyNPerM(double massKg,
                                                               double targetHz);
[[nodiscard]] std::optional<double> staticDeflectionForFrequencyM(double targetHz,
                                                                  double gravityMps2);
[[nodiscard]] std::optional<double> massForFrequencyKg(double stiffnessNPerM,
                                                       double targetHz);

// ---------------------------------------------------------------- fleet
struct ResonanceEntry {
    std::string name;
    std::optional<ResonanceCase> mount;        // unknown if absent
    std::optional<double> forcingHz;           // unknown if absent, >= 0
    std::optional<double> minSeparationRatio;  // unknown if absent, >= 0
};
enum class ResonanceVerdict { Separated, TooClose, Unknown, Invalid };
[[nodiscard]] const char* toString(ResonanceVerdict v);

struct ResonanceFleetReport {
    ResonanceVerdict verdict = ResonanceVerdict::Unknown;
    std::size_t knownCount = 0; // entries with a computable separation
    std::vector<std::string> unknownNames;
    std::vector<std::string> tooCloseNames; // separation < declared (boundary passes)
    std::string worstName;                  // smallest separation among known
    std::optional<double> worstSeparationRatio;
    std::vector<ResonanceIssue> issues;
    std::string disclaimer = kResonanceDisclaimer;
};
// Precedence Invalid > TooClose > Unknown > Separated. A mount with
// neither stiffness nor deflection is Unknown, never counted as
// separated; a known too-close entry is never masked by an unknown
// neighbour; empty fleet is Unknown. Present-but-invalid is Invalid
// even if a partner field is absent. Boundary passes.
[[nodiscard]] ResonanceFleetReport resonanceFleetReport(
    const std::vector<ResonanceEntry>& entries);

} // namespace lumen::fix20
