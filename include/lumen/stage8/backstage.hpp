#pragma once
// LUMEN stage8 — backstage space planning (Stage Designer depth 8).
// Dressing rooms, quick-change booths, wings, crossovers, prop/costume
// stores, green room and corridors as floor-plan rectangles in stage
// coordinates: area per occupant, suggested occupancy from entered
// planning figures, company-needs shortfall checks, costume-rail
// totals, distances to stage entrances, overlap checks and paperwork.
// *** PLANNING MODEL ONLY: occupancy, corridor-width and area figures
// are authoring aids over entered dimensions. They are NOT a building,
// fire-egress or accessibility compliance check. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z. Stage-left (SL) is +X, so SL rooms
// usually sit at large +x and SR rooms at large -x.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage8 {
using modules::Vec3;

inline constexpr const char* kBackstageDisclaimer =
    "PLANNING ONLY - backstage area/occupancy/corridor figures are not "
    "egress or accessibility compliance";

// ------------------------------------------------------------------- spaces
enum class SpaceKind {
  DressingRoom, QuickChange, Wing, Crossover, PropStore,
  CostumeStore, GreenRoom, Makeup, Corridor, Office
};
const char* toString(SpaceKind k);        // "DressingRoom"
const char* spaceKindNameIt(SpaceKind k); // "Camerino"
std::optional<SpaceKind> spaceKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): classify a label by keyword, EN+IT
// ("camerino coro" -> DressingRoom, "cambio rapido SL" -> QuickChange,
// unknown -> nullopt, never guessed).
std::optional<SpaceKind> suggestSpaceKind(const std::string& label);
// Default planning figure (m2 per occupant) per kind; 0 for kinds where
// occupancy is not the point (stores, wings, crossover, corridor).
double defaultAreaPerOccupantM2(SpaceKind k);

struct Space {
  std::uint64_t id = 0;
  std::string name;                 // "Camerino 1", "Quick change SL"
  SpaceKind kind = SpaceKind::DressingRoom;
  double centerXM = 10.0, centerZM = -4.0;
  double widthM = 4.0, depthM = 3.0;
  int occupants = 0;                // entered assigned headcount
  double railLengthM = 0;           // costume rail fitted, metres
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double areaM2() const;
  // Shorter side — the clear width that matters for corridors/wings.
  [[nodiscard]] double clearWidthM() const;
  // area / occupants; nullopt when nobody is assigned.
  [[nodiscard]] std::optional<double> areaPerOccupantM2() const;
  [[nodiscard]] modules::Aabb bounds() const;
};

// Suggested occupancy: floor(area / areaPerOccupant). Uses the kind
// default when areaPerOccupantM2 <= 0; 0 for non-occupancy kinds.
int suggestedOccupants(const Space& s, double areaPerOccupantM2 = 0);
// Costume rail a wardrobe wants: garments * entered metres per garment
// (default 0.05 m — a planning hint, hangers vary). 0 when invalid.
double railNeededM(int garments, double metresPerGarment = 0.05);
// Corridor clear width hint: occupants * entered mm-per-person factor.
// A hint over entered figures only — NOT an egress calculation.
double corridorWidthHintM(int occupants, double mmPerPerson = 5.0);

// ---------------------------------------------------------------- distances
// Centre-to-centre floor-plan distance.
double spaceDistanceM(const Space& a, const Space& b);
// Distance from a space centre to an entered stage-entrance point
// (e.g. a wing entrance at the proscenium). Quick-change planning.
double distanceToEntranceM(const Space& s, Vec3 entrance);
// Nearest space of a kind to a point; nullptr when none exists.
const Space* nearestOfKind(const std::vector<Space>& spaces, SpaceKind k,
                           Vec3 from);
// AI-hook explain (data only): one-line summary of a space.
std::string explainSpace(const Space& s);

// -------------------------------------------------------------- company needs
struct CompanyNeeds {
  int castCount = 0;             // performers needing dressing space
  int quickChangeBooths = 0;     // booths wanted (one per side typical)
  double railNeededM = 0;        // total costume rail wanted
  int propStoreM2 = 0;           // prop storage area wanted (whole m2)
};
struct BackstageDiagnostic {
  std::string code;    // stable machine code, e.g. "dressing-shortfall"
  std::string level;   // "error" | "warning" | "info"
  std::string space;   // space name, "" for book-wide findings
  std::string message;
};
// Shortfall checks of the book against entered company needs. Only
// needs entered as positive are checked; met needs report "info".
std::vector<BackstageDiagnostic> checkCompanyNeeds(
    const std::vector<Space>& spaces, const CompanyNeeds& needs);

struct SpaceOverlap {
  std::string a, b;
  double overlapAreaM2 = 0;
};
std::vector<SpaceOverlap> spaceOverlaps(const std::vector<Space>& spaces);
// Per-space checks (non-finite, occupants above suggested occupancy,
// corridor narrower than the entered-factor hint for its occupants,
// quick-change with no rail) plus duplicate names (ci) and overlaps.
std::vector<BackstageDiagnostic> validateBackstage(
    const std::vector<Space>& spaces);

// ------------------------------------------------------------------- book
class BackstageBook {
 public:
  // Assigns id. Rejects empty/duplicate name (ci), non-finite or
  // non-positive footprint.
  bool add(Space s);
  bool remove(const std::string& name);
  const Space* find(const std::string& name) const;  // ci
  std::vector<const Space*> search(const std::string& text) const;
  std::vector<const Space*> byKind(SpaceKind k) const;
  double totalAreaM2() const;
  double areaByKindM2(SpaceKind k) const;
  double totalRailM() const;         // rail in dressing/quick/costume
  int totalOccupants() const;
  // Suggested dressing capacity (dressing rooms + makeup, kind defaults).
  int suggestedDressingCapacity() const;
  const std::vector<Space>& spaces() const { return spaces_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Room schedule in name order; disclaimer is the first line.
  std::string scheduleCsv() const;

 private:
  std::vector<Space> spaces_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage8
