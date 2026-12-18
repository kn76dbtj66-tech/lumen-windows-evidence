#pragma once
// LUMEN stage21 — environmental monitoring point planning (depth 21).
// Noise, weather, air-quality, light-spill, vibration and water-level
// monitoring points from entered sensors, sample interval, bytes per
// sample, battery/draw, coverage radius and entered site area.
// (Show comms stage18; site power stage17; atmospherics stage13.)
// *** PLANNING MODEL ONLY: no acoustic, environmental, meteorological
// or regulatory standard, limit or propagation model is embedded;
// coverage is one entered-radius circle (pi r^2, overlaps/gaps ignored,
// stated as such), data volume is samples x entered bytes (decimal MB),
// battery runtime is entered Wh / entered W. No sensor is read and no
// measurement is made. Unentered = Unknown. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage21 {
using modules::Vec3;

inline constexpr const char* kMonitoringDisclaimer =
    "PLANNING ONLY - monitoring figures use entered sampling/coverage/limits, not an acoustic, environmental or regulatory assessment";

enum class MonitoringKind { NoisePoint, WeatherStation, AirQualityPoint, LightSpillPoint, VibrationPoint, WaterLevelPoint };
const char* toString(MonitoringKind k);
const char* monitoringKindNameIt(MonitoringKind k);
std::optional<MonitoringKind> monitoringKindFromString(const std::string& s);
std::optional<MonitoringKind> suggestMonitoringKind(const std::string& label);

struct MonitoringUnit {
  std::uint64_t id = 0;
  std::string name;
  MonitoringKind kind = MonitoringKind::NoisePoint;
  Vec3 base{60, 0, -20};             // plan centre
  double widthM = 2;
  double depthM = 2;
  int sensors = 3;  // entered sensors at the point
  int quantity = 1;  // identical points
  double mountHeightM = 4;  // entered mounting height
  double sampleIntervalSec = 0;  // entered seconds between samples
  double operatingHours = 0;  // entered operating window
  double bytesPerSample = 0;  // entered stored bytes per sample
  double storageMbEntered = 0;  // entered storage budget, decimal MB
  double maxStorageUtilisation = 0;  // entered storage ceiling, e.g. 0.9
  double batteryWh = 0;  // entered battery capacity
  double drawWatts = 0;  // entered draw of the whole point
  double coverageRadiusM = 0;  // entered nominal coverage radius
  double siteAreaM2 = 0;  // entered area this point should cover
  double minCoverageFraction = 0;  // entered coverage floor, e.g. 0.8
  bool distanceEntered = false;  // true if distance below was entered
  double distanceToSourceM = 0;  // entered distance to source/boundary
  double maxDistanceM = 0;  // entered distance ceiling
  double unitMassKg = 0;  // both masses or unknown
  double fitoutMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double monitoringFootprintM2(const MonitoringUnit& u);
double monitoringPerimeterM(const MonitoringUnit& u);
std::optional<double> monitoringAreaPerSensorM2(const MonitoringUnit& u);
// Samples per sensor in the window (window seconds / interval).
std::optional<double> monitoringSamplesPerSensor(const MonitoringUnit& u);
std::optional<double> monitoringTotalSamples(const MonitoringUnit& u);
// Stored volume, decimal MB (1 MB = 1,000,000 bytes, stated).
std::optional<double> monitoringDataMb(const MonitoringUnit& u);
std::optional<double> monitoringStorageUtilisation(const MonitoringUnit& u);
std::optional<double> monitoringStorageShortfallMb(const MonitoringUnit& u);
// Battery runtime at entered draw (Wh / W); shortfall vs entered window.
std::optional<double> monitoringBatteryRuntimeHours(const MonitoringUnit& u);
std::optional<double> monitoringRuntimeShortfallHours(const MonitoringUnit& u);
// Batteries (swaps) the entered window needs; exact fit needs no extra.
std::optional<int> monitoringBatteriesRequired(const MonitoringUnit& u);
// One entered-radius circle; overlaps/gaps between points ignored.
std::optional<double> monitoringCoverageAreaM2(const MonitoringUnit& u);
std::optional<double> monitoringCoverageFraction(const MonitoringUnit& u);
// Points the entered site area needs at entered radius (circle tiling
// arithmetic only, not a placement); shortfall vs entered quantity.
std::optional<int> monitoringPointsRequired(const MonitoringUnit& u);
std::optional<int> monitoringPointShortfall(const MonitoringUnit& u);
std::optional<double> monitoringEnergyKwh(const MonitoringUnit& u);
std::optional<double> monitoringTotalMassKg(const MonitoringUnit& u);  // per point

enum class MonitoringCoverageStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(MonitoringCoverageStatus s);
MonitoringCoverageStatus monitoringCoverageStatus(const MonitoringUnit& u);
enum class MonitoringStorageStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(MonitoringStorageStatus s);
MonitoringStorageStatus monitoringStorageStatus(const MonitoringUnit& u);
enum class MonitoringRuntimeStatus { Unknown, MeetsEnteredWindow, BelowEnteredWindow };
const char* toString(MonitoringRuntimeStatus s);
MonitoringRuntimeStatus monitoringRuntimeStatus(const MonitoringUnit& u);
enum class MonitoringDistanceStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(MonitoringDistanceStatus s);
MonitoringDistanceStatus monitoringDistanceStatus(const MonitoringUnit& u);
std::string explainMonitoring(const MonitoringUnit& u);

struct MonitoringDiagnostic { std::string code, level, unit, message; };
std::vector<MonitoringDiagnostic> validateMonitoring(const std::vector<MonitoringUnit>& items);

class MonitoringBook {
 public:
  bool add(MonitoringUnit u);
  bool remove(const std::string& name);
  const MonitoringUnit* find(const std::string& name) const;
  std::vector<const MonitoringUnit*> search(const std::string& text) const;
  std::vector<const MonitoringUnit*> byKind(MonitoringKind k) const;
  int totalQuantity() const;
  int totalSensors() const;
  std::optional<double> totalMassKg() const;  // all-or-nothing
  std::optional<double> totalDataMb() const;  // all-or-nothing
  std::optional<double> totalEnergyKwh() const;  // all-or-nothing
  double totalFootprintM2() const;
  int unknownMassCount() const;
  int overUtilisedCount() const;  // over entered ceiling / below window
  std::optional<std::string> largestUnitName() const;  // by sensors
  const std::vector<MonitoringUnit>& units() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<MonitoringUnit> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage21
