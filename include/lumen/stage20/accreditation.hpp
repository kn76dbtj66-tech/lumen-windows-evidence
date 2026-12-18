#pragma once
// LUMEN stage20 — accreditation / credential-desk planning (depth 20).
// Artist, crew, media, vendor, guest and volunteer credential desks
// from entered stations, passes to issue, minutes per pass, operating
// window, pass stock and reprint fraction. (Audience entry gates and
// box-office lanes are stage15; this is pass issuing, not ingress.)
// *** PLANNING MODEL ONLY: no security, identity-check, access-control
// or licensing standard is embedded; throughput is entered-rate
// arithmetic, not a service prediction. An unentered figure is
// Unknown, never assumed; the reprint figure needs its entered flag
// because an entered true 0 differs from unentered. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage20 {
using modules::Vec3;

inline constexpr const char* kAccreditationDisclaimer =
    "PLANNING ONLY - accreditation figures use entered passes/rates/limits, "
    "not a security, access-control or licensing assessment";

enum class AccreditationKind { ArtistDesk, CrewDesk, MediaDesk,
                               VendorDesk, GuestDesk, VolunteerDesk };
const char* toString(AccreditationKind k);
const char* accreditationKindNameIt(AccreditationKind k);
std::optional<AccreditationKind> accreditationKindFromString(const std::string& s);
std::optional<AccreditationKind> suggestAccreditationKind(const std::string& label);

struct AccreditationDesk {
  std::uint64_t id = 0;
  std::string name;
  AccreditationKind kind = AccreditationKind::CrewDesk;
  Vec3 base{0, 0, 55};              // plan centre
  double widthM = 12;
  double depthM = 4;
  int stations = 4;                 // entered issuing stations
  int quantity = 1;                 // identical desk groups
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  int passesToIssue = 0;            // entered passes to issue in window
  double minutesPerPass = 0;        // entered handling time per pass
  double operatingHours = 0;        // entered operating window
  int passStockEntered = 0;         // entered blank-pass stock on hand
  double reprintFraction = 0;       // entered extra passes per pass, 0..1
  bool reprintEntered = false;      // distinguishes an entered true 0
  int staffEntered = 0;             // entered staff assigned
  double maxUtilisation = 0;        // entered ceiling, e.g. 0.85
  double maxClearanceHours = 0;     // entered clearance-time ceiling
  double minAreaPerStationM2 = 0;
  double deskMassKg = 0;            // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double accreditationFootprintM2(const AccreditationDesk& d);
double accreditationPerimeterM(const AccreditationDesk& d);
std::optional<double> accreditationAreaPerStationM2(const AccreditationDesk& d);
std::optional<double> accreditationPassesPerHour(const AccreditationDesk& d);
std::optional<double> accreditationCapacityPasses(const AccreditationDesk& d);
// Passes to issue as a fraction of entered-window capacity; nullopt
// when demand, rate or window is unentered (never assumed).
std::optional<double> accreditationUtilisation(const AccreditationDesk& d);
std::optional<double> accreditationPassShortfall(const AccreditationDesk& d);  // >= 0
// Stations the entered passes need in the entered window at the
// entered minutes-per-pass (exact multiples need no extra station).
std::optional<int> accreditationStationsRequired(const AccreditationDesk& d);
std::optional<int> accreditationStationShortfall(const AccreditationDesk& d);  // >= 0
// Hours to issue the entered passes at the entered rate/stations.
std::optional<double> accreditationClearanceHours(const AccreditationDesk& d);
// Expected reprints; nullopt until the reprint fraction is entered.
std::optional<double> accreditationReprintsExpected(const AccreditationDesk& d);
// Whole passes of stock needed incl. entered reprints (ceil).
std::optional<int> accreditationStockNeeded(const AccreditationDesk& d);
std::optional<int> accreditationStockShortfall(const AccreditationDesk& d);  // >= 0
std::optional<double> accreditationPassesPerStaff(const AccreditationDesk& d);
std::optional<double> accreditationTotalMassKg(const AccreditationDesk& d);  // per group

enum class AccreditationUtilisationStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(AccreditationUtilisationStatus s);
AccreditationUtilisationStatus accreditationUtilisationStatus(const AccreditationDesk& d);
enum class AccreditationClearanceStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(AccreditationClearanceStatus s);
AccreditationClearanceStatus accreditationClearanceStatus(const AccreditationDesk& d);
enum class AccreditationStockStatus { Unknown, CoversEnteredNeed, BelowEnteredNeed };
const char* toString(AccreditationStockStatus s);
AccreditationStockStatus accreditationStockStatus(const AccreditationDesk& d);
enum class AccreditationAreaStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(AccreditationAreaStatus s);
AccreditationAreaStatus accreditationAreaStatus(const AccreditationDesk& d);
std::string explainAccreditation(const AccreditationDesk& d);

struct AccreditationDiagnostic { std::string code, level, desk, message; };
std::vector<AccreditationDiagnostic> validateAccreditation(
    const std::vector<AccreditationDesk>& items);

class AccreditationBook {
 public:
  bool add(AccreditationDesk d);
  bool remove(const std::string& name);
  const AccreditationDesk* find(const std::string& name) const;
  std::vector<const AccreditationDesk*> search(const std::string& text) const;
  std::vector<const AccreditationDesk*> byKind(AccreditationKind k) const;
  int totalQuantity() const;
  int totalStations() const;
  int totalPassesToIssue() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;          // all-or-nothing
  std::optional<double> totalCapacityPasses() const;  // all-or-nothing
  int unknownMassCount() const;
  int overUtilisedCount() const;                      // over entered ceiling
  std::optional<std::string> largestDeskName() const;  // by stations
  const std::vector<AccreditationDesk>& desks() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<AccreditationDesk> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage20
