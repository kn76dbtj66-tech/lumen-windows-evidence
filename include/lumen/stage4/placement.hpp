#pragma once
// LUMEN stage4 — fixture placement tools (Stage Designer depth 4).
// Hanging positions, parametric placement on a truss line, arrays, batch
// edits (nudge/rotate/mirror/duplicate/renumber), alignment/distribution,
// collision + patch-link validation, search/filter, JSON + CSV paperwork.
// Demo/visualization only: positions describe the plot model; nothing here
// drives physical output and masses are planning annotations, never a
// rigging calculation (see rigging.hpp for the loads model + disclaimer).
// Coordinates: metres, x right, y up, z toward audience (stage2 convention).
// Yaw: degrees, 0 = lens facing +Z (audience), yaw 90 faces +X
// (measured as atan2(dx,dz); see aimYawDeg).
#include "lumen/modules/common.hpp"
#include "lumen/stage2/stage.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage4 {
using modules::Aabb;
using modules::ColorRgb;
using modules::Vec3;

// ---------------------------------------------------------- hanging position
enum class HangKind { Truss, Pipe, Boom, Floor, Tower, Foh, Ladder, Custom };
const char* toString(HangKind k);
std::optional<HangKind> hangKindFromString(const std::string& s); // EN+IT aliases

// A named hanging position: a straight run fixtures can be hung along
// (truss/pipe/boom) or a point/area (floor/tower). start->end is the hang
// line; trimHeightM is the nominal hang height used for paperwork.
struct HangPosition {
  std::uint64_t id = 0;
  std::string name;                    // e.g. "LX1", "FOH truss", "Boom SL"
  HangKind kind = HangKind::Truss;
  Vec3 start, end;                     // hang line endpoints (world)
  double trimHeightM = 0;              // 0 = derive from start.y
  double sectionM = 0.30;              // truss/pipe section (clamp clearance)
  bool visible = true, locked = false;
  std::string notes;
  [[nodiscard]] double lengthM() const { return (end - start).length(); }
  [[nodiscard]] Vec3 pointAt(double t01) const;          // clamped t
  [[nodiscard]] Vec3 pointAtDistance(double distM) const; // from start, clamped
  // Closest parameter + distance of a world point to the hang line.
  [[nodiscard]] double closestT(Vec3 p, double* distM = nullptr) const;
  [[nodiscard]] bool valid() const; // finite, named, non-degenerate or point kind
};

// ------------------------------------------------------------- placed fixture
enum class MountKind { Clamp, HalfCoupler, HookClamp, FloorStand, YokeDown,
                       SafetyBondOnly, Custom };
const char* toString(MountKind k);
std::optional<MountKind> mountKindFromString(const std::string& s);

struct PlacedFixture {
  std::uint64_t id = 0;               // placement id (plot instance)
  std::uint64_t fixtureDefId = 0;     // library definition link (0 = generic)
  std::string model;                  // display model name (generic allowed)
  std::string label;                  // plot label, e.g. "LX1-03"
  int unitNumber = 0;                 // 0 = unnumbered
  int channel = 0;                    // console channel, 0 = unpatched
  int universe = 0;                   // 0 = unpatched, else 1-based
  int address = 0;                    // DMX start address 1..512, 0 = unpatched
  int footprint = 0;                  // DMX footprint (channels), 0 = unknown
  std::uint64_t hangPositionId = 0;   // 0 = free placement
  double hangT = 0;                   // parameter along hang line [0,1]
  Vec3 position;                      // world hang point (kept in sync by tools)
  double yawDeg = 0;                  // base orientation, 0 = facing +Z
  double panDeg = 0, tiltDeg = 0;     // posed head (visual)
  double hangDropM = 0;               // clamp-to-lens drop below hang line
  MountKind mount = MountKind::Clamp;
  double massKg = 0;                  // nominal, annotation/planning only
  double powerW = 0;                  // nominal draw, paperwork only
  Vec3 sizeM{0.36, 0.62, 0.40};       // envelope for collision checks
  ColorRgb color{0.40, 0.42, 1.0};
  bool visible = true, locked = false;
  std::string purpose;                // e.g. "front wash", "backlight"
  std::string notes;
  [[nodiscard]] Vec3 lensPosition() const { return position + Vec3{0, -hangDropM, 0}; }
  [[nodiscard]] Aabb bounds() const;  // envelope around lens position (yaw-aware XZ)
  [[nodiscard]] bool patched() const { return universe > 0 && address > 0; }
  [[nodiscard]] bool valid() const;
};

// Yaw (deg, (-180,180]) that faces `to` from `from` in XZ; tilt of the
// sight line (deg, negative = aiming down). Aim helper for placement tools.
double aimYawDeg(Vec3 from, Vec3 to);
double aimTiltDeg(Vec3 from, Vec3 to);
double wrapDeg180(double deg);

// --------------------------------------------------------------- diagnostics
enum class PlaceSeverity { Info, Warning, Error };
struct PlaceDiagnostic {
  PlaceSeverity severity = PlaceSeverity::Info;
  std::string code;                   // stable machine code
  std::string message;
  std::vector<std::uint64_t> fixtureIds;
};
struct PlacementReport {
  std::vector<PlaceDiagnostic> diagnostics;
  int fixtureCount = 0, patchedCount = 0, unpatchedCount = 0;
  double totalMassKg = 0, totalPowerW = 0;
  Aabb bounds;
  [[nodiscard]] bool hasErrors() const;
  [[nodiscard]] int count(PlaceSeverity s) const;
};

// ------------------------------------------------------------------- the book
struct PlacementFilter {
  std::string text;                   // ci substring over label/model/purpose
  std::uint64_t hangPositionId = 0;   // 0 = any
  int universe = -1;                  // -1 any, 0 unpatched only
  bool onlyUnpatched = false, onlyVisible = false;
};

class PlacementBook {
 public:
  // Hang positions. add assigns id when 0; rejects invalid/duplicate name.
  bool addHang(HangPosition h);
  bool removeHang(std::uint64_t id, bool detachFixtures = true);
  HangPosition* hang(std::uint64_t id);
  const HangPosition* hang(std::uint64_t id) const;
  const HangPosition* hangByName(const std::string& name) const; // ci
  const std::vector<HangPosition>& hangs() const { return hangs_; }

  // Fixtures. add assigns id/unitNumber(label) when unset; when hangPositionId
  // is set the world position is derived from hangT (single source of truth).
  bool addFixture(PlacedFixture f);
  bool removeFixture(std::uint64_t id);
  PlacedFixture* fixture(std::uint64_t id);
  const PlacedFixture* fixture(std::uint64_t id) const;
  const std::vector<PlacedFixture>& fixtures() const { return fixtures_; }
  std::vector<const PlacedFixture*> onHang(std::uint64_t hangId) const; // by hangT
  std::vector<const PlacedFixture*> filter(const PlacementFilter& f) const;

  // --- placement tools (return affected ids; locked fixtures are skipped
  // unless includeLocked). All are pure model edits: caller wraps in undo.
  // Place `count` copies of a template evenly along a hang line, inset from
  // both ends by marginM. Labels/unit numbers continue the existing series.
  std::vector<std::uint64_t> hangRow(std::uint64_t hangId, const PlacedFixture& tmpl,
                                     int count, double marginM = 0.5);
  // Place copies at a fixed spacing from `firstDistM` along the hang line.
  std::vector<std::uint64_t> hangSpaced(std::uint64_t hangId, const PlacedFixture& tmpl,
                                        int count, double spacingM, double firstDistM = 0.5);
  // Free-space arrays from a template (stage2 distribution geometry).
  std::vector<std::uint64_t> arrayLinear(const PlacedFixture& tmpl, Vec3 start,
                                         Vec3 step, int count);
  std::vector<std::uint64_t> arrayArc(const PlacedFixture& tmpl, Vec3 center,
                                      double radiusM, double startDeg, double endDeg,
                                      int count, bool faceCenter = true);
  std::vector<std::uint64_t> arrayGrid(const PlacedFixture& tmpl, Vec3 origin,
                                       int cols, int rows, double dxM, double dzM);
  // Duplicate a selection with an offset (new ids, renumbered, patch cleared
  // by default so a copy never silently double-patches an address).
  std::vector<std::uint64_t> duplicate(const std::vector<std::uint64_t>& ids, Vec3 offset,
                                       bool keepPatch = false);
  // Mirror a selection about x = mirrorXM (yaw mirrored too). In place.
  int mirrorX(const std::vector<std::uint64_t>& ids, double mirrorXM = 0,
              bool includeLocked = false);
  int nudge(const std::vector<std::uint64_t>& ids, Vec3 delta, bool includeLocked = false);
  int rotateYaw(const std::vector<std::uint64_t>& ids, double deltaDeg,
                bool includeLocked = false);
  // Aim every selected fixture's base yaw (+tilt pose) at a target point.
  int aimAt(const std::vector<std::uint64_t>& ids, Vec3 target, bool includeLocked = false);
  // Snap free fixtures to a grid; hung fixtures snap along their hang line.
  int snap(const std::vector<std::uint64_t>& ids, double gridM, bool includeLocked = false);
  // Move a hung fixture along its line (t or metres from start); keeps the
  // world position in sync. Free fixtures: moveFixtureTo.
  bool slideAlongHang(std::uint64_t fixtureId, double t01);
  bool moveFixtureTo(std::uint64_t fixtureId, Vec3 world); // detaches from hang
  // Re-derive world positions of hung fixtures after a hang line moved.
  int refreshHangPositions(std::uint64_t hangId);
  // Evenly redistribute the fixtures on a hang line (keeps order by hangT).
  int distributeOnHang(std::uint64_t hangId, double marginM = 0.5);
  // Align free fixtures to the selection's min/mean/max on one axis (0=x,1=y,2=z).
  enum class AlignMode { Min, Mean, Max };
  int align(const std::vector<std::uint64_t>& ids, int axis, AlignMode mode,
            bool includeLocked = false);
  // Renumber unit numbers (and optionally labels "<prefix>-NN") in hangT /
  // channel / label order. Returns fixtures touched.
  enum class NumberOrder { HangOrder, Channel, Label, PositionX };
  int renumber(const std::vector<std::uint64_t>& ids, int startAt = 1,
               NumberOrder order = NumberOrder::HangOrder,
               const std::string& labelPrefix = "");
  // Sequential patch helper: assign universe/address from a start, stepping by
  // footprint (unknown footprint = step 1, flagged in validate()). Overflow
  // past 512 rolls to the next universe when rollUniverse, else stops.
  int autoPatch(const std::vector<std::uint64_t>& ids, int universe, int address,
                bool rollUniverse = true);

  // Validation: duplicate unit/label/channel, DMX overlap, unpatched,
  // collisions (envelope overlap), off-hang drift, outside optional venue
  // bounds, unknown mass/power. Never mutates.
  PlacementReport validate(const Aabb* venueBounds = nullptr,
                           double collisionPadM = 0.02) const;
  Aabb bounds() const;
  double totalMassKg() const;
  double totalPowerW() const;
  // Nearest fixture to a point (lens position), optionally within maxDistM.
  const PlacedFixture* nearest(Vec3 p, double maxDistM = 1e9) const;

  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Paperwork: one row per fixture sorted by hang position then hangT.
  std::string toCsv() const;

 private:
  std::vector<HangPosition> hangs_;
  std::vector<PlacedFixture> fixtures_;
  std::uint64_t nextHangId_ = 1, nextFixtureId_ = 1;
  void syncFromHang(PlacedFixture& f) const;
  int nextUnitNumber() const;
};

} // namespace lumen::stage4
