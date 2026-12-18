#pragma once
// LUMEN stage10 — load-in route & case planning (Stage Designer depth 10).
// The path from dock to stage as entered segments (doors, corridors, ramps,
// lifts, stairs, turns) and the cases that must travel it: fit checks in
// any orientation, route bottleneck, first blocking segment, ramp slope
// and push-force component, lift utilization, travel-time estimate and
// truck floor-area packing.
// *** PLANNING MODEL ONLY: entered clearances/dimensions arithmetic. It is
// NOT a manual-handling, lifting, vehicle-loading or building-code
// assessment. Unknown entered masses/capacities report Unknown/nullopt,
// never Ok and never an assumed weight. ***
// Demo/visualization only; no physical output of any kind.
// Dimensions are metres / kilograms / seconds throughout.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::stage10 {

inline constexpr const char* kLoadInDisclaimer =
    "PLANNING ONLY - load-in figures are not a manual-handling or "
    "vehicle-loading assessment";
inline constexpr double kGravityMps2 = 9.80665;

enum class SegmentKind { Door, Corridor, Ramp, Lift, Stairs, Turn, Dock };
const char* toString(SegmentKind k);         // "Corridor"
const char* segmentKindNameIt(SegmentKind k); // "Corridoio"
std::optional<SegmentKind> segmentKindFromString(const std::string& s); // EN+IT
// AI-hook suggest (data only): keyword classify EN+IT ("porta palco" ->
// Door, "montacarichi" -> Lift, "rampa" -> Ramp, unknown -> nullopt).
std::optional<SegmentKind> suggestSegmentKind(const std::string& label);

struct RouteSegment {
  std::uint64_t id = 0;
  std::string name;                  // "Stage door", "Lift B"
  SegmentKind kind = SegmentKind::Door;
  double clearWidthM = 1.8;          // entered clear opening; 0 = unknown
  double clearHeightM = 2.2;         // entered; 0 = unknown (open sky)
  double lengthM = 1.0;              // travel length along the route
  double riseM = 0;                  // ramp/stairs height change (signed)
  double capacityKg = 0;             // lift/dock entered rating; 0 = unknown
  double handlingSeconds = 0;        // entered per-case handling at segment
  std::string notes;
  [[nodiscard]] bool finite() const;
  // Ramp slope angle from rise over horizontal run sqrt(length^2-rise^2);
  // nullopt when not a ramp/stairs, length unusable or |rise| >= length.
  [[nodiscard]] std::optional<double> slopeDeg() const;
  // Gradient as rise/run percent; nullopt as above.
  [[nodiscard]] std::optional<double> gradientPercent() const;
};

struct CaseItem {
  std::uint64_t id = 0;
  std::string name;                  // "Console case", "Truss bundle"
  double widthM = 1.2, depthM = 0.8, heightM = 0.9;
  double massKg = 0;                 // entered per case; 0 = unknown
  int quantity = 1;
  bool stackable = true;
  bool wheeled = true;
  std::string notes;
  [[nodiscard]] bool finite() const;
  [[nodiscard]] double footprintM2() const;  // width * depth (as stored)
  [[nodiscard]] double volumeM3() const;     // per case
  // Smallest footprint over the three resting orientations.
  [[nodiscard]] double minFootprintM2() const;
  // Largest single dimension (the dimension that fights turns/doors).
  [[nodiscard]] double longestM() const;
};

// --------------------------------------------------------------- fit / route
// True when some orientation puts one case dimension within the clear
// width and another within the clear height (tipping allowed). An
// unentered clear width (<=0) fits nothing; unentered clear height (<=0)
// means no height limit was entered and only width constrains. Stairs
// additionally reject wheeled cases only via validation, not here: a
// wheeled case can be carried, the plan must say so (see validateRoute).
bool caseFitsSegment(const CaseItem& c, const RouteSegment& s);
// First segment (route order) the case cannot pass; nullptr when it fits
// everywhere (or the route is empty).
const RouteSegment* firstBlockingSegment(const CaseItem& c,
                                         const std::vector<RouteSegment>& route);
bool caseFitsRoute(const CaseItem& c, const std::vector<RouteSegment>& route);
// Narrowest entered clear width / height on the route with its segment
// name; nullopt when no segment entered that figure.
std::optional<std::pair<double, std::string>> routeBottleneckWidth(
    const std::vector<RouteSegment>& route);
std::optional<std::pair<double, std::string>> routeBottleneckHeight(
    const std::vector<RouteSegment>& route);
double routeLengthM(const std::vector<RouteSegment>& route);
// One-way travel time for one case: length / entered speed + handling.
// nullopt when speed unentered/non-positive (never an invented pace).
std::optional<double> routeTravelSeconds(const std::vector<RouteSegment>& route,
                                         double speedMps);
// Push-force component along a ramp: m*g*sin(slope), newtons. nullopt
// when mass unentered or slope unknown — never planned as weightless.
std::optional<double> rampPushForceN(const CaseItem& c, const RouteSegment& s);

enum class LiftStatus { Ok, Over, Unknown };
// Entered load vs entered lift/dock capacity; Unknown when either figure
// is missing (never Ok on absent data).
LiftStatus liftStatus(double loadKg, double capacityKg,
                      double* utilization = nullptr);

// ------------------------------------------------------------ truck packing
struct PackPlan {
  double floorAreaUsedM2 = 0;  // stacked footprint actually occupied
  double floorUtilization = 0; // used / entered truck floor area (0 unknown)
  double knownMassKg = 0;      // entered masses only
  int unknownMassCases = 0;    // cases (incl. quantity) with no entered mass
  int totalCases = 0;
  bool fitsFloor = false;      // used <= entered floor area (false if unknown)
};
// Floor-area pack: stackable cases stack `stackLayers` high (entered,
// >=1), non-stackable occupy their own footprint; footprint is as-stored
// width*depth. Area arithmetic only — not a load-securing plan.
PackPlan packPlan(const std::vector<CaseItem>& cases, double truckFloorAreaM2,
                  int stackLayers = 2);
// AI-hook explain (data only): one-line summary incl. disclaimer tag.
std::string explainCase(const CaseItem& c);

// -------------------------------------------------------------- validation
struct LoadInDiagnostic {
  std::string code;    // "case-blocked", "slope-steep", ...
  std::string level;   // "error" | "warning" | "info"
  std::string subject; // segment or case name, "" for book-wide findings
  std::string message;
};
// Route checks (non-finite, clear width unentered, ramp rise >= length,
// slope over entered maxSlopeDeg, lift capacity unentered) and case
// checks (non-finite, non-positive size, quantity < 1, unknown mass,
// blocked by a named segment, wheeled case meeting stairs, case mass
// over an entered lift capacity) plus duplicate names (ci) per list.
std::vector<LoadInDiagnostic> validateRoute(
    const std::vector<RouteSegment>& route, const std::vector<CaseItem>& cases,
    double maxSlopeDeg = 12.0);

// ------------------------------------------------------------------- book
class LoadInBook {
 public:
  bool addSegment(RouteSegment s); // id assigned; empty/dup name (ci) rejected
  bool addCase(CaseItem c);
  bool removeSegment(const std::string& name);
  bool removeCase(const std::string& name);
  const RouteSegment* findSegment(const std::string& name) const; // ci
  const CaseItem* findCase(const std::string& name) const;        // ci
  std::vector<const CaseItem*> searchCases(const std::string& text) const;
  int totalCases() const;         // including quantities
  double knownMassKg() const;     // entered masses * quantity
  int unknownMassCases() const;   // including quantities
  const std::vector<RouteSegment>& route() const { return route_; }
  const std::vector<CaseItem>& cases() const { return cases_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  // Route sheet in route order then case list; disclaimer first line.
  // Unknown figures print as "unknown", never as 0.
  std::string routeCsv() const;

 private:
  std::vector<RouteSegment> route_;
  std::vector<CaseItem> cases_;
  std::uint64_t nextId_ = 1;
};

} // namespace lumen::stage10
