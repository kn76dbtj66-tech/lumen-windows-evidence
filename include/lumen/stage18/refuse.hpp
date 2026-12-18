#pragma once
// LUMEN stage18 — solid-waste / recycling planning (depth 18).
// Bin stations, recycling points, skips, compactors, bottle-return and
// litter-collection points: entered container capacity vs entered
// generation, fill time, collections and mass. (Wastewater is stage15.)
// *** PLANNING MODEL ONLY: no waste, recycling, hygiene or licensing
// standard is embedded; every figure/limit is entered and an unentered
// figure is Unknown, never "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage18 {
using modules::Vec3;

inline constexpr const char* kRefuseDisclaimer =
    "PLANNING ONLY - refuse figures use entered containers/generation/"
    "limits, not a waste, hygiene or licensing assessment";

enum class RefuseKind { BinStation, RecyclingPoint, Skip, Compactor,
                        BottleReturn, LitterPoint };
const char* toString(RefuseKind k);
const char* refuseKindNameIt(RefuseKind k);
std::optional<RefuseKind> refuseKindFromString(const std::string& s);
std::optional<RefuseKind> suggestRefuseKind(const std::string& label);

struct RefusePoint {
  std::uint64_t id = 0;
  std::string name;
  RefuseKind kind = RefuseKind::BinStation;
  Vec3 base{-10, 0, 25};            // plan centre
  double widthM = 3;
  double depthM = 1.5;
  int containerCount = 6;
  double containerVolumeL = 240;    // entered nominal volume each
  double usableFraction = 0.85;     // entered fill-before-service fraction
  int quantity = 1;                 // identical points
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double litresPerPersonPerDay = 0; // entered generation rate
  int personsServed = 0;            // entered population feeding this point
  double eventDays = 0;             // entered duration
  double emptyingIntervalHours = 0; // entered service cadence
  double densityKgPerL = 0;         // entered bulk density
  double maxFillFraction = 0;       // entered ceiling at service, e.g. 0.9
  double minLitresPerPerson = 0;    // entered capacity-per-person floor
  double unitMassKg = 0;            // both masses or unknown (empty kit)
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double refuseFootprintM2(const RefusePoint& r);
double refusePerimeterM(const RefusePoint& r);
double refuseNominalCapacityL(const RefusePoint& r);   // count x volume
double refuseUsableCapacityL(const RefusePoint& r);    // x usable fraction
std::optional<double> refuseLitresPerPerson(const RefusePoint& r);
std::optional<double> refuseDailyGenerationL(const RefusePoint& r);
std::optional<double> refuseTotalGenerationL(const RefusePoint& r);  // x days
// Hours for entered generation to fill usable capacity.
std::optional<double> refuseFillTimeHours(const RefusePoint& r);
// Fill fraction reached after one entered emptying interval.
std::optional<double> refuseFillAtService(const RefusePoint& r);
// Services (emptyings) the entered total generation needs, ceil; a total
// exactly equal to one capacity needs 1, not 2.
std::optional<int> refuseCollectionsRequired(const RefusePoint& r);
// Containers the entered total generation needs at usable volume, ceil.
std::optional<int> refuseContainersRequired(const RefusePoint& r);
std::optional<int> refuseContainerShortfall(const RefusePoint& r);  // >= 0
// Mass of a full usable load; needs entered density.
std::optional<double> refuseFullLoadMassKg(const RefusePoint& r);
std::optional<double> refuseTotalMassKg(const RefusePoint& r);  // empty kit

enum class RefuseFillStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(RefuseFillStatus s);
RefuseFillStatus refuseFillStatus(const RefusePoint& r);
enum class RefuseCapacityStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(RefuseCapacityStatus s);
RefuseCapacityStatus refuseCapacityStatus(const RefusePoint& r);
std::string explainRefuse(const RefusePoint& r);

struct RefuseDiagnostic { std::string code, level, point, message; };
std::vector<RefuseDiagnostic> validateRefuse(const std::vector<RefusePoint>& items);

class RefuseBook {
 public:
  bool add(RefusePoint r);
  bool remove(const std::string& name);
  const RefusePoint* find(const std::string& name) const;
  std::vector<const RefusePoint*> search(const std::string& text) const;
  std::vector<const RefusePoint*> byKind(RefuseKind k) const;
  int totalQuantity() const;
  int totalContainers() const;
  double totalUsableCapacityL() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;           // all-or-nothing
  std::optional<double> totalGenerationL() const;      // all-or-nothing
  int unknownMassCount() const;
  int overFillCount() const;                           // over entered ceiling
  std::optional<std::string> largestPointName() const; // usable capacity
  const std::vector<RefusePoint>& points() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<RefusePoint> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage18
