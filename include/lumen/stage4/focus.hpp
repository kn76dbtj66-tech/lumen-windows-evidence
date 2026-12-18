#pragma once
// LUMEN stage4 — focus points (Stage Designer depth 4).
// Named focus areas on stage, fixture->focus assignments, pan/tilt/throw/
// beam-diameter computation from placed fixtures, coverage + overlap
// analysis, focus-chart paperwork, JSON persistence.
// Demo/visualization only; angles describe the plot model, no output.
// Conventions: yaw/pan 0 = facing +Z (audience), positive toward +X
// (atan2(dx,dz)); tilt 0 = horizontal, negative = aiming down.
#include "lumen/modules/common.hpp"
#include "lumen/stage4/placement.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage4 {
using modules::ColorRgb;
using modules::Vec3;

enum class FocusKind { Actor, Musician, Dancer, Speaker, Scenic, Aerial,
                       Audience, Custom };
const char* toString(FocusKind k);
std::optional<FocusKind> focusKindFromString(const std::string& s); // EN+IT

struct FocusPoint {
  std::uint64_t id = 0;
  std::string name;                   // e.g. "DSC", "Keys", "Lead vox"
  FocusKind kind = FocusKind::Actor;
  Vec3 position;                      // floor/mark position (world)
  double targetHeightM = 1.6;         // aim height above position (face/torso)
  double radiusM = 0.75;              // coverage area radius on the floor
  ColorRgb color{1.0, 0.85, 0.30};
  bool visible = true, locked = false;
  std::string notes;
  [[nodiscard]] Vec3 aimPoint() const { return position + Vec3{0, targetHeightM, 0}; }
  [[nodiscard]] bool valid() const;
};

// Fixture head limits used to judge whether a focus is reachable.
struct HeadLimits {
  double panMinDeg = -270, panMaxDeg = 270;
  double tiltMinDeg = -135, tiltMaxDeg = 135; // tilt 0 = horizontal fwd
  double beamAngleDeg = 20;                   // full beam angle, 0 = unknown
};

struct FocusAssignment {
  std::uint64_t fixtureId = 0;
  std::uint64_t focusId = 0;
  HeadLimits limits{};                // per-fixture copy (from its definition)
  std::string gelOrColor;             // paperwork note, free text
  std::string notes;
};

// Computed focus geometry for one assignment.
struct FocusSolution {
  std::uint64_t fixtureId = 0, focusId = 0;
  bool valid = false;
  double throwM = 0;                  // lens -> aim point distance
  double horizontalM = 0;
  double panDeg = 0;                  // absolute pan (0=+Z, + toward +X)
  double panRelativeDeg = 0;          // pan minus fixture base yaw, (-180,180]
  double tiltDeg = 0;                // 0 horizontal, negative down
  double beamDiameterM = 0;           // at aim point, perpendicular to beam
  double poolDiameterM = 0;           // ellipse major axis on floor plane
  double poolMinorM = 0;
  double incidenceDeg = 0;            // beam vs floor normal (0 = straight down)
  double relativeIlluminance = 0;     // 1/throw^2 normalized to 10 m = 1
  bool panReachable = false, tiltReachable = false;
  bool coversRadius = false;          // pool covers the focus radius
  std::vector<std::string> warnings;
};

FocusSolution solveFocus(const PlacedFixture& fixture, const FocusPoint& focus,
                         const HeadLimits& limits = {});

// Coverage of one focus point by its assigned fixtures.
struct FocusCoverage {
  std::uint64_t focusId = 0;
  int assigned = 0, reachable = 0;
  double bestPoolDiameterM = 0;
  double totalRelativeIlluminance = 0;
  bool covered = false;               // >=1 reachable fixture covers radius
  std::vector<std::string> warnings;
};

// Overlap between two focus pools on the floor (circle approximation using
// pool minor radius at each focus position).
struct PoolOverlap {
  std::uint64_t focusA = 0, focusB = 0;
  double centerDistanceM = 0;
  double overlap01 = 0;               // overlap area / smaller pool area
};

class FocusBook {
 public:
  bool addPoint(FocusPoint p);        // assigns id, rejects invalid/dup name
  bool removePoint(std::uint64_t id); // also drops its assignments
  FocusPoint* point(std::uint64_t id);
  const FocusPoint* point(std::uint64_t id) const;
  const FocusPoint* pointByName(const std::string& name) const; // ci
  const std::vector<FocusPoint>& points() const { return points_; }
  std::vector<const FocusPoint*> search(const std::string& text) const;
  // Standard stage marks grid: DSC/DSC... names like "USL","CS","DSR" over a
  // stage rectangle (x: -w/2..w/2 stage-left = +X from audience view is
  // documented in cpp; z: upstage..downstage). Returns created ids.
  std::vector<std::uint64_t> addStageMarks(double stageWidthM, double stageDepthM,
                                           double downstageZM = 0,
                                           int cols = 3, int rows = 3);

  bool assign(FocusAssignment a);     // upsert by (fixture,focus)
  bool unassign(std::uint64_t fixtureId, std::uint64_t focusId);
  int unassignFixture(std::uint64_t fixtureId);
  const std::vector<FocusAssignment>& assignments() const { return assignments_; }
  std::vector<const FocusAssignment*> forFocus(std::uint64_t focusId) const;
  std::vector<const FocusAssignment*> forFixture(std::uint64_t fixtureId) const;

  // Solve every assignment against the placement book (missing fixture or
  // focus -> invalid solution with warning, never silently dropped).
  std::vector<FocusSolution> solveAll(const PlacementBook& book) const;
  FocusCoverage coverage(std::uint64_t focusId, const PlacementBook& book) const;
  std::vector<PoolOverlap> poolOverlaps(const PlacementBook& book) const;
  // Greedy suggestion: for each uncovered focus, the nearest reachable
  // unassigned fixture (does not mutate; caller previews/applies).
  struct Suggestion { std::uint64_t focusId, fixtureId; double throwM; };
  std::vector<Suggestion> suggestAssignments(const PlacementBook& book,
                                             const HeadLimits& limits = {}) const;
  // Apply solutions back as posed pan/tilt on the placement book (visual).
  int applyPoses(PlacementBook& book) const;

  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Focus chart: fixture label, focus, pan, tilt, throw, pool, color note.
  std::string chartCsv(const PlacementBook& book) const;

 private:
  std::vector<FocusPoint> points_;
  std::vector<FocusAssignment> assignments_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage4
