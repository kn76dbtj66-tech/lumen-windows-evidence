#pragma once
// LUMEN fixture depth-13: colour / gobo wheel motion planning
// (lumen::fix13).
//
// Declared geometry/kinematics only, from caller-entered slot count,
// angles, slew speed and acceleration: slot positions, shortest-path
// indexing (direction matters on a wheel that can turn either way),
// trapezoidal-profile move times, continuous-spin slot-pass frequency
// and aperture dwell, split positions between adjacent slots, nearest
// slot / snap tolerance, and index-error residuals. No fixture's real
// wheel behaviour (backlash, homing, sensor layout) is invented.
// Demo mode only: angles and times are data; nothing turns a wheel,
// emits DMX or enables physical output. Unknown stays unknown.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix13 {

struct WheelIssue {
    std::string code;
    std::string detail;
};

// Normalise to [0,360). Non-finite input is returned unchanged so the
// caller can detect it instead of receiving a plausible-looking angle.
[[nodiscard]] double normalizeDeg360(double deg);
// Signed shortest rotation from->to in (-180,180]; +180 (not -180) for
// exactly opposite, so direction is deterministic.
[[nodiscard]] double shortestRotationDeg(double fromDeg, double toDeg);

// ------------------------------------------------------------ slot layout
struct WheelSpec {
    int slotCount = 0;                 // >= 1 (1 = fixed/open only)
    double offsetDeg = 0.0;            // angle of slot 0
    std::optional<double> apertureDeg; // beam aperture width at the wheel
};
[[nodiscard]] std::vector<WheelIssue> validateWheel(const WheelSpec& spec);
// Pitch between adjacent slots: 360/slotCount. Nullopt invalid spec.
[[nodiscard]] std::optional<double> slotPitchDeg(const WheelSpec& spec);
// Angle of slot `index` (0-based, must be < slotCount), in [0,360).
[[nodiscard]] std::optional<double> slotAngleDeg(const WheelSpec& spec, int index);
// Aperture as a fraction of pitch: > 1 means the aperture always sees
// (parts of) two slots -- no clean single-slot position exists.
// Nullopt when aperture unknown/invalid.
[[nodiscard]] std::optional<double> aperturePitchFraction(const WheelSpec& spec);

struct NearestSlot {
    int index = 0;
    double slotAngleDeg = 0.0;
    double residualDeg = 0.0; // shortest rotation angle -> slot, (-180,180]
};
// Nearest slot to an entered wheel angle. Ties resolve to the lower
// index. Nullopt invalid spec / non-finite angle.
[[nodiscard]] std::optional<NearestSlot> nearestSlot(const WheelSpec& spec, double angleDeg);
// Is `angleDeg` within toleranceDeg of some slot centre (a clean index)?
// Nullopt invalid; tolerance must be >= 0.
[[nodiscard]] std::optional<bool> isIndexed(const WheelSpec& spec, double angleDeg,
                                            double toleranceDeg);
// Split position: fraction f in [0,1] of the pitch from slot `index`
// toward the next slot (wrapping). f=0 is the slot, f=0.5 midway.
[[nodiscard]] std::optional<double> splitAngleDeg(const WheelSpec& spec, int index,
                                                  double fraction);
// Index error: shortest rotation commanded -> measured. Nullopt non-finite.
[[nodiscard]] std::optional<double> indexErrorDeg(double commandedDeg, double measuredDeg);

// ------------------------------------------------------------ motion
enum class WheelDirection { Clockwise, CounterClockwise, None };
// Direction of the shortest rotation; None when already there (< 1e-9 deg).
// Sign convention: positive rotation = Clockwise as entered by the caller.
[[nodiscard]] WheelDirection shortestDirection(double fromDeg, double toDeg);

// Constant-speed indexing time: |shortest rotation| / slewDegPerSec.
[[nodiscard]] std::optional<double> indexTimeSeconds(double fromDeg, double toDeg,
                                                     double slewDegPerSec);
struct TrapezoidMove {
    double distanceDeg = 0.0;   // absolute rotation travelled
    double peakDegPerSec = 0.0; // reached speed (<= slew limit)
    double accelSeconds = 0.0;  // one ramp (accel == decel, declared model)
    double cruiseSeconds = 0.0; // 0 for a triangular profile
    double totalSeconds = 0.0;
};
// Trapezoidal velocity profile over the shortest rotation: accelerate at
// accelDegPerSec2 up to slewDegPerSec, cruise, decelerate symmetrically.
// Short moves never reach slew speed (triangular profile).
[[nodiscard]] std::optional<TrapezoidMove> trapezoidMove(double fromDeg, double toDeg,
                                                         double slewDegPerSec,
                                                         double accelDegPerSec2);

// ------------------------------------------------------------ continuous spin
[[nodiscard]] std::optional<double> rpmToDegPerSec(double rpm);   // signed
[[nodiscard]] std::optional<double> degPerSecToRpm(double degPerSec);
// Slots passing the aperture per second at a spin speed: |rpm|/60*slots.
[[nodiscard]] std::optional<double> slotPassHz(const WheelSpec& spec, double rpm);
// Time one slot spends crossing the aperture: apertureDeg / |degPerSec|.
// Nullopt when aperture unknown or the wheel is stopped (dwell unbounded,
// reported as unknown rather than infinity).
[[nodiscard]] std::optional<double> apertureDwellSeconds(const WheelSpec& spec, double rpm);
// Spin speed at which slots pass at `hz`: hz*60/slots rpm (magnitude).
[[nodiscard]] std::optional<double> rpmForSlotPassHz(const WheelSpec& spec, double hz);

// ------------------------------------------------------------ batch plan
struct WheelRequest {
    std::string id;
    WheelSpec spec;
    int targetSlot = 0;
    std::optional<double> currentAngleDeg; // unknown -> move unknown
    std::optional<double> slewDegPerSec;   // unknown -> time unknown
    std::optional<double> accelDegPerSec2; // optional refinement
};
enum class WheelVerdict { Ready, Unknown, Invalid };
struct WheelPlanEntry {
    std::string id;
    WheelVerdict verdict = WheelVerdict::Unknown;
    std::optional<double> targetAngleDeg;
    std::optional<double> rotationDeg;   // signed shortest rotation
    std::optional<double> moveSeconds;   // trapezoid if accel known, else constant-speed
    std::vector<WheelIssue> issues;
};
struct WheelReport {
    std::vector<WheelPlanEntry> entries; // input order
    std::size_t ready = 0, unknown = 0, invalid = 0;
    std::optional<double> slowestSeconds; // max known move time
    std::optional<std::string> slowestId;
    std::vector<WheelIssue> issues; // duplicates etc.
};
// Ready only when target, current angle and slew are all known and
// valid; a missing current angle/slew is Unknown, never a zero move.
[[nodiscard]] WheelReport planWheelMoves(const std::vector<WheelRequest>& requests);

} // namespace lumen::fix13
