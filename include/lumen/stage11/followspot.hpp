#pragma once
// LUMEN stage11 — followspot position planning (Stage Designer depth 11).
// Operator positions (FOH booth, truss spot, balcony rail, side box, rear
// house, stage wing) aimed at a target: throw, pan/tilt, beam diameter and
// floor pool ellipse, iris range for a desired pool, entered-candela
// illuminance, pan/tilt reach vs entered head limits and follow-path rates.
// *** PLANNING MODEL ONLY: geometry from entered positions/figures. It is
// NOT an electrical, eye-safety, structural or working-at-height assessment;
// entered candela/limits are unverified authoring figures. Unknown entered
// figures stay unknown (nullopt / Unknown), never assumed. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X (house positions have
// z > 0). Pan 0 = aimed upstage (-Z), positive toward stage-left (+X);
// tilt is elevation above horizontal (negative looking down at the stage).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage11 {
using modules::Vec3;

inline constexpr const char* kFollowspotDisclaimer =
    "PLANNING ONLY - followspot geometry is not an electrical, eye-safety "
    "or working-at-height assessment";

enum class SpotKind { FohBooth, TrussSpot, BalconyRail, SideBox, RearHouse, StageWing };
const char* toString(SpotKind k);        // "FohBooth"
const char* spotKindNameIt(SpotKind k);  // "Cabina FOH"
std::optional<SpotKind> spotKindFromString(const std::string& s);  // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("cabina regia" -> FohBooth, "balconata" -> BalconyRail).
std::optional<SpotKind> suggestSpotKind(const std::string& label);
// True for positions normally in the house (z > 0 expected); wing/truss
// spots may legitimately sit over or beside the stage.
bool isHouseKind(SpotKind k);

struct SpotPosition {
  std::uint64_t id = 0;
  std::string name;  // "FOH spot 1", "Occhio di bue balconata"
  SpotKind kind = SpotKind::FohBooth;
  Vec3 position{0, 8, 18};        // lens position
  Vec3 target{0, 1.7, -5};        // default aim point (performer height)
  double beamAngleDeg = 10;       // entered full beam angle at the iris set
  double minBeamAngleDeg = 0;     // entered iris range; 0 = unknown
  double maxBeamAngleDeg = 0;
  double desiredPoolDiameterM = 0;  // entered wanted pool; 0 = unset
  double enteredCandela = 0;        // entered intensity; 0 = unknown
  double referenceLux = 0;          // entered comparison level; 0 = unset
  double panLimitDeg = 0;           // entered +/- pan limit; 0 = unknown
  double tiltMinDeg = 0, tiltMaxDeg = 0;  // entered tilt range; both 0 = unknown
  double minThrowM = 0, maxThrowM = 0;    // entered planning band; 0 = unset
  double platformWidthM = 0, platformDepthM = 0;  // entered; 0 = unknown
  double minPlatformAreaPerOperatorM2 = 0;        // entered; 0 = unset
  int operators = 1;
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double platformAreaM2() const;  // 0 when unentered
};

// -------------------------------------------------------------------- aim
double throwDistanceM(const SpotPosition& s);              // to its target
double throwDistanceM(const SpotPosition& s, const Vec3& target);
double panDeg(const SpotPosition& s);                      // to its target
double panDeg(const SpotPosition& s, const Vec3& target);
double tiltDeg(const SpotPosition& s);
double tiltDeg(const SpotPosition& s, const Vec3& target);
// Beam diameter perpendicular to the axis at the target for the entered
// beam angle. 0 when the angle is unusable (validation flags it).
double beamDiameterM(const SpotPosition& s);
double beamDiameterM(const SpotPosition& s, const Vec3& target);

struct FloorPool {
  Vec3 center{};      // where the axis meets the floor (y = 0)
  double distanceM = 0;  // lens-to-floor-hit distance along the axis
  double minorM = 0;     // across the beam (perpendicular diameter there)
  double majorM = 0;     // along the beam: minor / sin(depression angle)
};
// Pool ellipse where the axis extended meets the floor. nullopt when the
// beam is level or rising (never meets the floor) or the angle is unusable.
std::optional<FloorPool> floorPool(const SpotPosition& s);

// -------------------------------------------------------------------- iris
// Beam angle needed for the entered desired pool diameter at the target:
// 2*atan((D/2)/throw). nullopt when no desired pool entered.
std::optional<double> requiredBeamAngleDeg(const SpotPosition& s);
enum class IrisStatus { Unknown, WithinRange, BelowMin, AboveMax };
const char* toString(IrisStatus s);
// Unknown when the desired pool or either iris limit is unentered.
IrisStatus irisStatus(const SpotPosition& s);

// ------------------------------------------------------------------- light
// Illuminance at the target from entered candela: I / throw^2.
// nullopt when candela unentered (never an invented lamp figure).
std::optional<double> illuminanceLux(const SpotPosition& s);
// Illuminance vs the entered reference level. nullopt when either missing.
std::optional<double> illuminanceRatio(const SpotPosition& s);

// ------------------------------------------------------------------- reach
enum class ReachStatus { Unknown, Reachable, OutOfPan, OutOfTilt };
const char* toString(ReachStatus s);
// Reach of an arbitrary target vs entered pan/tilt limits. Unknown when
// the relevant limit is unentered and nothing entered is violated — an
// unentered limit is never read as unlimited reach.
ReachStatus reachStatus(const SpotPosition& s, const Vec3& target);
// Pan sweep between two targets (wrapped to 0..180) and the mean pan rate
// to follow it in an entered duration. Rate nullopt when duration <= 0.
double panSweepDeg(const SpotPosition& s, const Vec3& from, const Vec3& to);
std::optional<double> requiredPanRateDegPerS(const SpotPosition& s,
                                             const Vec3& from, const Vec3& to,
                                             double durationS);
// Angle between two spots' beams on a shared target (cross-light geometry).
double beamCrossAngleDeg(const SpotPosition& a, const SpotPosition& b,
                         const Vec3& target);
// Mirror a position about the centre line x=0 (name/notes untouched).
SpotPosition mirrored(const SpotPosition& s);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainSpot(const SpotPosition& s);

// -------------------------------------------------------------- validation
struct SpotDiagnostic {
  std::string code;   // "iris-above-max", "throw-too-long", ...
  std::string level;  // "error" | "warning" | "info"
  std::string spot;   // spot name, "" for book-wide findings
  std::string message;
};
// Per-spot checks (non-finite, beam angle unusable, iris range inverted,
// desired pool outside the entered iris range, throw outside the entered
// planning band, target behind the lens plane, house kind on the stage
// side of the plaster line, platform area per operator under the entered
// figure, operators < 1, candela unentered) plus duplicate names (ci) and
// positions closer than minSeparationM when > 0 (0 disables that check).
std::vector<SpotDiagnostic> validateSpots(const std::vector<SpotPosition>& spots,
                                          double minSeparationM = 0);

// ------------------------------------------------------------------- book
class SpotBook {
 public:
  bool add(SpotPosition s);  // assigns id; rejects empty/dup name (ci), bad angle
  bool remove(const std::string& name);
  const SpotPosition* find(const std::string& name) const;  // ci
  std::vector<const SpotPosition*> search(const std::string& text) const;
  std::vector<const SpotPosition*> byKind(SpotKind k) const;
  int totalOperators() const;
  // Mean throw over the book; 0 for an empty book.
  double meanThrowM() const;
  int unknownLuxCount() const;  // spots with no entered candela
  const std::vector<SpotPosition>& spots() const { return spots_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Position schedule in name order; disclaimer is the first line. Unknown
  // quantities print as "unknown", never as 0.
  std::string scheduleCsv() const;

 private:
  std::vector<SpotPosition> spots_;
  std::uint64_t nextId_ = 1;
};

}  // namespace lumen::stage11
