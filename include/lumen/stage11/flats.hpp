#pragma once
// LUMEN stage11 — scenic flat construction & bracing (Stage Designer depth 11).
// Flats (soft/canvas, hard/plywood, door, window, book, profile) as oriented
// plan segments: timber cut list (stiles, rails, toggles, frame diagonal),
// facing area/material, entered-mass estimate, stage-brace geometry and
// stacked storage footprint.
// *** PLANNING MODEL ONLY: quantities from entered dimensions/figures. It is
// NOT a structural, stability, fire or manual-handling assessment; brace
// geometry is authoring geometry, not a verdict that a flat will stand.
// Unknown entered figures stay unknown (nullopt), never assumed. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X. yawDeg rotates the flat
// about Y: 0 = face toward the audience (+Z), width along X; positive yaw
// turns the stage-left end upstage (local +X -> (cos, 0, -sin), face normal
// local +Z -> (sin, 0, cos)).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage11 {
using modules::Vec3;

inline constexpr const char* kFlatDisclaimer =
    "PLANNING ONLY - flat quantities are not a structural, stability or "
    "manual-handling assessment";

enum class FlatKind { SoftFlat, HardFlat, DoorFlat, WindowFlat, BookFlat, ProfileFlat };
const char* toString(FlatKind k);        // "SoftFlat"
const char* flatKindNameIt(FlatKind k);  // "Quinta morbida (tela)"
std::optional<FlatKind> flatKindFromString(const std::string& s);  // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("quinta con porta" -> DoorFlat, "sagoma albero" -> ProfileFlat).
std::optional<FlatKind> suggestFlatKind(const std::string& label);
// True for kinds that carry a rectangular opening (door/window).
bool hasOpening(FlatKind k);

struct FlatUnit {
  std::uint64_t id = 0;
  std::string name;  // "Wall SL", "Quinta porta"
  FlatKind kind = FlatKind::SoftFlat;
  double centerXM = 0, centerZM = -5;
  double yawDeg = 0;
  double widthM = 2.4, heightM = 3.0;
  double frameDepthM = 0.05;    // frame thickness, plan depth
  double timberWidthM = 0.07;   // face width of stile/rail timber
  double toggleSpacingM = 0.6;  // entered max toggle spacing; 0 = unknown
  bool diagonalBrace = false;   // frame diagonal toggle-to-toggle
  double openingWidthM = 0, openingHeightM = 0;  // door/window; 0 = none
  double profileFillPercent = 100;  // ProfileFlat only: entered fill of bbox
  double wastePercent = 10;         // entered cutting waste, >= 0
  double sheetWidthM = 0, sheetHeightM = 0;  // facing sheets; 0 = unknown
  double canvasRollWidthM = 0;               // canvas roll; 0 = unknown
  double timberMassKgPerM = 0;    // entered; 0 = unknown
  double facingMassKgPerM2 = 0;   // entered; 0 = unknown
  double braceAttachHeightM = 2.0;  // brace meets the flat at this height
  double braceFootDistanceM = 1.2;  // brace foot behind the flat plane
  double braceLateralOffsetM = 0;   // along width from centre (+ = stage-left)
  double maxBraceAngleDeg = 0;      // entered planning max; 0 = unset
  double stackGapM = 0.02;          // entered gap between stacked flats
  int quantity = 1;
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double grossAreaM2() const;      // width * height
  [[nodiscard]] double openingAreaM2() const;    // 0 when no opening entered
  // Facing area: gross minus opening; ProfileFlat scaled by entered fill %.
  [[nodiscard]] double facingAreaM2() const;
  [[nodiscard]] Vec3 widthAxis() const;  // unit local +X in stage space
  [[nodiscard]] Vec3 faceNormal() const; // unit local +Z (toward audience)
  // Plan centre-line endpoints {stage-right end, stage-left end}, y = 0.
  [[nodiscard]] std::pair<Vec3, Vec3> planEndpoints() const;
  // Rotated-corner bounds incl. frame depth, y = 0..height.
  [[nodiscard]] modules::Aabb bounds() const;
};

// ------------------------------------------------------------------ timber
// Inner clear width between stiles / height between rails. 0 when the timber
// is too wide for the flat (validation flags it).
double innerWidthM(const FlatUnit& f);
double innerHeightM(const FlatUnit& f);
// Intermediate horizontal toggles so no bay exceeds the entered spacing:
// ceil(height/spacing)-1. nullopt when spacing unentered/non-positive.
std::optional<int> toggleCount(const FlatUnit& f);
struct CutPiece {
  std::string piece;  // "stile" | "rail" | "toggle" | "diagonal"
  int count = 0;
  double lengthM = 0;  // each
};
// Cut list for ONE flat. Toggles appear only when their count is known, so a
// list without them is visibly incomplete (validation warns), never padded.
std::vector<CutPiece> cutList(const FlatUnit& f);
// Total timber length for one flat. nullopt when toggle count is unknown.
std::optional<double> timberLengthM(const FlatUnit& f);

// ------------------------------------------------------------------ facing
// Facing material to order for one flat, incl. entered waste.
double facingMaterialAreaM2(const FlatUnit& f);
// Whole facing sheets (area-based, waste included, partial counted whole).
// nullopt when sheet size unentered.
std::optional<int> facingSheetsNeeded(const FlatUnit& f);
// Canvas linear metres off an entered roll width: strips across the width,
// each one flat-height long, waste included. nullopt when roll unentered.
std::optional<double> canvasLinearM(const FlatUnit& f);
// Mass of one flat: timber + facing from entered figures. nullopt when
// either figure (or the timber length) is unknown — never a partial mass.
std::optional<double> flatMassKg(const FlatUnit& f);

// ------------------------------------------------------------------- brace
// Stage-brace length / angle above the floor from attach height + foot
// distance. 0 when either figure is non-positive (validation flags it).
double braceLengthM(const FlatUnit& f);
double braceAngleDeg(const FlatUnit& f);
// Brace foot position on the floor (behind the face, lateral offset applied).
Vec3 braceFoot(const FlatUnit& f);
// Foot distance needed to keep the brace at/below an entered max angle:
// attach / tan(maxAngle). nullopt when no max angle entered.
std::optional<double> requiredBraceFootDistanceM(const FlatUnit& f);
// Stacked storage: total depth of `quantity` flats with entered gaps, and
// the upright rack footprint (width x stack depth).
double stackDepthM(const FlatUnit& f);
double storageAreaM2(const FlatUnit& f);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainFlat(const FlatUnit& f);

// -------------------------------------------------------------- validation
struct FlatDiagnostic {
  std::string code;   // "flat-overlap", "brace-too-steep", ...
  std::string level;  // "error" | "warning" | "info"
  std::string flat;   // flat name, "" for book-wide findings
  std::string message;
};
// Per-flat checks (non-finite, non-positive size/quantity, timber too wide,
// toggle spacing unknown, opening missing/misplaced/oversized, profile fill
// out of range, brace attach above the flat, brace steeper than the entered
// planning max, waste out of range, mass figures missing, downstage of the
// plaster line) plus duplicate names (ci) and plan overlaps: centre-lines
// crossing interior-to-interior or collinear-overlapping count, flats joined
// end-to-end (shared corner) do not.
std::vector<FlatDiagnostic> validateFlats(const std::vector<FlatUnit>& flats);

// ------------------------------------------------------------------- book
class FlatBook {
 public:
  bool add(FlatUnit f);  // assigns id; rejects empty/dup name (ci), bad size
  bool remove(const std::string& name);
  const FlatUnit* find(const std::string& name) const;  // ci
  std::vector<const FlatUnit*> search(const std::string& text) const;
  std::vector<const FlatUnit*> byKind(FlatKind k) const;
  int totalQuantity() const;
  double totalFacingAreaM2() const;  // quantity-weighted
  // Sums of known figures; the unknown counts say how many entries
  // contributed nothing, so a total is never read as complete.
  double knownTimberLengthM() const;  // quantity-weighted
  int unknownTimberCount() const;
  double knownMassKg() const;  // quantity-weighted
  int unknownMassCount() const;
  const std::vector<FlatUnit>& flats() const { return flats_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Schedule in name order; disclaimer is the first line. Unknown
  // quantities print as "unknown", never as 0.
  std::string scheduleCsv() const;

 private:
  std::vector<FlatUnit> flats_;
  std::uint64_t nextId_ = 1;
};

}  // namespace lumen::stage11
