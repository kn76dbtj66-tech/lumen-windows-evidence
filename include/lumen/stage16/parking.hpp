#pragma once
// LUMEN stage16 — vehicle parking / cycle parking planning (depth 16).
// Car, accessible, coach, truck, bicycle and motorcycle bays in rows
// with entered aisles: block footprint, bay capacity, entered vehicle
// demand with entered turnover, entered persons-per-vehicle, entered
// accessible-bay fraction, marking length and entered consumables.
// *** PLANNING MODEL ONLY: no highway, accessibility, fire, licensing
// or traffic standard is embedded; every ratio/limit is entered and an
// unentered figure is Unknown, never "sufficient" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage16 {
using modules::Vec3;

inline constexpr const char* kParkingDisclaimer =
    "PLANNING ONLY - parking figures use entered demand/ratios, not a "
    "highway, accessibility, fire or traffic assessment";

enum class ParkingKind { Car, AccessibleBay, Coach, Truck, Bicycle, Motorcycle };
const char* toString(ParkingKind k);
const char* parkingKindNameIt(ParkingKind k);
std::optional<ParkingKind> parkingKindFromString(const std::string& s);
std::optional<ParkingKind> suggestParkingKind(const std::string& label);

struct ParkingBlock {
  std::uint64_t id = 0;
  std::string name;
  ParkingKind kind = ParkingKind::Car;
  Vec3 base{-14, 0, 30};           // plan centre of the block
  double bayWidthM = 2.5;
  double bayLengthM = 5;
  int rows = 2;
  int baysPerRow = 20;
  double aisleWidthM = 6;          // between rows (rows-1 aisles)
  int quantity = 1;                // identical blocks
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  int accessibleBays = 0;          // entered count within the block
  double accessibleFraction = 0;   // entered required fraction 0..1
  double expectedVehicles = 0;     // entered demand over the period
  double turnoverPerBay = 0;       // entered vehicles served per bay
  double personsPerVehicle = 0;
  double minBayWidthM = 0;
  double minAisleWidthM = 0;
  double walkingDistanceM = 0;     // entered distance to destination
  double maxWalkingDistanceM = 0;
  double markingPaintLitresPerBay = 0;
  double wheelStopMassKgPerBay = 0;
  double signageMassKg = 0;        // both masses or unknown (per block)
  std::string notes;
  [[nodiscard]] bool finite() const;
};

int parkingBayCount(const ParkingBlock& p);
double parkingBlockLengthM(const ParkingBlock& p);  // baysPerRow x bayWidth
double parkingBlockDepthM(const ParkingBlock& p);   // rows + aisles between
double parkingFootprintM2(const ParkingBlock& p);
double parkingBayAreaM2(const ParkingBlock& p);     // one bay only
double parkingAreaPerBayM2(const ParkingBlock& p);  // incl. aisle share
double parkingMarkingLengthM(const ParkingBlock& p);  // model: 2L+W per bay
std::optional<int> parkingAccessibleRequired(const ParkingBlock& p);
std::optional<int> parkingAccessibleShortfall(const ParkingBlock& p);
std::optional<int> parkingRequiredBays(const ParkingBlock& p);
std::optional<int> parkingBayShortfall(const ParkingBlock& p);
std::optional<double> parkingUtilisation(const ParkingBlock& p);
std::optional<double> parkingCapacityPersons(const ParkingBlock& p);
std::optional<double> parkingPaintLitres(const ParkingBlock& p);
std::optional<double> parkingTotalMassKg(const ParkingBlock& p);  // per block

enum class ParkingCapacityStatus { Unknown, MeetsEnteredDemand, BelowEnteredDemand };
const char* toString(ParkingCapacityStatus s);
ParkingCapacityStatus parkingCapacityStatus(const ParkingBlock& p);
enum class ParkingAccessibleStatus { Unknown, MeetsEnteredFraction, BelowEnteredFraction, NotApplicable };
const char* toString(ParkingAccessibleStatus s);
ParkingAccessibleStatus parkingAccessibleStatus(const ParkingBlock& p);
enum class ParkingBayWidthStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(ParkingBayWidthStatus s);
ParkingBayWidthStatus parkingBayWidthStatus(const ParkingBlock& p);
enum class ParkingAisleStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum, NotApplicable };
const char* toString(ParkingAisleStatus s);
ParkingAisleStatus parkingAisleStatus(const ParkingBlock& p);
enum class ParkingWalkingStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(ParkingWalkingStatus s);
ParkingWalkingStatus parkingWalkingStatus(const ParkingBlock& p);
std::string explainParking(const ParkingBlock& p);

struct ParkingDiagnostic { std::string code, level, block, message; };
std::vector<ParkingDiagnostic> validateParking(const std::vector<ParkingBlock>& items);

class ParkingBook {
 public:
  bool add(ParkingBlock p);
  bool remove(const std::string& name);
  const ParkingBlock* find(const std::string& name) const;
  std::vector<const ParkingBlock*> search(const std::string& text) const;
  std::vector<const ParkingBlock*> byKind(ParkingKind k) const;
  int totalQuantity() const;
  int totalBays() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;   // all-or-nothing
  std::optional<double> totalPaintLitres() const;  // all-or-nothing
  int unknownMassCount() const;
  int belowDemandCount() const;
  std::optional<std::string> largestBlockName() const;  // footprint
  const std::vector<ParkingBlock>& blocks() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<ParkingBlock> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage16
