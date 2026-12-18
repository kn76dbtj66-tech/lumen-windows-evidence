#pragma once
// LUMEN stage17 — site power planning (depth 17).
// Generators, mains feeds, battery units, distro boards and feeder runs:
// entered rating / power factor / derate arithmetic, fuel runtime from
// entered figures, feeder voltage-drop model from entered resistance.
// *** PLANNING MODEL ONLY: nothing is energised, no electrical standard,
// protection or earthing assessment is embedded; every figure is entered
// and an unentered figure is Unknown, never "safe" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage17 {
using modules::Vec3;

inline constexpr const char* kSitePowerDisclaimer =
    "PLANNING ONLY - site power figures use entered ratings/limits, not "
    "an electrical safety, protection or earthing assessment; nothing "
    "is energised";

enum class PowerKind { Generator, MainsFeed, BatteryUnit, DistroBoard, FeederRun };
const char* toString(PowerKind k);
const char* powerKindNameIt(PowerKind k);
std::optional<PowerKind> powerKindFromString(const std::string& s);
std::optional<PowerKind> suggestPowerKind(const std::string& label);

struct PowerUnit {
  std::uint64_t id = 0;
  std::string name;
  PowerKind kind = PowerKind::Generator;
  Vec3 base{16, 0, -14};           // plan centre (backstage side)
  double widthM = 3;
  double depthM = 1.5;
  double ratedKva = 100;
  double feederLengthM = 50;       // one-way run to the load
  int quantity = 1;                // identical units
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double powerFactor = 0;          // entered, (0,1]
  double derateFraction = 0;       // entered, [0,1); 0 = unset (see below)
  bool derateEntered = false;      // distinguishes entered 0 from unset
  double loadKw = 0;               // entered connected load per unit
  double fuelLitres = 0;
  double fuelLitresPerHour = 0;
  double requiredRuntimeHours = 0;
  double voltageV = 0;             // entered nominal voltage (model)
  double feederResistanceOhmPerM = 0;  // entered per-conductor figure
  double maxVoltageDropFraction = 0;   // entered limit, e.g. 0.05
  double unitMassKg = 0;
  double maxMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double powerFootprintM2(const PowerUnit& u);
std::optional<double> powerUsableKva(const PowerUnit& u);   // derate entered
std::optional<double> powerCapacityKw(const PowerUnit& u);  // usable x pf
std::optional<double> powerLoadUtilisation(const PowerUnit& u);  // load/capacity
std::optional<double> powerHeadroomKw(const PowerUnit& u);       // capacity-load
std::optional<double> powerRuntimeHours(const PowerUnit& u);     // fuel / rate
std::optional<double> powerFuelNeededLitres(const PowerUnit& u); // rate x required
std::optional<double> powerFuelShortfallLitres(const PowerUnit& u);
std::optional<double> powerCurrentA(const PowerUnit& u);  // P/(V x pf) model
std::optional<double> powerVoltageDropV(const PowerUnit& u);  // 2 x L x R x I
std::optional<double> powerVoltageDropFraction(const PowerUnit& u);

enum class PowerLoadStatus { Unknown, WithinEnteredCapacity, OverEnteredCapacity };
const char* toString(PowerLoadStatus s);
PowerLoadStatus powerLoadStatus(const PowerUnit& u);
enum class PowerRuntimeStatus { Unknown, MeetsEnteredRequirement, BelowEnteredRequirement,
                                NotApplicable };
const char* toString(PowerRuntimeStatus s);
PowerRuntimeStatus powerRuntimeStatus(const PowerUnit& u);
enum class PowerDropStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(PowerDropStatus s);
PowerDropStatus powerDropStatus(const PowerUnit& u);
enum class PowerMassStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(PowerMassStatus s);
PowerMassStatus powerMassStatus(const PowerUnit& u);
std::string explainPowerUnit(const PowerUnit& u);

struct PowerDiagnostic { std::string code, level, unit, message; };
std::vector<PowerDiagnostic> validateSitePower(const std::vector<PowerUnit>& items);

class PowerBook {
 public:
  bool add(PowerUnit u);
  bool remove(const std::string& name);
  const PowerUnit* find(const std::string& name) const;
  std::vector<const PowerUnit*> search(const std::string& text) const;
  std::vector<const PowerUnit*> byKind(PowerKind k) const;
  int totalQuantity() const;
  double totalRatedKva() const;                 // incl. quantity
  double totalFootprintM2() const;
  std::optional<double> totalLoadKw() const;    // all-or-nothing, incl. qty
  std::optional<double> totalMassKg() const;    // all-or-nothing, incl. qty
  int unknownLoadCount() const;
  int unknownMassCount() const;
  int overLoadCount() const;                    // over entered capacity
  std::optional<std::string> largestUnitName() const;  // rated kVA
  const std::vector<PowerUnit>& units() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<PowerUnit> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage17
