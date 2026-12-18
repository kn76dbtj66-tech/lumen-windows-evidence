#pragma once
// LUMEN stage21 — hospitality lounge planning (depth 21).
// VIP, guest, sponsor, artist and family lounges and viewing suites
// from entered seats/tables, expected and peak guests, dwell, operating
// window and entered staffing ratio. (Tiered stands/viewing platforms
// stage17; dressing rooms stage8; credential desks stage20; medical
// quiet rooms stage18.)
// *** PLANNING MODEL ONLY: no occupancy, fire, egress, accessibility or
// licensing standard is embedded; guest capacity is seats x entered
// window/dwell turnovers and staff required is entered peak guests /
// entered guests-per-staff (uniform-arrival arithmetic, stated as
// such), not a demand prediction. Unentered = Unknown. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage21 {
using modules::Vec3;

inline constexpr const char* kHospitalityDisclaimer =
    "PLANNING ONLY - hospitality figures use entered seats/guests/limits, not an occupancy, fire or licensing assessment";

enum class HospitalityKind { VipLounge, GuestLounge, SponsorLounge, ArtistLounge, ViewingSuite, FamilyLounge };
const char* toString(HospitalityKind k);
const char* hospitalityKindNameIt(HospitalityKind k);
std::optional<HospitalityKind> hospitalityKindFromString(const std::string& s);
std::optional<HospitalityKind> suggestHospitalityKind(const std::string& label);

struct HospitalityUnit {
  std::uint64_t id = 0;
  std::string name;
  HospitalityKind kind = HospitalityKind::VipLounge;
  Vec3 base{0, 0, 70};             // plan centre
  double widthM = 18;
  double depthM = 12;
  int seats = 60;  // entered seats
  int tables = 15;  // entered tables
  int quantity = 1;  // identical units
  int expectedGuests = 0;  // entered guests over the window
  int peakGuestsEntered = 0;  // entered simultaneous peak guests
  double dwellHours = 0;  // entered mean stay per guest
  double operatingHours = 0;  // entered operating window
  int staffEntered = 0;  // entered staff on duty
  double guestsPerStaff = 0;  // entered staffing ratio denominator
  double maxUtilisation = 0;  // entered window ceiling, e.g. 0.85
  double maxPeakUtilisation = 0;  // entered peak ceiling
  double minAreaPerSeatM2 = 0;
  double powerKw = 0;  // entered draw while operating
  double unitMassKg = 0;  // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double hospitalityFootprintM2(const HospitalityUnit& u);
double hospitalityPerimeterM(const HospitalityUnit& u);
std::optional<double> hospitalityAreaPerSeatM2(const HospitalityUnit& u);
std::optional<double> hospitalityAreaPerTableM2(const HospitalityUnit& u);
std::optional<double> hospitalitySeatsPerTable(const HospitalityUnit& u);
// Seat turnovers in the entered window (window / dwell).
std::optional<double> hospitalityTurnovers(const HospitalityUnit& u);
std::optional<double> hospitalityCapacityGuests(const HospitalityUnit& u);
std::optional<double> hospitalityUtilisation(const HospitalityUnit& u);
std::optional<double> hospitalityGuestShortfall(const HospitalityUnit& u);  // >= 0
// Seats the entered guests need at entered dwell/window (exact = no extra).
std::optional<int> hospitalitySeatsRequired(const HospitalityUnit& u);
std::optional<int> hospitalitySeatShortfall(const HospitalityUnit& u);  // >= 0
// Mean simultaneously occupied seats (guests x dwell / window).
std::optional<double> hospitalityMeanOccupied(const HospitalityUnit& u);
std::optional<double> hospitalityPeakUtilisation(const HospitalityUnit& u);
// Staff the entered peak needs at the entered ratio (exact = no extra).
std::optional<int> hospitalityStaffRequired(const HospitalityUnit& u);
std::optional<int> hospitalityStaffShortfall(const HospitalityUnit& u);  // >= 0
// Entered peak guests per entered staff member.
std::optional<double> hospitalityGuestsPerStaffActual(const HospitalityUnit& u);
std::optional<double> hospitalityEnergyKwh(const HospitalityUnit& u);
std::optional<double> hospitalityTotalMassKg(const HospitalityUnit& u);  // per unit

enum class HospitalityUtilisationStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(HospitalityUtilisationStatus s);
HospitalityUtilisationStatus hospitalityUtilisationStatus(const HospitalityUnit& u);
enum class HospitalityPeakStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(HospitalityPeakStatus s);
HospitalityPeakStatus hospitalityPeakStatus(const HospitalityUnit& u);
enum class HospitalityAreaStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(HospitalityAreaStatus s);
HospitalityAreaStatus hospitalityAreaStatus(const HospitalityUnit& u);
enum class HospitalityStaffingStatus { Unknown, MeetsEnteredNeed, BelowEnteredNeed };
const char* toString(HospitalityStaffingStatus s);
HospitalityStaffingStatus hospitalityStaffingStatus(const HospitalityUnit& u);
std::string explainHospitality(const HospitalityUnit& u);

struct HospitalityDiagnostic { std::string code, level, unit, message; };
std::vector<HospitalityDiagnostic> validateHospitality(const std::vector<HospitalityUnit>& items);

class HospitalityBook {
 public:
  bool add(HospitalityUnit u);
  bool remove(const std::string& name);
  const HospitalityUnit* find(const std::string& name) const;
  std::vector<const HospitalityUnit*> search(const std::string& text) const;
  std::vector<const HospitalityUnit*> byKind(HospitalityKind k) const;
  int totalQuantity() const;
  int totalSeats() const;
  int totalTables() const;
  int totalExpectedGuests() const;
  std::optional<double> totalMassKg() const;  // all-or-nothing
  std::optional<double> totalCapacityGuests() const;  // all-or-nothing
  std::optional<double> totalEnergyKwh() const;  // all-or-nothing
  double totalFootprintM2() const;
  int unknownMassCount() const;
  int overUtilisedCount() const;  // over entered ceiling / below window
  std::optional<std::string> largestUnitName() const;  // by seats
  const std::vector<HospitalityUnit>& units() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<HospitalityUnit> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage21
