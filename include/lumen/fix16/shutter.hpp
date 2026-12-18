#pragma once
// LUMEN fixture depth-16: mechanical shutter-blade planning
// (lumen::fix16).
//
// Declared geometry only, from a caller-entered circular aperture
// radius, blade edge position and blade speed: the open fraction of a
// circular gate behind one straight blade edge (circular-segment
// area), the edge position a target open fraction needs, the same
// for a symmetric two-blade shutter, where the centroid of the open
// region sits (a half-open single blade does not just dim the beam,
// it moves its centre), blade transit times, the full-open-equivalent
// exposure a blade pulse actually delivers while it is still
// sweeping, and the fastest full-open flash rate a declared hold /
// closed dwell allows. This complements fix12's iris scaling (a
// centred circular hole) and fix13's strobe timing (rates against
// declared limits): here the blade geometry itself is the subject.
// No blade, motor or gate behaviour is built in or claimed.
//
// Demo mode only: fractions, times and verdicts are data; nothing
// opens or closes a shutter, flashes a fixture, emits DMX or enables
// physical output. Unknown radius/speed stay unknown and are named
// as such, never counted as fast enough or fully open.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix16 {

struct ShutterIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value
};

// --------------------------------------------------------- one blade
// Edge position `edgeOffsetM` is the signed distance of the straight
// blade edge from the aperture centre; the blade covers the side
// beyond the edge. Edge at +radius: blade clear, fully open. Edge at
// -radius: fully closed. Edge through the centre: exactly half.
// Positions beyond +-radius clamp to fully open / closed (a real
// blade can park past the gate); non-finite input is nullopt.
[[nodiscard]] std::optional<double> openFractionOneBlade(double radiusM, double edgeOffsetM);
// Open area in m^2: fraction * pi * radius^2.
[[nodiscard]] std::optional<double> openAreaOneBladeM2(double radiusM, double edgeOffsetM);
// Inverse: edge offset for a target open fraction in [0,1]. The
// endpoints return exactly -radius / +radius. Monotonic in the
// fraction, so bisection on the segment formula is exact to ~1e-12.
[[nodiscard]] std::optional<double> edgeOffsetForOpenFraction(double radiusM, double fraction);
// Centroid of the open region along the blade-travel axis, metres
// from the aperture centre (negative: shifted away from the covered
// side). Fully open is a real 0; fully closed has no open region and
// is nullopt, not 0. A semicircle (edge at centre) sits at -4R/(3pi).
[[nodiscard]] std::optional<double> openCentroidOneBladeM(double radiusM, double edgeOffsetM);

// -------------------------------------------------------- two blades
// Symmetric pair: edges at +-halfGapM, open region is the central
// band. Half-gap 0 is closed, radius (or beyond) fully open. The
// centroid stays centred by symmetry, unlike the single blade.
[[nodiscard]] std::optional<double> openFractionTwoBlades(double radiusM, double halfGapM);
[[nodiscard]] std::optional<double> openAreaTwoBladesM2(double radiusM, double halfGapM);
// Inverse: half-gap for a target open fraction in [0,1]; endpoints
// return exactly 0 / radius.
[[nodiscard]] std::optional<double> halfGapForOpenFraction(double radiusM, double fraction);

// ------------------------------------------------------------ transit
// Time for one blade edge to sweep the whole gate at a constant
// entered speed: 2*radius / speed. Each blade of a symmetric pair
// travels only the radius, so its sweep takes half as long.
[[nodiscard]] std::optional<double> transitTimeOneBladeSec(double radiusM, double bladeSpeedMPerSec);
[[nodiscard]] std::optional<double> transitTimeTwoBladesSec(double radiusM,
                                                             double bladeSpeedMPerSec);
// Integral of open fraction over edge travel, in metres of
// full-open-equivalent travel: sweeping one blade from closed to
// open averages exactly half open, so the integral is the radius.
// The two-blade band opens faster than linearly near closed and its
// integral is radius * (1 - 4/(3pi)) ~= 0.576 * radius.
[[nodiscard]] std::optional<double> sweepIntegralOneBladeM(double radiusM);
[[nodiscard]] std::optional<double> sweepIntegralTwoBladesM(double radiusM);
// Partial sweep: integral of the one-blade open fraction as the edge
// travels from `fromOffsetM` to `toOffsetM` (either direction; the
// result is the positive exposure integral of the travel). Edge
// positions beyond the gate count at their clamped fraction (parked
// clear is fully open for that whole stretch, parked shut is dark).
[[nodiscard]] std::optional<double> sweepIntegralBetweenM(double radiusM, double fromOffsetM,
                                                          double toOffsetM);

// -------------------------------------------------------------- pulses
// A full pulse: sweep open, hold fully open `holdOpenSec`, sweep
// shut. Returns the full-open-equivalent exposure seconds actually
// delivered -- less than the pulse's wall-clock length, because the
// sweeps are only partly open. Wall clock is available separately
// so the two are never confused.
[[nodiscard]] std::optional<double> pulseExposureOneBladeSec(double radiusM,
                                                             double bladeSpeedMPerSec,
                                                             double holdOpenSec);
[[nodiscard]] std::optional<double> pulseExposureTwoBladesSec(double radiusM,
                                                              double bladeSpeedMPerSec,
                                                              double holdOpenSec);
[[nodiscard]] std::optional<double> pulseWallClockOneBladeSec(double radiusM,
                                                              double bladeSpeedMPerSec,
                                                              double holdOpenSec);
[[nodiscard]] std::optional<double> pulseWallClockTwoBladesSec(double radiusM,
                                                               double bladeSpeedMPerSec,
                                                               double holdOpenSec);
// Fastest repeating full-open pulse rate (Hz) when each cycle must
// also hold open at least `minHoldOpenSec` and stay shut at least
// `minClosedSec` (both caller-declared, >= 0): 1 / (sweeps + dwells).
// Zero dwells is allowed and means back-to-back sweeps.
[[nodiscard]] std::optional<double> maxPulseRateOneBladeHz(double radiusM,
                                                           double bladeSpeedMPerSec,
                                                           double minHoldOpenSec,
                                                           double minClosedSec);
[[nodiscard]] std::optional<double> maxPulseRateTwoBladesHz(double radiusM,
                                                            double bladeSpeedMPerSec,
                                                            double minHoldOpenSec,
                                                            double minClosedSec);
// Average transmission of a repeating pulse train at `rateHz`: the
// per-pulse exposure times the rate. Nullopt when the rate exceeds
// the mechanical maximum above -- a train that cannot physically
// repeat has no average, it is not silently capped.
[[nodiscard]] std::optional<double> averageTransmissionOneBlade(double radiusM,
                                                                double bladeSpeedMPerSec,
                                                                double holdOpenSec,
                                                                double minClosedSec, double rateHz);

// --------------------------------------------------------------- fleet
enum class ShutterVerdict { Ready, TooSlow, Unknown, Invalid };
struct ShutterEntry {
    std::string id;
    std::optional<double> radiusM;          // unknown -> cannot judge
    std::optional<double> bladeSpeedMPerSec; // unknown -> cannot judge
    bool twoBlades = false;
};
struct ShutterResult {
    std::string id;
    ShutterVerdict verdict = ShutterVerdict::Unknown;
    std::optional<double> maxPulseRateHz; // present only when judgeable
    std::vector<ShutterIssue> issues;
};
struct ShutterReport {
    std::vector<ShutterResult> entries; // input order
    ShutterVerdict verdict = ShutterVerdict::Unknown;
    std::size_t ready = 0, tooSlow = 0, unknown = 0, invalid = 0;
    // Slowest judgeable fixture (lowest max rate); absent if none.
    std::optional<std::string> slowestId;
    std::optional<double> slowestMaxRateHz;
    std::vector<ShutterIssue> issues;
};
// Can every fixture repeat a full-open pulse at `requiredRateHz`
// (> 0) with the declared dwells? Overall: Invalid if any entry or
// the requirement is invalid, else TooSlow if any judgeable fixture
// cannot keep up, else Unknown if any fixture is unmeasured (or the
// fleet is empty), else Ready. Boundary rate counts as Ready.
[[nodiscard]] ShutterReport shutterFleetReport(const std::vector<ShutterEntry>& entries,
                                               double requiredRateHz, double minHoldOpenSec,
                                               double minClosedSec);

} // namespace lumen::fix16
