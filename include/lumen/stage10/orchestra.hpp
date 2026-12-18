#pragma once
// LUMEN stage10 — orchestra / ensemble layout planning (depth 10).
// Sections (strings, woodwind, brass, percussion, harp, keyboard, choir,
// soloists) seated in arcs around a conductor point: generated seats with
// facing yaw, music-stand positions, stand counts, footprint bounds,
// conductor distance/angle metrics and area-per-player figures.
// *** PLANNING MODEL ONLY: seating geometry from entered spacing figures.
// It is NOT an acoustic, hearing-exposure, egress or accessibility
// assessment. Unknown entered areas report Unknown, never Ok. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; downstage edge
// z=0, stage extends to negative z, stage-left = +X. The conductor stands
// downstage of the ensemble; seats arc upstage of the conductor point and
// every seat faces the conductor. centreAngleDeg rotates the arc centre
// from straight upstage (-Z) toward stage-left (+X).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage10 {
using modules::Vec3;

inline constexpr const char* kOrchestraDisclaimer =
    "PLANNING ONLY - ensemble layout is not an acoustic, hearing or egress "
    "assessment";

enum class SectionKind {
  Strings, Woodwind, Brass, Percussion, Harp, Keyboard, Choir, Soloists
};
const char* toString(SectionKind k);         // "Woodwind"
const char* sectionKindNameIt(SectionKind k); // "Fiati (legni)"
std::optional<SectionKind> sectionKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): keyword classify EN+IT ("violini I" ->
// Strings, "ottoni" -> Brass, "coro" -> Choir, unknown -> nullopt).
std::optional<SectionKind> suggestSectionKind(const std::string& label);
// Planning hint only: typical chairs sharing one stand per kind
// (strings 2, most others 1). Entered figure always wins.
int typicalChairsPerStand(SectionKind k);

struct Section {
  std::uint64_t id = 0;
  std::string name;                 // "Violins I", "Brass"
  SectionKind kind = SectionKind::Strings;
  int players = 12;
  int seatsPerRow = 6;              // arc row capacity
  int chairsPerStand = 2;           // entered; <=0 = unknown
  double firstRowRadiusM = 3.0;     // conductor -> first row arc
  double rowSpacingM = 1.1;         // radial gap between rows
  double seatSpacingM = 0.9;        // arc length between neighbouring seats
  double centreAngleDeg = 0;        // arc centre from -Z toward +X
  double standOffsetM = 0.45;       // stand in front of seat, toward conductor
  double enteredAreaM2 = 0;         // entered pit/stage area; 0 = unknown
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] int rowCount() const; // ceil(players / seatsPerRow), 0 if invalid
  // Music stands: ceil(players / chairsPerStand); nullopt when the
  // chairs-per-stand figure was not entered (never assumed).
  [[nodiscard]] std::optional<int> standCount() const;
  // Area per player from the entered area; nullopt when unentered.
  [[nodiscard]] std::optional<double> areaPerPlayerM2() const;
};

struct Seat {
  std::string section;
  int index = 0;        // 0-based within the section, row-major
  int row = 0;          // 0 = nearest the conductor
  Vec3 position{};      // y = conductor y (flat floor model)
  Vec3 standPosition{}; // toward the conductor by standOffsetM
  double facingYawDeg = 0; // yaw of facing direction, 0 = +Z (audience)
  double distanceToConductorM = 0;
  double angleOffCentreDeg = 0; // signed, + toward stage-left
};

// Generate seats for one section around `conductor`. Rows fill in order;
// each row is centred on centreAngleDeg with angular step
// seatSpacingM / rowRadius (arc-length spacing). Empty when the section
// figures are unusable (players/seatsPerRow/radius/spacing <= 0, non-finite).
std::vector<Seat> generateSeats(const Section& s, Vec3 conductor);
// Plan bounds of seat positions (y from conductor); invalid when empty.
modules::Aabb seatBounds(const std::vector<Seat>& seats);
// Smallest pairwise seat distance (crowding figure); nullopt < 2 seats.
// O(n^2) by design: sections are tens of seats, not thousands.
std::optional<double> minSeatSpacingM(const std::vector<Seat>& seats);
// Widest |angleOffCentreDeg| in the section: how far edge players sit
// from the conductor's centre line. 0 when empty.
double maxOffCentreDeg(const std::vector<Seat>& seats);
// Radius the widest row would need for its seats to span at most
// maxSpanDeg: (seatsInRow-1)*seatSpacing / spanRad. nullopt on bad input.
std::optional<double> requiredRadiusM(const Section& s, double maxSpanDeg);

enum class AreaStatus { Ok, Crowded, Unknown };
// Area-per-player vs an entered minimum: Unknown when either figure is
// missing (never Ok on absent data).
AreaStatus areaStatus(const Section& s, double minAreaPerPlayerM2,
                      double* areaPerPlayer = nullptr);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainSection(const Section& s, Vec3 conductor);

// -------------------------------------------------------------- validation
struct OrchestraDiagnostic {
  std::string code;    // "section-overlap", "arc-too-wide", ...
  std::string level;   // "error" | "warning" | "info"
  std::string section; // section name, "" for book-wide findings
  std::string message;
};
// Per-section checks (non-finite, no players, unusable spacing/radius,
// chairs-per-stand unentered, arc span over entered maxSpanDeg, seats
// downstage of the plaster line z>0) plus duplicate names (ci) and
// seat-bounds overlaps between sections around the same conductor.
std::vector<OrchestraDiagnostic> validateOrchestra(
    const std::vector<Section>& sections, Vec3 conductor,
    double maxSpanDeg = 120.0);

// ------------------------------------------------------------------- book
class OrchestraBook {
 public:
  bool add(Section s); // assigns id; rejects empty/dup name (ci), bad figures
  bool remove(const std::string& name);
  const Section* find(const std::string& name) const; // ci
  std::vector<const Section*> search(const std::string& text) const;
  std::vector<const Section*> byKind(SectionKind k) const;
  int totalPlayers() const;
  // Sum of known stand counts; unknownStandCount() counts sections whose
  // chairs-per-stand was not entered, so the total is never read complete.
  int knownStandCount() const;
  int unknownStandCount() const;
  const std::vector<Section>& sections() const { return sections_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Seat plot around `conductor`, section then index order; disclaimer is
  // the first line.
  std::string seatPlotCsv(Vec3 conductor) const;

 private:
  std::vector<Section> sections_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage10
