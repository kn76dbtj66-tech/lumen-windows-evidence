#pragma once
// LUMEN stage5 — truss layouts (Stage Designer depth 5).
// Whole-structure layouts (straight, goalpost, box, U, T, arc, overhead
// ladder) assembled from stock pieces: run list, corner/support nodes,
// motor pick points, bill of materials, and export to stage4 hang
// positions + rig spans. Geometry reuses stage2 stock splitting.
// *** PLANNING / VISUALIZATION MODEL ONLY — NOT STRUCTURAL ENGINEERING. ***
// Masses are nominal user-entered figures; span/support warnings are
// authoring hints, never a rigging approval (see stage4 rigging.hpp,
// whose disclaimer travels with every exported span/report).
// Demo mode: no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; layout centre
// is on the floor plan (x,z), runs sit at trimHeightM unless they are legs.
#include "lumen/modules/common.hpp"
#include "lumen/stage4/placement.hpp"
#include "lumen/stage4/rigging.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage5 {
using modules::Aabb;
using modules::Vec3;

enum class TrussLayoutKind { Straight, Goalpost, Box, UShape, TShape, Arc,
                             Ladder };
const char* toString(TrussLayoutKind k);
std::optional<TrussLayoutKind> trussLayoutKindFromString(const std::string& s); // EN+IT

enum class TrussRunRole { Front, Back, Side, Spine, Leg, Rail, Rung, ArcChord };
const char* toString(TrussRunRole r);

struct TrussLayoutParams {
  TrussLayoutKind kind = TrussLayoutKind::Box;
  double widthM = 12;                  // X extent (arc: chord)
  double depthM = 8;                   // Z extent (arc: sagitta/bulge)
  double trimHeightM = 7.0;            // centreline height of flown runs
  Vec3 center{0, 0, -4};               // floor-plan centre (y ignored)
  double sectionM = 0.30;              // truss section (square)
  double massPerMetreKg = 6.5;         // nominal, planning only
  std::vector<double> stockM{3, 2, 1, 0.5, 0.25};
  double supportInsetM = 0.5;          // motor inset from run ends
  double maxUnsupportedSpanM = 12;     // planning hint threshold
  int motorsPerRun = 0;                // 0 = auto from span hint
  double cornerMassKg = 8;             // nominal per corner block
  double motorMassKg = 45;             // nominal per motor+steel pick
  double basePlateMassKg = 25;         // ground-support legs
  int arcSegments = 7;                 // Arc only (chord count)
  double rungSpacingM = 2.0;           // Ladder only
  [[nodiscard]] bool finite() const;
};

struct TrussRun5 {
  std::string name;                    // "Front", "Side SL", "Leg SR"...
  TrussRunRole role = TrussRunRole::Front;
  Vec3 start, end;                     // centreline endpoints (world)
  double lengthM = 0;
  std::vector<double> piecesM;         // stock split (descending greedy)
  double remainderM = 0;               // >0.01 = custom piece needed
  double massKg = 0;                   // nominal
  bool flown = true;                   // legs/rungs are not hang lines
  [[nodiscard]] Vec3 pointAt(double distM) const; // clamped, from start
};

enum class TrussNodeKind { Corner, Tee, End, Support, BasePlate };
struct TrussNode {
  std::string name;
  TrussNodeKind kind = TrussNodeKind::Corner;
  Vec3 position;
  std::string runName;                 // owning run (supports/bases)
  double distAlongRunM = 0;
};

struct BomLine {
  std::string item;                    // "Truss 3.00 m", "Corner block"...
  int quantity = 0;
  double unitMassKg = 0, totalMassKg = 0;
};

struct TrussLayout {
  TrussLayoutKind kind = TrussLayoutKind::Box;
  std::string name;
  TrussLayoutParams params;            // sanitized copy actually used
  std::vector<TrussRun5> runs;
  std::vector<TrussNode> nodes;        // corners/tees/ends
  std::vector<TrussNode> supports;     // motor picks + base plates
  Aabb bounds;
  double totalRunLengthM = 0;
  double trussMassKg = 0;              // runs only
  double hardwareMassKg = 0;           // corners+motors+bases (nominal)
  double totalMassKg = 0;
  int pieceCount = 0, cornerCount = 0, motorCount = 0;
  std::vector<std::string> warnings;   // planning hints, incl. sanitizing
  const TrussRun5* run(const std::string& name) const; // ci exact
  std::vector<BomLine> billOfMaterials() const;
  std::string toJson() const;
  std::string bomCsv() const;          // disclaimer comment first line
  std::string runsCsv() const;
};
// Build (sanitizes impossible values with warnings; nullopt only when
// params are non-finite).
std::optional<TrussLayout> buildTrussLayout(const TrussLayoutParams& p,
                                            const std::string& name = "");
std::optional<TrussLayout> trussLayoutFromJson(const std::string& text,
                                               std::string* error = nullptr);

// Planning validation against a venue: trim+section vs ceiling, layout
// footprint vs venue bounds, unsupported spans, stock remainders,
// ground-support legs landing outside the stage rectangle (optional).
struct TrussDiagnostic { std::string code, message; bool error = false; };
std::vector<TrussDiagnostic> validateTrussLayout(
    const TrussLayout& layout, const Aabb* venueBounds = nullptr,
    double ceilingHeightM = 0, const Aabb* stageBounds = nullptr);

// Evenly spaced fixture hang points along a run (inset from both ends).
std::vector<Vec3> hangPointsAlong(const TrussRun5& run, int count,
                                  double marginM = 0.5);

// ------------------------------------------------------------ stage4 export
// One hang position per flown run, named "<layout> <run>".
std::vector<stage4::HangPosition> exportHangPositions(const TrussLayout& layout);
// One rig span per flown run; supports from the motor picks on that run.
// Ratings are user-entered (0 = unknown -> stage4 reports Unknown).
struct RigRatings { double supportKg = 0, udlKgPerM = 0, pointKg = 0,
                    momentKgM = 0; };
std::vector<stage4::RigSpan> exportRigSpans(const TrussLayout& layout,
                                            const RigRatings& ratings = {});

// ---------------------------------------------------------- layout library
class TrussBook {
 public:
  bool addLayout(TrussLayout layout);  // rejects empty/dup name (ci)
  bool removeLayout(const std::string& name);
  const TrussLayout* find(const std::string& name) const; // ci exact
  std::vector<const TrussLayout*> search(const std::string& text) const;
  const std::vector<TrussLayout>& layouts() const { return layouts_; }
  double totalMassKg() const;
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
 private:
  std::vector<TrussLayout> layouts_;
};

} // namespace lumen::stage5
