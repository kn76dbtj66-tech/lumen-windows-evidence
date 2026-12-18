#pragma once
// LUMEN fixture depth-13: strobe / flash timing planning (lumen::fix13).
//
// Declared arithmetic only, from caller-entered rate, duty, pulse width,
// peak power and caller-declared flash limits: period/duty/pulse
// conversions, flash-start counts in a window, flashes under a linear
// rate ramp, energy per flash and average power, circular phase spread
// across synchronised fixtures, and verdicts against the entered limit.
//
// This is NOT a photosensitivity, medical or regulatory assessment and
// no limit is built in: a verdict of Within means only "within the limit
// the caller entered" (see kStrobeDisclaimer). Unknown rate or a missing
// limit is Unknown, never Within. Demo mode only: figures are data;
// nothing flashes a fixture, emits DMX or enables physical output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix13 {

inline constexpr const char* kStrobeDisclaimer =
    "Planning arithmetic against caller-declared limits only; not a "
    "photosensitivity, medical or regulatory safety assessment.";

struct StrobeIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value/id
};

// ------------------------------------------------------------ conversions
// Period of a flash rate. Rate 0 (off) has no period: nullopt, as for
// negative / non-finite rates.
[[nodiscard]] std::optional<double> strobePeriodSeconds(double rateHz);
// Inverse. Period must be > 0.
[[nodiscard]] std::optional<double> strobeRateHz(double periodSeconds);
// Pulse (on) width from rate and duty fraction in (0,1]. Rate 0: nullopt
// (no pulse exists), not a zero-width pulse.
[[nodiscard]] std::optional<double> pulseWidthSeconds(double rateHz, double dutyFraction);
// Duty fraction from rate and pulse width; nullopt when the pulse would
// exceed the period (duty > 1) or inputs are invalid.
[[nodiscard]] std::optional<double> dutyFraction(double rateHz, double pulseSeconds);
// Dark (off) gap between pulses: period - pulse. Nullopt as above.
[[nodiscard]] std::optional<double> darkGapSeconds(double rateHz, double dutyFraction);

// Flash starts in [0, windowSeconds) for a periodic strobe whose first
// flash starts at t=0. Rate 0 is a real 0. Nullopt on invalid input.
[[nodiscard]] std::optional<long long> flashesInWindow(double rateHz, double windowSeconds);
// Flashes under a linear rate ramp fromHz -> toHz over durationSeconds:
// integral of rate = mean rate * duration (fractional: an expectation
// over phase, not a guaranteed integer count). Nullopt invalid.
[[nodiscard]] std::optional<double> flashesDuringRamp(double fromHz, double toHz,
                                                      double durationSeconds);
// Duration of a linear ramp that yields `flashes` flashes, or nullopt
// when both rates are 0 (never accumulates) / inputs invalid.
[[nodiscard]] std::optional<double> rampDurationForFlashes(double fromHz, double toHz,
                                                           double flashes);

// ------------------------------------------------------------ energy
// Energy of one rectangular pulse: peakW * pulseSeconds (joules).
[[nodiscard]] std::optional<double> energyPerFlashJ(double peakW, double pulseSeconds);
// Average power of a rectangular pulse train: peakW * duty.
[[nodiscard]] std::optional<double> averagePowerW(double peakW, double dutyFraction);
// Peak power implied by an average and a duty; duty 0 with average > 0
// is impossible (nullopt), duty 0 with average 0 is undefined (nullopt).
[[nodiscard]] std::optional<double> peakPowerW(double averageW, double dutyFraction);

struct DutyCap {
    double maxDutyFraction = 0.0; // in [0,1]
    bool clamped = false;         // true when even duty 1 stays under the cap
};
// Largest duty keeping average power <= averageCapW at peakW. Peak 0
// never draws power: duty 1, clamped=true. Nullopt invalid.
[[nodiscard]] std::optional<DutyCap> maxDutyForAveragePower(double peakW, double averageCapW);

// ------------------------------------------------------------ phase sync
struct PhaseSpread {
    double spreadDeg = 0.0;       // 360 - largest empty arc; 0 = all aligned
    double meanResultant = 0.0;   // circular R in [0,1]; 1 = perfectly aligned
    std::optional<double> meanPhaseDeg; // [0,360); nullopt when R ~ 0 (undefined)
    std::size_t count = 0;
};
// Circular spread of entered phases (degrees, any finite value, taken
// mod 360). Nullopt for an empty list or a non-finite phase: an unknown
// phase is not silently dropped to make the rig look synchronised.
[[nodiscard]] std::optional<PhaseSpread> phaseSpread(const std::vector<double>& phasesDeg);
// Phase offset that aligns a fixture at `phaseDeg` to `referenceDeg`,
// as a delay in [0, period): delay = ((reference-phase) mod 360)/360*period.
[[nodiscard]] std::optional<double> alignDelaySeconds(double phaseDeg, double referenceDeg,
                                                      double rateHz);

// ------------------------------------------------------------ declared limit
// A caller-declared limit. Either or both fields may be set; a limit
// with neither field judges nothing (verdict Unknown).
struct FlashLimit {
    std::optional<double> maxRateHz;          // >= 0
    std::optional<long long> maxFlashes;      // >= 0, per windowSeconds
    double windowSeconds = 1.0;               // > 0 when maxFlashes is set
};

enum class FlashVerdict { Within, Exceeds, Unknown, Invalid };

struct StrobeFixture {
    std::string id;
    std::optional<double> rateHz;       // unknown stays unknown
    std::optional<double> dutyFraction; // (0,1] when known; 0 = dark
    std::optional<double> peakW;
};

struct StrobeAssessment {
    std::string id;
    FlashVerdict verdict = FlashVerdict::Unknown;
    std::optional<long long> flashesInWindow; // when rate + window known
    std::optional<double> averageW;           // when peak + duty known
    std::vector<StrobeIssue> issues;
};

struct StrobeReport {
    std::vector<StrobeAssessment> fixtures; // input order
    std::size_t within = 0, exceeds = 0, unknown = 0, invalid = 0;
    // Pass rate over assessed (Within+Exceeds) only; nullopt when none
    // could be assessed -- unknowns never inflate it.
    std::optional<double> passRate;
    std::optional<std::string> worstId; // highest rate among Exceeds
    std::vector<StrobeIssue> issues;    // duplicates, invalid limit, ...
};

// Judge one fixture against the declared limit. Invalid entered values
// (negative rate, duty outside [0,1], ...) are Invalid, not Unknown;
// missing rate or an empty/invalid limit is Unknown (limit problems are
// also reported in issues by evaluateStrobe).
[[nodiscard]] StrobeAssessment assessStrobe(const StrobeFixture& fixture,
                                            const FlashLimit& limit);
[[nodiscard]] StrobeReport evaluateStrobe(const std::vector<StrobeFixture>& fixtures,
                                          const FlashLimit& limit);
[[nodiscard]] std::vector<StrobeIssue> validateFlashLimit(const FlashLimit& limit);

} // namespace lumen::fix13
