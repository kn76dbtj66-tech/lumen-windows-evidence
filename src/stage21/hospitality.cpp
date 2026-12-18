#include "lumen/stage21/hospitality.hpp"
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
bool overlap(const HospitalityUnit& a, const HospitalityUnit& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
int ceilExact(double v) { return static_cast<int>(std::ceil(v - 1e-9)); }
constexpr HospitalityKind kKinds[] = {HospitalityKind::VipLounge, HospitalityKind::GuestLounge, HospitalityKind::SponsorLounge, HospitalityKind::ArtistLounge, HospitalityKind::ViewingSuite, HospitalityKind::FamilyLounge};
}  // namespace

const char* toString(HospitalityKind k) {
  switch (k) {
    case HospitalityKind::VipLounge: return "VIP lounge";
    case HospitalityKind::GuestLounge: return "Guest lounge";
    case HospitalityKind::SponsorLounge: return "Sponsor lounge";
    case HospitalityKind::ArtistLounge: return "Artist lounge";
    case HospitalityKind::ViewingSuite: return "Viewing suite";
    case HospitalityKind::FamilyLounge: return "Family lounge";
  }
  return "VIP lounge";
}
const char* hospitalityKindNameIt(HospitalityKind k) {
  switch (k) {
    case HospitalityKind::VipLounge: return "Lounge VIP";
    case HospitalityKind::GuestLounge: return "Lounge ospiti";
    case HospitalityKind::SponsorLounge: return "Lounge sponsor";
    case HospitalityKind::ArtistLounge: return "Lounge artisti";
    case HospitalityKind::ViewingSuite: return "Suite panoramica";
    case HospitalityKind::FamilyLounge: return "Lounge famiglie";
  }
  return "Lounge VIP";
}
std::optional<HospitalityKind> hospitalityKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : kKinds)
    if (t == lower(toString(k)) || t == lower(hospitalityKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<HospitalityKind> suggestHospitalityKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("vip"))
    return HospitalityKind::VipLounge;
  if (has("guest lounge") || has("lounge ospiti"))
    return HospitalityKind::GuestLounge;
  if (has("sponsor"))
    return HospitalityKind::SponsorLounge;
  if (has("artist lounge") || has("lounge artisti"))
    return HospitalityKind::ArtistLounge;
  if (has("viewing suite") || has("suite panoramica") || has("skybox"))
    return HospitalityKind::ViewingSuite;
  if (has("family") || has("famiglie") || has("kids lounge"))
    return HospitalityKind::FamilyLounge;
  return std::nullopt;
}

bool HospitalityUnit::finite() const {
  return std::isfinite(base.x) &&
         std::isfinite(base.y) &&
         std::isfinite(base.z) &&
         std::isfinite(widthM) &&
         std::isfinite(depthM) &&
         std::isfinite(dwellHours) &&
         std::isfinite(operatingHours) &&
         std::isfinite(guestsPerStaff) &&
         std::isfinite(maxUtilisation) &&
         std::isfinite(maxPeakUtilisation) &&
         std::isfinite(minAreaPerSeatM2) &&
         std::isfinite(powerKw) &&
         std::isfinite(unitMassKg) &&
         std::isfinite(fitoutMassKg);
}

double hospitalityFootprintM2(const HospitalityUnit& u) { return u.widthM * u.depthM; }
double hospitalityPerimeterM(const HospitalityUnit& u) { return 2 * (u.widthM + u.depthM); }
std::optional<double> hospitalityAreaPerSeatM2(const HospitalityUnit& u) {
  if (u.seats <= 0) return std::nullopt;
  return hospitalityFootprintM2(u) / u.seats;
}
std::optional<double> hospitalityAreaPerTableM2(const HospitalityUnit& u) {
  if (u.tables <= 0) return std::nullopt;
  return hospitalityFootprintM2(u) / u.tables;
}
std::optional<double> hospitalitySeatsPerTable(const HospitalityUnit& u) {
  if (u.tables <= 0 || u.seats <= 0) return std::nullopt;
  return static_cast<double>(u.seats) / u.tables;
}
std::optional<double> hospitalityTurnovers(const HospitalityUnit& u) {
  if (u.dwellHours <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.operatingHours / u.dwellHours;
}
std::optional<double> hospitalityCapacityGuests(const HospitalityUnit& u) {
  auto t = hospitalityTurnovers(u);
  if (!t || u.seats <= 0) return std::nullopt;
  return u.seats * *t;
}
std::optional<double> hospitalityUtilisation(const HospitalityUnit& u) {
  auto c = hospitalityCapacityGuests(u);
  if (!c || *c <= 0 || u.expectedGuests <= 0) return std::nullopt;
  return u.expectedGuests / *c;
}
std::optional<double> hospitalityGuestShortfall(const HospitalityUnit& u) {
  auto c = hospitalityCapacityGuests(u);
  if (!c || u.expectedGuests <= 0) return std::nullopt;
  return std::max(0.0, u.expectedGuests - *c);
}
std::optional<int> hospitalitySeatsRequired(const HospitalityUnit& u) {
  if (u.expectedGuests <= 0 || u.dwellHours <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return ceilExact(u.expectedGuests * u.dwellHours / u.operatingHours);
}
std::optional<int> hospitalitySeatShortfall(const HospitalityUnit& u) {
  auto r = hospitalitySeatsRequired(u);
  if (!r || u.seats <= 0) return std::nullopt;
  return std::max(0, *r - u.seats);
}
std::optional<double> hospitalityMeanOccupied(const HospitalityUnit& u) {
  if (u.expectedGuests <= 0 || u.dwellHours <= 0 || u.operatingHours <= 0)
    return std::nullopt;
  return u.expectedGuests * u.dwellHours / u.operatingHours;
}
std::optional<double> hospitalityPeakUtilisation(const HospitalityUnit& u) {
  if (u.peakGuestsEntered <= 0 || u.seats <= 0) return std::nullopt;
  return static_cast<double>(u.peakGuestsEntered) / u.seats;
}
std::optional<int> hospitalityStaffRequired(const HospitalityUnit& u) {
  if (u.peakGuestsEntered <= 0 || u.guestsPerStaff <= 0) return std::nullopt;
  return ceilExact(u.peakGuestsEntered / u.guestsPerStaff);
}
std::optional<int> hospitalityStaffShortfall(const HospitalityUnit& u) {
  auto r = hospitalityStaffRequired(u);
  if (!r || u.staffEntered <= 0) return std::nullopt;
  return std::max(0, *r - u.staffEntered);
}
std::optional<double> hospitalityGuestsPerStaffActual(const HospitalityUnit& u) {
  if (u.peakGuestsEntered <= 0 || u.staffEntered <= 0) return std::nullopt;
  return static_cast<double>(u.peakGuestsEntered) / u.staffEntered;
}
std::optional<double> hospitalityEnergyKwh(const HospitalityUnit& u) {
  if (u.powerKw <= 0 || u.operatingHours <= 0) return std::nullopt;
  return u.powerKw * u.operatingHours;
}
std::optional<double> hospitalityTotalMassKg(const HospitalityUnit& u) {
  if (u.unitMassKg <= 0 || u.fitoutMassKg <= 0) return std::nullopt;
  return u.unitMassKg + u.fitoutMassKg;
}
const char* toString(HospitalityUtilisationStatus s) {
  switch (s) { case HospitalityUtilisationStatus::Unknown: return "Unknown";
    case HospitalityUtilisationStatus::WithinEnteredMax: return "Within entered max";
    case HospitalityUtilisationStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
HospitalityUtilisationStatus hospitalityUtilisationStatus(const HospitalityUnit& u) {
  auto v = hospitalityUtilisation(u);
  if (!v || u.maxUtilisation <= 0) return HospitalityUtilisationStatus::Unknown;
  return *v <= u.maxUtilisation ? HospitalityUtilisationStatus::WithinEnteredMax
                                : HospitalityUtilisationStatus::OverEnteredMax;
}
const char* toString(HospitalityPeakStatus s) {
  switch (s) { case HospitalityPeakStatus::Unknown: return "Unknown";
    case HospitalityPeakStatus::WithinEnteredMax: return "Within entered max";
    case HospitalityPeakStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
HospitalityPeakStatus hospitalityPeakStatus(const HospitalityUnit& u) {
  auto v = hospitalityPeakUtilisation(u);
  if (!v || u.maxPeakUtilisation <= 0) return HospitalityPeakStatus::Unknown;
  return *v <= u.maxPeakUtilisation ? HospitalityPeakStatus::WithinEnteredMax
                                    : HospitalityPeakStatus::OverEnteredMax;
}
const char* toString(HospitalityAreaStatus s) {
  switch (s) { case HospitalityAreaStatus::Unknown: return "Unknown";
    case HospitalityAreaStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case HospitalityAreaStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
HospitalityAreaStatus hospitalityAreaStatus(const HospitalityUnit& u) {
  auto v = hospitalityAreaPerSeatM2(u);
  if (!v || u.minAreaPerSeatM2 <= 0) return HospitalityAreaStatus::Unknown;
  return *v >= u.minAreaPerSeatM2 ? HospitalityAreaStatus::MeetsEnteredMinimum
                                  : HospitalityAreaStatus::BelowEnteredMinimum;
}
const char* toString(HospitalityStaffingStatus s) {
  switch (s) { case HospitalityStaffingStatus::Unknown: return "Unknown";
    case HospitalityStaffingStatus::MeetsEnteredNeed: return "Meets entered need";
    case HospitalityStaffingStatus::BelowEnteredNeed: return "Below entered need"; }
  return "Unknown";
}
HospitalityStaffingStatus hospitalityStaffingStatus(const HospitalityUnit& u) {
  auto s = hospitalityStaffShortfall(u);
  if (!s) return HospitalityStaffingStatus::Unknown;
  return *s == 0 ? HospitalityStaffingStatus::MeetsEnteredNeed
                 : HospitalityStaffingStatus::BelowEnteredNeed;
}
std::string explainHospitality(const HospitalityUnit& u) {
  return std::string(toString(u.kind)) + " '" + u.name + "': " +
         std::to_string(u.seats) + " seats, capacity " +
         optFmt(hospitalityCapacityGuests(u)) + " guests/window, utilisation " +
         optFmt(hospitalityUtilisation(u)) + ", mean occupied " +
         optFmt(hospitalityMeanOccupied(u)) + ", staff required " +
         (hospitalityStaffRequired(u) ? std::to_string(*hospitalityStaffRequired(u))
                                      : std::string("unknown")) +
         ", utilisation status " + toString(hospitalityUtilisationStatus(u)) +
         ". " + kHospitalityDisclaimer + ".";
}

std::vector<HospitalityDiagnostic> validateHospitality(const std::vector<HospitalityUnit>& items) {
  std::vector<HospitalityDiagnostic> out;
  auto add = [&](const char* code, const char* level, const HospitalityUnit& u,
                 std::string msg) { out.push_back({code, level, u.name, std::move(msg)}); };
  for (size_t i = 0; i < items.size(); ++i) {
    const HospitalityUnit& u = items[i];
    if (!u.finite()) { add("non-finite", "error", u, "non-finite figure"); continue; }
    if (u.name.empty()) add("empty-name", "error", u, "unit has no name");
    if (u.widthM <= 0 || u.depthM <= 0 || u.quantity <= 0 || u.seats <= 0)
      add("invalid-geometry", "error", u,
          "width/depth/quantity/seats must be > 0");
    if (u.base.y < 0) add("base-below-ground", "error", u, "base below ground");

    if (u.tables <= 0)
      add("invalid-tables", "error", u, "tables must be > 0");
    if (u.expectedGuests > 0 && u.dwellHours <= 0)
      add("guests-without-dwell", "warning", u, "entered guests but no dwell; capacity unknown");
    if (u.expectedGuests > 0 && u.operatingHours <= 0)
      add("guests-without-window", "warning", u, "entered guests but no operating window; utilisation unknown");
    if (u.dwellHours > 0 && u.operatingHours > 0 && u.dwellHours > u.operatingHours)
      add("dwell-exceeds-window", "warning", u, "entered dwell exceeds the entered window; turnovers below 1");
    if (u.peakGuestsEntered > 0 && u.seats > 0 && u.peakGuestsEntered > u.seats)
      add("peak-exceeds-seats", "warning", u, "entered simultaneous peak exceeds entered seats");
    if (u.peakGuestsEntered > 0 && u.guestsPerStaff <= 0)
      add("peak-without-staff-ratio", "warning", u, "entered peak but no guests-per-staff ratio; staffing unknown");
    if (u.maxUtilisation > 1 || u.maxPeakUtilisation > 1)
      add("utilisation-ceiling-over-one", "warning", u, "an entered max utilisation exceeds 1");
    if (auto s = hospitalityGuestShortfall(u); s && *s > 0)
      add("guest-shortfall", "warning", u, "entered guests exceed entered-window capacity");
    if (auto s = hospitalityStaffShortfall(u); s && *s > 0)
      add("staff-shortfall", "warning", u, "entered staff below staff required at entered ratio");
    if (hospitalityUtilisationStatus(u) == HospitalityUtilisationStatus::OverEnteredMax)
      add("utilisation-over-entered-max", "warning", u, "utilisation over the entered ceiling");
    if (hospitalityPeakStatus(u) == HospitalityPeakStatus::OverEnteredMax)
      add("peak-over-entered-max", "warning", u, "peak utilisation over the entered ceiling");
    if (hospitalityAreaStatus(u) == HospitalityAreaStatus::BelowEnteredMinimum)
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

bool HospitalityBook::add(HospitalityUnit u) {
  if (u.name.empty() || find(u.name)) return false;
  u.id = nextId_++;
  items_.push_back(std::move(u));
  return true;
}
bool HospitalityBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const HospitalityUnit* HospitalityBook::find(const std::string& name) const {
  for (auto& u : items_) if (lower(u.name) == lower(name)) return &u;
  return nullptr;
}
std::vector<const HospitalityUnit*> HospitalityBook::search(const std::string& text) const {
  std::vector<const HospitalityUnit*> out;
  for (auto& u : items_)
    if (text.empty() || modules::containsCi(u.name, text) ||
        modules::containsCi(toString(u.kind), text) ||
        modules::containsCi(hospitalityKindNameIt(u.kind), text) ||
        modules::containsCi(u.notes, text))
      out.push_back(&u);
  return out;
}
std::vector<const HospitalityUnit*> HospitalityBook::byKind(HospitalityKind k) const {
  std::vector<const HospitalityUnit*> out;
  for (auto& u : items_) if (u.kind == k) out.push_back(&u);
  return out;
}
int HospitalityBook::totalQuantity() const {
  int n = 0; for (auto& u : items_) n += std::max(0, u.quantity); return n;
}
int HospitalityBook::totalSeats() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.seats) * std::max(0, u.quantity);
  return n;
}
int HospitalityBook::totalTables() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.tables) * std::max(0, u.quantity);
  return n;
}
int HospitalityBook::totalExpectedGuests() const {
  int n = 0;
  for (auto& u : items_) n += std::max(0, u.expectedGuests) * std::max(0, u.quantity);
  return n;
}
std::optional<double> HospitalityBook::totalMassKg() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = hospitalityTotalMassKg(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> HospitalityBook::totalCapacityGuests() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = hospitalityCapacityGuests(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
std::optional<double> HospitalityBook::totalEnergyKwh() const {
  double n = 0;
  for (auto& u : items_) {
    auto v = hospitalityEnergyKwh(u);
    if (!v) return std::nullopt;
    n += *v * std::max(0, u.quantity);
  }
  return n;
}
double HospitalityBook::totalFootprintM2() const {
  double n = 0;
  for (auto& u : items_) n += hospitalityFootprintM2(u) * std::max(0, u.quantity);
  return n;
}
int HospitalityBook::unknownMassCount() const {
  int n = 0; for (auto& u : items_) if (!hospitalityTotalMassKg(u)) ++n; return n;
}
int HospitalityBook::overUtilisedCount() const {
  int n = 0;
  for (auto& u : items_) if (hospitalityUtilisationStatus(u) == HospitalityUtilisationStatus::OverEnteredMax) ++n;
  return n;
}
std::optional<std::string> HospitalityBook::largestUnitName() const {
  const HospitalityUnit* best = nullptr;
  for (auto& u : items_)
    if (!best || u.seats > best->seats) best = &u;
  if (!best) return std::nullopt;
  return best->name;
}
std::string HospitalityBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"hospitality\":[";
  bool first = true;
  for (auto& u : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(u.name) + ",\"kind\":" + jsonStr(toString(u.kind)) +
           ",\"x\":" + jsonNum(u.base.x) + ",\"y\":" + jsonNum(u.base.y) +
           ",\"z\":" + jsonNum(u.base.z) + ",\"widthM\":" + jsonNum(u.widthM) +
           ",\"depthM\":" + jsonNum(u.depthM) +
           ",\"seats\":" + jsonNum(u.seats) +
           ",\"tables\":" + jsonNum(u.tables) +
           ",\"quantity\":" + jsonNum(u.quantity) +
           ",\"expectedGuests\":" + jsonNum(u.expectedGuests) +
           ",\"peakGuestsEntered\":" + jsonNum(u.peakGuestsEntered) +
           ",\"dwellHours\":" + jsonNum(u.dwellHours) +
           ",\"operatingHours\":" + jsonNum(u.operatingHours) +
           ",\"staffEntered\":" + jsonNum(u.staffEntered) +
           ",\"guestsPerStaff\":" + jsonNum(u.guestsPerStaff) +
           ",\"maxUtilisation\":" + jsonNum(u.maxUtilisation) +
           ",\"maxPeakUtilisation\":" + jsonNum(u.maxPeakUtilisation) +
           ",\"minAreaPerSeatM2\":" + jsonNum(u.minAreaPerSeatM2) +
           ",\"powerKw\":" + jsonNum(u.powerKw) +
           ",\"unitMassKg\":" + jsonNum(u.unitMassKg) +
           ",\"fitoutMassKg\":" + jsonNum(u.fitoutMassKg) +
           ",\"notes\":" + jsonStr(u.notes) + "}";
  }
  return out + "]}";
}
bool HospitalityBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("hospitality");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'hospitality' array";
    return false;
  }
  std::vector<HospitalityUnit> next;
  for (auto& j : arr->arr) {
    HospitalityUnit u;
    u.name = j.getStr("name");
    if (auto k = hospitalityKindFromString(j.getStr("kind"))) u.kind = *k;
    u.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    u.widthM = j.getNum("widthM", u.widthM);
    u.depthM = j.getNum("depthM", u.depthM);
    u.seats = static_cast<int>(j.getNum("seats", u.seats));
    u.tables = static_cast<int>(j.getNum("tables", u.tables));
    u.quantity = static_cast<int>(j.getNum("quantity", u.quantity));
    u.expectedGuests = static_cast<int>(j.getNum("expectedGuests", u.expectedGuests));
    u.peakGuestsEntered = static_cast<int>(j.getNum("peakGuestsEntered", u.peakGuestsEntered));
    u.dwellHours = j.getNum("dwellHours", u.dwellHours);
    u.operatingHours = j.getNum("operatingHours", u.operatingHours);
    u.staffEntered = static_cast<int>(j.getNum("staffEntered", u.staffEntered));
    u.guestsPerStaff = j.getNum("guestsPerStaff", u.guestsPerStaff);
    u.maxUtilisation = j.getNum("maxUtilisation", u.maxUtilisation);
    u.maxPeakUtilisation = j.getNum("maxPeakUtilisation", u.maxPeakUtilisation);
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
std::string HospitalityBook::scheduleCsv() const {
  std::string out = std::string("# ") + kHospitalityDisclaimer + "\n";
  out += "name,kind,quantity,seats,tables,footprint_m2,capacity_guests,utilisation,utilisation_status,peak_utilisation,staff_required,energy_kwh,mass_kg\n";
  for (auto& u : items_) {
    out += csvCell(u.name) + "," +
           csvCell(toString(u.kind)) + "," +
           std::to_string(u.quantity) + "," +
           std::to_string(u.seats) + "," +
           std::to_string(u.tables) + "," +
           fmt(hospitalityFootprintM2(u)) + "," +
           optFmt(hospitalityCapacityGuests(u)) + "," +
           optFmt(hospitalityUtilisation(u)) + "," +
           csvCell(toString(hospitalityUtilisationStatus(u))) + "," +
           optFmt(hospitalityPeakUtilisation(u)) + "," +
           (hospitalityStaffRequired(u) ? std::to_string(*hospitalityStaffRequired(u)) : std::string("unknown")) + "," +
           optFmt(hospitalityEnergyKwh(u)) + "," +
           optFmt(hospitalityTotalMassKg(u)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage21
