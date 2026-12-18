#include "lumen/stage20/accreditation.hpp"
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
bool overlap(const AccreditationDesk& a, const AccreditationDesk& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
int ceilExact(double v) { return static_cast<int>(std::ceil(v - 1e-9)); }
constexpr AccreditationKind kKinds[] = {
    AccreditationKind::ArtistDesk, AccreditationKind::CrewDesk,
    AccreditationKind::MediaDesk, AccreditationKind::VendorDesk,
    AccreditationKind::GuestDesk, AccreditationKind::VolunteerDesk};
}  // namespace

const char* toString(AccreditationKind k) {
  switch (k) {
    case AccreditationKind::ArtistDesk: return "Artist desk";
    case AccreditationKind::CrewDesk: return "Crew desk";
    case AccreditationKind::MediaDesk: return "Media desk";
    case AccreditationKind::VendorDesk: return "Vendor desk";
    case AccreditationKind::GuestDesk: return "Guest desk";
    case AccreditationKind::VolunteerDesk: return "Volunteer desk";
  }
  return "Crew desk";
}
const char* accreditationKindNameIt(AccreditationKind k) {
  switch (k) {
    case AccreditationKind::ArtistDesk: return "Banco artisti";
    case AccreditationKind::CrewDesk: return "Banco equipaggio";
    case AccreditationKind::MediaDesk: return "Banco stampa";
    case AccreditationKind::VendorDesk: return "Banco fornitori";
    case AccreditationKind::GuestDesk: return "Banco ospiti";
    case AccreditationKind::VolunteerDesk: return "Banco volontari";
  }
  return "Banco equipaggio";
}
std::optional<AccreditationKind> accreditationKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : kKinds)
    if (t == lower(toString(k)) || t == lower(accreditationKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<AccreditationKind> suggestAccreditationKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("volunteer") || has("volontari")) return AccreditationKind::VolunteerDesk;
  if (has("media") || has("stampa") || has("press")) return AccreditationKind::MediaDesk;
  if (has("vendor") || has("fornitori") || has("espositori"))
    return AccreditationKind::VendorDesk;
  if (has("guest") || has("ospiti") || has("invitati"))
    return AccreditationKind::GuestDesk;
  if (has("artist") || has("artisti")) return AccreditationKind::ArtistDesk;
  if (has("crew") || has("equipaggio") || has("accredit"))
    return AccreditationKind::CrewDesk;
  return std::nullopt;
}

bool AccreditationDesk::finite() const {
  return std::isfinite(base.x) && std::isfinite(base.y) && std::isfinite(base.z) &&
         std::isfinite(widthM) && std::isfinite(depthM) &&
         std::isfinite(minutesPerPass) && std::isfinite(operatingHours) &&
         std::isfinite(reprintFraction) && std::isfinite(maxUtilisation) &&
         std::isfinite(maxClearanceHours) && std::isfinite(minAreaPerStationM2) &&
         std::isfinite(deskMassKg) && std::isfinite(fitoutMassKg);
}
double accreditationFootprintM2(const AccreditationDesk& d) { return d.widthM * d.depthM; }
double accreditationPerimeterM(const AccreditationDesk& d) {
  return 2 * (d.widthM + d.depthM);
}
std::optional<double> accreditationAreaPerStationM2(const AccreditationDesk& d) {
  if (d.stations <= 0) return std::nullopt;
  return accreditationFootprintM2(d) / d.stations;
}
std::optional<double> accreditationPassesPerHour(const AccreditationDesk& d) {
  if (d.stations <= 0 || d.minutesPerPass <= 0) return std::nullopt;
  return d.stations * 60.0 / d.minutesPerPass;
}
std::optional<double> accreditationCapacityPasses(const AccreditationDesk& d) {
  auto r = accreditationPassesPerHour(d);
  if (!r || d.operatingHours <= 0) return std::nullopt;
  return *r * d.operatingHours;
}
std::optional<double> accreditationUtilisation(const AccreditationDesk& d) {
  auto c = accreditationCapacityPasses(d);
  if (!c || *c <= 0 || d.passesToIssue <= 0) return std::nullopt;
  return d.passesToIssue / *c;
}
std::optional<double> accreditationPassShortfall(const AccreditationDesk& d) {
  auto c = accreditationCapacityPasses(d);
  if (!c || d.passesToIssue <= 0) return std::nullopt;
  return std::max(0.0, d.passesToIssue - *c);
}
std::optional<int> accreditationStationsRequired(const AccreditationDesk& d) {
  if (d.passesToIssue <= 0 || d.minutesPerPass <= 0 || d.operatingHours <= 0)
    return std::nullopt;
  return ceilExact(d.passesToIssue * d.minutesPerPass / (60.0 * d.operatingHours));
}
std::optional<int> accreditationStationShortfall(const AccreditationDesk& d) {
  auto r = accreditationStationsRequired(d);
  if (!r || d.stations <= 0) return std::nullopt;
  return std::max(0, *r - d.stations);
}
std::optional<double> accreditationClearanceHours(const AccreditationDesk& d) {
  auto r = accreditationPassesPerHour(d);
  if (!r || *r <= 0 || d.passesToIssue <= 0) return std::nullopt;
  return d.passesToIssue / *r;
}
std::optional<double> accreditationReprintsExpected(const AccreditationDesk& d) {
  if (!d.reprintEntered || d.passesToIssue <= 0 || d.reprintFraction < 0)
    return std::nullopt;
  return d.passesToIssue * d.reprintFraction;
}
std::optional<int> accreditationStockNeeded(const AccreditationDesk& d) {
  auto r = accreditationReprintsExpected(d);
  if (!r) return std::nullopt;
  return ceilExact(d.passesToIssue + *r);
}
std::optional<int> accreditationStockShortfall(const AccreditationDesk& d) {
  auto n = accreditationStockNeeded(d);
  if (!n || d.passStockEntered <= 0) return std::nullopt;
  return std::max(0, *n - d.passStockEntered);
}
std::optional<double> accreditationPassesPerStaff(const AccreditationDesk& d) {
  if (d.passesToIssue <= 0 || d.staffEntered <= 0) return std::nullopt;
  return static_cast<double>(d.passesToIssue) / d.staffEntered;
}
std::optional<double> accreditationTotalMassKg(const AccreditationDesk& d) {
  if (d.deskMassKg <= 0 || d.fitoutMassKg <= 0) return std::nullopt;
  return d.deskMassKg + d.fitoutMassKg;
}

const char* toString(AccreditationUtilisationStatus s) {
  switch (s) { case AccreditationUtilisationStatus::Unknown: return "Unknown";
    case AccreditationUtilisationStatus::WithinEnteredMax: return "Within entered max";
    case AccreditationUtilisationStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
AccreditationUtilisationStatus accreditationUtilisationStatus(
    const AccreditationDesk& d) {
  auto v = accreditationUtilisation(d);
  if (!v || d.maxUtilisation <= 0) return AccreditationUtilisationStatus::Unknown;
  return *v <= d.maxUtilisation ? AccreditationUtilisationStatus::WithinEnteredMax
                                : AccreditationUtilisationStatus::OverEnteredMax;
}
const char* toString(AccreditationClearanceStatus s) {
  switch (s) { case AccreditationClearanceStatus::Unknown: return "Unknown";
    case AccreditationClearanceStatus::WithinEnteredMax: return "Within entered max";
    case AccreditationClearanceStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
AccreditationClearanceStatus accreditationClearanceStatus(
    const AccreditationDesk& d) {
  auto v = accreditationClearanceHours(d);
  if (!v || d.maxClearanceHours <= 0) return AccreditationClearanceStatus::Unknown;
  return *v <= d.maxClearanceHours ? AccreditationClearanceStatus::WithinEnteredMax
                                   : AccreditationClearanceStatus::OverEnteredMax;
}
const char* toString(AccreditationStockStatus s) {
  switch (s) { case AccreditationStockStatus::Unknown: return "Unknown";
    case AccreditationStockStatus::CoversEnteredNeed: return "Covers entered need";
    case AccreditationStockStatus::BelowEnteredNeed: return "Below entered need"; }
  return "Unknown";
}
AccreditationStockStatus accreditationStockStatus(const AccreditationDesk& d) {
  auto s = accreditationStockShortfall(d);
  if (!s) return AccreditationStockStatus::Unknown;
  return *s == 0 ? AccreditationStockStatus::CoversEnteredNeed
                 : AccreditationStockStatus::BelowEnteredNeed;
}
const char* toString(AccreditationAreaStatus s) {
  switch (s) { case AccreditationAreaStatus::Unknown: return "Unknown";
    case AccreditationAreaStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case AccreditationAreaStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
AccreditationAreaStatus accreditationAreaStatus(const AccreditationDesk& d) {
  auto v = accreditationAreaPerStationM2(d);
  if (!v || d.minAreaPerStationM2 <= 0) return AccreditationAreaStatus::Unknown;
  return *v >= d.minAreaPerStationM2 ? AccreditationAreaStatus::MeetsEnteredMinimum
                                     : AccreditationAreaStatus::BelowEnteredMinimum;
}
std::string explainAccreditation(const AccreditationDesk& d) {
  return std::string(toString(d.kind)) + " '" + d.name + "': " +
         std::to_string(d.stations) + " stations, capacity " +
         optFmt(accreditationCapacityPasses(d)) + " passes/window, utilisation " +
         optFmt(accreditationUtilisation(d)) + ", clearance " +
         optFmt(accreditationClearanceHours(d)) + " h, mass " +
         optFmt(accreditationTotalMassKg(d)) + " kg, utilisation status " +
         toString(accreditationUtilisationStatus(d)) + ". " +
         kAccreditationDisclaimer + ".";
}

std::vector<AccreditationDiagnostic> validateAccreditation(
    const std::vector<AccreditationDesk>& items) {
  std::vector<AccreditationDiagnostic> out;
  auto add = [&](const char* code, const char* level, const AccreditationDesk& d,
                 std::string msg) { out.push_back({code, level, d.name, std::move(msg)}); };
  for (size_t i = 0; i < items.size(); ++i) {
    const AccreditationDesk& d = items[i];
    if (!d.finite()) { add("non-finite", "error", d, "non-finite figure"); continue; }
    if (d.name.empty()) add("empty-name", "error", d, "desk has no name");
    if (d.widthM <= 0 || d.depthM <= 0 || d.quantity <= 0 || d.stations <= 0)
      add("invalid-geometry", "error", d,
          "width/depth/quantity/stations must be > 0");
    if (d.base.y < 0) add("base-below-ground", "error", d, "base below ground");
    if (d.passesToIssue > 0 && d.minutesPerPass <= 0)
      add("passes-without-rate", "warning", d,
          "entered passes but no minutes-per-pass; capacity unknown");
    if (d.passesToIssue > 0 && d.operatingHours <= 0)
      add("passes-without-window", "warning", d,
          "entered passes but no operating window; utilisation unknown");
    if (d.reprintEntered && (d.reprintFraction < 0 || d.reprintFraction > 1))
      add("reprint-fraction-out-of-range", "warning", d,
          "entered reprint fraction is outside 0..1");
    if (d.passStockEntered > 0 && !d.reprintEntered)
      add("stock-without-reprint-figure", "warning", d,
          "entered pass stock but no reprint figure; stock need unknown");
    if (d.maxUtilisation > 1)
      add("utilisation-ceiling-over-one", "warning", d,
          "entered max utilisation exceeds 1");
    if (auto s = accreditationPassShortfall(d); s && *s > 0)
      add("pass-shortfall", "warning", d,
          "entered passes exceed entered-window capacity");
    if (auto s = accreditationStockShortfall(d); s && *s > 0)
      add("stock-shortfall", "warning", d,
          "entered pass stock below the entered need incl. reprints");
    if (accreditationUtilisationStatus(d) ==
        AccreditationUtilisationStatus::OverEnteredMax)
      add("utilisation-over-entered-max", "warning", d,
          "utilisation over the entered ceiling");
    if (accreditationClearanceStatus(d) ==
        AccreditationClearanceStatus::OverEnteredMax)
      add("clearance-over-entered-max", "warning", d,
          "clearance time over the entered ceiling");
    if (accreditationAreaStatus(d) == AccreditationAreaStatus::BelowEnteredMinimum)
      add("area-below-entered-minimum", "warning", d,
          "area per station below the entered minimum");
    for (size_t j = i + 1; j < items.size(); ++j) {
      if (lower(items[j].name) == lower(d.name) && !d.name.empty())
        add("duplicate-name", "error", d, "duplicate desk name '" + items[j].name + "'");
      if (items[j].finite() && overlap(d, items[j]))
        add("footprint-overlap", "warning", d,
            "footprint overlaps '" + items[j].name + "'");
    }
  }
  return out;
}

bool AccreditationBook::add(AccreditationDesk d) {
  if (d.name.empty() || find(d.name)) return false;
  d.id = nextId_++;
  items_.push_back(std::move(d));
  return true;
}
bool AccreditationBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const AccreditationDesk* AccreditationBook::find(const std::string& name) const {
  for (auto& d : items_) if (lower(d.name) == lower(name)) return &d;
  return nullptr;
}
std::vector<const AccreditationDesk*> AccreditationBook::search(
    const std::string& text) const {
  std::vector<const AccreditationDesk*> out;
  for (auto& d : items_)
    if (text.empty() || modules::containsCi(d.name, text) ||
        modules::containsCi(toString(d.kind), text) ||
        modules::containsCi(accreditationKindNameIt(d.kind), text) ||
        modules::containsCi(d.notes, text))
      out.push_back(&d);
  return out;
}
std::vector<const AccreditationDesk*> AccreditationBook::byKind(
    AccreditationKind k) const {
  std::vector<const AccreditationDesk*> out;
  for (auto& d : items_) if (d.kind == k) out.push_back(&d);
  return out;
}
int AccreditationBook::totalQuantity() const {
  int n = 0; for (auto& d : items_) n += std::max(0, d.quantity); return n;
}
int AccreditationBook::totalStations() const {
  int n = 0;
  for (auto& d : items_) n += std::max(0, d.stations) * std::max(0, d.quantity);
  return n;
}
int AccreditationBook::totalPassesToIssue() const {
  int n = 0;
  for (auto& d : items_)
    n += std::max(0, d.passesToIssue) * std::max(0, d.quantity);
  return n;
}
double AccreditationBook::totalFootprintM2() const {
  double n = 0;
  for (auto& d : items_) n += accreditationFootprintM2(d) * std::max(0, d.quantity);
  return n;
}
std::optional<double> AccreditationBook::totalMassKg() const {
  double n = 0;
  for (auto& d : items_) {
    auto v = accreditationTotalMassKg(d);
    if (!v) return std::nullopt;
    n += *v * std::max(0, d.quantity);
  }
  return n;
}
std::optional<double> AccreditationBook::totalCapacityPasses() const {
  double n = 0;
  for (auto& d : items_) {
    auto v = accreditationCapacityPasses(d);
    if (!v) return std::nullopt;
    n += *v * std::max(0, d.quantity);
  }
  return n;
}
int AccreditationBook::unknownMassCount() const {
  int n = 0; for (auto& d : items_) if (!accreditationTotalMassKg(d)) ++n; return n;
}
int AccreditationBook::overUtilisedCount() const {
  int n = 0;
  for (auto& d : items_)
    if (accreditationUtilisationStatus(d) ==
        AccreditationUtilisationStatus::OverEnteredMax) ++n;
  return n;
}
std::optional<std::string> AccreditationBook::largestDeskName() const {
  const AccreditationDesk* best = nullptr;
  for (auto& d : items_)
    if (!best || d.stations > best->stations) best = &d;
  if (!best) return std::nullopt;
  return best->name;
}
std::string AccreditationBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"accreditation\":[";
  bool first = true;
  for (auto& d : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(d.name) + ",\"kind\":" + jsonStr(toString(d.kind)) +
           ",\"x\":" + jsonNum(d.base.x) + ",\"y\":" + jsonNum(d.base.y) +
           ",\"z\":" + jsonNum(d.base.z) + ",\"widthM\":" + jsonNum(d.widthM) +
           ",\"depthM\":" + jsonNum(d.depthM) + ",\"stations\":" + jsonNum(d.stations) +
           ",\"quantity\":" + jsonNum(d.quantity) +
           ",\"passesToIssue\":" + jsonNum(d.passesToIssue) +
           ",\"minutesPerPass\":" + jsonNum(d.minutesPerPass) +
           ",\"operatingHours\":" + jsonNum(d.operatingHours) +
           ",\"passStockEntered\":" + jsonNum(d.passStockEntered) +
           ",\"reprintFraction\":" + jsonNum(d.reprintFraction) +
           ",\"reprintEntered\":" + (d.reprintEntered ? "true" : "false") +
           ",\"staffEntered\":" + jsonNum(d.staffEntered) +
           ",\"maxUtilisation\":" + jsonNum(d.maxUtilisation) +
           ",\"maxClearanceHours\":" + jsonNum(d.maxClearanceHours) +
           ",\"minAreaPerStationM2\":" + jsonNum(d.minAreaPerStationM2) +
           ",\"deskMassKg\":" + jsonNum(d.deskMassKg) +
           ",\"fitoutMassKg\":" + jsonNum(d.fitoutMassKg) +
           ",\"notes\":" + jsonStr(d.notes) + "}";
  }
  return out + "]}";
}
bool AccreditationBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("accreditation");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'accreditation' array";
    return false;
  }
  std::vector<AccreditationDesk> next;
  for (auto& j : arr->arr) {
    AccreditationDesk d;
    d.name = j.getStr("name");
    if (auto k = accreditationKindFromString(j.getStr("kind"))) d.kind = *k;
    d.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    d.widthM = j.getNum("widthM", d.widthM);
    d.depthM = j.getNum("depthM", d.depthM);
    d.stations = static_cast<int>(j.getNum("stations", d.stations));
    d.quantity = static_cast<int>(j.getNum("quantity", d.quantity));
    d.passesToIssue = static_cast<int>(j.getNum("passesToIssue"));
    d.minutesPerPass = j.getNum("minutesPerPass");
    d.operatingHours = j.getNum("operatingHours");
    d.passStockEntered = static_cast<int>(j.getNum("passStockEntered"));
    d.reprintFraction = j.getNum("reprintFraction");
    d.reprintEntered = j.getBool("reprintEntered");
    d.staffEntered = static_cast<int>(j.getNum("staffEntered"));
    d.maxUtilisation = j.getNum("maxUtilisation");
    d.maxClearanceHours = j.getNum("maxClearanceHours");
    d.minAreaPerStationM2 = j.getNum("minAreaPerStationM2");
    d.deskMassKg = j.getNum("deskMassKg");
    d.fitoutMassKg = j.getNum("fitoutMassKg");
    d.notes = j.getStr("notes");
    if (d.name.empty()) { if (error) *error = "desk without name"; return false; }
    next.push_back(std::move(d));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string AccreditationBook::scheduleCsv() const {
  std::string out = std::string("# ") + kAccreditationDisclaimer + "\n";
  out += "name,kind,quantity,stations,footprint_m2,capacity_passes,"
         "utilisation,utilisation_status,clearance_h,stock_needed,mass_kg\n";
  for (auto& d : items_) {
    auto stock = accreditationStockNeeded(d);
    out += csvCell(d.name) + "," + csvCell(toString(d.kind)) + "," +
           std::to_string(d.quantity) + "," + std::to_string(d.stations) + "," +
           fmt(accreditationFootprintM2(d)) + "," +
           optFmt(accreditationCapacityPasses(d)) + "," +
           optFmt(accreditationUtilisation(d)) + "," +
           csvCell(toString(accreditationUtilisationStatus(d))) + "," +
           optFmt(accreditationClearanceHours(d)) + "," +
           (stock ? std::to_string(*stock) : "unknown") + "," +
           optFmt(accreditationTotalMassKg(d)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage20
