#include "lumen/stage21/catering.hpp"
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
bool overlap(const CateringUnit& a, const CateringUnit& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
int ceilExact(double v) { return static_cast<int>(std::ceil(v - 1e-9)); }
constexpr CateringKind kKinds[] = {CateringKind::CrewDining, CateringKind::ArtistDining, CateringKind::KitchenServery, CateringKind::CoffeePoint, CateringKind::PackedMealPoint, CateringKind::NightCatering};
}  // namespace

const char* toString(CateringKind k) {
  switch (k) {
    case CateringKind::CrewDining: return "Crew dining";
    case CateringKind::ArtistDining: return "Artist dining";
    case CateringKind::KitchenServery: return "Kitchen servery";
    case CateringKind::CoffeePoint: return "Coffee point";
    case CateringKind::PackedMealPoint: return "Packed-meal point";
    case CateringKind::NightCatering: return "Night catering";
  }
  return "Crew dining";
}
const char* cateringKindNameIt(CateringKind k) {
  switch (k) {
    case CateringKind::CrewDining: return "Mensa crew";
    case CateringKind::ArtistDining: return "Mensa artisti";
    case CateringKind::KitchenServery: return "Linea di servizio";
    case CateringKind::CoffeePoint: return "Punto caffe";
    case CateringKind::PackedMealPoint: return "Punto pasti confezionati";
    case CateringKind::NightCatering: return "Catering notturno";
  }
  return "Mensa crew";
}
std::optional<CateringKind> cateringKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : kKinds)
    if (t == lower(toString(k)) || t == lower(cateringKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<CateringKind> suggestCateringKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("crew dining") || has("mensa crew") || has("crew canteen"))
    return CateringKind::CrewDining;
  if (has("artist dining") || has("mensa artisti"))
    return CateringKind::ArtistDining;
  if (has("servery") || has("linea di servizio") || has("serving line"))
    return CateringKind::KitchenServery;
  if (has("coffee") || has("caffe") || has("espresso"))
    return CateringKind::CoffeePoint;
  if (has("packed meal") || has("pasti confezionati") || has("lunch box") || has("cestini"))
    return CateringKind::PackedMealPoint;
  if (has("night catering") || has("catering notturno") || has("overnight catering"))
    return CateringKind::NightCatering;
  return std::nullopt;
}

bool CateringUnit::finite() const {
  return std::isfinite(base.x) &&
         std::isfinite(base.y) &&
         std::isfinite(base.z) &&
         std::isfinite(widthM) &&
         std::isfinite(depthM) &&
         std::isfinite(dwellMinutes) &&
         std::isfinite(operatingHours) &&
         std::isfinite(secondsPerMeal) &&
         std::isfinite(maxSeatUtilisation) &&
         std::isfinite(maxServeryUtilisation) &&
         std::isfinite(minAreaPerSeatM2) &&
         std::isfinite(powerKw) &&
         std::isfinite(unitMassKg) &&
         std::isfinite(fitoutMassKg);
}

double cateringFootprintM2(const CateringUnit& u) { return u.widthM * u.depthM; }
double cateringPerimeterM(const CateringUnit& u) { return 2 * (u.widthM + u.depthM); }
std::optional<double> cateringAreaPerSeatM2(const CateringUnit& u) {
  if (u.seats <= 0) return std::nullopt;
  return cateringFootprintM2(u) / u.seats;
}
std::optional<double> cateringSeatTurnovers(const CateringUnit& u) {
  if (u.dwellMinutes <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.operatingHours * 60.0 / u.dwellMinutes;
}
std::optional<double> cateringSeatCapacityMeals(const CateringUnit& u) {
  auto t = cateringSeatTurnovers(u);
  if (!t || u.seats <= 0) return std::nullopt;
  return u.seats * *t;
}
std::optional<double> cateringSeatUtilisation(const CateringUnit& u) {
  auto c = cateringSeatCapacityMeals(u);
  if (!c || *c <= 0 || u.expectedMeals <= 0) return std::nullopt;
  return u.expectedMeals / *c;
}
std::optional<double> cateringMealShortfall(const CateringUnit& u) {
  auto c = cateringSeatCapacityMeals(u);
  if (!c || u.expectedMeals <= 0) return std::nullopt;
  return std::max(0.0, u.expectedMeals - *c);
}
std::optional<int> cateringSeatsRequired(const CateringUnit& u) {
  if (u.expectedMeals <= 0 || u.dwellMinutes <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return ceilExact(u.expectedMeals * u.dwellMinutes / (u.operatingHours * 60.0));
}
std::optional<int> cateringSeatShortfall(const CateringUnit& u) {
  auto r = cateringSeatsRequired(u);
  if (!r || u.seats <= 0) return std::nullopt;
  return std::max(0, *r - u.seats);
}
std::optional<double> cateringMeanOccupiedSeats(const CateringUnit& u) {
  if (u.expectedMeals <= 0 || u.dwellMinutes <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return u.expectedMeals * u.dwellMinutes / (u.operatingHours * 60.0);
}
std::optional<double> cateringPeakSeatUtilisation(const CateringUnit& u) {
  if (u.peakDinersEntered <= 0 || u.seats <= 0) return std::nullopt;
  return static_cast<double>(u.peakDinersEntered) / u.seats;
}
std::optional<double> cateringServeryCapacityMeals(const CateringUnit& u) {
  if (u.servingPoints <= 0 || u.secondsPerMeal <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return u.servingPoints * u.operatingHours * 3600.0 / u.secondsPerMeal;
}
std::optional<double> cateringServeryUtilisation(const CateringUnit& u) {
  auto c = cateringServeryCapacityMeals(u);
  if (!c || *c <= 0 || u.expectedMeals <= 0) return std::nullopt;
  return u.expectedMeals / *c;
}
std::optional<int> cateringServingPointsRequired(const CateringUnit& u) {
  if (u.expectedMeals <= 0 || u.secondsPerMeal <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return ceilExact(u.expectedMeals * u.secondsPerMeal / (u.operatingHours * 3600.0));
}
std::optional<int> cateringServingPointShortfall(const CateringUnit& u) {
  auto r = cateringServingPointsRequired(u);
  if (!r || u.servingPoints <= 0) return std::nullopt;
  return std::max(0, *r - u.servingPoints);
}
std::optional<double> cateringEnergyKwh(const CateringUnit& u) {
  if (u.powerKw <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.powerKw * u.operatingHours;
}
std::optional<double> cateringTotalMassKg(const CateringUnit& u) {
  if (u.unitMassKg <= 0 || u.fitoutMassKg <= 0) return std::nullopt;
  return u.unitMassKg + u.fitoutMassKg;
}
const char* toString(CateringSeatStatus s) {
  switch (s) { case CateringSeatStatus::Unknown: return "Unknown";
    case CateringSeatStatus::WithinEnteredMax: return "Within entered max";
    case CateringSeatStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
CateringSeatStatus cateringSeatStatus(const CateringUnit& u) {
  auto v = cateringSeatUtilisation(u);
  if (!v || u.maxSeatUtilisation <= 0) return CateringSeatStatus::Unknown;
  return *v <= u.maxSeatUtilisation ? CateringSeatStatus::WithinEnteredMax
                                    : CateringSeatStatus::OverEnteredMax;
}
const char* toString(CateringServeryStatus s) {
  switch (s) { case CateringServeryStatus::Unknown: return "Unknown";
    case CateringServeryStatus::WithinEnteredMax: return "Within entered max";
    case CateringServeryStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
CateringServeryStatus cateringServeryStatus(const CateringUnit& u) {
  auto v = cateringServeryUtilisation(u);
  if (!v || u.maxServeryUtilisation <= 0) return CateringServeryStatus::Unknown;
  return *v <= u.maxServeryUtilisation ? CateringServeryStatus::WithinEnteredMax
                                       : CateringServeryStatus::OverEnteredMax;
}
const char* toString(CateringAreaStatus s) {
  switch (s) { case CateringAreaStatus::Unknown: return "Unknown";
    case CateringAreaStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case CateringAreaStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
CateringAreaStatus cateringAreaStatus(const CateringUnit& u) {
  auto v = cateringAreaPerSeatM2(u);
  if (!v || u.minAreaPerSeatM2 <= 0) return CateringAreaStatus::Unknown;
  return *v >= u.minAreaPerSeatM2 ? CateringAreaStatus::MeetsEnteredMinimum
                                  : CateringAreaStatus::BelowEnteredMinimum;
}
std::string explainCatering(const CateringUnit& u) {
  return std::string(toString(u.kind)) + " '" + u.name + "': " +
         std::to_string(u.seats) + " seats, seat capacity " +
         optFmt(cateringSeatCapacityMeals(u)) + " meals/window, seat utilisation " +
         optFmt(cateringSeatUtilisation(u)) + ", servery utilisation " +
         optFmt(cateringServeryUtilisation(u)) + ", mass " +
         optFmt(cateringTotalMassKg(u)) + " kg, seat status " +
         toString(cateringSeatStatus(u)) + ". " + kCateringDisclaimer + ".";
}

std::vector<CateringDiagnostic> validateCatering(const std::vector<CateringUnit>& items) {
  std::vector<CateringDiagnostic> out;
  auto add = [&](const char* code, const char* level, const CateringUnit& u,
                 std::string msg) { out.push_back({code, level, u.name, std::move(msg)}); };
  for (size_t i = 0; i < items.size(); ++i) {
    const CateringUnit& u = items[i];
    if (!u.finite()) { add("non-finite", "error", u, "non-finite figure"); continue; }
    if (u.name.empty()) add("empty-name", "error", u, "unit has no name");
    if (u.widthM <= 0 || u.depthM <= 0 || u.quantity <= 0 || u.seats <= 0)
      add("invalid-geometry", "error", u,
          "width/depth/quantity/seats must be > 0");
    if (u.base.y < 0) add("base-below-ground", "error", u, "base below ground");

    if (u.servingPoints <= 0)
      add("invalid-serving-points", "error", u, "serving points must be > 0");
    if (u.expectedMeals > 0 && u.dwellMinutes <= 0)
      add("meals-without-dwell", "warning", u, "entered meals but no seat dwell; seat capacity unknown");
    if (u.expectedMeals > 0 && u.operatingHours <= 0)
      add("meals-without-window", "warning", u, "entered meals but no operating window; utilisation unknown");
    if (u.expectedMeals > 0 && u.secondsPerMeal <= 0)
      add("meals-without-servery-rate", "warning", u, "entered meals but no seconds per meal; servery capacity unknown");
    if (u.dwellMinutes > 0 && u.operatingHours > 0 && u.dwellMinutes > u.operatingHours * 60.0)
      add("dwell-exceeds-window", "warning", u, "entered dwell exceeds the entered window; turnovers below 1");
    if (u.peakDinersEntered > 0 && u.seats > 0 && u.peakDinersEntered > u.seats)
      add("peak-exceeds-seats", "warning", u, "entered simultaneous peak exceeds entered seats");
    if (u.maxSeatUtilisation > 1 || u.maxServeryUtilisation > 1)
      add("utilisation-ceiling-over-one", "warning", u, "an entered max utilisation exceeds 1");
    if (auto s = cateringMealShortfall(u); s && *s > 0)
      add("meal-shortfall", "warning", u, "entered meals exceed entered-window seat capacity");
    if (auto s = cateringServingPointShortfall(u); s && *s > 0)
      add("serving-point-shortfall", "warning", u, "entered meals need more serving points at entered rate");
    if (cateringSeatStatus(u) == CateringSeatStatus::OverEnteredMax)
      add("seat-utilisation-over-entered-max", "warning", u, "seat utilisation over the entered ceiling");
    if (cateringServeryStatus(u) == CateringServeryStatus::OverEnteredMax)
      add("servery-utilisation-over-entered-max", "warning", u, "servery utilisation over the entered ceiling");
    if (cateringAreaStatus(u) == CateringAreaStatus::BelowEnteredMinimum)
      add("area-below-entered-minimum", "warning", u, "area per seat below the entered minimum");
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

bool CateringBook::add(CateringUnit u) {
  if (u.name.empty() || find(u.name)) return false;
  u.id = nextId_++;
  items_.push_back(std::move(u));
  return true;
}
bool CateringBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const CateringUnit* CateringBook::find(const std::string& name) const {
  for (auto& u : items_) if (lower(u.name) == lower(name)) return &u;
  return nullptr;
}
std::vector<const CateringUnit*> CateringBook::search(const std::string& text) const {
  std::vector<const CateringUnit*> out;
  for (auto& u : items_)
    if (text.empty() || modules::containsCi(u.name, text) ||
        modules::containsCi(toString(u.kind), text) ||
        modules::containsCi(cateringKindNameIt(u.kind), text) ||
        modules::containsCi(u.notes, text))
      out.push_back(&u);
  return out;
}
std::vector<const CateringUnit*> CateringBook::byKind(CateringKind k) const {
  std::vector<const CateringUnit*> out;
  for (auto& u : items_) if (u.kind == k) out.push_back(&u);
  return out;
}
int CateringBook::totalQuantity() const {
  int n = 0; for (auto& u : items_) n += std::max(0, u.quantity); return n;
}
int CateringBook::totalSeats() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.seats) * std::max(0, u.quantity);
  return n;
}
int CateringBook::totalServingPoints() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.servingPoints) * std::max(0, u.quantity);
  return n;
}
int CateringBook::totalExpectedMeals() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.expectedMeals) * std::max(0, u.quantity);
  return n;
}
std::optional<double> CateringBook::totalMassKg() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = cateringTotalMassKg(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> CateringBook::totalSeatCapacityMeals() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = cateringSeatCapacityMeals(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> CateringBook::totalEnergyKwh() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = cateringEnergyKwh(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
double CateringBook::totalFootprintM2() const {
  double n = 0;
  for (auto& u : items_) n += cateringFootprintM2(u) * std::max(0, u.quantity);
  return n;
}
int CateringBook::unknownMassCount() const {
  int n = 0; for (auto& u : items_) if (!cateringTotalMassKg(u)) ++n; return n;
}
int CateringBook::overUtilisedCount() const {
  int n = 0;
  for (auto& u : items_) if (cateringSeatStatus(u) == CateringSeatStatus::OverEnteredMax) ++n;
  return n;
}
std::optional<std::string> CateringBook::largestUnitName() const {
  const CateringUnit* best = nullptr;
  for (auto& u : items_)
    if (!best || u.seats > best->seats) best = &u;
  if (!best) return std::nullopt;
  return best->name;
}
std::string CateringBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"catering\":[";
  bool first = true;
  for (auto& u : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(u.name) + ",\"kind\":" + jsonStr(toString(u.kind)) +
           ",\"x\":" + jsonNum(u.base.x) + ",\"y\":" + jsonNum(u.base.y) +
           ",\"z\":" + jsonNum(u.base.z) + ",\"widthM\":" + jsonNum(u.widthM) +
           ",\"depthM\":" + jsonNum(u.depthM) +
           ",\"seats\":" + jsonNum(u.seats) +
           ",\"servingPoints\":" + jsonNum(u.servingPoints) +
           ",\"quantity\":" + jsonNum(u.quantity) +
           ",\"expectedMeals\":" + jsonNum(u.expectedMeals) +
           ",\"peakDinersEntered\":" + jsonNum(u.peakDinersEntered) +
           ",\"dwellMinutes\":" + jsonNum(u.dwellMinutes) +
           ",\"operatingHours\":" + jsonNum(u.operatingHours) +
           ",\"secondsPerMeal\":" + jsonNum(u.secondsPerMeal) +
           ",\"maxSeatUtilisation\":" + jsonNum(u.maxSeatUtilisation) +
           ",\"maxServeryUtilisation\":" + jsonNum(u.maxServeryUtilisation) +
           ",\"minAreaPerSeatM2\":" + jsonNum(u.minAreaPerSeatM2) +
           ",\"powerKw\":" + jsonNum(u.powerKw) +
           ",\"unitMassKg\":" + jsonNum(u.unitMassKg) +
           ",\"fitoutMassKg\":" + jsonNum(u.fitoutMassKg) +
           ",\"notes\":" + jsonStr(u.notes) + "}";
  }
  return out + "]}";
}
bool CateringBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("catering");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'catering' array";
    return false;
  }
  std::vector<CateringUnit> next;
  for (auto& j : arr->arr) {
    CateringUnit u;
    u.name = j.getStr("name");
    if (auto k = cateringKindFromString(j.getStr("kind"))) u.kind = *k;
    u.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    u.widthM = j.getNum("widthM", u.widthM);
    u.depthM = j.getNum("depthM", u.depthM);
    u.seats = static_cast<int>(j.getNum("seats", u.seats));
    u.servingPoints = static_cast<int>(j.getNum("servingPoints", u.servingPoints));
    u.quantity = static_cast<int>(j.getNum("quantity", u.quantity));
    u.expectedMeals = static_cast<int>(j.getNum("expectedMeals", u.expectedMeals));
    u.peakDinersEntered = static_cast<int>(j.getNum("peakDinersEntered", u.peakDinersEntered));
    u.dwellMinutes = j.getNum("dwellMinutes", u.dwellMinutes);
    u.operatingHours = j.getNum("operatingHours", u.operatingHours);
    u.secondsPerMeal = j.getNum("secondsPerMeal", u.secondsPerMeal);
    u.maxSeatUtilisation = j.getNum("maxSeatUtilisation", u.maxSeatUtilisation);
    u.maxServeryUtilisation = j.getNum("maxServeryUtilisation", u.maxServeryUtilisation);
    u.minAreaPerSeatM2 = j.getNum("minAreaPerSeatM2", u.minAreaPerSeatM2);
    u.powerKw = j.getNum("powerKw", u.powerKw);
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
std::string CateringBook::scheduleCsv() const {
  std::string out = std::string("# ") + kCateringDisclaimer + "\n";
  out += "name,kind,quantity,seats,serving_points,footprint_m2,seat_capacity_meals,seat_utilisation,seat_status,servery_utilisation,energy_kwh,mass_kg\n";
  for (auto& u : items_) {
    out += csvCell(u.name) + "," +
           csvCell(toString(u.kind)) + "," +
           std::to_string(u.quantity) + "," +
           std::to_string(u.seats) + "," +
           std::to_string(u.servingPoints) + "," +
           fmt(cateringFootprintM2(u)) + "," +
           optFmt(cateringSeatCapacityMeals(u)) + "," +
           optFmt(cateringSeatUtilisation(u)) + "," +
           csvCell(toString(cateringSeatStatus(u))) + "," +
           optFmt(cateringServeryUtilisation(u)) + "," +
           optFmt(cateringEnergyKwh(u)) + "," +
           optFmt(cateringTotalMassKg(u)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage21
