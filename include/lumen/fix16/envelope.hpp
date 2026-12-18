#pragma once
// LUMEN fixture depth-16: moving-head swept-envelope / clearance
// planning (lumen::fix16).
//
// Declared geometry only, from caller-entered head size, tilt-axis
// offsets, tilt range, mount positions and a caller-declared
// required gap: how far a moving head can reach while it moves (its
// swept envelope, conservatively a sphere about the mount), how far
// it reaches above / below / sideways of its tilt axis over a
// declared tilt range, the clearance that envelope leaves to a plane
// (floor, truss chord, wall) or to a neighbouring fixture, and the
// centre spacing a declared gap needs. The sphere is deliberately
// conservative -- a real head is not a sphere and may fit where this
// model says Tight -- and that direction of error is labelled
// wherever the figure is used. "Clear" means only "clear under this
// entered model", never a rigging or safety approval; a qualified
// rigger governs real clearances. Every report carries
// kEnvelopeDisclaimer.
//
// Demo mode only: envelopes, clearances and verdicts are data;
// nothing moves, hangs or powers a fixture, emits DMX or enables
// physical output. Unknown size/position stay unknown and are named
// as such, never counted as clear, small or far away.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix16 {

inline constexpr const char* kEnvelopeDisclaimer =
    "Planning estimate from entered dimensions under a conservative "
    "spherical swept-envelope model. Clear means clear under this "
    "model only, not a rigging or safety approval.";

struct EnvelopeIssue {
    std::string code;   // stable machine code
    std::string detail; // human-readable, names the offending value
};

struct Vec3m {
    double x = 0.0, y = 0.0, z = 0.0; // metres; y up (stage convention)
};
[[nodiscard]] std::optional<double> distanceM(Vec3m a, Vec3m b);

// --------------------------------------------------------- head model
// The head is a bounding sphere: centre `centreOffsetFromTiltAxisM`
// from the tilt axis, radius `radiusM`. The tilt axis itself sits
// `tiltAxisOffsetFromMountM` from the mount point (pan axis / clamp).
// All offsets >= 0, radius > 0.
struct HeadModel {
    double radiusM = 0.0;
    double centreOffsetFromTiltAxisM = 0.0;
    double tiltAxisOffsetFromMountM = 0.0;
};
[[nodiscard]] std::vector<EnvelopeIssue> validateHead(const HeadModel& head);
// Radius of the sphere about the mount that contains the head at
// every pan/tilt angle: axis offset + centre offset + radius. This
// is the conservative reach used for plane/neighbour clearance.
[[nodiscard]] std::optional<double> sweptRadiusM(const HeadModel& head);
// Bounding-sphere radius of a box-shaped head from its half extents
// (each > 0) and the offset of the box centre from the tilt axis:
// |centre offset| + |half extents|. Conservative by construction.
[[nodiscard]] std::optional<double> boxHeadRadiusM(Vec3m halfExtentsM, Vec3m centreOffsetM);

// -------------------------------------------------------- tilt extent
struct TiltExtent {
    double maxAboveAxisM = 0.0;    // highest head point above tilt axis
    double maxBelowAxisM = 0.0;    // lowest head point below it (depth)
    double maxHorizontalReachM = 0.0; // farthest sideways from the axis
};
// Extent over a declared tilt range, tilt measured from horizontal
// (0 = head centre level with the axis, +90 = centre straight above
// it). The centre travels on a circle of the entered offset radius;
// extrema inside the range (straight up/down/level) count, not just
// the endpoints. Range width may not exceed 360 degrees; a full
// turn reaches offset+radius in every direction.
[[nodiscard]] std::optional<TiltExtent> tiltExtent(const HeadModel& head, double tiltMinDeg,
                                                   double tiltMaxDeg);
// Lowest head point height above a floor when the tilt axis is
// `tiltAxisHeightM` above it, over the declared tilt range.
// Negative means the model puts the head through the floor.
[[nodiscard]] std::optional<double> floorClearanceM(const HeadModel& head, double tiltAxisHeightM,
                                                    double tiltMinDeg, double tiltMaxDeg);

// ------------------------------------------------------------ planes
enum class ClearanceVerdict { Clear, Tight, Intrudes, Unknown, Invalid };
// Signed clearance of the swept sphere to a plane through
// `planePoint` with `planeNormal` (need not be unit; zero is
// invalid). The normal points to the side the fixture should stay
// on: clearance = signed distance of the mount from the plane minus
// the swept radius. Negative means the envelope crosses the plane.
[[nodiscard]] std::optional<double> planeClearanceM(Vec3m mount, double sweptRadiusMValue,
                                                    Vec3m planePoint, Vec3m planeNormal);
// Judge a clearance against a caller-declared required gap (>= 0):
// Intrudes below 0, Tight from 0 up to the gap, Clear at/above it
// (boundary is Clear). No gap is built in.
[[nodiscard]] ClearanceVerdict judgeClearance(std::optional<double> clearanceM,
                                              double requiredGapM);

// --------------------------------------------------------- neighbours
// Centre spacing two swept envelopes need for a declared gap.
[[nodiscard]] std::optional<double> minCentreSpacingM(double sweptRadiusAM, double sweptRadiusBM,
                                                      double requiredGapM);
// Gap actually left between two envelopes: centre distance minus
// both radii. Negative means the envelopes overlap.
[[nodiscard]] std::optional<double> pairGapM(Vec3m centreA, double sweptRadiusAM, Vec3m centreB,
                                             double sweptRadiusBM);

// --------------------------------------------------------------- fleet
struct EnvelopeEntry {
    std::string id;
    std::optional<Vec3m> mount;        // unknown -> cannot judge pairs
    std::optional<double> sweptRadius; // unknown -> cannot judge pairs
};
struct EnvelopeReport {
    ClearanceVerdict verdict = ClearanceVerdict::Unknown;
    std::size_t clear = 0, tight = 0, intrudes = 0, unknown = 0, invalid = 0;
    // Tightest gap among pairs that could be judged, with the pair
    // named. Absent when fewer than two fixtures are judgeable. This
    // is a known-pairs figure only: if any fixture is unknown the
    // verdict stays Unknown however roomy the known pairs look.
    std::optional<double> minKnownGapM;
    std::optional<std::string> closestA;
    std::optional<std::string> closestB;
    std::vector<EnvelopeIssue> issues;
    std::string disclaimer = kEnvelopeDisclaimer;
};
// Pairwise envelope clearance over a rig against a declared required
// gap. Counts are per fixture: a fixture is Intrudes/Tight if its
// worst judged pair is, Clear only if every pair involving it was
// judged Clear, Unknown if it (or any partner) could not be judged,
// Invalid on bad data (empty/duplicate id, non-finite position,
// non-positive radius). Overall: Invalid > Intrudes > Tight >
// Unknown > Clear; an empty rig is Unknown, a single judgeable
// fixture has no pair to clash with and is Clear.
[[nodiscard]] EnvelopeReport envelopeFleetReport(const std::vector<EnvelopeEntry>& entries,
                                                 double requiredGapM);

} // namespace lumen::fix16
