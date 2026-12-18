#pragma once
// LUMEN stage21 — crew / artist catering planning (depth 21).
// Crew/artist dining halls, kitchen serveries, coffee and packed-meal
// points and night catering from entered seats, serving points, expected
// meals, seat dwell, servery seconds per meal and operating window.
// (Food/beverage vendor stalls for the public are stage17; welfare
// water/toilets stage15; backstage dressing rooms stage8.)
// *** PLANNING MODEL ONLY: no food-safety, hygiene, allergen, fire or
// licensing standard is embedded; seat capacity is seats x entered
// window/dwell turnovers and servery capacity is serving points x
// entered window / entered seconds-per-meal (uniform-arrival arithmetic,
// stated as such), not a demand or queueing prediction. Unentered =
// Unknown. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage21 {
using modules::Vec3;

inline constexpr const char* kCateringDisclaimer =
    "PLANNING ONLY - catering figures use entered seats/meals/limits, not a food-safety, hygiene or licensing assessment";

enum class CateringKind { CrewDining, ArtistDining, KitchenServery, CoffeePoint, PackedMealPoint, NightCatering };
const char* toString(CateringKind k);
const char* cateringKindNameIt(CateringKind k);
std::optional<CateringKind> cateringKindFromString(const std::string& s);
std::optional<CateringKind> suggestCateringKind(const std::string& label);

struct CateringUnit {
  std::uint64_t id = 0;
  std::string name;
  CateringKind kind = CateringKind::CrewDining;
  Vec3 base{-35, 0, 40};             // plan centre
  double widthM = 20;
  double depthM = 10;
  int seats = 80;  // entered seats
  int servingPoints = 4;  // entered servery points
  int quantity = 1;  // identical units
  int expectedMeals = 0;  // entered meals over the window
  int peakDinersEntered = 0;  // entered simultaneous peak diners
  double dwellMinutes = 0;  // entered mean seat occupancy per meal
  double operatingHours = 0;  // entered operating window
  double secondsPerMeal = 0;  // entered servery seconds per meal
  double maxSeatUtilisation = 0;  // entered seat ceiling, e.g. 0.85
  double maxServeryUtilisation = 0;  // entered servery ceiling
  double minAreaPerSeatM2 = 0;
  double powerKw = 0;  // entered draw while operating
  double unitMassKg = 0;  // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double cateringFootprintM2(const CateringUnit& u);
double cateringPerimeterM(const CateringUnit& u);
std::optional<double> cateringAreaPerSeatM2(const CateringUnit& u);
// Seat turnovers in the entered window (window minutes / dwell).
std::optional<double> cateringSeatTurnovers(const CateringUnit& u);
std::optional<double> cateringSeatCapacityMeals(const CateringUnit& u);
std::optional<double> cateringSeatUtilisation(const CateringUnit& u);
std::optional<double> cateringMealShortfall(const CateringUnit& u);  // >= 0
// Seats the entered meals need at entered dwell/window (exact = no extra).
std::optional<int> cateringSeatsRequired(const CateringUnit& u);
std::optional<int> cateringSeatShortfall(const CateringUnit& u);  // >= 0
// Mean simultaneously occupied seats (meals x dwell / window minutes).
std::optional<double> cateringMeanOccupiedSeats(const CateringUnit& u);
std::optional<double> cateringPeakSeatUtilisation(const CateringUnit& u);
// Meals the entered serving points pass in the window at entered rate.
std::optional<double> cateringServeryCapacityMeals(const CateringUnit& u);
std::optional<double> cateringServeryUtilisation(const CateringUnit& u);
std::optional<int> cateringServingPointsRequired(const CateringUnit& u);
std::optional<int> cateringServingPointShortfall(const CateringUnit& u);
std::optional<double> cateringEnergyKwh(const CateringUnit& u);  // power x window
std::optional<double> cateringTotalMassKg(const CateringUnit& u);  // per unit

enum class CateringSeatStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(CateringSeatStatus s);
CateringSeatStatus cateringSeatStatus(const CateringUnit& u);
enum class CateringServeryStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(CateringServeryStatus s);
CateringServeryStatus cateringServeryStatus(const CateringUnit& u);
enum class CateringAreaStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(CateringAreaStatus s);
CateringAreaStatus cateringAreaStatus(const CateringUnit& u);
std::string explainCatering(const CateringUnit& u);

struct CateringDiagnostic { std::string code, level, unit, message; };
std::vector<CateringDiagnostic> validateCatering(const std::vector<CateringUnit>& items);

class CateringBook {
 public:
  bool add(CateringUnit u);
  bool remove(const std::string& name);
  const CateringUnit* find(const std::string& name) const;
  std::vector<const CateringUnit*> search(const std::string& text) const;
  std::vector<const CateringUnit*> byKind(CateringKind k) const;
  int totalQuantity() const;
  int totalSeats() const;
  int totalServingPoints() const;
  int totalExpectedMeals() const;
  std::optional<double> totalMassKg() const;  // all-or-nothing
  std::optional<double> totalSeatCapacityMeals() const;  // all-or-nothing
  std::optional<double> totalEnergyKwh() const;  // all-or-nothing
  double totalFootprintM2() const;
  int unknownMassCount() const;
  int overUtilisedCount() const;  // over entered ceiling / below window
  std::optional<std::string> largestUnitName() const;  // by seats
  const std::vector<CateringUnit>& units() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<CateringUnit> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage21
