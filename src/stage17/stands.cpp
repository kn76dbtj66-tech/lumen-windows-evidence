#include "lumen/stage17/stands.hpp"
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
bool overlap(const Stand& a, const Stand& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (standDepthM(a) + standDepthM(b)) / 2 - 1e-9;
}
}  // namespace

const char* toString(StandKind k) {
  switch (k) {
    case StandKind::Grandstand: return "Grandstand";
    case StandKind::Bleacher: return "Bleacher";
    case StandKind::ViewingPlatform: return "Viewing platform";
    case StandKind::PressPlatform: return "Press platform";
    case StandKind::AccessiblePlatform: return "Accessible platform";
    case StandKind::StandingTerrace: return "Standing terrace";
  }
  return "Grandstand";
}
const char* standKindNameIt(StandKind k) {
  switch (k) {
    case StandKind::Grandstand: return "Tribuna";
    case StandKind::Bleacher: return "Gradinata";
    case StandKind::ViewingPlatform: return "Piattaforma panoramica";
    case StandKind::PressPlatform: return "Piattaforma stampa";
    case StandKind::AccessiblePlatform: return "Piattaforma accessibile";
    case StandKind::StandingTerrace: return "Terrazza in piedi";
  }
  return "Tribuna";
}
std::optional<StandKind> standKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : {StandKind::Grandstand, StandKind::Bleacher, StandKind::ViewingPlatform,
                 StandKind::PressPlatform, StandKind::AccessiblePlatform,
                 StandKind::StandingTerrace})
    if (t == lower(toString(k)) || t == lower(standKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<StandKind> suggestStandKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("accessib") || has("disabil") || has("wheelchair")) return StandKind::AccessiblePlatform;
  if (has("press") || has("stampa") || has("media")) return StandKind::PressPlatform;
  if (has("terrace") || has("terrazza") || has("standing")) return StandKind::StandingTerrace;
  if (has("bleacher") || has("gradinata")) return StandKind::Bleacher;
  if (has("viewing") || has("panoram") || has("platform") || has("piattaforma"))
    return StandKind::ViewingPlatform;
  if (has("grandstand") || has("tribuna")) return StandKind::Grandstand;
  return std::nullopt;
}

bool Stand::finite() const {
  return std::isfinite(base.x) && std::isfinite(base.y) && std::isfinite(base.z) &&
         std::isfinite(widthM) && std::isfinite(rowDepthM) &&
         std::isfinite(firstRowHeightM) && std::isfinite(rowRiseM) &&
         std::isfinite(seatWidthM) && std::isfinite(aisleWidthM) &&
         std::isfinite(maxHeightM) && std::isfinite(minRowDepthM) &&
         std::isfinite(maxRowRiseM) && std::isfinite(maxSlopeDeg) &&
         std::isfinite(structureMassKgPerM2) && std::isfinite(seatMassKg);
}
double standDepthM(const Stand& s) { return std::max(0, s.rows) * s.rowDepthM; }
double standFootprintM2(const Stand& s) { return s.widthM * standDepthM(s); }
double standPerimeterM(const Stand& s) { return 2 * (s.widthM + standDepthM(s)); }
double standTopRowHeightM(const Stand& s) {
  return s.firstRowHeightM + std::max(0, s.rows - 1) * s.rowRiseM;
}
double standSlopeDeg(const Stand& s) {
  if (s.rows <= 1 || s.rowDepthM <= 0) return 0;
  return modules::rad2deg(std::atan2(s.rowRiseM, s.rowDepthM));
}
double standUsableWidthM(const Stand& s) {
  return std::max(0.0, s.widthM - std::max(0, s.aisleCount) * s.aisleWidthM);
}
double standAisleAreaM2(const Stand& s) {
  return std::max(0, s.aisleCount) * s.aisleWidthM * standDepthM(s);
}
int standSeatsPerRow(const Stand& s) {
  if (s.seatWidthM <= 0) return 0;
  return static_cast<int>(std::floor(standUsableWidthM(s) / s.seatWidthM + 1e-9));
}
int standCapacityPersons(const Stand& s) {
  return standSeatsPerRow(s) * std::max(0, s.rows);
}
std::optional<int> standCapacityShortfall(const Stand& s) {
  if (s.requiredCapacity <= 0) return std::nullopt;
  return std::max(0, s.requiredCapacity - standCapacityPersons(s));
}
std::optional<double> standCapacityUtilisation(const Stand& s) {
  if (s.requiredCapacity <= 0) return std::nullopt;
  return double(standCapacityPersons(s)) / s.requiredCapacity;
}
std::optional<double> standTotalMassKg(const Stand& s) {
  if (s.structureMassKgPerM2 <= 0 || s.seatMassKg <= 0) return std::nullopt;
  return s.structureMassKgPerM2 * standFootprintM2(s) +
         s.seatMassKg * standCapacityPersons(s);
}

const char* toString(StandHeightStatus s) {
  switch (s) { case StandHeightStatus::Unknown: return "Unknown";
    case StandHeightStatus::WithinEnteredMax: return "Within entered max";
    case StandHeightStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
StandHeightStatus standHeightStatus(const Stand& s) {
  if (s.maxHeightM <= 0) return StandHeightStatus::Unknown;
  return standTopRowHeightM(s) <= s.maxHeightM ? StandHeightStatus::WithinEnteredMax
                                               : StandHeightStatus::OverEnteredMax;
}
const char* toString(StandRowDepthStatus s) {
  switch (s) { case StandRowDepthStatus::Unknown: return "Unknown";
    case StandRowDepthStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case StandRowDepthStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
StandRowDepthStatus standRowDepthStatus(const Stand& s) {
  if (s.minRowDepthM <= 0) return StandRowDepthStatus::Unknown;
  return s.rowDepthM >= s.minRowDepthM ? StandRowDepthStatus::MeetsEnteredMinimum
                                       : StandRowDepthStatus::BelowEnteredMinimum;
}
const char* toString(StandRiseStatus s) {
  switch (s) { case StandRiseStatus::Unknown: return "Unknown";
    case StandRiseStatus::WithinEnteredMax: return "Within entered max";
    case StandRiseStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
StandRiseStatus standRiseStatus(const Stand& s) {
  if (s.maxRowRiseM <= 0) return StandRiseStatus::Unknown;
  return s.rowRiseM <= s.maxRowRiseM ? StandRiseStatus::WithinEnteredMax
                                     : StandRiseStatus::OverEnteredMax;
}
const char* toString(StandSlopeStatus s) {
  switch (s) { case StandSlopeStatus::Unknown: return "Unknown";
    case StandSlopeStatus::WithinEnteredMax: return "Within entered max";
    case StandSlopeStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
StandSlopeStatus standSlopeStatus(const Stand& s) {
  if (s.maxSlopeDeg <= 0) return StandSlopeStatus::Unknown;
  return standSlopeDeg(s) <= s.maxSlopeDeg ? StandSlopeStatus::WithinEnteredMax
                                           : StandSlopeStatus::OverEnteredMax;
}
const char* toString(StandCapacityStatus s) {
  switch (s) { case StandCapacityStatus::Unknown: return "Unknown";
    case StandCapacityStatus::MeetsEnteredRequirement: return "Meets entered requirement";
    case StandCapacityStatus::BelowEnteredRequirement: return "Below entered requirement"; }
  return "Unknown";
}
StandCapacityStatus standCapacityStatus(const Stand& s) {
  if (s.requiredCapacity <= 0) return StandCapacityStatus::Unknown;
  return standCapacityPersons(s) >= s.requiredCapacity
             ? StandCapacityStatus::MeetsEnteredRequirement
             : StandCapacityStatus::BelowEnteredRequirement;
}
std::string explainStand(const Stand& s) {
  return std::string(toString(s.kind)) + " '" + s.name + "': " +
         std::to_string(standCapacityPersons(s)) + " seats (" +
         std::to_string(standSeatsPerRow(s)) + "/row x " + std::to_string(s.rows) +
         " rows), footprint " + fmt(standFootprintM2(s)) + " m2, top row " +
         fmt(standTopRowHeightM(s)) + " m, slope " + fmt(standSlopeDeg(s)) +
         " deg, mass " + optFmt(standTotalMassKg(s)) + " kg, capacity status " +
         toString(standCapacityStatus(s)) + ". " + kStandsDisclaimer + ".";
}

std::vector<StandDiagnostic> validateStands(const std::vector<Stand>& items) {
  std::vector<StandDiagnostic> out;
  auto add = [&](const char* code, const char* level, const Stand& s, std::string msg) {
    out.push_back({code, level, s.name, std::move(msg)});
  };
  for (size_t i = 0; i < items.size(); ++i) {
    const Stand& s = items[i];
    if (!s.finite()) { add("non-finite", "error", s, "non-finite figure"); continue; }
    if (s.name.empty()) add("empty-name", "error", s, "stand has no name");
    if (s.widthM <= 0 || s.rows <= 0 || s.rowDepthM <= 0 || s.seatWidthM <= 0 ||
        s.quantity <= 0 || s.aisleCount < 0 || s.aisleWidthM < 0 ||
        s.firstRowHeightM < 0 || s.rowRiseM < 0)
      add("invalid-geometry", "error", s, "width/rows/row depth/seat width must be > 0");
    if (s.base.y < 0) add("base-below-ground", "error", s, "base below ground");
    if (standUsableWidthM(s) <= 0 && s.widthM > 0)
      add("aisles-exceed-width", "error", s, "aisles consume the whole width");
    if (standCapacityStatus(s) == StandCapacityStatus::BelowEnteredRequirement)
      add("capacity-below-entered-requirement", "warning", s,
          "capacity below the entered requirement");
    if (standHeightStatus(s) == StandHeightStatus::OverEnteredMax)
      add("height-over-entered-max", "warning", s, "top row over the entered max height");
    if (standRowDepthStatus(s) == StandRowDepthStatus::BelowEnteredMinimum)
      add("row-depth-below-entered-minimum", "warning", s, "row depth below entered minimum");
    if (standSlopeStatus(s) == StandSlopeStatus::OverEnteredMax)
      add("slope-over-entered-max", "warning", s, "tier slope over the entered max");
    for (size_t j = i + 1; j < items.size(); ++j) {
      if (lower(items[j].name) == lower(s.name) && !s.name.empty())
        add("duplicate-name", "error", s, "duplicate stand name '" + items[j].name + "'");
      if (items[j].finite() && overlap(s, items[j]))
        add("footprint-overlap", "warning", s, "footprint overlaps '" + items[j].name + "'");
    }
  }
  return out;
}

bool StandBook::add(Stand s) {
  if (s.name.empty() || find(s.name)) return false;
  s.id = nextId_++;
  items_.push_back(std::move(s));
  return true;
}
bool StandBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const Stand* StandBook::find(const std::string& name) const {
  for (auto& s : items_) if (lower(s.name) == lower(name)) return &s;
  return nullptr;
}
std::vector<const Stand*> StandBook::search(const std::string& text) const {
  std::vector<const Stand*> out;
  for (auto& s : items_)
    if (text.empty() || modules::containsCi(s.name, text) ||
        modules::containsCi(toString(s.kind), text) ||
        modules::containsCi(standKindNameIt(s.kind), text) ||
        modules::containsCi(s.notes, text))
      out.push_back(&s);
  return out;
}
std::vector<const Stand*> StandBook::byKind(StandKind k) const {
  std::vector<const Stand*> out;
  for (auto& s : items_) if (s.kind == k) out.push_back(&s);
  return out;
}
int StandBook::totalQuantity() const {
  int n = 0; for (auto& s : items_) n += std::max(0, s.quantity); return n;
}
int StandBook::totalCapacityPersons() const {
  int n = 0;
  for (auto& s : items_) n += standCapacityPersons(s) * std::max(0, s.quantity);
  return n;
}
double StandBook::totalFootprintM2() const {
  double n = 0;
  for (auto& s : items_) n += standFootprintM2(s) * std::max(0, s.quantity);
  return n;
}
std::optional<double> StandBook::totalMassKg() const {
  double n = 0;
  for (auto& s : items_) {
    auto m = standTotalMassKg(s);
    if (!m) return std::nullopt;
    n += *m * std::max(0, s.quantity);
  }
  return n;
}
int StandBook::unknownMassCount() const {
  int n = 0; for (auto& s : items_) if (!standTotalMassKg(s)) ++n; return n;
}
int StandBook::belowCapacityCount() const {
  int n = 0;
  for (auto& s : items_)
    if (standCapacityStatus(s) == StandCapacityStatus::BelowEnteredRequirement) ++n;
  return n;
}
std::optional<std::string> StandBook::largestStandName() const {
  const Stand* best = nullptr;
  for (auto& s : items_)
    if (!best || standCapacityPersons(s) > standCapacityPersons(*best)) best = &s;
  if (!best) return std::nullopt;
  return best->name;
}
std::string StandBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"stands\":[";
  bool first = true;
  for (auto& s : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(s.name) + ",\"kind\":" + jsonStr(toString(s.kind)) +
           ",\"x\":" + jsonNum(s.base.x) + ",\"y\":" + jsonNum(s.base.y) +
           ",\"z\":" + jsonNum(s.base.z) + ",\"widthM\":" + jsonNum(s.widthM) +
           ",\"rows\":" + jsonNum(s.rows) + ",\"rowDepthM\":" + jsonNum(s.rowDepthM) +
           ",\"firstRowHeightM\":" + jsonNum(s.firstRowHeightM) +
           ",\"rowRiseM\":" + jsonNum(s.rowRiseM) +
           ",\"seatWidthM\":" + jsonNum(s.seatWidthM) +
           ",\"aisleCount\":" + jsonNum(s.aisleCount) +
           ",\"aisleWidthM\":" + jsonNum(s.aisleWidthM) +
           ",\"quantity\":" + jsonNum(s.quantity) +
           ",\"maxHeightM\":" + jsonNum(s.maxHeightM) +
           ",\"minRowDepthM\":" + jsonNum(s.minRowDepthM) +
           ",\"maxRowRiseM\":" + jsonNum(s.maxRowRiseM) +
           ",\"maxSlopeDeg\":" + jsonNum(s.maxSlopeDeg) +
           ",\"requiredCapacity\":" + jsonNum(s.requiredCapacity) +
           ",\"structureMassKgPerM2\":" + jsonNum(s.structureMassKgPerM2) +
           ",\"seatMassKg\":" + jsonNum(s.seatMassKg) +
           ",\"notes\":" + jsonStr(s.notes) + "}";
  }
  return out + "]}";
}
bool StandBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("stands");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'stands' array";
    return false;
  }
  std::vector<Stand> next;
  for (auto& j : arr->arr) {
    Stand s;
    s.name = j.getStr("name");
    if (auto k = standKindFromString(j.getStr("kind"))) s.kind = *k;
    s.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    s.widthM = j.getNum("widthM", s.widthM);
    s.rows = static_cast<int>(j.getNum("rows", s.rows));
    s.rowDepthM = j.getNum("rowDepthM", s.rowDepthM);
    s.firstRowHeightM = j.getNum("firstRowHeightM", s.firstRowHeightM);
    s.rowRiseM = j.getNum("rowRiseM", s.rowRiseM);
    s.seatWidthM = j.getNum("seatWidthM", s.seatWidthM);
    s.aisleCount = static_cast<int>(j.getNum("aisleCount", s.aisleCount));
    s.aisleWidthM = j.getNum("aisleWidthM", s.aisleWidthM);
    s.quantity = static_cast<int>(j.getNum("quantity", s.quantity));
    s.maxHeightM = j.getNum("maxHeightM");
    s.minRowDepthM = j.getNum("minRowDepthM");
    s.maxRowRiseM = j.getNum("maxRowRiseM");
    s.maxSlopeDeg = j.getNum("maxSlopeDeg");
    s.requiredCapacity = static_cast<int>(j.getNum("requiredCapacity"));
    s.structureMassKgPerM2 = j.getNum("structureMassKgPerM2");
    s.seatMassKg = j.getNum("seatMassKg");
    s.notes = j.getStr("notes");
    if (s.name.empty()) { if (error) *error = "stand without name"; return false; }
    next.push_back(std::move(s));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string StandBook::scheduleCsv() const {
  std::string out = std::string("# ") + kStandsDisclaimer + "\n";
  out += "name,kind,quantity,width_m,rows,depth_m,footprint_m2,top_row_m,slope_deg,"
         "seats_per_row,capacity_persons,required_capacity,capacity_status,mass_kg\n";
  for (auto& s : items_) {
    out += csvCell(s.name) + "," + csvCell(toString(s.kind)) + "," +
           std::to_string(s.quantity) + "," + fmt(s.widthM) + "," +
           std::to_string(s.rows) + "," + fmt(standDepthM(s)) + "," +
           fmt(standFootprintM2(s)) + "," + fmt(standTopRowHeightM(s)) + "," +
           fmt(standSlopeDeg(s)) + "," + std::to_string(standSeatsPerRow(s)) + "," +
           std::to_string(standCapacityPersons(s)) + "," +
           (s.requiredCapacity > 0 ? std::to_string(s.requiredCapacity) : "unknown") + "," +
           csvCell(toString(standCapacityStatus(s))) + "," +
           optFmt(standTotalMassKg(s)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage17
