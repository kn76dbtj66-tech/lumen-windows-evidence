#include "lumen/stage17/sitepower.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage17 {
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
bool overlap(const PowerUnit& a, const PowerUnit& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
bool pfValid(const PowerUnit& u) { return u.powerFactor > 0 && u.powerFactor <= 1; }
bool derateValid(const PowerUnit& u) {
  return u.derateEntered && u.derateFraction >= 0 && u.derateFraction < 1;
}
}  // namespace

const char* toString(PowerKind k) {
  switch (k) {
    case PowerKind::Generator: return "Generator";
    case PowerKind::MainsFeed: return "Mains feed";
    case PowerKind::BatteryUnit: return "Battery unit";
    case PowerKind::DistroBoard: return "Distro board";
    case PowerKind::FeederRun: return "Feeder run";
  }
  return "Generator";
}
const char* powerKindNameIt(PowerKind k) {
  switch (k) {
    case PowerKind::Generator: return "Gruppo elettrogeno";
    case PowerKind::MainsFeed: return "Alimentazione di rete";
    case PowerKind::BatteryUnit: return "Batteria";
    case PowerKind::DistroBoard: return "Quadro di distribuzione";
    case PowerKind::FeederRun: return "Linea di alimentazione";
  }
  return "Gruppo elettrogeno";
}
std::optional<PowerKind> powerKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : {PowerKind::Generator, PowerKind::MainsFeed, PowerKind::BatteryUnit,
                 PowerKind::DistroBoard, PowerKind::FeederRun})
    if (t == lower(toString(k)) || t == lower(powerKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<PowerKind> suggestPowerKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("distro") || has("quadro") || has("board")) return PowerKind::DistroBoard;
  if (has("feeder") || has("linea") || has("cable run")) return PowerKind::FeederRun;
  if (has("batter") || has("ups")) return PowerKind::BatteryUnit;
  if (has("mains") || has("rete") || has("grid")) return PowerKind::MainsFeed;
  if (has("generator") || has("gruppo") || has("genset") || has("elettrogeno"))
    return PowerKind::Generator;
  return std::nullopt;
}

bool PowerUnit::finite() const {
  return std::isfinite(base.x) && std::isfinite(base.y) && std::isfinite(base.z) &&
         std::isfinite(widthM) && std::isfinite(depthM) && std::isfinite(ratedKva) &&
         std::isfinite(feederLengthM) && std::isfinite(powerFactor) &&
         std::isfinite(derateFraction) && std::isfinite(loadKw) &&
         std::isfinite(fuelLitres) && std::isfinite(fuelLitresPerHour) &&
         std::isfinite(requiredRuntimeHours) && std::isfinite(voltageV) &&
         std::isfinite(feederResistanceOhmPerM) &&
         std::isfinite(maxVoltageDropFraction) && std::isfinite(unitMassKg) &&
         std::isfinite(maxMassKg);
}
double powerFootprintM2(const PowerUnit& u) { return u.widthM * u.depthM; }
std::optional<double> powerUsableKva(const PowerUnit& u) {
  if (!derateValid(u) || u.ratedKva <= 0) return std::nullopt;
  return u.ratedKva * (1 - u.derateFraction);
}
std::optional<double> powerCapacityKw(const PowerUnit& u) {
  auto usable = powerUsableKva(u);
  if (!usable || !pfValid(u)) return std::nullopt;
  return *usable * u.powerFactor;
}
std::optional<double> powerLoadUtilisation(const PowerUnit& u) {
  auto cap = powerCapacityKw(u);
  if (!cap || *cap <= 0 || u.loadKw <= 0) return std::nullopt;
  return u.loadKw / *cap;
}
std::optional<double> powerHeadroomKw(const PowerUnit& u) {
  auto cap = powerCapacityKw(u);
  if (!cap || u.loadKw <= 0) return std::nullopt;
  return *cap - u.loadKw;
}
std::optional<double> powerRuntimeHours(const PowerUnit& u) {
  if (u.fuelLitres <= 0 || u.fuelLitresPerHour <= 0) return std::nullopt;
  return u.fuelLitres / u.fuelLitresPerHour;
}
std::optional<double> powerFuelNeededLitres(const PowerUnit& u) {
  if (u.fuelLitresPerHour <= 0 || u.requiredRuntimeHours <= 0) return std::nullopt;
  return u.fuelLitresPerHour * u.requiredRuntimeHours;
}
std::optional<double> powerFuelShortfallLitres(const PowerUnit& u) {
  auto need = powerFuelNeededLitres(u);
  if (!need || u.fuelLitres <= 0) return std::nullopt;
  return std::max(0.0, *need - u.fuelLitres);
}
std::optional<double> powerCurrentA(const PowerUnit& u) {
  if (u.loadKw <= 0 || u.voltageV <= 0 || !pfValid(u)) return std::nullopt;
  return u.loadKw * 1000.0 / (u.voltageV * u.powerFactor);
}
std::optional<double> powerVoltageDropV(const PowerUnit& u) {
  auto i = powerCurrentA(u);
  if (!i || u.feederLengthM <= 0 || u.feederResistanceOhmPerM <= 0) return std::nullopt;
  return 2 * u.feederLengthM * u.feederResistanceOhmPerM * *i;  // go + return
}
std::optional<double> powerVoltageDropFraction(const PowerUnit& u) {
  auto drop = powerVoltageDropV(u);
  if (!drop || u.voltageV <= 0) return std::nullopt;
  return *drop / u.voltageV;
}

const char* toString(PowerLoadStatus s) {
  switch (s) { case PowerLoadStatus::Unknown: return "Unknown";
    case PowerLoadStatus::WithinEnteredCapacity: return "Within entered capacity";
    case PowerLoadStatus::OverEnteredCapacity: return "Over entered capacity"; }
  return "Unknown";
}
PowerLoadStatus powerLoadStatus(const PowerUnit& u) {
  auto cap = powerCapacityKw(u);
  if (!cap || u.loadKw <= 0) return PowerLoadStatus::Unknown;
  return u.loadKw <= *cap ? PowerLoadStatus::WithinEnteredCapacity
                          : PowerLoadStatus::OverEnteredCapacity;
}
const char* toString(PowerRuntimeStatus s) {
  switch (s) { case PowerRuntimeStatus::Unknown: return "Unknown";
    case PowerRuntimeStatus::MeetsEnteredRequirement: return "Meets entered requirement";
    case PowerRuntimeStatus::BelowEnteredRequirement: return "Below entered requirement";
    case PowerRuntimeStatus::NotApplicable: return "Not applicable"; }
  return "Unknown";
}
PowerRuntimeStatus powerRuntimeStatus(const PowerUnit& u) {
  if (u.kind == PowerKind::MainsFeed || u.kind == PowerKind::DistroBoard ||
      u.kind == PowerKind::FeederRun)
    return PowerRuntimeStatus::NotApplicable;  // no onboard fuel store modelled
  auto run = powerRuntimeHours(u);
  if (!run || u.requiredRuntimeHours <= 0) return PowerRuntimeStatus::Unknown;
  return *run >= u.requiredRuntimeHours ? PowerRuntimeStatus::MeetsEnteredRequirement
                                        : PowerRuntimeStatus::BelowEnteredRequirement;
}
const char* toString(PowerDropStatus s) {
  switch (s) { case PowerDropStatus::Unknown: return "Unknown";
    case PowerDropStatus::WithinEnteredMax: return "Within entered max";
    case PowerDropStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
PowerDropStatus powerDropStatus(const PowerUnit& u) {
  auto frac = powerVoltageDropFraction(u);
  if (!frac || u.maxVoltageDropFraction <= 0) return PowerDropStatus::Unknown;
  return *frac <= u.maxVoltageDropFraction ? PowerDropStatus::WithinEnteredMax
                                           : PowerDropStatus::OverEnteredMax;
}
const char* toString(PowerMassStatus s) {
  switch (s) { case PowerMassStatus::Unknown: return "Unknown";
    case PowerMassStatus::WithinEnteredMax: return "Within entered max";
    case PowerMassStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
PowerMassStatus powerMassStatus(const PowerUnit& u) {
  if (u.unitMassKg <= 0 || u.maxMassKg <= 0) return PowerMassStatus::Unknown;
  return u.unitMassKg <= u.maxMassKg ? PowerMassStatus::WithinEnteredMax
                                     : PowerMassStatus::OverEnteredMax;
}
std::string explainPowerUnit(const PowerUnit& u) {
  return std::string(toString(u.kind)) + " '" + u.name + "': rated " + fmt(u.ratedKva) +
         " kVA, usable " + optFmt(powerUsableKva(u)) + " kVA, capacity " +
         optFmt(powerCapacityKw(u)) + " kW, load " +
         (u.loadKw > 0 ? fmt(u.loadKw) : std::string("unknown")) +
         " kW, runtime " + optFmt(powerRuntimeHours(u)) + " h, voltage drop " +
         optFmt(powerVoltageDropV(u)) + " V, load status " +
         toString(powerLoadStatus(u)) + ". " + kSitePowerDisclaimer + ".";
}

std::vector<PowerDiagnostic> validateSitePower(const std::vector<PowerUnit>& items) {
  std::vector<PowerDiagnostic> out;
  auto add = [&](const char* code, const char* level, const PowerUnit& u, std::string msg) {
    out.push_back({code, level, u.name, std::move(msg)});
  };
  for (size_t i = 0; i < items.size(); ++i) {
    const PowerUnit& u = items[i];
    if (!u.finite()) { add("non-finite", "error", u, "non-finite figure"); continue; }
    if (u.name.empty()) add("empty-name", "error", u, "power unit has no name");
    if (u.widthM <= 0 || u.depthM <= 0 || u.ratedKva <= 0 || u.quantity <= 0 ||
        u.feederLengthM < 0)
      add("invalid-geometry", "error", u, "width/depth/rating/quantity must be > 0");
    if (u.base.y < 0) add("base-below-ground", "error", u, "base below ground");
    if (u.powerFactor != 0 && !pfValid(u))
      add("power-factor-out-of-range", "error", u, "entered power factor outside (0,1]");
    if (u.derateEntered && !derateValid(u))
      add("derate-out-of-range", "error", u, "entered derate outside [0,1)");
    if (!u.derateEntered)
      add("derate-unentered", "info", u,
          "no derate entered: usable capacity stays unknown, never assumed");
    if (u.loadKw > 0 && !powerCapacityKw(u))
      add("capacity-unknown", "warning", u,
          "entered load but capacity unknown (derate/power factor unentered)");
    if (powerLoadStatus(u) == PowerLoadStatus::OverEnteredCapacity)
      add("load-over-entered-capacity", "warning", u, "entered load over entered capacity");
    if (powerRuntimeStatus(u) == PowerRuntimeStatus::BelowEnteredRequirement)
      add("runtime-below-entered-requirement", "warning", u,
          "fuel runtime below the entered requirement");
    if (powerDropStatus(u) == PowerDropStatus::OverEnteredMax)
      add("voltage-drop-over-entered-max", "warning", u,
          "modelled voltage drop over the entered max");
    if (powerMassStatus(u) == PowerMassStatus::OverEnteredMax)
      add("mass-over-entered-max", "warning", u, "unit mass over the entered max");
    for (size_t j = i + 1; j < items.size(); ++j) {
      if (lower(items[j].name) == lower(u.name) && !u.name.empty())
        add("duplicate-name", "error", u, "duplicate unit name '" + items[j].name + "'");
      if (items[j].finite() && overlap(u, items[j]))
        add("footprint-overlap", "warning", u, "footprint overlaps '" + items[j].name + "'");
    }
  }
  return out;
}

bool PowerBook::add(PowerUnit u) {
  if (u.name.empty() || find(u.name)) return false;
  u.id = nextId_++;
  items_.push_back(std::move(u));
  return true;
}
bool PowerBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const PowerUnit* PowerBook::find(const std::string& name) const {
  for (auto& u : items_) if (lower(u.name) == lower(name)) return &u;
  return nullptr;
}
std::vector<const PowerUnit*> PowerBook::search(const std::string& text) const {
  std::vector<const PowerUnit*> out;
  for (auto& u : items_)
    if (text.empty() || modules::containsCi(u.name, text) ||
        modules::containsCi(toString(u.kind), text) ||
        modules::containsCi(powerKindNameIt(u.kind), text) ||
        modules::containsCi(u.notes, text))
      out.push_back(&u);
  return out;
}
std::vector<const PowerUnit*> PowerBook::byKind(PowerKind k) const {
  std::vector<const PowerUnit*> out;
  for (auto& u : items_) if (u.kind == k) out.push_back(&u);
  return out;
}
int PowerBook::totalQuantity() const {
  int n = 0; for (auto& u : items_) n += std::max(0, u.quantity); return n;
}
double PowerBook::totalRatedKva() const {
  double n = 0;
  for (auto& u : items_) n += u.ratedKva * std::max(0, u.quantity);
  return n;
}
double PowerBook::totalFootprintM2() const {
  double n = 0;
  for (auto& u : items_) n += powerFootprintM2(u) * std::max(0, u.quantity);
  return n;
}
std::optional<double> PowerBook::totalLoadKw() const {
  double n = 0;
  for (auto& u : items_) {
    if (u.loadKw <= 0) return std::nullopt;
    n += u.loadKw * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> PowerBook::totalMassKg() const {
  double n = 0;
  for (auto& u : items_) {
    if (u.unitMassKg <= 0) return std::nullopt;
    n += u.unitMassKg * std::max(0, u.quantity);
  }
  return n;
}
int PowerBook::unknownLoadCount() const {
  int n = 0; for (auto& u : items_) if (u.loadKw <= 0) ++n; return n;
}
int PowerBook::unknownMassCount() const {
  int n = 0; for (auto& u : items_) if (u.unitMassKg <= 0) ++n; return n;
}
int PowerBook::overLoadCount() const {
  int n = 0;
  for (auto& u : items_)
    if (powerLoadStatus(u) == PowerLoadStatus::OverEnteredCapacity) ++n;
  return n;
}
std::optional<std::string> PowerBook::largestUnitName() const {
  const PowerUnit* best = nullptr;
  for (auto& u : items_)
    if (!best || u.ratedKva > best->ratedKva) best = &u;
  if (!best) return std::nullopt;
  return best->name;
}
std::string PowerBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"units\":[";
  bool first = true;
  for (auto& u : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(u.name) + ",\"kind\":" + jsonStr(toString(u.kind)) +
           ",\"x\":" + jsonNum(u.base.x) + ",\"y\":" + jsonNum(u.base.y) +
           ",\"z\":" + jsonNum(u.base.z) + ",\"widthM\":" + jsonNum(u.widthM) +
           ",\"depthM\":" + jsonNum(u.depthM) + ",\"ratedKva\":" + jsonNum(u.ratedKva) +
           ",\"feederLengthM\":" + jsonNum(u.feederLengthM) +
           ",\"quantity\":" + jsonNum(u.quantity) +
           ",\"powerFactor\":" + jsonNum(u.powerFactor) +
           ",\"derateFraction\":" + jsonNum(u.derateFraction) +
           ",\"derateEntered\":" + (u.derateEntered ? "true" : "false") +
           ",\"loadKw\":" + jsonNum(u.loadKw) +
           ",\"fuelLitres\":" + jsonNum(u.fuelLitres) +
           ",\"fuelLitresPerHour\":" + jsonNum(u.fuelLitresPerHour) +
           ",\"requiredRuntimeHours\":" + jsonNum(u.requiredRuntimeHours) +
           ",\"voltageV\":" + jsonNum(u.voltageV) +
           ",\"feederResistanceOhmPerM\":" + jsonNum(u.feederResistanceOhmPerM) +
           ",\"maxVoltageDropFraction\":" + jsonNum(u.maxVoltageDropFraction) +
           ",\"unitMassKg\":" + jsonNum(u.unitMassKg) +
           ",\"maxMassKg\":" + jsonNum(u.maxMassKg) +
           ",\"notes\":" + jsonStr(u.notes) + "}";
  }
  return out + "]}";
}
bool PowerBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("units");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'units' array";
    return false;
  }
  std::vector<PowerUnit> next;
  for (auto& j : arr->arr) {
    PowerUnit u;
    u.name = j.getStr("name");
    if (auto k = powerKindFromString(j.getStr("kind"))) u.kind = *k;
    u.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    u.widthM = j.getNum("widthM", u.widthM);
    u.depthM = j.getNum("depthM", u.depthM);
    u.ratedKva = j.getNum("ratedKva", u.ratedKva);
    u.feederLengthM = j.getNum("feederLengthM", u.feederLengthM);
    u.quantity = static_cast<int>(j.getNum("quantity", u.quantity));
    u.powerFactor = j.getNum("powerFactor");
    u.derateFraction = j.getNum("derateFraction");
    u.derateEntered = j.getBool("derateEntered");
    u.loadKw = j.getNum("loadKw");
    u.fuelLitres = j.getNum("fuelLitres");
    u.fuelLitresPerHour = j.getNum("fuelLitresPerHour");
    u.requiredRuntimeHours = j.getNum("requiredRuntimeHours");
    u.voltageV = j.getNum("voltageV");
    u.feederResistanceOhmPerM = j.getNum("feederResistanceOhmPerM");
    u.maxVoltageDropFraction = j.getNum("maxVoltageDropFraction");
    u.unitMassKg = j.getNum("unitMassKg");
    u.maxMassKg = j.getNum("maxMassKg");
    u.notes = j.getStr("notes");
    if (u.name.empty()) { if (error) *error = "unit without name"; return false; }
    next.push_back(std::move(u));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string PowerBook::scheduleCsv() const {
  std::string out = std::string("# ") + kSitePowerDisclaimer + "\n";
  out += "name,kind,quantity,rated_kva,usable_kva,capacity_kw,load_kw,load_status,"
         "runtime_h,voltage_drop_v,drop_status,mass_kg\n";
  for (auto& u : items_) {
    out += csvCell(u.name) + "," + csvCell(toString(u.kind)) + "," +
           std::to_string(u.quantity) + "," + fmt(u.ratedKva) + "," +
           optFmt(powerUsableKva(u)) + "," + optFmt(powerCapacityKw(u)) + "," +
           (u.loadKw > 0 ? fmt(u.loadKw) : "unknown") + "," +
           csvCell(toString(powerLoadStatus(u))) + "," +
           optFmt(powerRuntimeHours(u)) + "," + optFmt(powerVoltageDropV(u)) + "," +
           csvCell(toString(powerDropStatus(u))) + "," +
           (u.unitMassKg > 0 ? fmt(u.unitMassKg) : "unknown") + "\n";
  }
  return out;
}
}  // namespace lumen::stage17
