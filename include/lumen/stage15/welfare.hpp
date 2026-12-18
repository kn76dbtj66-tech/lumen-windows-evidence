#pragma once
// LUMEN stage15 — welfare provision planning (depth 15).
// Toilet/urinal/shower blocks, accessible units, water points and
// first-aid points: footprint from entered unit size/rows, units
// required for an entered attendance at an entered persons-per-unit
// ratio, demand vs entered service capacity, water use / tank autonomy /
// refills and waste from entered figures, servicing count.
// *** PLANNING MODEL ONLY: no sanitary, health, accessibility or
// licensing ratio is embedded; every ratio/rate is entered and an
// unentered figure is Unknown, never "sufficient" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage15 {
using modules::Vec3;

inline constexpr const char* kWelfareDisclaimer =
    "PLANNING ONLY - welfare figures use entered ratios/rates, not a "
    "sanitary, health, accessibility or licensing assessment";

enum class WelfareKind { ToiletBlock, AccessibleToilet, UrinalBlock, WaterPoint, ShowerBlock, FirstAidPoint };
const char* toString(WelfareKind k);
const char* welfareKindNameIt(WelfareKind k);
std::optional<WelfareKind> welfareKindFromString(const std::string& s);
std::optional<WelfareKind> suggestWelfareKind(const std::string& label);

struct WelfareUnit {
  std::uint64_t id = 0;
  std::string name;
  WelfareKind kind = WelfareKind::ToiletBlock;
  Vec3 base{-14, 0, 24};          // plan centre of footprint
  int unitCount = 10;
  double unitWidthM = 1.2;
  double unitDepthM = 1.2;
  double unitGapM = 0.1;
  int rows = 1;
  double accessDepthM = 2;        // entered clear depth in front
  int quantity = 1;               // identical blocks
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double attendance = 0;
  double personsPerUnit = 0;      // entered planning ratio
  double usesPerPersonPerHour = 0;
  double serviceMinutesPerUse = 0;
  double durationHours = 0;
  double litresPerUse = 0;
  double tankCapacityLitres = 0;
  double wasteFraction = 0;       // entered 0..1 of water becoming waste
  double serviceIntervalHours = 0;
  double unitMassKg = 0;
  double consumablesMassKg = 0;   // per block; both masses or unknown
  double maxUtilisationPercent = 0;
  double minAccessDepthM = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

int unitsPerRow(const WelfareUnit& w);        // ceil(unitCount/rows)
double footprintWidthM(const WelfareUnit& w);
double footprintDepthM(const WelfareUnit& w); // rows + access depth
double footprintAreaM2(const WelfareUnit& w);
double frontageM(const WelfareUnit& w);       // == footprint width
std::optional<int> requiredUnits(const WelfareUnit& w);
std::optional<int> unitShortfall(const WelfareUnit& w);
std::optional<double> demandPerHour(const WelfareUnit& w);   // uses/h
std::optional<double> capacityPerHour(const WelfareUnit& w); // uses/h
std::optional<double> utilisationPercent(const WelfareUnit& w);
// Simple M/M/1-style mean queue per unit from utilisation; nullopt when
// utilisation is unknown or >=100% (queue unbounded in this model).
std::optional<double> meanQueuePerUnit(const WelfareUnit& w);
std::optional<double> waterLitresPerHour(const WelfareUnit& w);
std::optional<double> totalWaterLitres(const WelfareUnit& w);
std::optional<double> totalWasteLitres(const WelfareUnit& w);
std::optional<double> tankAutonomyHours(const WelfareUnit& w);
std::optional<int> refillsNeeded(const WelfareUnit& w);  // beyond first fill
std::optional<int> servicesNeeded(const WelfareUnit& w);
std::optional<double> welfareTotalMassKg(const WelfareUnit& w);  // per block

enum class WelfareRatioStatus { Unknown, MeetsEnteredRatio, BelowEnteredRatio };
const char* toString(WelfareRatioStatus s);
WelfareRatioStatus welfareRatioStatus(const WelfareUnit& w);
enum class WelfareUtilisationStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(WelfareUtilisationStatus s);
WelfareUtilisationStatus welfareUtilisationStatus(const WelfareUnit& w);
enum class WelfareAccessStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(WelfareAccessStatus s);
WelfareAccessStatus welfareAccessStatus(const WelfareUnit& w);
std::string explainWelfare(const WelfareUnit& w);

struct WelfareDiagnostic { std::string code, level, unit, message; };
std::vector<WelfareDiagnostic> validateWelfare(const std::vector<WelfareUnit>& units);

class WelfareBook {
 public:
  bool add(WelfareUnit w);
  bool remove(const std::string& name);
  const WelfareUnit* find(const std::string& name) const;
  std::vector<const WelfareUnit*> search(const std::string& text) const;
  std::vector<const WelfareUnit*> byKind(WelfareKind k) const;
  int totalQuantity() const;
  int totalUnits() const;
  double totalFootprintAreaM2() const;
  std::optional<double> totalMassKg() const;
  std::optional<double> totalWaterLitresAll() const;  // all-or-nothing
  int unknownMassCount() const;
  int belowRatioCount() const;
  std::optional<std::string> mostUtilisedName() const;
  const std::vector<WelfareUnit>& units() const { return units_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<WelfareUnit> units_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage15
