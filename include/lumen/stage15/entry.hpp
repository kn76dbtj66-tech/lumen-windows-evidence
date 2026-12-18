#pragma once
// LUMEN stage15 — audience entry gates / ingress lanes (depth 15).
// Turnstiles, scanner lanes, wide/accessible gates, box-office and
// re-entry lanes: footprint, entered-service-time throughput, lanes
// required for an entered attendance in an entered window, clearance
// time, queue growth when entered arrivals exceed entered service, and
// status vs entered limits only.
// *** PLANNING MODEL ONLY: no crowd-safety, egress, accessibility or
// licensing standard is embedded; every rate/limit is entered and an
// unentered figure is Unknown, never "compliant" or "safe". ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience; stage-left = +X.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage15 {
using modules::Vec3;

inline constexpr const char* kEntryDisclaimer =
    "PLANNING ONLY - entry figures use entered service times/rates/limits, "
    "not a crowd-safety, egress, accessibility or licensing assessment";

enum class GateKind { Turnstile, ScannerLane, WideGate, BoxOffice, ReEntry, AccessibleLane };
const char* toString(GateKind k);
const char* gateKindNameIt(GateKind k);
std::optional<GateKind> gateKindFromString(const std::string& s);
std::optional<GateKind> suggestGateKind(const std::string& label);

struct EntryGate {
  std::uint64_t id = 0;
  std::string name;
  GateKind kind = GateKind::ScannerLane;
  Vec3 base{0, 0, 30};            // plan centre of footprint
  int laneCount = 6;
  double laneWidthM = 0.9;        // clear width per lane
  double laneLengthM = 4;         // depth of the gate hardware zone
  double dividerGapM = 0.2;       // entered gap/divider between lanes
  double queueDepthM = 6;         // entered queuing depth in front
  double serviceSecondsPerPerson = 6;  // entered mean service time
  int quantity = 1;               // identical gate banks
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double attendance = 0;          // entered people to admit
  double windowMinutes = 0;       // entered admission window
  double arrivalRatePerMinute = 0;
  double areaPerQueuedPersonM2 = 0;
  double staffPerLane = 0;
  double unitMassKgPerLane = 0;
  double frameMassKg = 0;         // per bank; both masses or unknown
  double targetPerHour = 0;       // entered throughput target (per bank)
  double minLaneWidthM = 0;
  double maxQueueAreaM2 = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double footprintWidthM(const EntryGate& g);
double footprintDepthM(const EntryGate& g);   // lane length + queue depth
double footprintAreaM2(const EntryGate& g);
double queueAreaM2(const EntryGate& g);
double totalClearWidthM(const EntryGate& g);
double perLanePerHour(const EntryGate& g);    // 3600 / service seconds
double totalPerHour(const EntryGate& g);      // per bank
double serviceRatePerMinute(const EntryGate& g);
// Attendance/window dependent; nullopt when either unentered.
std::optional<int> requiredLanes(const EntryGate& g);
std::optional<int> laneShortfall(const EntryGate& g);  // >0 = too few
std::optional<double> clearanceMinutes(const EntryGate& g);
std::optional<double> windowUtilisationPercent(const EntryGate& g);
// Queue at end of window if arrivals outrun service (0 if they do not);
// nullopt without arrival rate and window.
std::optional<double> endQueuePersons(const EntryGate& g);
std::optional<double> queueAreaNeededM2(const EntryGate& g);
// Mean people in service (Little's law on entered arrival/service).
std::optional<double> meanInService(const EntryGate& g);
std::optional<double> totalStaff(const EntryGate& g);
std::optional<double> gateTotalMassKg(const EntryGate& g);  // per bank

enum class GateThroughputStatus { Unknown, MeetsEnteredTarget, BelowEnteredTarget };
const char* toString(GateThroughputStatus s);
GateThroughputStatus gateThroughputStatus(const EntryGate& g);
enum class GateWidthStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(GateWidthStatus s);
GateWidthStatus gateWidthStatus(const EntryGate& g);
enum class GateQueueStatus { Unknown, WithinEnteredArea, OverEnteredArea };
const char* toString(GateQueueStatus s);
GateQueueStatus gateQueueStatus(const EntryGate& g);
enum class GateWindowStatus { Unknown, ClearsInWindow, OverrunsWindow };
const char* toString(GateWindowStatus s);
GateWindowStatus gateWindowStatus(const EntryGate& g);
std::string explainEntryGate(const EntryGate& g);

struct EntryDiagnostic { std::string code, level, gate, message; };
std::vector<EntryDiagnostic> validateEntryGates(const std::vector<EntryGate>& gates);

class EntryBook {
 public:
  bool add(EntryGate g);
  bool remove(const std::string& name);
  const EntryGate* find(const std::string& name) const;
  std::vector<const EntryGate*> search(const std::string& text) const;
  std::vector<const EntryGate*> byKind(GateKind k) const;
  int totalQuantity() const;
  int totalLanes() const;                    // quantity-weighted
  double totalPerHourAll() const;            // quantity-weighted
  double totalFootprintAreaM2() const;
  std::optional<double> totalMassKg() const; // all-or-nothing
  int unknownMassCount() const;
  int overrunningCount() const;
  std::optional<std::string> busiestGateName() const;  // highest utilisation
  const std::vector<EntryGate>& gates() const { return gates_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<EntryGate> gates_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage15
