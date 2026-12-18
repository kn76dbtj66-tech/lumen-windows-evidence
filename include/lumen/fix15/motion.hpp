#pragma once
// LUMEN fixture depth-15: pan/tilt motion-profile planning
// (lumen::fix15).
//
// Declared trapezoidal-velocity model only, from caller-entered move
// distance, peak velocity and acceleration limits: move time, peak
// velocity actually reached, distance/velocity at a time, the peak
// velocity or acceleration a target move time requires, and a
// synchronised-arrival plan that slows faster fixtures (lower peak
// velocity, same declared acceleration) so a group lands together.
// Plus shortest-path angular deltas, continuous-rotation turn counts
// and a declared exponential settling model. No motor, inertia,
// backlash or real fixture behaviour is built in or claimed.
//
// Demo mode only: profiles and times are data; nothing moves, emits
// DMX or enables physical output. Unknown distance/limits stay
// unknown and are never counted as arriving on time.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix15 {

struct MotionIssue {
    std::string code;
    std::string detail;
};

// ------------------------------------------------------------ profile
struct MotionProfile {
    double distanceDeg = 0.0;
    double timeSec = 0.0;
    double peakVelDegPerSec = 0.0; // actually reached (<= limit)
    double accelTimeSec = 0.0;     // ramp up (== ramp down)
    double cruiseTimeSec = 0.0;    // 0 for a triangular profile
    double accelDistanceDeg = 0.0; // distance during ramp up
    bool triangular = false;       // peak limit never reached
};
// Trapezoidal profile for `distanceDeg` >= 0 under peak-velocity and
// acceleration limits, both > 0. Zero distance is a real zero-time
// profile. Triangular when distance < vmax^2/amax (ramps meet).
[[nodiscard]] std::optional<MotionProfile> motionProfile(double distanceDeg,
                                                         double maxVelDegPerSec,
                                                         double maxAccelDegPerSec2);
// Distance covered / velocity at time t in [0, profile time] under
// the same declared model. t outside the move is nullopt, not
// extrapolated or clamped.
[[nodiscard]] std::optional<double> motionDistanceAt(double distanceDeg, double maxVelDegPerSec,
                                                     double maxAccelDegPerSec2, double tSec);
[[nodiscard]] std::optional<double> motionVelocityAt(double distanceDeg, double maxVelDegPerSec,
                                                     double maxAccelDegPerSec2, double tSec);
// Peak velocity a move of `distanceDeg` in exactly `timeSec` needs at
// declared acceleration: the smaller root of d = v*T - v^2/a.
// Nullopt when even a triangular profile at that acceleration is too
// slow (T < 2*sqrt(d/a)): no peak velocity fixes that.
[[nodiscard]] std::optional<double> peakVelForMoveTime(double distanceDeg, double timeSec,
                                                       double maxAccelDegPerSec2);
// Acceleration a move in exactly `timeSec` needs under a peak-velocity
// limit. Triangular regime (2d/T <= vmax): a = 4d/T^2. Trapezoidal:
// a = v^2/(v*T-d). Nullopt when T <= d/vmax with d > 0 (would need
// infinite acceleration), or on invalid input. Zero distance needs
// zero acceleration in any positive time.
[[nodiscard]] std::optional<double> accelForMoveTime(double distanceDeg, double timeSec,
                                                     double maxVelDegPerSec);

// ------------------------------------------------------------ sync arrival
struct MotionFixture {
    std::string id;
    std::optional<double> distanceDeg;       // unknown -> cannot sync
    std::optional<double> maxVelDegPerSec;   // unknown -> cannot sync
    std::optional<double> maxAccelDegPerSec2; // unknown -> cannot sync
};
enum class SyncVerdict { Ready, TooFast, Unknown, Invalid };
struct SyncEntry {
    std::string id;
    SyncVerdict verdict = SyncVerdict::Unknown;
    std::optional<double> naturalTimeSec;  // fastest move at its limits
    std::optional<double> scaledPeakVelDegPerSec; // peak to land on time
    std::vector<MotionIssue> issues;
};
struct SyncReport {
    std::vector<SyncEntry> entries; // input order
    SyncVerdict verdict = SyncVerdict::Unknown;
    std::optional<double> arrivalTimeSec; // common landing time
    std::optional<std::string> slowestId; // largest natural time
    std::size_t ready = 0, tooFast = 0, unknown = 0, invalid = 0;
    std::vector<MotionIssue> issues;
};
// Synchronised arrival: with no `targetTimeSec`, the group lands at
// the slowest fixture's natural time; with one, at that time. Each
// fixture keeps its declared acceleration and lowers its peak
// velocity to land exactly then (the slowest keeps its natural peak).
// A fixture whose natural time exceeds the target is TooFast, named,
// and no scaled peak is invented for it. Any unknown fixture makes
// the report Unknown (arrival time then only over known fixtures is
// NOT reported: arrivalTimeSec stays nullopt so nobody cues off a
// partial group); invalid values make it Invalid. An empty group is
// Unknown with no arrival time, not a vacuous Ready.
[[nodiscard]] SyncReport planSyncArrival(const std::vector<MotionFixture>& fixtures,
                                         std::optional<double> targetTimeSec);

// ------------------------------------------------------------ angles / turns
// Shortest signed angular delta from `fromDeg` to `toDeg`, in
// (-180, 180]. Exactly opposite is +180 (declared tie-break).
[[nodiscard]] std::optional<double> shortestAngularDeltaDeg(double fromDeg, double toDeg);
// Signed delta the long way round: shortest - sign*360, in
// [-360, 360); zero delta stays zero both ways.
[[nodiscard]] std::optional<double> longestAngularDeltaDeg(double fromDeg, double toDeg);
// Whole revolutions in a continuous rotation of `totalDeg` (signed):
// truncates toward zero, remainder keeps the sign.
[[nodiscard]] std::optional<long long> wholeRevolutions(double totalDeg);
[[nodiscard]] std::optional<double> revolutionRemainderDeg(double totalDeg);
// Cable-wrap position after rotating `deltaDeg` from a wrap state of
// `currentTurns` turns: currentTurns + delta/360 (fractional turns).
[[nodiscard]] std::optional<double> cableWrapTurnsAfter(double currentTurns, double deltaDeg);
// Is a wrap state within a caller-declared symmetric limit
// |turns| <= maxTurns (boundary inside)? No limit is built in.
[[nodiscard]] std::optional<bool> cableWrapWithinLimit(double turns, double maxTurns);

// ------------------------------------------------------------ settling
// Declared exponential settling: residual error after t seconds,
// initial * exp(-t/tau), tau > 0, initial >= 0, t >= 0.
[[nodiscard]] std::optional<double> settlingResidualDeg(double initialDeg, double tauSec,
                                                         double tSec);
// Time for the residual to fall to `thresholdDeg` in (0, initial]:
// tau * ln(initial/threshold). Threshold >= initial is a real 0
// (already settled); threshold <= 0 is nullopt (never reaches zero).
[[nodiscard]] std::optional<double> settlingTimeSec(double initialDeg, double tauSec,
                                                    double thresholdDeg);

} // namespace lumen::fix15
