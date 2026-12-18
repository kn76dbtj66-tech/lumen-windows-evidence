#pragma once
// LUMEN stage9 — props & furniture preset tracking (Stage Designer depth 9).
// Prop/furniture inventory with per-scene preset positions: scene-change
// move lists (appears / disappears / moves / stays), travel distance and
// crew-time planning figures, storage footprint, consumable stock and a
// preset sheet per scene.
// *** PLANNING MODEL ONLY: masses, crew and timing figures are authoring
// estimates over entered data. They are NOT manual-handling, fire or
// weapons/food safety assessments; unknown mass stays unknown and is
// never silently treated as light. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage9 {
using modules::Vec3;

inline constexpr const char* kPropsDisclaimer =
    "PLANNING ONLY - prop masses/crew/timing figures are not a "
    "manual-handling or safety assessment";

// -------------------------------------------------------------------- kinds
enum class PropKind {
  Furniture, HandProp, SetDressing, FoodDrink,
  Document, Instrument, Breakaway, Consumable
};
const char* toString(PropKind k);        // "Furniture"
const char* propKindNameIt(PropKind k);  // "Arredo"
std::optional<PropKind> propKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("tavolo atto 2" -> Furniture, "lettera" -> Document,
// unknown -> nullopt, never guessed).
std::optional<PropKind> suggestPropKind(const std::string& label);
// Kinds normally consumed/replaced per performance (stock matters).
bool isConsumableKind(PropKind k);

// -------------------------------------------------------------------- items
struct Preset {
  std::string scene;        // "Act 2", "Scena 3"
  double xM = 0, zM = -3;   // centre on the floor plan
  double yawDeg = 0;        // facing rotation, 0 = facing audience
  std::string zone;         // optional named area, free text
};

struct Prop {
  std::uint64_t id = 0;
  std::string name;                 // "Tavolo ovale", "Calice x2"
  PropKind kind = PropKind::Furniture;
  int quantity = 1;                 // identical units tracked together
  double widthM = 0.5, depthM = 0.5, heightM = 0.5;
  double massKgEach = 0;            // entered; 0 = unknown, never assumed
  std::string homeZone;             // where it lives offstage, free text
  bool fragile = false;
  int stockUnits = 0;               // consumables on hand
  double unitsPerShow = 0;          // consumable burn rate, entered
  std::vector<Preset> presets;      // at most one per scene (ci)
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double footprintM2() const;       // one unit
  // Entered mass of all units; nullopt when mass was not entered.
  [[nodiscard]] std::optional<double> totalMassKg() const;
  [[nodiscard]] const Preset* presetFor(const std::string& scene) const; // ci
  // Rotated floor-plan bounds of one unit at a preset (exact for a
  // rectangle rotated about Y).
  [[nodiscard]] modules::Aabb boundsAt(const Preset& p) const;
};

// Crew to carry one unit at an entered kg-per-person planning figure.
// nullopt when mass unknown or the figure is not positive — an unknown
// mass must never plan as a one-person carry.
std::optional<int> crewForCarry(const Prop& p, double kgPerPerson = 20.0);
// Storage floor area for all units with an entered clearance factor
// (>=1; smaller/invalid factors are treated as 1, never as compression).
double storageAreaM2(const Prop& p, double clearanceFactor = 1.3);
// Whole shows the entered stock covers at the entered burn rate;
// nullopt when either figure is missing. Floor: a part-show is not a show.
std::optional<int> showsOfStock(const Prop& p);
// True when stock covers at most `warnShows` more shows (reorder hint);
// false when stock figures are missing (unknown is not "fine", it is
// simply not this check — validation reports missing figures instead).
bool needsReorder(const Prop& p, int warnShows = 2);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainProp(const Prop& p);

// ------------------------------------------------------------ scene changes
enum class MoveKind { Appears, Disappears, Moves, Stays };
const char* toString(MoveKind k);
struct SceneMove {
  std::string prop;
  MoveKind kind = MoveKind::Stays;
  double distanceM = 0;     // floor-plan travel of the centre (Moves only)
  double yawChangeDeg = 0;  // smallest signed turn, -180..180
  // Crew-minutes at entered figures; nullopt when mass/crew unknown.
  std::optional<double> crewMinutes;
};
// Diff two scenes over the whole inventory. Appears = preset only in
// `to`, Disappears = only in `from`, Moves = both but centre/yaw changed
// beyond epsilon, Stays = both, unchanged. Props in neither scene are
// omitted. Order: prop name. Crew-minutes = crew * (distance / entered
// carry speed + entered handling seconds), per unit, times quantity.
std::vector<SceneMove> sceneChange(
    const std::vector<Prop>& props, const std::string& fromScene,
    const std::string& toScene, double carrySpeedMps = 0.8,
    double handlingS = 20.0, double kgPerPerson = 20.0);
// Totals over a move list; unknownCrewMoves counts moves whose crew
// figure could not be planned (excluded from the minute total).
struct SceneChangeTotals {
  int appears = 0, disappears = 0, moves = 0, stays = 0;
  double travelM = 0;
  double knownCrewMinutes = 0;
  int unknownCrewMoves = 0;
};
SceneChangeTotals sceneChangeTotals(const std::vector<SceneMove>& moves);

// -------------------------------------------------------------- validation
struct PropsDiagnostic {
  std::string code;   // stable machine code, e.g. "preset-overlap"
  std::string level;  // "error" | "warning" | "info"
  std::string prop;   // prop name, "" for book-wide findings
  std::string message;
};
// Per-prop checks (non-finite, non-positive size/quantity, unknown mass
// on furniture, consumable without stock figures, no home zone, no
// presets, duplicate preset scene) plus duplicate names (ci) and
// same-scene preset footprint overlaps between different props.
std::vector<PropsDiagnostic> validateProps(const std::vector<Prop>& props);

// ------------------------------------------------------------------- book
class PropsBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci), non-finite or
  // non-positive size, quantity < 1, duplicate preset scene (ci).
  bool add(Prop p);
  bool remove(const std::string& name);
  const Prop* find(const std::string& name) const;  // ci
  std::vector<const Prop*> search(const std::string& text) const;
  std::vector<const Prop*> byKind(PropKind k) const;
  // Distinct scene names across presets, first-seen order.
  std::vector<std::string> scenes() const;
  std::vector<const Prop*> inScene(const std::string& scene) const;
  double knownMassKg() const;      // entered masses only
  int unknownMassCount() const;    // props contributing nothing above
  double totalStorageM2(double clearanceFactor = 1.3) const;
  const std::vector<Prop>& props() const { return props_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Inventory schedule in name order; disclaimer is the first line.
  std::string scheduleCsv() const;
  // Preset sheet for one scene (name order, only props preset there);
  // disclaimer first line, scene named in the header row.
  std::string presetCsv(const std::string& scene) const;

 private:
  std::vector<Prop> props_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage9
