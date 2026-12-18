#pragma once
// LUMEN stage7 — audience seating layout (Stage Designer depth 7).
// Parametric house: straight or arc-curved rows, sections split by
// aisles, continental odd/even or continuous seat numbering, row
// labels (A..Z, AA..), wheelchair/companion spaces next to aisles,
// per-seat viewing metrics (distance, off-axis, subtended stage
// angle), price-zone bands by distance, an ASCII seat map and
// CSV/JSON paperwork.
// *** PLANNING MODEL ONLY: capacity, aisle and wheelchair figures are
// authoring aids over entered dimensions. They are NOT a building,
// fire-egress or accessibility compliance check. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage
// edge z=0, audience at z>0. The audience faces -z, so audience-left
// is -x and audience-right is +x (stage-left, SL, is +X).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage7 {
using modules::Vec3;

inline constexpr const char* kSeatingDisclaimer =
    "PLANNING ONLY - seating/aisle/wheelchair figures are not egress or "
    "accessibility compliance";

enum class SeatKind { Standard, WheelchairSpace, Companion, Blocked };
const char* toString(SeatKind k);
const char* seatKindNameIt(SeatKind k);
std::optional<SeatKind> seatKindFromString(const std::string& s); // EN+IT

enum class NumberingScheme {
  Continuous,       // 1..N from audience-left (-x) to audience-right
  OddEvenContinental // odd toward audience-left, even toward right;
                     // innermost seats are 1 (left) and 2 (right),
                     // a lone centre seat (odd count) is 1
};
const char* toString(NumberingScheme s);
std::optional<NumberingScheme> numberingSchemeFromString(const std::string& s);

struct SeatSectionSpec {
  std::string name;        // "Left", "Centre", "Right" (free text)
  int seatsPerRow = 10;
};

struct SeatingParams {
  int rows = 12;
  std::vector<SeatSectionSpec> sections{{"Centre", 16}};
  double firstRowZM = 4.0;     // z of row A seat centres
  double rowDepthM = 0.90;     // row-to-row pitch in z
  double seatWidthM = 0.52;    // centre-to-centre along the row
  double aisleWidthM = 1.10;   // gap between sections
  double rakePerRowM = 0.0;    // floor rise per row (flat floor = 0)
  double firstRowFloorYM = 0.0;
  bool curvedRows = false;     // arc rows around the focal point
  double focalZM = 0.0;        // focal point (0, focalZM), usually stage
  bool staggerRows = false;    // alternate rows offset half a seat
  bool skipRowLettersIO = false; // house style: no rows I or O
  NumberingScheme numbering = NumberingScheme::OddEvenContinental;
  int wheelchairFirstRow = 0;  // spaces converted in row A
  int wheelchairLastRow = 0;   // spaces converted in the last row
  double venueWidthM = 0;      // 0 = unchecked; seats beyond warn
};

struct Seat {
  std::string rowLabel;    // "A", "B", ... "AA"
  int rowIndex = 0;        // 0-based from the stage
  int number = 0;          // per the numbering scheme
  std::string section;
  SeatKind kind = SeatKind::Standard;
  Vec3 position;           // seat centre; y = row floor height
  std::string zone;        // price zone, set by assignZones (may be "")
  [[nodiscard]] bool finite() const;
  // "B-7" style label for paperwork.
  [[nodiscard]] std::string label() const;
};

// Row label for a 0-based index: A..Z then AA, AB... With skipIO the
// letters I and O are skipped (A..H, J..N, P..Z, AA...). Negative
// indices read as "A".
std::string rowLabelFor(int rowIndex, bool skipIO = false);

struct SeatingDiagnostic {
  std::string code;    // stable machine code, e.g. "row-depth-tight"
  std::string level;   // "error" | "warning" | "info"
  std::string message;
};

struct SeatingPlan {
  SeatingParams params;    // as sanitized by buildSeating
  std::vector<Seat> seats; // row-major, audience-left to right per row
  std::vector<SeatingDiagnostic> diagnostics;

  int capacity() const;                    // all seats incl. blocked
  int sellable() const;                    // capacity minus Blocked
  int countKind(SeatKind k) const;
  int countSection(const std::string& name) const; // ci
  int countZone(const std::string& zone) const;    // ci
  const Seat* find(const std::string& rowLabel, int number) const;
  // Floor-plan bounds over seat centres; invalid Aabb when empty.
  modules::Aabb bounds() const;
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // One row per seat; disclaimer is the first line.
  std::string seatsCsv() const;
  // ASCII map, last row first (as seen from the stage looking out is
  // NOT used: rows print back-to-front so the stage reads at the
  // bottom). '.' standard, 'W' wheelchair, 'C' companion, 'X' blocked,
  // ' ' aisle. Row label prefixes each line.
  std::string seatMapText() const;
};

// Build a plan. Impossible values are sanitized with diagnostics
// (rows/sections clamped, non-positive pitches defaulted); nullopt
// only for non-finite params. Total seats are capped at 20000 by
// reducing rows, with a diagnostic — never silently.
std::optional<SeatingPlan> buildSeating(const SeatingParams& params);

// ------------------------------------------------------- viewing metrics
// Straight-line distance from the seat to a stage point (eye height
// above the row floor is added to the seat y).
double seatDistanceM(const Seat& s, Vec3 stagePoint, double eyeHeightM = 1.15);
// Horizontal angle between the seat->stage-centre line and the house
// centre line, degrees >= 0 (0 = dead centre). Centre is (0, y, 0).
double seatOffAxisDeg(const Seat& s);
// Angle subtended at the seat by a stage of the given width at z=0
// (edges at x = +/-width/2), degrees. Wider = more immersive/closer.
double seatStageAngleDeg(const Seat& s, double stageWidthM);
// AI-hook explain (data only): one-line summary of a seat's view.
std::string explainSeat(const Seat& s, double stageWidthM = 12.0);

struct HouseExtremes {
  bool valid = false;
  double nearestM = 0, farthestM = 0;   // to the stage point
  double maxOffAxisDeg = 0;
  std::string nearestLabel, farthestLabel;
};
HouseExtremes houseExtremes(const SeatingPlan& plan,
                            Vec3 stagePoint = {0, 1.6, -3.0});

// ------------------------------------------------------------ price zones
struct ZoneBand {
  std::string name;        // "Premium", "Standard", "Rear"
  double maxDistanceM = 0; // seats up to this distance; last band may
                           // use a huge value to catch the rest
};
// Assign each seat the first band whose maxDistanceM covers its
// distance to the stage point; seats beyond every band get "".
// Returns per-band counts in band order. Bands are used as given
// (callers sort by distance); non-finite bands are skipped.
std::vector<std::pair<std::string, int>> assignZones(
    SeatingPlan& plan, const std::vector<ZoneBand>& bands,
    Vec3 stagePoint = {0, 1.6, -3.0});

} // namespace lumen::stage7
