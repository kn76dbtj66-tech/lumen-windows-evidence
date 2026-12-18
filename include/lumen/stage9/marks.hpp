#pragma once
// LUMEN stage9 — spike marks & floor-marking plan (Stage Designer depth 9).
// Tape/glow marks for actors, furniture and scenery: shapes and tape
// maths, stage-grid references, centre/plaster-line descriptions,
// mirroring/offsetting, same-scene crowding checks and a spike plot.
// *** PLANNING MODEL ONLY: a marking plan over entered coordinates. It
// is NOT an egress, trip-hazard or floor-safety assessment; glow marks
// here are a paperwork attribute, not a visibility guarantee. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// (plaster line) z=0, stage extends to negative z, stage-left = +X,
// centre line x=0.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage9 {
using modules::Vec3;

inline constexpr const char* kMarksDisclaimer =
    "PLANNING ONLY - spike-mark plan is not an egress or floor-safety "
    "assessment";

// ------------------------------------------------------------------- shapes
enum class MarkShape { Cross, TMark, Corner, Dot, Line, Arrow };
const char* toString(MarkShape s);        // "Cross"
const char* markShapeNameIt(MarkShape s); // "Croce"
std::optional<MarkShape> markShapeFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("croce Amleto" -> Cross, "angolo tavolo" -> Corner,
// unknown -> nullopt, never guessed).
std::optional<MarkShape> suggestMarkShape(const std::string& label);

// -------------------------------------------------------------------- marks
struct Mark {
  std::uint64_t id = 0;
  std::string name;          // "Hamlet soliloquy", "Tavolo SL"
  MarkShape shape = MarkShape::Cross;
  std::string target;        // actor / furniture / scenery it marks
  std::string scene;         // scene it belongs to ("" = all scenes)
  std::string color;         // tape colour, free text ("pink", "rosa")
  double xM = 0, zM = -3;    // centre on the floor plan
  double yawDeg = 0;         // orientation (T stem / arrow / line axis)
  double sizeM = 0.15;       // arm length (cross/T/corner) or dot diameter
  double lengthM = 0;        // Line/Arrow tape length; 0 = use sizeM
  bool glow = false;         // glow tape (blackout visibility paperwork)
  std::string notes;
  [[nodiscard]] bool finite() const;
  // Tape consumed by this mark: Cross 2 arms, T 2 arms, Corner 2 arms,
  // Dot = circumference of the entered diameter, Line/Arrow = length
  // (lengthM, falling back to sizeM). 0 when size invalid.
  [[nodiscard]] double tapeLengthM() const;
};

// Whole rolls to cover a tape total at an entered roll length, with an
// entered waste factor (>=1). 0 when figures invalid or total is 0.
int tapeRollsNeeded(double totalTapeM, double rollLengthM,
                    double wasteFactor = 1.1);
// Tape totals grouped by colour (ci grouping, first-seen spelling kept;
// colourless marks group under "").
std::map<std::string, double> tapeByColor(const std::vector<Mark>& marks);

// ------------------------------------------------------------- grid & words
// Stage-grid reference for a floor-plan point: columns are letters from
// stage-right (-halfWidth) toward stage-left, rows count upstage from
// the plaster line, both at the entered spacing. E.g. halfWidth 6,
// spacing 1: centre line downstage is "G1". Points outside the grid
// still get a reference (letters extend past Z as AA, AB...; row can
// be <=0 downstage of the plaster line) — never clamped silently.
// Empty string when spacing/halfWidth are not positive finite.
std::string gridRef(double xM, double zM, double spacingM = 1.0,
                    double halfWidthM = 6.0);
// Human position: "2.50 m SL of centre, 3.00 m upstage of plaster line"
// (SR / on centre line / downstage variants; Italian with italian=true:
// "2.50 m a sinistra palco dalla mezzeria, ..."). Empty when non-finite.
std::string describePosition(double xM, double zM, bool italian = false);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainMark(const Mark& m);

// --------------------------------------------------------------- transforms
// Mirror across the centre line (x -> -x, yaw -> -yaw). Name/target/
// scene/colour are kept; renaming the copy is the caller's job.
Mark mirrored(const Mark& m);
// Translate on the floor plan.
Mark offset(const Mark& m, double dxM, double dzM);
// Rotate the mark centre about a floor-plan pivot by deg (counter-
// clockwise seen from above, +X toward -Z i.e. toward upstage), and
// add deg to its yaw.
Mark rotatedAbout(const Mark& m, double pivotXM, double pivotZM, double deg);
// Floor-plan distance between two mark centres.
double markDistanceM(const Mark& a, const Mark& b);

// -------------------------------------------------------------- validation
struct MarksDiagnostic {
  std::string code;   // stable machine code, e.g. "marks-too-close"
  std::string level;  // "error" | "warning" | "info"
  std::string mark;   // mark name, "" for book-wide findings
  std::string message;
};
// Stage box for offstage checks: |x| <= halfWidthM, -depthM <= z <= 0.
struct StageBox {
  double halfWidthM = 6.0;
  double depthM = 10.0;
};
// Per-mark checks (non-finite, non-positive size, no target, no colour,
// downstage/offstage of the entered box) plus duplicate name+scene
// (ci), duplicate target+scene, same-scene marks closer than the
// entered separation (scene "" counts as every scene), and a colour
// reused for different targets in one scene (confusion hint, once
// per colour+scene).
std::vector<MarksDiagnostic> validateMarks(
    const std::vector<Mark>& marks, const StageBox& box = {},
    double minSeparationM = 0.15);

// ------------------------------------------------------------------- book
class MarksBook {
 public:
  // Assigns id. Rejects empty name, duplicate name+scene (ci),
  // non-finite position, non-positive size.
  bool add(Mark m);
  // Removes every mark with this name (ci), any scene; true if any went.
  bool remove(const std::string& name);
  const Mark* find(const std::string& name,
                   const std::string& scene = "") const;  // ci; "" = any
  std::vector<const Mark*> search(const std::string& text) const;
  std::vector<const Mark*> inScene(const std::string& scene) const;
  std::vector<const Mark*> byColor(const std::string& color) const; // ci
  int glowCount() const;
  double totalTapeM() const;
  const std::vector<Mark>& marks() const { return marks_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Spike plot sorted by scene then name; disclaimer is the first line.
  std::string spikePlotCsv(double gridSpacingM = 1.0,
                           double halfWidthM = 6.0) const;

 private:
  std::vector<Mark> marks_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage9
