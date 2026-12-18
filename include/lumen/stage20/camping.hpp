#pragma once
// LUMEN stage20 — campsite / pitch-area planning (depth 20).
// Tent, campervan, glamping, crew, accessible and family pitch areas
// from entered pitches, persons per pitch, expected campers, nights,
// hookups and water/power figures. (Vehicle parking bays are stage16;
// production-compound cabins stage19; toilets/showers stage15.)
// *** PLANNING MODEL ONLY: no campsite, fire-spacing, sanitation,
// accessibility or licensing standard is embedded; every figure/limit
// is entered and an unentered figure is Unknown, never "sufficient".
// Water/energy are entered-rate x entered-duration arithmetic only. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage20 {
using modules::Vec3;

inline constexpr const char* kCampingDisclaimer =
    "PLANNING ONLY - camping figures use entered pitches/campers/limits, "
    "not a campsite, fire-spacing or licensing assessment";

enum class CampingKind { TentPitch, CampervanPitch, GlampingUnit,
                         CrewCamping, AccessiblePitch, FamilyPitch };
const char* toString(CampingKind k);
const char* campingKindNameIt(CampingKind k);
std::optional<CampingKind> campingKindFromString(const std::string& s);
std::optional<CampingKind> suggestCampingKind(const std::string& label);

struct CampingZone {
  std::uint64_t id = 0;
  std::string name;
  CampingKind kind = CampingKind::TentPitch;
  Vec3 base{-30, 0, 60};            // plan centre
  double widthM = 80;
  double depthM = 50;
  int pitches = 40;                 // entered pitches in the zone
  int personsPerPitch = 4;          // entered places per pitch
  int quantity = 1;                 // identical zones
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  int expectedCampers = 0;          // entered campers expected in zone
  double nights = 0;                // entered stay length
  int hookupsEntered = 0;           // entered power hookups provided
  double hookupsPerPitch = 0;       // entered hookups wanted per pitch
  double waterLitresPerCamperNight = 0;
  double tankLitres = 0;            // entered tank size, if tank-fed
  double powerKw = 0;               // entered electrical load
  double hoursPerNight = 0;         // entered powered hours per night
  double maxUtilisation = 0;        // entered ceiling, e.g. 0.9
  double minAreaPerPitchM2 = 0;
  double maxDistanceM = 0;
  double distanceToArenaM = 0;      // 0 = unset; distanceEntered for true 0
  bool distanceEntered = false;
  double infrastructureMassKg = 0;  // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double campingFootprintM2(const CampingZone& z);
double campingPerimeterM(const CampingZone& z);
std::optional<double> campingAreaPerPitchM2(const CampingZone& z);
std::optional<int> campingCapacityPersons(const CampingZone& z);
// Expected campers as a fraction of entered pitch capacity; nullopt
// when demand or capacity is unentered (never assumed).
std::optional<double> campingUtilisation(const CampingZone& z);
std::optional<int> campingCamperShortfall(const CampingZone& z);  // >= 0
// Pitches the entered campers need at entered persons-per-pitch
// (exact multiples need no extra pitch).
std::optional<int> campingPitchesRequired(const CampingZone& z);
std::optional<int> campingPitchShortfall(const CampingZone& z);   // >= 0
std::optional<double> campingAreaPerCamperM2(const CampingZone& z);
std::optional<double> campingCamperNights(const CampingZone& z);
std::optional<double> campingWaterLitres(const CampingZone& z);   // rate x nights
// Whole tankfuls the entered water figure needs (exact multiples fit).
std::optional<int> campingTankfulsRequired(const CampingZone& z);
std::optional<double> campingEnergyKwh(const CampingZone& z);     // kW x h x nights
// Hookups wanted: ceil(pitches x entered hookups-per-pitch).
std::optional<int> campingHookupsRequired(const CampingZone& z);
std::optional<int> campingHookupShortfall(const CampingZone& z);  // >= 0
std::optional<double> campingTotalMassKg(const CampingZone& z);   // per zone

enum class CampingUtilisationStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(CampingUtilisationStatus s);
CampingUtilisationStatus campingUtilisationStatus(const CampingZone& z);
enum class CampingAreaStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(CampingAreaStatus s);
CampingAreaStatus campingAreaStatus(const CampingZone& z);
enum class CampingHookupStatus { Unknown, MeetsEnteredNeed, BelowEnteredNeed };
const char* toString(CampingHookupStatus s);
CampingHookupStatus campingHookupStatus(const CampingZone& z);
enum class CampingDistanceStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(CampingDistanceStatus s);
CampingDistanceStatus campingDistanceStatus(const CampingZone& z);
std::string explainCamping(const CampingZone& z);

struct CampingDiagnostic { std::string code, level, zone, message; };
std::vector<CampingDiagnostic> validateCamping(const std::vector<CampingZone>& items);

class CampingBook {
 public:
  bool add(CampingZone z);
  bool remove(const std::string& name);
  const CampingZone* find(const std::string& name) const;
  std::vector<const CampingZone*> search(const std::string& text) const;
  std::vector<const CampingZone*> byKind(CampingKind k) const;
  int totalQuantity() const;
  int totalPitches() const;
  int totalExpectedCampers() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;        // all-or-nothing
  std::optional<double> totalCamperNights() const;  // all-or-nothing
  std::optional<double> totalWaterLitres() const;   // all-or-nothing
  int unknownMassCount() const;
  int overUtilisedCount() const;                    // over entered ceiling
  std::optional<std::string> largestZoneName() const;  // by pitches
  const std::vector<CampingZone>& zones() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<CampingZone> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage20
