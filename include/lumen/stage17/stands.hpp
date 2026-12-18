#pragma once
// LUMEN stage17 — tiered stands / viewing platforms planning (depth 17).
// Grandstands, bleachers, viewing/press/accessible platforms and standing
// terraces: tier geometry, seat capacity net of aisles, entered limits.
// *** PLANNING MODEL ONLY: no structural, egress, accessibility or crowd
// standard is embedded; every limit is entered and an unentered figure is
// Unknown, never "safe" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage17 {
using modules::Vec3;

inline constexpr const char* kStandsDisclaimer =
    "PLANNING ONLY - stand figures use entered geometry/limits, not a "
    "structural, egress or crowd-safety assessment";

enum class StandKind { Grandstand, Bleacher, ViewingPlatform, PressPlatform,
                       AccessiblePlatform, StandingTerrace };
const char* toString(StandKind k);
const char* standKindNameIt(StandKind k);
std::optional<StandKind> standKindFromString(const std::string& s);
std::optional<StandKind> suggestStandKind(const std::string& label);

struct Stand {
  std::uint64_t id = 0;
  std::string name;
  StandKind kind = StandKind::Grandstand;
  Vec3 base{0, 0, 30};             // plan centre
  double widthM = 20;
  int rows = 10;
  double rowDepthM = 0.8;
  double firstRowHeightM = 0.4;    // deck height of row 1
  double rowRiseM = 0.4;           // added height per row behind
  double seatWidthM = 0.5;
  int aisleCount = 2;
  double aisleWidthM = 1.2;
  int quantity = 1;                // identical stands
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double maxHeightM = 0;
  double minRowDepthM = 0;
  double maxRowRiseM = 0;
  double maxSlopeDeg = 0;
  int requiredCapacity = 0;        // entered persons required
  double structureMassKgPerM2 = 0; // both masses or unknown
  double seatMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double standDepthM(const Stand& s);            // rows x row depth
double standFootprintM2(const Stand& s);
double standPerimeterM(const Stand& s);
double standTopRowHeightM(const Stand& s);     // first + (rows-1) x rise
double standSlopeDeg(const Stand& s);          // tier rake angle (0 if 1 row)
double standUsableWidthM(const Stand& s);      // width net of aisles, >= 0
double standAisleAreaM2(const Stand& s);
int standSeatsPerRow(const Stand& s);
int standCapacityPersons(const Stand& s);      // seats x rows (per stand)
std::optional<int> standCapacityShortfall(const Stand& s);
std::optional<double> standCapacityUtilisation(const Stand& s);  // cap/required
std::optional<double> standTotalMassKg(const Stand& s);          // per stand

enum class StandHeightStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(StandHeightStatus s);
StandHeightStatus standHeightStatus(const Stand& s);
enum class StandRowDepthStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(StandRowDepthStatus s);
StandRowDepthStatus standRowDepthStatus(const Stand& s);
enum class StandRiseStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(StandRiseStatus s);
StandRiseStatus standRiseStatus(const Stand& s);
enum class StandSlopeStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(StandSlopeStatus s);
StandSlopeStatus standSlopeStatus(const Stand& s);
enum class StandCapacityStatus { Unknown, MeetsEnteredRequirement, BelowEnteredRequirement };
const char* toString(StandCapacityStatus s);
StandCapacityStatus standCapacityStatus(const Stand& s);
std::string explainStand(const Stand& s);

struct StandDiagnostic { std::string code, level, stand, message; };
std::vector<StandDiagnostic> validateStands(const std::vector<Stand>& items);

class StandBook {
 public:
  bool add(Stand s);
  bool remove(const std::string& name);
  const Stand* find(const std::string& name) const;
  std::vector<const Stand*> search(const std::string& text) const;
  std::vector<const Stand*> byKind(StandKind k) const;
  int totalQuantity() const;
  int totalCapacityPersons() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;  // all-or-nothing
  int unknownMassCount() const;
  int belowCapacityCount() const;             // below entered requirement
  std::optional<std::string> largestStandName() const;  // capacity
  const std::vector<Stand>& stands() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<Stand> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage17
