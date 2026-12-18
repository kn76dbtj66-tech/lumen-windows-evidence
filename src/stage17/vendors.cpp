#include "lumen/stage17/vendors.hpp"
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
bool overlap(const Vendor& a, const Vendor& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
}  // namespace

const char* toString(VendorKind k) {
  switch (k) {
    case VendorKind::Food: return "Food";
    case VendorKind::Beverage: return "Beverage";
    case VendorKind::Merchandise: return "Merchandise";
    case VendorKind::Information: return "Information";
    case VendorKind::Sponsor: return "Sponsor";
    case VendorKind::Service: return "Service";
  }
  return "Food";
}
const char* vendorKindNameIt(VendorKind k) {
  switch (k) {
    case VendorKind::Food: return "Ristoro";
    case VendorKind::Beverage: return "Bevande";
    case VendorKind::Merchandise: return "Merchandising";
    case VendorKind::Information: return "Informazioni";
    case VendorKind::Sponsor: return "Sponsor";
    case VendorKind::Service: return "Servizi";
  }
  return "Ristoro";
}
std::optional<VendorKind> vendorKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : {VendorKind::Food, VendorKind::Beverage, VendorKind::Merchandise,
                 VendorKind::Information, VendorKind::Sponsor, VendorKind::Service})
    if (t == lower(toString(k)) || t == lower(vendorKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<VendorKind> suggestVendorKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("merch") || has("shop") || has("store")) return VendorKind::Merchandise;
  if (has("info") || has("informazioni") || has("help")) return VendorKind::Information;
  if (has("sponsor") || has("brand") || has("activation")) return VendorKind::Sponsor;
  if (has("charging") || has("locker") || has("servizi") || has("service"))
    return VendorKind::Service;
  if (has("bar") || has("drink") || has("bevande") || has("beer") || has("birra"))
    return VendorKind::Beverage;
  if (has("food") || has("ristoro") || has("catering") || has("burger") || has("pizza"))
    return VendorKind::Food;
  return std::nullopt;
}

bool Vendor::finite() const {
  return std::isfinite(base.x) && std::isfinite(base.y) && std::isfinite(base.z) &&
         std::isfinite(widthM) && std::isfinite(depthM) &&
         std::isfinite(secondsPerCustomer) && std::isfinite(queueDepthM) &&
         std::isfinite(openHours) && std::isfinite(powerKw) &&
         std::isfinite(maxPowerKw) && std::isfinite(waterLitresPerHour) &&
         std::isfinite(minFrontagePerPointM) && std::isfinite(queueAreaPerPersonM2) &&
         std::isfinite(unitMassKg) && std::isfinite(fitoutMassKgPerM2);
}
double vendorFootprintM2(const Vendor& v) { return v.widthM * v.depthM; }
double vendorPerimeterM(const Vendor& v) { return 2 * (v.widthM + v.depthM); }
double vendorFrontagePerPointM(const Vendor& v) {
  return v.servicePoints > 0 ? v.widthM / v.servicePoints : 0;
}
double vendorThroughputPerHour(const Vendor& v) {
  if (v.servicePoints <= 0 || v.secondsPerCustomer <= 0) return 0;
  return v.servicePoints * 3600.0 / v.secondsPerCustomer;
}
std::optional<double> vendorThroughputTotal(const Vendor& v) {
  if (v.openHours <= 0) return std::nullopt;
  return vendorThroughputPerHour(v) * v.openHours;
}
std::optional<double> vendorDemandUtilisation(const Vendor& v) {
  auto cap = vendorThroughputTotal(v);
  if (!cap || *cap <= 0 || v.expectedCustomers <= 0) return std::nullopt;
  return v.expectedCustomers / *cap;
}
double vendorQueueAreaM2(const Vendor& v) { return v.widthM * v.queueDepthM; }
std::optional<int> vendorQueueCapacityPersons(const Vendor& v) {
  if (v.queueAreaPerPersonM2 <= 0) return std::nullopt;
  return static_cast<int>(std::floor(vendorQueueAreaM2(v) / v.queueAreaPerPersonM2 + 1e-9));
}
std::optional<double> vendorTotalPowerKw(const Vendor& v) {
  if (v.powerKw <= 0) return std::nullopt;
  return v.powerKw;
}
std::optional<double> vendorTotalWaterLitres(const Vendor& v) {
  if (v.waterLitresPerHour <= 0 || v.openHours <= 0) return std::nullopt;
  return v.waterLitresPerHour * v.openHours;
}
std::optional<double> vendorTotalMassKg(const Vendor& v) {
  if (v.unitMassKg <= 0 || v.fitoutMassKgPerM2 <= 0) return std::nullopt;
  return v.unitMassKg + v.fitoutMassKgPerM2 * vendorFootprintM2(v);
}

const char* toString(VendorThroughputStatus s) {
  switch (s) { case VendorThroughputStatus::Unknown: return "Unknown";
    case VendorThroughputStatus::MeetsEnteredDemand: return "Meets entered demand";
    case VendorThroughputStatus::BelowEnteredDemand: return "Below entered demand"; }
  return "Unknown";
}
VendorThroughputStatus vendorThroughputStatus(const Vendor& v) {
  auto cap = vendorThroughputTotal(v);
  if (!cap || v.expectedCustomers <= 0) return VendorThroughputStatus::Unknown;
  return *cap >= v.expectedCustomers ? VendorThroughputStatus::MeetsEnteredDemand
                                     : VendorThroughputStatus::BelowEnteredDemand;
}
const char* toString(VendorPowerStatus s) {
  switch (s) { case VendorPowerStatus::Unknown: return "Unknown";
    case VendorPowerStatus::WithinEnteredSupply: return "Within entered supply";
    case VendorPowerStatus::OverEnteredSupply: return "Over entered supply"; }
  return "Unknown";
}
VendorPowerStatus vendorPowerStatus(const Vendor& v) {
  if (v.powerKw <= 0 || v.maxPowerKw <= 0) return VendorPowerStatus::Unknown;
  return v.powerKw <= v.maxPowerKw ? VendorPowerStatus::WithinEnteredSupply
                                   : VendorPowerStatus::OverEnteredSupply;
}
const char* toString(VendorFrontageStatus s) {
  switch (s) { case VendorFrontageStatus::Unknown: return "Unknown";
    case VendorFrontageStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case VendorFrontageStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
VendorFrontageStatus vendorFrontageStatus(const Vendor& v) {
  if (v.minFrontagePerPointM <= 0 || v.servicePoints <= 0)
    return VendorFrontageStatus::Unknown;
  return vendorFrontagePerPointM(v) >= v.minFrontagePerPointM
             ? VendorFrontageStatus::MeetsEnteredMinimum
             : VendorFrontageStatus::BelowEnteredMinimum;
}
const char* toString(VendorQueueStatus s) {
  switch (s) { case VendorQueueStatus::Unknown: return "Unknown";
    case VendorQueueStatus::WithinEnteredMax: return "Within entered max";
    case VendorQueueStatus::OverEnteredMax: return "Over entered max";
    case VendorQueueStatus::NotApplicable: return "Not applicable"; }
  return "Unknown";
}
VendorQueueStatus vendorQueueStatus(const Vendor& v) {
  if (v.queueDepthM <= 0) return VendorQueueStatus::NotApplicable;
  auto cap = vendorQueueCapacityPersons(v);
  if (!cap || v.maxQueuePersons <= 0) return VendorQueueStatus::Unknown;
  return *cap <= v.maxQueuePersons ? VendorQueueStatus::WithinEnteredMax
                                   : VendorQueueStatus::OverEnteredMax;
}
std::string explainVendor(const Vendor& v) {
  return std::string(toString(v.kind)) + " stall '" + v.name + "': footprint " +
         fmt(vendorFootprintM2(v)) + " m2, " + std::to_string(v.servicePoints) +
         " service points, throughput " + fmt(vendorThroughputPerHour(v)) +
         "/h, total capacity " + optFmt(vendorThroughputTotal(v)) + ", power " +
         optFmt(vendorTotalPowerKw(v)) + " kW, throughput status " +
         toString(vendorThroughputStatus(v)) + ". " + kVendorsDisclaimer + ".";
}

std::vector<VendorDiagnostic> validateVendors(const std::vector<Vendor>& items) {
  std::vector<VendorDiagnostic> out;
  auto add = [&](const char* code, const char* level, const Vendor& v, std::string msg) {
    out.push_back({code, level, v.name, std::move(msg)});
  };
  for (size_t i = 0; i < items.size(); ++i) {
    const Vendor& v = items[i];
    if (!v.finite()) { add("non-finite", "error", v, "non-finite figure"); continue; }
    if (v.name.empty()) add("empty-name", "error", v, "vendor has no name");
    if (v.widthM <= 0 || v.depthM <= 0 || v.quantity <= 0 || v.queueDepthM < 0)
      add("invalid-geometry", "error", v, "width/depth/quantity must be > 0");
    if (v.servicePoints <= 0)
      add("no-service-points", "error", v, "stall has no service points");
    if (v.secondsPerCustomer <= 0)
      add("invalid-service-time", "error", v, "seconds per customer must be > 0");
    if (v.base.y < 0) add("base-below-ground", "error", v, "base below ground");
    if (v.expectedCustomers > 0 && v.openHours <= 0)
      add("demand-without-open-hours", "warning", v,
          "entered demand but no open hours: throughput status stays unknown");
    if (vendorThroughputStatus(v) == VendorThroughputStatus::BelowEnteredDemand)
      add("throughput-below-entered-demand", "warning", v,
          "modelled throughput below the entered demand");
    if (vendorPowerStatus(v) == VendorPowerStatus::OverEnteredSupply)
      add("power-over-entered-supply", "warning", v, "entered demand over entered supply");
    if (vendorFrontageStatus(v) == VendorFrontageStatus::BelowEnteredMinimum)
      add("frontage-below-entered-minimum", "warning", v,
          "frontage per point below the entered minimum");
    if (vendorQueueStatus(v) == VendorQueueStatus::OverEnteredMax)
      add("queue-over-entered-max", "warning", v, "queue capacity over the entered max");
    for (size_t j = i + 1; j < items.size(); ++j) {
      if (lower(items[j].name) == lower(v.name) && !v.name.empty())
        add("duplicate-name", "error", v, "duplicate vendor name '" + items[j].name + "'");
      if (items[j].finite() && overlap(v, items[j]))
        add("footprint-overlap", "warning", v, "footprint overlaps '" + items[j].name + "'");
    }
  }
  return out;
}

bool VendorBook::add(Vendor v) {
  if (v.name.empty() || find(v.name)) return false;
  v.id = nextId_++;
  items_.push_back(std::move(v));
  return true;
}
bool VendorBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const Vendor* VendorBook::find(const std::string& name) const {
  for (auto& v : items_) if (lower(v.name) == lower(name)) return &v;
  return nullptr;
}
std::vector<const Vendor*> VendorBook::search(const std::string& text) const {
  std::vector<const Vendor*> out;
  for (auto& v : items_)
    if (text.empty() || modules::containsCi(v.name, text) ||
        modules::containsCi(toString(v.kind), text) ||
        modules::containsCi(vendorKindNameIt(v.kind), text) ||
        modules::containsCi(v.notes, text))
      out.push_back(&v);
  return out;
}
std::vector<const Vendor*> VendorBook::byKind(VendorKind k) const {
  std::vector<const Vendor*> out;
  for (auto& v : items_) if (v.kind == k) out.push_back(&v);
  return out;
}
int VendorBook::totalQuantity() const {
  int n = 0; for (auto& v : items_) n += std::max(0, v.quantity); return n;
}
int VendorBook::totalServicePoints() const {
  int n = 0;
  for (auto& v : items_) n += std::max(0, v.servicePoints) * std::max(0, v.quantity);
  return n;
}
double VendorBook::totalFootprintM2() const {
  double n = 0;
  for (auto& v : items_) n += vendorFootprintM2(v) * std::max(0, v.quantity);
  return n;
}
double VendorBook::totalThroughputPerHour() const {
  double n = 0;
  for (auto& v : items_) n += vendorThroughputPerHour(v) * std::max(0, v.quantity);
  return n;
}
std::optional<double> VendorBook::totalPowerKw() const {
  double n = 0;
  for (auto& v : items_) {
    auto p = vendorTotalPowerKw(v);
    if (!p) return std::nullopt;
    n += *p * std::max(0, v.quantity);
  }
  return n;
}
std::optional<double> VendorBook::totalMassKg() const {
  double n = 0;
  for (auto& v : items_) {
    auto m = vendorTotalMassKg(v);
    if (!m) return std::nullopt;
    n += *m * std::max(0, v.quantity);
  }
  return n;
}
int VendorBook::unknownPowerCount() const {
  int n = 0; for (auto& v : items_) if (!vendorTotalPowerKw(v)) ++n; return n;
}
int VendorBook::unknownMassCount() const {
  int n = 0; for (auto& v : items_) if (!vendorTotalMassKg(v)) ++n; return n;
}
int VendorBook::belowDemandCount() const {
  int n = 0;
  for (auto& v : items_)
    if (vendorThroughputStatus(v) == VendorThroughputStatus::BelowEnteredDemand) ++n;
  return n;
}
std::optional<std::string> VendorBook::busiestVendorName() const {
  const Vendor* best = nullptr;
  for (auto& v : items_)
    if (!best || vendorThroughputPerHour(v) > vendorThroughputPerHour(*best)) best = &v;
  if (!best) return std::nullopt;
  return best->name;
}
std::string VendorBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"vendors\":[";
  bool first = true;
  for (auto& v : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(v.name) + ",\"kind\":" + jsonStr(toString(v.kind)) +
           ",\"x\":" + jsonNum(v.base.x) + ",\"y\":" + jsonNum(v.base.y) +
           ",\"z\":" + jsonNum(v.base.z) + ",\"widthM\":" + jsonNum(v.widthM) +
           ",\"depthM\":" + jsonNum(v.depthM) +
           ",\"servicePoints\":" + jsonNum(v.servicePoints) +
           ",\"secondsPerCustomer\":" + jsonNum(v.secondsPerCustomer) +
           ",\"queueDepthM\":" + jsonNum(v.queueDepthM) +
           ",\"quantity\":" + jsonNum(v.quantity) +
           ",\"expectedCustomers\":" + jsonNum(v.expectedCustomers) +
           ",\"openHours\":" + jsonNum(v.openHours) +
           ",\"powerKw\":" + jsonNum(v.powerKw) +
           ",\"maxPowerKw\":" + jsonNum(v.maxPowerKw) +
           ",\"waterLitresPerHour\":" + jsonNum(v.waterLitresPerHour) +
           ",\"minFrontagePerPointM\":" + jsonNum(v.minFrontagePerPointM) +
           ",\"queueAreaPerPersonM2\":" + jsonNum(v.queueAreaPerPersonM2) +
           ",\"maxQueuePersons\":" + jsonNum(v.maxQueuePersons) +
           ",\"unitMassKg\":" + jsonNum(v.unitMassKg) +
           ",\"fitoutMassKgPerM2\":" + jsonNum(v.fitoutMassKgPerM2) +
           ",\"notes\":" + jsonStr(v.notes) + "}";
  }
  return out + "]}";
}
bool VendorBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("vendors");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'vendors' array";
    return false;
  }
  std::vector<Vendor> next;
  for (auto& j : arr->arr) {
    Vendor v;
    v.name = j.getStr("name");
    if (auto k = vendorKindFromString(j.getStr("kind"))) v.kind = *k;
    v.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    v.widthM = j.getNum("widthM", v.widthM);
    v.depthM = j.getNum("depthM", v.depthM);
    v.servicePoints = static_cast<int>(j.getNum("servicePoints", v.servicePoints));
    v.secondsPerCustomer = j.getNum("secondsPerCustomer", v.secondsPerCustomer);
    v.queueDepthM = j.getNum("queueDepthM", v.queueDepthM);
    v.quantity = static_cast<int>(j.getNum("quantity", v.quantity));
    v.expectedCustomers = static_cast<int>(j.getNum("expectedCustomers"));
    v.openHours = j.getNum("openHours");
    v.powerKw = j.getNum("powerKw");
    v.maxPowerKw = j.getNum("maxPowerKw");
    v.waterLitresPerHour = j.getNum("waterLitresPerHour");
    v.minFrontagePerPointM = j.getNum("minFrontagePerPointM");
    v.queueAreaPerPersonM2 = j.getNum("queueAreaPerPersonM2");
    v.maxQueuePersons = static_cast<int>(j.getNum("maxQueuePersons"));
    v.unitMassKg = j.getNum("unitMassKg");
    v.fitoutMassKgPerM2 = j.getNum("fitoutMassKgPerM2");
    v.notes = j.getStr("notes");
    if (v.name.empty()) { if (error) *error = "vendor without name"; return false; }
    next.push_back(std::move(v));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string VendorBook::scheduleCsv() const {
  std::string out = std::string("# ") + kVendorsDisclaimer + "\n";
  out += "name,kind,quantity,width_m,depth_m,footprint_m2,service_points,"
         "throughput_per_hour,throughput_total,expected_customers,throughput_status,"
         "power_kw,water_litres,mass_kg\n";
  for (auto& v : items_) {
    out += csvCell(v.name) + "," + csvCell(toString(v.kind)) + "," +
           std::to_string(v.quantity) + "," + fmt(v.widthM) + "," + fmt(v.depthM) + "," +
           fmt(vendorFootprintM2(v)) + "," + std::to_string(v.servicePoints) + "," +
           fmt(vendorThroughputPerHour(v)) + "," + optFmt(vendorThroughputTotal(v)) + "," +
           (v.expectedCustomers > 0 ? std::to_string(v.expectedCustomers) : "unknown") + "," +
           csvCell(toString(vendorThroughputStatus(v))) + "," +
           optFmt(vendorTotalPowerKw(v)) + "," + optFmt(vendorTotalWaterLitres(v)) + "," +
           optFmt(vendorTotalMassKg(v)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage17
