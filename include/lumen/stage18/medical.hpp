#pragma once
// LUMEN stage18 — medical / first-aid post planning (depth 18).
// First-aid posts, treatment tents, triage points, ambulance bays,
// quiet rooms and welfare-medical points: treatment-bay throughput,
// entered demand utilisation, staffing ratios, entered limits.
// *** PLANNING MODEL ONLY: no medical, staffing-ratio, response-time or
// licensing standard is embedded; every figure/limit is entered and an
// unentered figure is Unknown, never "safe" or "adequate". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage18 {
using modules::Vec3;

inline constexpr const char* kMedicalDisclaimer =
    "PLANNING ONLY - medical figures use entered geometry/demand/limits, "
    "not a medical, staffing or licensing assessment";

enum class MedicalKind { FirstAidPost, TreatmentTent, TriagePoint,
                         AmbulanceBay, QuietRoom, WelfareMedicalPoint };
const char* toString(MedicalKind k);
const char* medicalKindNameIt(MedicalKind k);
std::optional<MedicalKind> medicalKindFromString(const std::string& s);
std::optional<MedicalKind> suggestMedicalKind(const std::string& label);

struct MedicalPost {
  std::uint64_t id = 0;
  std::string name;
  MedicalKind kind = MedicalKind::FirstAidPost;
  Vec3 base{0, 0, 25};              // plan centre
  double widthM = 6;
  double depthM = 4;
  int treatmentBays = 4;            // simultaneous treatment places
  int waitingSeats = 8;
  int staffCount = 6;               // entered rostered staff on shift
  double minutesPerCase = 20;       // entered mean treatment time
  int quantity = 1;                 // identical posts
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double openHours = 0;             // entered operating window
  double expectedCases = 0;         // entered expected presentations
  int catchmentPersons = 0;         // entered population served
  double distanceToStageM = 0;      // entered walk distance (0 = unset;
                                    // use distanceEntered for a true 0)
  bool distanceEntered = false;
  double maxUtilisation = 0;        // entered ceiling, e.g. 0.85
  double minAreaPerBayM2 = 0;
  double minStaffPerBay = 0;
  double maxDistanceM = 0;
  double unitMassKg = 0;            // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double medicalFootprintM2(const MedicalPost& m);
double medicalPerimeterM(const MedicalPost& m);
std::optional<double> medicalAreaPerBayM2(const MedicalPost& m);  // no bays
std::optional<double> medicalStaffPerBay(const MedicalPost& m);
std::optional<double> medicalThroughputPerHour(const MedicalPost& m);
std::optional<double> medicalCapacityCases(const MedicalPost& m);  // openHours
// Expected cases as a fraction of entered-window capacity; nullopt when
// demand or window is unentered (never assumed).
std::optional<double> medicalUtilisation(const MedicalPost& m);
std::optional<double> medicalCaseShortfall(const MedicalPost& m);  // >= 0
// Entered expected cases per 1000 catchment persons; nullopt if either unset.
std::optional<double> medicalCasesPer1000(const MedicalPost& m);
// Bays that the entered demand/window would need at the entered pace.
std::optional<int> medicalBaysRequired(const MedicalPost& m);
std::optional<double> medicalTotalMassKg(const MedicalPost& m);  // per post

enum class MedicalUtilisationStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(MedicalUtilisationStatus s);
MedicalUtilisationStatus medicalUtilisationStatus(const MedicalPost& m);
enum class MedicalAreaStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(MedicalAreaStatus s);
MedicalAreaStatus medicalAreaStatus(const MedicalPost& m);
enum class MedicalStaffStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(MedicalStaffStatus s);
MedicalStaffStatus medicalStaffStatus(const MedicalPost& m);
enum class MedicalDistanceStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(MedicalDistanceStatus s);
MedicalDistanceStatus medicalDistanceStatus(const MedicalPost& m);
std::string explainMedical(const MedicalPost& m);

struct MedicalDiagnostic { std::string code, level, post, message; };
std::vector<MedicalDiagnostic> validateMedical(const std::vector<MedicalPost>& items);

class MedicalBook {
 public:
  bool add(MedicalPost m);
  bool remove(const std::string& name);
  const MedicalPost* find(const std::string& name) const;
  std::vector<const MedicalPost*> search(const std::string& text) const;
  std::vector<const MedicalPost*> byKind(MedicalKind k) const;
  int totalQuantity() const;
  int totalBays() const;
  int totalStaff() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;       // all-or-nothing
  std::optional<double> totalCapacityCases() const;  // all-or-nothing
  int unknownMassCount() const;
  int overUtilisedCount() const;                   // over entered ceiling
  std::optional<std::string> largestPostName() const;  // by bays
  const std::vector<MedicalPost>& posts() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<MedicalPost> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage18
