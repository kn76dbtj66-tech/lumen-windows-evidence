#pragma once
// LUMEN stage20 — locker / cloakroom / charging-store planning (depth 20).
// Locker banks, cloakrooms, phone-charging lockers, valuables,
// instrument and bag stores from entered compartments, expected items,
// dwell and operating window. (Storage containers are stage19 compound;
// prop/costume stores stage8; vendor stalls stage17.)
// *** PLANNING MODEL ONLY: no security, fire, electrical or licensing
// standard is embedded; window capacity is compartments x entered
// window/dwell turnovers and mean occupancy is expected-items x dwell
// / window (uniform-arrival arithmetic, stated as such), not a demand
// prediction. Charging energy assumes every compartment draws the
// entered watts for the whole entered window. Unentered = Unknown. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage20 {
using modules::Vec3;

inline constexpr const char* kLockersDisclaimer =
    "PLANNING ONLY - locker figures use entered compartments/dwell/limits, "
    "not a security, electrical or licensing assessment";

enum class LockerKind { LockerBank, Cloakroom, ChargingLockers,
                        ValuablesStore, InstrumentStore, BagStore };
const char* toString(LockerKind k);
const char* lockerKindNameIt(LockerKind k);
std::optional<LockerKind> lockerKindFromString(const std::string& s);
std::optional<LockerKind> suggestLockerKind(const std::string& label);

struct LockerUnit {
  std::uint64_t id = 0;
  std::string name;
  LockerKind kind = LockerKind::LockerBank;
  Vec3 base{30, 0, 55};             // plan centre
  double widthM = 10;
  double depthM = 2;
  int compartments = 100;           // entered compartments/hooks
  int quantity = 1;                 // identical units
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  int expectedItems = 0;            // entered items over the window
  int peakItemsEntered = 0;         // entered simultaneous peak items
  double dwellHours = 0;            // entered mean storage time per item
  double operatingHours = 0;        // entered operating window
  double wattsPerCompartment = 0;   // entered charging draw, if any
  double maxUtilisation = 0;        // entered window ceiling, e.g. 0.85
  double maxPeakUtilisation = 0;    // entered peak ceiling, e.g. 0.95
  double minAreaPerCompartmentM2 = 0;
  double unitMassKg = 0;            // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double lockerFootprintM2(const LockerUnit& u);
double lockerPerimeterM(const LockerUnit& u);
std::optional<double> lockerAreaPerCompartmentM2(const LockerUnit& u);
// Turnovers per compartment in the entered window (window / dwell).
std::optional<double> lockerTurnovers(const LockerUnit& u);
// Items the entered compartments turn over in the entered window.
std::optional<double> lockerCapacityItems(const LockerUnit& u);
// Expected items as a fraction of entered-window capacity; nullopt
// when demand, dwell or window is unentered (never assumed).
std::optional<double> lockerUtilisation(const LockerUnit& u);
std::optional<double> lockerItemShortfall(const LockerUnit& u);  // >= 0
// Compartments the entered items need at entered dwell/window
// (exact multiples need no extra compartment).
std::optional<int> lockerCompartmentsRequired(const LockerUnit& u);
std::optional<int> lockerCompartmentShortfall(const LockerUnit& u);  // >= 0
// Mean simultaneously occupied compartments (items x dwell / window).
std::optional<double> lockerMeanOccupied(const LockerUnit& u);
// Entered simultaneous peak as a fraction of entered compartments.
std::optional<double> lockerPeakUtilisation(const LockerUnit& u);
std::optional<double> lockerPowerKw(const LockerUnit& u);
std::optional<double> lockerEnergyKwh(const LockerUnit& u);  // power x window
std::optional<double> lockerTotalMassKg(const LockerUnit& u);  // per unit

enum class LockerUtilisationStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(LockerUtilisationStatus s);
LockerUtilisationStatus lockerUtilisationStatus(const LockerUnit& u);
enum class LockerPeakStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(LockerPeakStatus s);
LockerPeakStatus lockerPeakStatus(const LockerUnit& u);
enum class LockerAreaStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(LockerAreaStatus s);
LockerAreaStatus lockerAreaStatus(const LockerUnit& u);
std::string explainLockers(const LockerUnit& u);

struct LockerDiagnostic { std::string code, level, unit, message; };
std::vector<LockerDiagnostic> validateLockers(const std::vector<LockerUnit>& items);

class LockerBook {
 public:
  bool add(LockerUnit u);
  bool remove(const std::string& name);
  const LockerUnit* find(const std::string& name) const;
  std::vector<const LockerUnit*> search(const std::string& text) const;
  std::vector<const LockerUnit*> byKind(LockerKind k) const;
  int totalQuantity() const;
  int totalCompartments() const;
  int totalExpectedItems() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;         // all-or-nothing
  std::optional<double> totalCapacityItems() const;  // all-or-nothing
  std::optional<double> totalEnergyKwh() const;      // all-or-nothing
  int unknownMassCount() const;
  int overUtilisedCount() const;                     // over entered ceiling
  std::optional<std::string> largestUnitName() const;  // by compartments
  const std::vector<LockerUnit>& units() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<LockerUnit> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage20
