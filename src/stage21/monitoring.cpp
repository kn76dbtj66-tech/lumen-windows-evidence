#include "lumen/stage21/monitoring.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage21 {
namespace {
std::string lower(std::string s) { return modules::toLower(std::move(s)); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
  return out + "\"";
}
std::string fmt(double v) { char b[64]; std::snprintf(b, sizeof b, "%.4g", v); return b; }
std::string optFmt(const std::optional<double>& v) { return v ? fmt(*v) : "unknown"; }
bool overlap(const MonitoringUnit& a, const MonitoringUnit& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
int ceilExact(double v) { return static_cast<int>(std::ceil(v - 1e-9)); }
constexpr MonitoringKind kKinds[] = {MonitoringKind::NoisePoint, MonitoringKind::WeatherStation, MonitoringKind::AirQualityPoint, MonitoringKind::LightSpillPoint, MonitoringKind::VibrationPoint, MonitoringKind::WaterLevelPoint};
}  // namespace

const char* toString(MonitoringKind k) {
  switch (k) {
    case MonitoringKind::NoisePoint: return "Noise point";
    case MonitoringKind::WeatherStation: return "Weather station";
    case MonitoringKind::AirQualityPoint: return "Air-quality point";
    case MonitoringKind::LightSpillPoint: return "Light-spill point";
    case MonitoringKind::VibrationPoint: return "Vibration point";
    case MonitoringKind::WaterLevelPoint: return "Water-level point";
  }
  return "Noise point";
}
const char* monitoringKindNameIt(MonitoringKind k) {
  switch (k) {
    case MonitoringKind::NoisePoint: return "Punto rumore";
    case MonitoringKind::WeatherStation: return "Stazione meteo";
    case MonitoringKind::AirQualityPoint: return "Punto qualita aria";
    case MonitoringKind::LightSpillPoint: return "Punto inquinamento luminoso";
    case MonitoringKind::VibrationPoint: return "Punto vibrazioni";
    case MonitoringKind::WaterLevelPoint: return "Punto livello acqua";
  }
  return "Punto rumore";
}
std::optional<MonitoringKind> monitoringKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : kKinds)
    if (t == lower(toString(k)) || t == lower(monitoringKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<MonitoringKind> suggestMonitoringKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("noise") || has("rumore") || has("sound level") || has("fonometro"))
    return MonitoringKind::NoisePoint;
  if (has("weather") || has("meteo") || has("anemometer") || has("anemometro"))
    return MonitoringKind::WeatherStation;
  if (has("air quality") || has("qualita aria") || has("dust") || has("polveri"))
    return MonitoringKind::AirQualityPoint;
  if (has("light spill") || has("inquinamento luminoso") || has("lux"))
    return MonitoringKind::LightSpillPoint;
  if (has("vibration") || has("vibrazioni"))
    return MonitoringKind::VibrationPoint;
  if (has("water level") || has("livello acqua") || has("river") || has("fiume"))
    return MonitoringKind::WaterLevelPoint;
  return std::nullopt;
}

bool MonitoringUnit::finite() const {
  return std::isfinite(base.x) &&
         std::isfinite(base.y) &&
         std::isfinite(base.z) &&
         std::isfinite(widthM) &&
         std::isfinite(depthM) &&
         std::isfinite(mountHeightM) &&
         std::isfinite(sampleIntervalSec) &&
         std::isfinite(operatingHours) &&
         std::isfinite(bytesPerSample) &&
         std::isfinite(storageMbEntered) &&
         std::isfinite(maxStorageUtilisation) &&
         std::isfinite(batteryWh) &&
         std::isfinite(drawWatts) &&
         std::isfinite(coverageRadiusM) &&
         std::isfinite(siteAreaM2) &&
         std::isfinite(minCoverageFraction) &&
         std::isfinite(distanceToSourceM) &&
         std::isfinite(maxDistanceM) &&
         std::isfinite(unitMassKg) &&
         std::isfinite(fitoutMassKg);
}

double monitoringFootprintM2(const MonitoringUnit& u) { return u.widthM * u.depthM; }
double monitoringPerimeterM(const MonitoringUnit& u) { return 2 * (u.widthM + u.depthM); }
std::optional<double> monitoringAreaPerSensorM2(const MonitoringUnit& u) {
  if (u.sensors <= 0) return std::nullopt;
  return monitoringFootprintM2(u) / u.sensors;
}
std::optional<double> monitoringSamplesPerSensor(const MonitoringUnit& u) {
  if (u.sampleIntervalSec <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.operatingHours * 3600.0 / u.sampleIntervalSec;
}
std::optional<double> monitoringTotalSamples(const MonitoringUnit& u) {
  auto s = monitoringSamplesPerSensor(u);
  if (!s || u.sensors <= 0) return std::nullopt;
  return *s * u.sensors;
}
std::optional<double> monitoringDataMb(const MonitoringUnit& u) {
  auto s = monitoringTotalSamples(u);
  if (!s || u.bytesPerSample <= 0) return std::nullopt;
  return *s * u.bytesPerSample / 1000000.0;
}
std::optional<double> monitoringStorageUtilisation(const MonitoringUnit& u) {
  auto d = monitoringDataMb(u);
  if (!d || u.storageMbEntered <= 0) return std::nullopt;
  return *d / u.storageMbEntered;
}
std::optional<double> monitoringStorageShortfallMb(const MonitoringUnit& u) {
  auto d = monitoringDataMb(u);
  if (!d || u.storageMbEntered <= 0) return std::nullopt;
  return std::max(0.0, *d - u.storageMbEntered);
}
std::optional<double> monitoringBatteryRuntimeHours(const MonitoringUnit& u) {
  if (u.batteryWh <= 0 || u.drawWatts <= 0) return std::nullopt;
  return u.batteryWh / u.drawWatts;
}
std::optional<double> monitoringRuntimeShortfallHours(const MonitoringUnit& u) {
  auto r = monitoringBatteryRuntimeHours(u);
  if (!r || u.operatingHours <= 0) return std::nullopt;
  return std::max(0.0, u.operatingHours - *r);
}
std::optional<int> monitoringBatteriesRequired(const MonitoringUnit& u) {
  if (u.batteryWh <= 0 || u.drawWatts <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return ceilExact(u.operatingHours * u.drawWatts / u.batteryWh);
}
std::optional<double> monitoringCoverageAreaM2(const MonitoringUnit& u) {
  if (u.coverageRadiusM <= 0) return std::nullopt;
  return modules::kPi * u.coverageRadiusM * u.coverageRadiusM;
}
std::optional<double> monitoringCoverageFraction(const MonitoringUnit& u) {
  auto a = monitoringCoverageAreaM2(u);
  if (!a || u.siteAreaM2 <= 0) return std::nullopt;
  return *a / u.siteAreaM2;
}
std::optional<int> monitoringPointsRequired(const MonitoringUnit& u) {
  auto a = monitoringCoverageAreaM2(u);
  if (!a || *a <= 0 || u.siteAreaM2 <= 0) return std::nullopt;
  return ceilExact(u.siteAreaM2 / *a);
}
std::optional<int> monitoringPointShortfall(const MonitoringUnit& u) {
  auto r = monitoringPointsRequired(u);
  if (!r || u.quantity <= 0) return std::nullopt;
  return std::max(0, *r - u.quantity);
}
std::optional<double> monitoringEnergyKwh(const MonitoringUnit& u) {
  if (u.drawWatts <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.drawWatts * u.operatingHours / 1000.0;
}
std::optional<double> monitoringTotalMassKg(const MonitoringUnit& u) {
  if (u.unitMassKg <= 0 || u.fitoutMassKg <= 0) return std::nullopt;
  return u.unitMassKg + u.fitoutMassKg;
}
const char* toString(MonitoringCoverageStatus s) {
  switch (s) { case MonitoringCoverageStatus::Unknown: return "Unknown";
    case MonitoringCoverageStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case MonitoringCoverageStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
MonitoringCoverageStatus monitoringCoverageStatus(const MonitoringUnit& u) {
  auto v = monitoringCoverageFraction(u);
  if (!v || u.minCoverageFraction <= 0) return MonitoringCoverageStatus::Unknown;
  return *v >= u.minCoverageFraction ? MonitoringCoverageStatus::MeetsEnteredMinimum
                                     : MonitoringCoverageStatus::BelowEnteredMinimum;
}
const char* toString(MonitoringStorageStatus s) {
  switch (s) { case MonitoringStorageStatus::Unknown: return "Unknown";
    case MonitoringStorageStatus::WithinEnteredMax: return "Within entered max";
    case MonitoringStorageStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
MonitoringStorageStatus monitoringStorageStatus(const MonitoringUnit& u) {
  auto v = monitoringStorageUtilisation(u);
  if (!v || u.maxStorageUtilisation <= 0) return MonitoringStorageStatus::Unknown;
  return *v <= u.maxStorageUtilisation ? MonitoringStorageStatus::WithinEnteredMax
                                       : MonitoringStorageStatus::OverEnteredMax;
}
const char* toString(MonitoringRuntimeStatus s) {
  switch (s) { case MonitoringRuntimeStatus::Unknown: return "Unknown";
    case MonitoringRuntimeStatus::MeetsEnteredWindow: return "Meets entered window";
    case MonitoringRuntimeStatus::BelowEnteredWindow: return "Below entered window"; }
  return "Unknown";
}
MonitoringRuntimeStatus monitoringRuntimeStatus(const MonitoringUnit& u) {
  auto r = monitoringBatteryRuntimeHours(u);
  if (!r || u.operatingHours <= 0) return MonitoringRuntimeStatus::Unknown;
  return *r >= u.operatingHours ? MonitoringRuntimeStatus::MeetsEnteredWindow
                                : MonitoringRuntimeStatus::BelowEnteredWindow;
}
const char* toString(MonitoringDistanceStatus s) {
  switch (s) { case MonitoringDistanceStatus::Unknown: return "Unknown";
    case MonitoringDistanceStatus::WithinEnteredMax: return "Within entered max";
    case MonitoringDistanceStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
MonitoringDistanceStatus monitoringDistanceStatus(const MonitoringUnit& u) {
  if (!u.distanceEntered || u.maxDistanceM <= 0) return MonitoringDistanceStatus::Unknown;
  return u.distanceToSourceM <= u.maxDistanceM
             ? MonitoringDistanceStatus::WithinEnteredMax
             : MonitoringDistanceStatus::OverEnteredMax;
}
std::string explainMonitoring(const MonitoringUnit& u) {
  return std::string(toString(u.kind)) + " '" + u.name + "': " +
         std::to_string(u.sensors) + " sensors, samples " +
         optFmt(monitoringTotalSamples(u)) + ", data " +
         optFmt(monitoringDataMb(u)) + " MB, battery runtime " +
         optFmt(monitoringBatteryRuntimeHours(u)) + " h, coverage fraction " +
         optFmt(monitoringCoverageFraction(u)) + ", runtime status " +
         toString(monitoringRuntimeStatus(u)) + ". " + kMonitoringDisclaimer + ".";
}

std::vector<MonitoringDiagnostic> validateMonitoring(const std::vector<MonitoringUnit>& items) {
  std::vector<MonitoringDiagnostic> out;
  auto add = [&](const char* code, const char* level, const MonitoringUnit& u,
                 std::string msg) { out.push_back({code, level, u.name, std::move(msg)}); };
  for (size_t i = 0; i < items.size(); ++i) {
    const MonitoringUnit& u = items[i];
    if (!u.finite()) { add("non-finite", "error", u, "non-finite figure"); continue; }
    if (u.name.empty()) add("empty-name", "error", u, "unit has no name");
    if (u.widthM <= 0 || u.depthM <= 0 || u.quantity <= 0 || u.sensors <= 0)
      add("invalid-geometry", "error", u,
          "width/depth/quantity/sensors must be > 0");
    if (u.base.y < 0) add("base-below-ground", "error", u, "base below ground");

    if (u.mountHeightM < 0)
      add("negative-mount-height", "error", u, "mount height below ground");
    if (u.operatingHours > 0 && u.sampleIntervalSec <= 0)
      add("window-without-interval", "warning", u, "entered window but no sample interval; sample count unknown");
    if (u.sampleIntervalSec > 0 && u.operatingHours > 0 &&
        u.sampleIntervalSec > u.operatingHours * 3600.0)
      add("interval-exceeds-window", "warning", u, "entered interval exceeds the entered window; under one sample");
    if (u.batteryWh > 0 && u.drawWatts <= 0)
      add("battery-without-draw", "warning", u, "entered battery but no draw; runtime unknown");
    if (u.maxStorageUtilisation > 1)
      add("utilisation-ceiling-over-one", "warning", u, "entered max storage utilisation exceeds 1");
    if (auto f = monitoringCoverageFraction(u); f && *f > 1)
      add("coverage-exceeds-site-area", "warning", u, "one entered-radius circle exceeds the entered site area; overlaps ignored");
    if (auto s = monitoringStorageShortfallMb(u); s && *s > 0)
      add("storage-shortfall", "warning", u, "entered data volume exceeds entered storage");
    if (auto s = monitoringPointShortfall(u); s && *s > 0)
      add("point-shortfall", "warning", u, "entered quantity below points required at entered radius");
    if (monitoringCoverageStatus(u) == MonitoringCoverageStatus::BelowEnteredMinimum)
      add("coverage-below-entered-minimum", "warning", u, "coverage fraction below the entered minimum");
    if (monitoringStorageStatus(u) == MonitoringStorageStatus::OverEnteredMax)
      add("storage-over-entered-max", "warning", u, "storage utilisation over the entered ceiling");
    if (monitoringRuntimeStatus(u) == MonitoringRuntimeStatus::BelowEnteredWindow)
      add("runtime-below-entered-window", "warning", u, "battery runtime below the entered window");
    if (monitoringDistanceStatus(u) == MonitoringDistanceStatus::OverEnteredMax)
      add("distance-over-entered-max", "warning", u, "entered distance over the entered ceiling");
    for (size_t j = i + 1; j < items.size(); ++j) {
      if (lower(items[j].name) == lower(u.name) && !u.name.empty())
        add("duplicate-name", "error", u, "duplicate unit name '" + items[j].name + "'");
      if (items[j].finite() && overlap(u, items[j]))
        add("footprint-overlap", "warning", u,
            "footprint overlaps '" + items[j].name + "'");
    }
  }
  return out;
}

bool MonitoringBook::add(MonitoringUnit u) {
  if (u.name.empty() || find(u.name)) return false;
  u.id = nextId_++;
  items_.push_back(std::move(u));
  return true;
}
bool MonitoringBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const MonitoringUnit* MonitoringBook::find(const std::string& name) const {
  for (auto& u : items_) if (lower(u.name) == lower(name)) return &u;
  return nullptr;
}
std::vector<const MonitoringUnit*> MonitoringBook::search(const std::string& text) const {
  std::vector<const MonitoringUnit*> out;
  for (auto& u : items_)
    if (text.empty() || modules::containsCi(u.name, text) ||
        modules::containsCi(toString(u.kind), text) ||
        modules::containsCi(monitoringKindNameIt(u.kind), text) ||
        modules::containsCi(u.notes, text))
      out.push_back(&u);
  return out;
}
std::vector<const MonitoringUnit*> MonitoringBook::byKind(MonitoringKind k) const {
  std::vector<const MonitoringUnit*> out;
  for (auto& u : items_) if (u.kind == k) out.push_back(&u);
  return out;
}
int MonitoringBook::totalQuantity() const {
  int n = 0; for (auto& u : items_) n += std::max(0, u.quantity); return n;
}
int MonitoringBook::totalSensors() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.sensors) * std::max(0, u.quantity);
  return n;
}
std::optional<double> MonitoringBook::totalMassKg() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = monitoringTotalMassKg(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> MonitoringBook::totalDataMb() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = monitoringDataMb(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> MonitoringBook::totalEnergyKwh() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = monitoringEnergyKwh(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
double MonitoringBook::totalFootprintM2() const {
  double n = 0;
  for (auto& u : items_) n += monitoringFootprintM2(u) * std::max(0, u.quantity);
  return n;
}
int MonitoringBook::unknownMassCount() const {
  int n = 0; for (auto& u : items_) if (!monitoringTotalMassKg(u)) ++n; return n;
}
int MonitoringBook::overUtilisedCount() const {
  int n = 0;
  for (auto& u : items_) if (monitoringRuntimeStatus(u) == MonitoringRuntimeStatus::BelowEnteredWindow) ++n;
  return n;
}
std::optional<std::string> MonitoringBook::largestUnitName() const {
  const MonitoringUnit* best = nullptr;
  for (auto& u : items_)
    if (!best || u.sensors > best->sensors) best = &u;
  if (!best) return std::nullopt;
  return best->name;
}
std::string MonitoringBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"monitoring\":[";
  bool first = true;
  for (auto& u : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(u.name) + ",\"kind\":" + jsonStr(toString(u.kind)) +
           ",\"x\":" + jsonNum(u.base.x) + ",\"y\":" + jsonNum(u.base.y) +
           ",\"z\":" + jsonNum(u.base.z) + ",\"widthM\":" + jsonNum(u.widthM) +
           ",\"depthM\":" + jsonNum(u.depthM) +
           ",\"sensors\":" + jsonNum(u.sensors) +
           ",\"quantity\":" + jsonNum(u.quantity) +
           ",\"mountHeightM\":" + jsonNum(u.mountHeightM) +
           ",\"sampleIntervalSec\":" + jsonNum(u.sampleIntervalSec) +
           ",\"operatingHours\":" + jsonNum(u.operatingHours) +
           ",\"bytesPerSample\":" + jsonNum(u.bytesPerSample) +
           ",\"storageMbEntered\":" + jsonNum(u.storageMbEntered) +
           ",\"maxStorageUtilisation\":" + jsonNum(u.maxStorageUtilisation) +
           ",\"batteryWh\":" + jsonNum(u.batteryWh) +
           ",\"drawWatts\":" + jsonNum(u.drawWatts) +
           ",\"coverageRadiusM\":" + jsonNum(u.coverageRadiusM) +
           ",\"siteAreaM2\":" + jsonNum(u.siteAreaM2) +
           ",\"minCoverageFraction\":" + jsonNum(u.minCoverageFraction) +
           ",\"distanceEntered\":" + (u.distanceEntered ? "true" : "false") +
           ",\"distanceToSourceM\":" + jsonNum(u.distanceToSourceM) +
           ",\"maxDistanceM\":" + jsonNum(u.maxDistanceM) +
           ",\"unitMassKg\":" + jsonNum(u.unitMassKg) +
           ",\"fitoutMassKg\":" + jsonNum(u.fitoutMassKg) +
           ",\"notes\":" + jsonStr(u.notes) + "}";
  }
  return out + "]}";
}
bool MonitoringBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("monitoring");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'monitoring' array";
    return false;
  }
  std::vector<MonitoringUnit> next;
  for (auto& j : arr->arr) {
    MonitoringUnit u;
    u.name = j.getStr("name");
    if (auto k = monitoringKindFromString(j.getStr("kind"))) u.kind = *k;
    u.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    u.widthM = j.getNum("widthM", u.widthM);
    u.depthM = j.getNum("depthM", u.depthM);
    u.sensors = static_cast<int>(j.getNum("sensors", u.sensors));
    u.quantity = static_cast<int>(j.getNum("quantity", u.quantity));
    u.mountHeightM = j.getNum("mountHeightM", u.mountHeightM);
    u.sampleIntervalSec = j.getNum("sampleIntervalSec", u.sampleIntervalSec);
    u.operatingHours = j.getNum("operatingHours", u.operatingHours);
    u.bytesPerSample = j.getNum("bytesPerSample", u.bytesPerSample);
    u.storageMbEntered = j.getNum("storageMbEntered", u.storageMbEntered);
    u.maxStorageUtilisation = j.getNum("maxStorageUtilisation", u.maxStorageUtilisation);
    u.batteryWh = j.getNum("batteryWh", u.batteryWh);
    u.drawWatts = j.getNum("drawWatts", u.drawWatts);
    u.coverageRadiusM = j.getNum("coverageRadiusM", u.coverageRadiusM);
    u.siteAreaM2 = j.getNum("siteAreaM2", u.siteAreaM2);
    u.minCoverageFraction = j.getNum("minCoverageFraction", u.minCoverageFraction);
    u.distanceEntered = j.getBool("distanceEntered", u.distanceEntered);
    u.distanceToSourceM = j.getNum("distanceToSourceM", u.distanceToSourceM);
    u.maxDistanceM = j.getNum("maxDistanceM", u.maxDistanceM);
    u.unitMassKg = j.getNum("unitMassKg", u.unitMassKg);
    u.fitoutMassKg = j.getNum("fitoutMassKg", u.fitoutMassKg);
    u.notes = j.getStr("notes");
    if (u.name.empty()) { if (error) *error = "unit without name"; return false; }
    next.push_back(std::move(u));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string MonitoringBook::scheduleCsv() const {
  std::string out = std::string("# ") + kMonitoringDisclaimer + "\n";
  out += "name,kind,quantity,sensors,footprint_m2,total_samples,data_mb,storage_status,battery_runtime_h,coverage_fraction,mass_kg\n";
  for (auto& u : items_) {
    out += csvCell(u.name) + "," +
           csvCell(toString(u.kind)) + "," +
           std::to_string(u.quantity) + "," +
           std::to_string(u.sensors) + "," +
           fmt(monitoringFootprintM2(u)) + "," +
           optFmt(monitoringTotalSamples(u)) + "," +
           optFmt(monitoringDataMb(u)) + "," +
           csvCell(toString(monitoringStorageStatus(u))) + "," +
           optFmt(monitoringBatteryRuntimeHours(u)) + "," +
           optFmt(monitoringCoverageFraction(u)) + "," +
           optFmt(monitoringTotalMassKg(u)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage21
