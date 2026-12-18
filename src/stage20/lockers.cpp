#include "lumen/stage20/lockers.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage20 {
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
bool overlap(const LockerUnit& a, const LockerUnit& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
int ceilExact(double v) { return static_cast<int>(std::ceil(v - 1e-9)); }
constexpr LockerKind kKinds[] = {LockerKind::LockerBank, LockerKind::Cloakroom,
    LockerKind::ChargingLockers, LockerKind::ValuablesStore,
    LockerKind::InstrumentStore, LockerKind::BagStore};
}  // namespace

const char* toString(LockerKind k) {
  switch (k) {
    case LockerKind::LockerBank: return "Locker bank";
    case LockerKind::Cloakroom: return "Cloakroom";
    case LockerKind::ChargingLockers: return "Charging lockers";
    case LockerKind::ValuablesStore: return "Valuables store";
    case LockerKind::InstrumentStore: return "Instrument store";
    case LockerKind::BagStore: return "Bag store";
  }
  return "Locker bank";
}
const char* lockerKindNameIt(LockerKind k) {
  switch (k) {
    case LockerKind::LockerBank: return "Armadietti";
    case LockerKind::Cloakroom: return "Guardaroba";
    case LockerKind::ChargingLockers: return "Armadietti ricarica";
    case LockerKind::ValuablesStore: return "Deposito valori";
    case LockerKind::InstrumentStore: return "Deposito strumenti";
    case LockerKind::BagStore: return "Deposito borse";
  }
  return "Armadietti";
}
std::optional<LockerKind> lockerKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : kKinds)
    if (t == lower(toString(k)) || t == lower(lockerKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<LockerKind> suggestLockerKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("charging") || has("ricarica") || has("phone") || has("telefono"))
    return LockerKind::ChargingLockers;
  if (has("cloak") || has("guardaroba") || has("coat")) return LockerKind::Cloakroom;
  if (has("valuable") || has("valori") || has("safe")) return LockerKind::ValuablesStore;
  if (has("instrument") || has("strumenti")) return LockerKind::InstrumentStore;
  if (has("bag") || has("borse") || has("zaini")) return LockerKind::BagStore;
  if (has("locker") || has("armadiett")) return LockerKind::LockerBank;
  return std::nullopt;
}

bool LockerUnit::finite() const {
  return std::isfinite(base.x) && std::isfinite(base.y) && std::isfinite(base.z) &&
         std::isfinite(widthM) && std::isfinite(depthM) &&
         std::isfinite(dwellHours) && std::isfinite(operatingHours) &&
         std::isfinite(wattsPerCompartment) && std::isfinite(maxUtilisation) &&
         std::isfinite(maxPeakUtilisation) &&
         std::isfinite(minAreaPerCompartmentM2) && std::isfinite(unitMassKg) &&
         std::isfinite(fitoutMassKg);
}
double lockerFootprintM2(const LockerUnit& u) { return u.widthM * u.depthM; }
double lockerPerimeterM(const LockerUnit& u) { return 2 * (u.widthM + u.depthM); }
std::optional<double> lockerAreaPerCompartmentM2(const LockerUnit& u) {
  if (u.compartments <= 0) return std::nullopt;
  return lockerFootprintM2(u) / u.compartments;
}
std::optional<double> lockerTurnovers(const LockerUnit& u) {
  if (u.dwellHours <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.operatingHours / u.dwellHours;
}
std::optional<double> lockerCapacityItems(const LockerUnit& u) {
  auto t = lockerTurnovers(u);
  if (!t || u.compartments <= 0) return std::nullopt;
  return u.compartments * *t;
}
std::optional<double> lockerUtilisation(const LockerUnit& u) {
  auto c = lockerCapacityItems(u);
  if (!c || *c <= 0 || u.expectedItems <= 0) return std::nullopt;
  return u.expectedItems / *c;
}
std::optional<double> lockerItemShortfall(const LockerUnit& u) {
  auto c = lockerCapacityItems(u);
  if (!c || u.expectedItems <= 0) return std::nullopt;
  return std::max(0.0, u.expectedItems - *c);
}
std::optional<int> lockerCompartmentsRequired(const LockerUnit& u) {
  if (u.expectedItems <= 0 || u.dwellHours <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return ceilExact(u.expectedItems * u.dwellHours / u.operatingHours);
}
std::optional<int> lockerCompartmentShortfall(const LockerUnit& u) {
  auto r = lockerCompartmentsRequired(u);
  if (!r || u.compartments <= 0) return std::nullopt;
  return std::max(0, *r - u.compartments);
}
std::optional<double> lockerMeanOccupied(const LockerUnit& u) {
  if (u.expectedItems <= 0 || u.dwellHours <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return u.expectedItems * u.dwellHours / u.operatingHours;
}
std::optional<double> lockerPeakUtilisation(const LockerUnit& u) {
  if (u.peakItemsEntered <= 0 || u.compartments <= 0) return std::nullopt;
  return static_cast<double>(u.peakItemsEntered) / u.compartments;
}
std::optional<double> lockerPowerKw(const LockerUnit& u) {
  if (u.compartments <= 0 || u.wattsPerCompartment <= 0) return std::nullopt;
  return u.compartments * u.wattsPerCompartment / 1000.0;
}
std::optional<double> lockerEnergyKwh(const LockerUnit& u) {
  auto p = lockerPowerKw(u);
  if (!p || u.operatingHours <= 0) return std::nullopt;
  return *p * u.operatingHours;
}
std::optional<double> lockerTotalMassKg(const LockerUnit& u) {
  if (u.unitMassKg <= 0 || u.fitoutMassKg <= 0) return std::nullopt;
  return u.unitMassKg + u.fitoutMassKg;
}

const char* toString(LockerUtilisationStatus s) {
  switch (s) { case LockerUtilisationStatus::Unknown: return "Unknown";
    case LockerUtilisationStatus::WithinEnteredMax: return "Within entered max";
    case LockerUtilisationStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
LockerUtilisationStatus lockerUtilisationStatus(const LockerUnit& u) {
  auto v = lockerUtilisation(u);
  if (!v || u.maxUtilisation <= 0) return LockerUtilisationStatus::Unknown;
  return *v <= u.maxUtilisation ? LockerUtilisationStatus::WithinEnteredMax
                                : LockerUtilisationStatus::OverEnteredMax;
}
const char* toString(LockerPeakStatus s) {
  switch (s) { case LockerPeakStatus::Unknown: return "Unknown";
    case LockerPeakStatus::WithinEnteredMax: return "Within entered max";
    case LockerPeakStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
LockerPeakStatus lockerPeakStatus(const LockerUnit& u) {
  auto v = lockerPeakUtilisation(u);
  if (!v || u.maxPeakUtilisation <= 0) return LockerPeakStatus::Unknown;
  return *v <= u.maxPeakUtilisation ? LockerPeakStatus::WithinEnteredMax
                                    : LockerPeakStatus::OverEnteredMax;
}
const char* toString(LockerAreaStatus s) {
  switch (s) { case LockerAreaStatus::Unknown: return "Unknown";
    case LockerAreaStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case LockerAreaStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
LockerAreaStatus lockerAreaStatus(const LockerUnit& u) {
  auto v = lockerAreaPerCompartmentM2(u);
  if (!v || u.minAreaPerCompartmentM2 <= 0) return LockerAreaStatus::Unknown;
  return *v >= u.minAreaPerCompartmentM2 ? LockerAreaStatus::MeetsEnteredMinimum
                                         : LockerAreaStatus::BelowEnteredMinimum;
}
std::string explainLockers(const LockerUnit& u) {
  return std::string(toString(u.kind)) + " '" + u.name + "': " +
         std::to_string(u.compartments) + " compartments, capacity " +
         optFmt(lockerCapacityItems(u)) + " items/window, utilisation " +
         optFmt(lockerUtilisation(u)) + ", mean occupied " +
         optFmt(lockerMeanOccupied(u)) + ", mass " +
         optFmt(lockerTotalMassKg(u)) + " kg, utilisation status " +
         toString(lockerUtilisationStatus(u)) + ". " + kLockersDisclaimer + ".";
}

std::vector<LockerDiagnostic> validateLockers(const std::vector<LockerUnit>& items) {
  std::vector<LockerDiagnostic> out;
  auto add = [&](const char* code, const char* level, const LockerUnit& u,
                 std::string msg) { out.push_back({code, level, u.name, std::move(msg)}); };
  for (size_t i = 0; i < items.size(); ++i) {
    const LockerUnit& u = items[i];
    if (!u.finite()) { add("non-finite", "error", u, "non-finite figure"); continue; }
    if (u.name.empty()) add("empty-name", "error", u, "unit has no name");
    if (u.widthM <= 0 || u.depthM <= 0 || u.quantity <= 0 || u.compartments <= 0)
      add("invalid-geometry", "error", u,
          "width/depth/quantity/compartments must be > 0");
    if (u.base.y < 0) add("base-below-ground", "error", u, "base below ground");
    if (u.expectedItems > 0 && u.dwellHours <= 0)
      add("items-without-dwell", "warning", u,
          "entered items but no dwell; capacity unknown");
    if (u.expectedItems > 0 && u.operatingHours <= 0)
      add("items-without-window", "warning", u,
          "entered items but no operating window; utilisation unknown");
    if (u.dwellHours > 0 && u.operatingHours > 0 && u.dwellHours > u.operatingHours)
      add("dwell-exceeds-window", "warning", u,
          "entered dwell exceeds the entered window; turnovers below 1");
    if (u.peakItemsEntered > 0 && u.compartments > 0 &&
        u.peakItemsEntered > u.compartments)
      add("peak-exceeds-compartments", "warning", u,
          "entered simultaneous peak exceeds entered compartments");
    if (u.maxUtilisation > 1 || u.maxPeakUtilisation > 1)
      add("utilisation-ceiling-over-one", "warning", u,
          "an entered max utilisation exceeds 1");
    if (auto s = lockerItemShortfall(u); s && *s > 0)
      add("item-shortfall", "warning", u,
          "entered items exceed entered-window capacity");
    if (lockerUtilisationStatus(u) == LockerUtilisationStatus::OverEnteredMax)
      add("utilisation-over-entered-max", "warning", u,
          "utilisation over the entered ceiling");
    if (lockerPeakStatus(u) == LockerPeakStatus::OverEnteredMax)
      add("peak-over-entered-max", "warning", u,
          "peak utilisation over the entered ceiling");
    if (lockerAreaStatus(u) == LockerAreaStatus::BelowEnteredMinimum)
      add("area-below-entered-minimum", "warning", u,
          "area per compartment below the entered minimum");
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

bool LockerBook::add(LockerUnit u) {
  if (u.name.empty() || find(u.name)) return false;
  u.id = nextId_++;
  items_.push_back(std::move(u));
  return true;
}
bool LockerBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const LockerUnit* LockerBook::find(const std::string& name) const {
  for (auto& u : items_) if (lower(u.name) == lower(name)) return &u;
  return nullptr;
}
std::vector<const LockerUnit*> LockerBook::search(const std::string& text) const {
  std::vector<const LockerUnit*> out;
  for (auto& u : items_)
    if (text.empty() || modules::containsCi(u.name, text) ||
        modules::containsCi(toString(u.kind), text) ||
        modules::containsCi(lockerKindNameIt(u.kind), text) ||
        modules::containsCi(u.notes, text))
      out.push_back(&u);
  return out;
}
std::vector<const LockerUnit*> LockerBook::byKind(LockerKind k) const {
  std::vector<const LockerUnit*> out;
  for (auto& u : items_) if (u.kind == k) out.push_back(&u);
  return out;
}
int LockerBook::totalQuantity() const {
  int n = 0; for (auto& u : items_) n += std::max(0, u.quantity); return n;
}
int LockerBook::totalCompartments() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.compartments) * std::max(0, u.quantity);
  return n;
}
int LockerBook::totalExpectedItems() const {
  int n = 0;
  for (auto& u : items_)
    n += std::max(0, u.expectedItems) * std::max(0, u.quantity);
  return n;
}
double LockerBook::totalFootprintM2() const {
  double n = 0;
  for (auto& u : items_) n += lockerFootprintM2(u) * std::max(0, u.quantity);
  return n;
}
std::optional<double> LockerBook::totalMassKg() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = lockerTotalMassKg(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> LockerBook::totalCapacityItems() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = lockerCapacityItems(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> LockerBook::totalEnergyKwh() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = lockerEnergyKwh(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
int LockerBook::unknownMassCount() const {
  int n = 0; for (auto& u : items_) if (!lockerTotalMassKg(u)) ++n; return n;
}
int LockerBook::overUtilisedCount() const {
  int n = 0;
  for (auto& u : items_)
    if (lockerUtilisationStatus(u) == LockerUtilisationStatus::OverEnteredMax) ++n;
  return n;
}
std::optional<std::string> LockerBook::largestUnitName() const {
  const LockerUnit* best = nullptr;
  for (auto& u : items_)
    if (!best || u.compartments > best->compartments) best = &u;
  if (!best) return std::nullopt;
  return best->name;
}
std::string LockerBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"lockers\":[";
  bool first = true;
  for (auto& u : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(u.name) + ",\"kind\":" + jsonStr(toString(u.kind)) +
           ",\"x\":" + jsonNum(u.base.x) + ",\"y\":" + jsonNum(u.base.y) +
           ",\"z\":" + jsonNum(u.base.z) + ",\"widthM\":" + jsonNum(u.widthM) +
           ",\"depthM\":" + jsonNum(u.depthM) +
           ",\"compartments\":" + jsonNum(u.compartments) +
           ",\"quantity\":" + jsonNum(u.quantity) +
           ",\"expectedItems\":" + jsonNum(u.expectedItems) +
           ",\"peakItemsEntered\":" + jsonNum(u.peakItemsEntered) +
           ",\"dwellHours\":" + jsonNum(u.dwellHours) +
           ",\"operatingHours\":" + jsonNum(u.operatingHours) +
           ",\"wattsPerCompartment\":" + jsonNum(u.wattsPerCompartment) +
           ",\"maxUtilisation\":" + jsonNum(u.maxUtilisation) +
           ",\"maxPeakUtilisation\":" + jsonNum(u.maxPeakUtilisation) +
           ",\"minAreaPerCompartmentM2\":" + jsonNum(u.minAreaPerCompartmentM2) +
           ",\"unitMassKg\":" + jsonNum(u.unitMassKg) +
           ",\"fitoutMassKg\":" + jsonNum(u.fitoutMassKg) +
           ",\"notes\":" + jsonStr(u.notes) + "}";
  }
  return out + "]}";
}
bool LockerBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("lockers");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'lockers' array";
    return false;
  }
  std::vector<LockerUnit> next;
  for (auto& j : arr->arr) {
    LockerUnit u;
    u.name = j.getStr("name");
    if (auto k = lockerKindFromString(j.getStr("kind"))) u.kind = *k;
    u.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    u.widthM = j.getNum("widthM", u.widthM);
    u.depthM = j.getNum("depthM", u.depthM);
    u.compartments = static_cast<int>(j.getNum("compartments", u.compartments));
    u.quantity = static_cast<int>(j.getNum("quantity", u.quantity));
    u.expectedItems = static_cast<int>(j.getNum("expectedItems"));
    u.peakItemsEntered = static_cast<int>(j.getNum("peakItemsEntered"));
    u.dwellHours = j.getNum("dwellHours");
    u.operatingHours = j.getNum("operatingHours");
    u.wattsPerCompartment = j.getNum("wattsPerCompartment");
    u.maxUtilisation = j.getNum("maxUtilisation");
    u.maxPeakUtilisation = j.getNum("maxPeakUtilisation");
    u.minAreaPerCompartmentM2 = j.getNum("minAreaPerCompartmentM2");
    u.unitMassKg = j.getNum("unitMassKg");
    u.fitoutMassKg = j.getNum("fitoutMassKg");
    u.notes = j.getStr("notes");
    if (u.name.empty()) { if (error) *error = "unit without name"; return false; }
    next.push_back(std::move(u));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string LockerBook::scheduleCsv() const {
  std::string out = std::string("# ") + kLockersDisclaimer + "\n";
  out += "name,kind,quantity,compartments,footprint_m2,capacity_items,"
         "utilisation,utilisation_status,peak_utilisation,energy_kwh,mass_kg\n";
  for (auto& u : items_) {
    out += csvCell(u.name) + "," + csvCell(toString(u.kind)) + "," +
           std::to_string(u.quantity) + "," + std::to_string(u.compartments) + "," +
           fmt(lockerFootprintM2(u)) + "," + optFmt(lockerCapacityItems(u)) + "," +
           optFmt(lockerUtilisation(u)) + "," +
           csvCell(toString(lockerUtilisationStatus(u))) + "," +
           optFmt(lockerPeakUtilisation(u)) + "," +
           optFmt(lockerEnergyKwh(u)) + "," +
           optFmt(lockerTotalMassKg(u)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage20
