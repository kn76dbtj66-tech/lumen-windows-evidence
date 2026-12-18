#pragma once
// LUMEN stage10 — stage floor covering planning (Stage Designer depth 10).
// Floor zones (marley/dance vinyl, sprung tiles, plywood, carpet, painted
// deck, artificial turf) as plan rectangles: roll-strip layout with seam
// overlap, seam positions/lengths, material area with entered waste, rolls
// needed, tile grids, paint volume and edge trim.
// *** PLANNING MODEL ONLY: quantities from entered dimensions/roll sizes.
// It is NOT a slip/friction, sprung-floor performance, fire or structural
// assessment, and seam placement is authoring geometry, not a safety
// verdict. Unknown entered figures stay unknown (nullopt), never assumed. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X. A zone is an
// axis-aligned plan rectangle centred at (centerXM, centerZM).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage10 {
using modules::Vec3;

inline constexpr const char* kFloorDisclaimer =
    "PLANNING ONLY - floor quantities are not a slip, fire or structural "
    "assessment";

enum class CoveringKind { Marley, SprungTiles, Plywood, Carpet, PaintedDeck, Turf };
const char* toString(CoveringKind k);         // "Marley"
const char* coveringKindNameIt(CoveringKind k); // "Tappeto danza (marley)"
std::optional<CoveringKind> coveringKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("marley nero" -> Marley, "moquette foyer" -> Carpet, unknown -> nullopt).
std::optional<CoveringKind> suggestCoveringKind(const std::string& label);
// True for roll goods laid in strips (marley/carpet/turf); false for tile,
// sheet and painted kinds, whose strip maths does not apply.
bool isRollGoods(CoveringKind k);

// Direction the long edge of each roll strip runs.
enum class StripDirection { AlongWidth, AlongDepth }; // strips run in x / in z
const char* toString(StripDirection d);
std::optional<StripDirection> stripDirectionFromString(const std::string& s);

struct FloorZone {
  std::uint64_t id = 0;
  std::string name;                    // "Marley main", "Pit carpet"
  CoveringKind kind = CoveringKind::Marley;
  double centerXM = 0, centerZM = -5;
  double widthM = 12, depthM = 10;     // plan size (x by z)
  StripDirection strips = StripDirection::AlongWidth;
  double rollWidthM = 2.0;             // entered; 0 = unknown
  double rollLengthM = 20.0;           // entered; 0 = unknown
  double seamOverlapM = 0.0;           // entered overlap at each seam
  double wastePercent = 10.0;          // entered cutting waste, >= 0
  double tileWidthM = 0.5, tileDepthM = 0.5; // tile/sheet kinds; 0 = unknown
  double paintCoverageM2PerL = 0;      // entered; 0 = unknown
  int paintCoats = 1;
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double areaM2() const;
  [[nodiscard]] double perimeterM() const; // edge-trim length
  // Plan bounds: {minX, minZ, maxX, maxZ} via modules::Aabb (y = 0).
  [[nodiscard]] modules::Aabb bounds() const;
  [[nodiscard]] bool contains(double xM, double zM) const; // inclusive
};

// ------------------------------------------------------------- roll strips
// Effective cover width of one strip: roll width minus seam overlap.
// nullopt when roll width is unentered/non-positive or overlap >= width.
std::optional<double> effectiveStripWidthM(const FloorZone& z);
// Strips needed across the covered dimension (depth for AlongWidth strips,
// width for AlongDepth). First strip covers a full roll width, each extra
// strip adds the effective width. nullopt as above / non-roll kind.
std::optional<int> stripCount(const FloorZone& z);
// Length of one strip (the run dimension). 0 for non-roll kinds.
double stripLengthM(const FloorZone& z);
// Seam centre offsets from the zone's covered-dimension start edge
// (upstage edge for AlongWidth, stage-right edge for AlongDepth), in
// metres, ascending; empty when <= 1 strip or strip maths unknown.
std::vector<double> seamOffsetsM(const FloorZone& z);
// Total seam length to tape/weld: (strips-1) * strip length. nullopt as above.
std::optional<double> seamLengthM(const FloorZone& z);
// Material to order: strips * stripLength * rollWidth, plus entered waste.
// (Full roll width per strip: the overlap/offcut is real material.)
// nullopt when strip maths unknown.
std::optional<double> materialAreaM2(const FloorZone& z);
// Whole rolls to order: ceil(total strip length / entered roll length).
// nullopt when strip maths or roll length unknown.
std::optional<int> rollsNeeded(const FloorZone& z);
// Offcut length left on the last roll, metres. nullopt as above.
std::optional<double> lastRollOffcutM(const FloorZone& z);

// ------------------------------------------------------------ tiles / paint
// Tile/sheet grid counts {across, deep} with partial tiles counted whole.
// nullopt when tile size unentered/non-positive.
std::optional<std::pair<int, int>> tileGrid(const FloorZone& z);
std::optional<int> tileCount(const FloorZone& z);
// Paint volume: area / entered coverage * coats. nullopt when coverage
// unentered or coats < 1 (never an invented coverage figure).
std::optional<double> paintLitres(const FloorZone& z);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainFloorZone(const FloorZone& z);

// -------------------------------------------------------------- validation
struct FloorDiagnostic {
  std::string code;  // "zone-overlap", "seam-at-centre", ...
  std::string level; // "error" | "warning" | "info"
  std::string zone;  // zone name, "" for book-wide findings
  std::string message;
};
// Per-zone checks (non-finite, non-positive size, roll width/overlap
// unusable, waste out of range, seam landing on the centre line x=0 for
// AlongDepth strips, zone crossing the plaster line z>0, paint coverage
// missing on a painted deck) plus duplicate names (ci) and plan overlaps
// (shared edges alone do not count). When stageHalfWidthM/stageDepthM > 0,
// zones extending past that stage box are flagged; 0 disables the check.
std::vector<FloorDiagnostic> validateFloor(const std::vector<FloorZone>& zones,
                                           double stageHalfWidthM = 0,
                                           double stageDepthM = 0);

// ------------------------------------------------------------------- book
class FloorBook {
 public:
  bool add(FloorZone z); // assigns id; rejects empty/dup name (ci), bad size
  bool remove(const std::string& name);
  const FloorZone* find(const std::string& name) const; // ci
  std::vector<const FloorZone*> search(const std::string& text) const;
  std::vector<const FloorZone*> byKind(CoveringKind k) const;
  double totalAreaM2() const;
  // Sum of known seam lengths; unknownSeamCount() says how many roll zones
  // contributed nothing, so the total is never read as complete.
  double knownSeamLengthM() const;
  int unknownSeamCount() const;
  const std::vector<FloorZone>& zones() const { return zones_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Cutting list in name order; disclaimer is the first line. Unknown
  // quantities print as "unknown", never as 0.
  std::string cuttingCsv() const;

 private:
  std::vector<FloorZone> zones_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage10
