#include "lumen/stage20/camping.hpp"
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
bool overlap(const CampingZone& a, const CampingZone& b) {
  return std::abs(a.base.x - b.base.x) < (a.widthM + b.widthM) / 2 - 1e-9 &&
         std::abs(a.base.z - b.base.z) < (a.depthM + b.depthM) / 2 - 1e-9;
}
int ceilExact(double v) { return static_cast<int>(std::ceil(v - 1e-9)); }
constexpr CampingKind kKinds[] = {CampingKind::TentPitch, CampingKind::CampervanPitch,
    CampingKind::GlampingUnit, CampingKind::CrewCamping,
    CampingKind::AccessiblePitch, CampingKind::FamilyPitch};
}  // namespace

const char* toString(CampingKind k) {
  switch (k) {
    case CampingKind::TentPitch: return "Tent pitch";
    case CampingKind::CampervanPitch: return "Campervan pitch";
    case CampingKind::GlampingUnit: return "Glamping unit";
    case CampingKind::CrewCamping: return "Crew camping";
    case CampingKind::AccessiblePitch: return "Accessible pitch";
    case CampingKind::FamilyPitch: return "Family pitch";
  }
  return "Tent pitch";
}
const char* campingKindNameIt(CampingKind k) {
  switch (k) {
    case CampingKind::TentPitch: return "Piazzola tenda";
    case CampingKind::CampervanPitch: return "Piazzola camper";
    case CampingKind::GlampingUnit: return "Unita glamping";
    case CampingKind::CrewCamping: return "Campeggio equipaggio";
    case CampingKind::AccessiblePitch: return "Piazzola accessibile";
    case CampingKind::FamilyPitch: return "Piazzola famiglia";
  }
  return "Piazzola tenda";
}
std::optional<CampingKind> campingKindFromString(const std::string& s) {
  const std::string t = lower(s);
  for (auto k : kKinds)
    if (t == lower(toString(k)) || t == lower(campingKindNameIt(k))) return k;
  return std::nullopt;
}
std::optional<CampingKind> suggestCampingKind(const std::string& label) {
  const std::string t = lower(label);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("glamping")) return CampingKind::GlampingUnit;
  if (has("camper") || has("motorhome") || has("roulotte"))
    return CampingKind::CampervanPitch;
  if (has("accessible") || has("accessibile") || has("disabili"))
    return CampingKind::AccessiblePitch;
  if (has("family") || has("famiglia") || has("famiglie"))
    return CampingKind::FamilyPitch;
  if (has("crew") || has("equipaggio")) return CampingKind::CrewCamping;
  if (has("tent") || has("tenda") || has("tende") || has("camping") ||
      has("campeggio"))
    return CampingKind::TentPitch;
  return std::nullopt;
}

bool CampingZone::finite() const {
  return std::isfinite(base.x) && std::isfinite(base.y) && std::isfinite(base.z) &&
         std::isfinite(widthM) && std::isfinite(depthM) &&
         std::isfinite(nights) && std::isfinite(hookupsPerPitch) &&
         std::isfinite(waterLitresPerCamperNight) && std::isfinite(tankLitres) &&
         std::isfinite(powerKw) && std::isfinite(hoursPerNight) &&
         std::isfinite(maxUtilisation) && std::isfinite(minAreaPerPitchM2) &&
         std::isfinite(maxDistanceM) && std::isfinite(distanceToArenaM) &&
         std::isfinite(infrastructureMassKg) && std::isfinite(fitoutMassKg);
}
double campingFootprintM2(const CampingZone& z) { return z.widthM * z.depthM; }
double campingPerimeterM(const CampingZone& z) { return 2 * (z.widthM + z.depthM); }
std::optional<double> campingAreaPerPitchM2(const CampingZone& z) {
  if (z.pitches <= 0) return std::nullopt;
  return campingFootprintM2(z) / z.pitches;
}
std::optional<int> campingCapacityPersons(const CampingZone& z) {
  if (z.pitches <= 0 || z.personsPerPitch <= 0) return std::nullopt;
  return z.pitches * z.personsPerPitch;
}
std::optional<double> campingUtilisation(const CampingZone& z) {
  auto c = campingCapacityPersons(z);
  if (!c || *c <= 0 || z.expectedCampers <= 0) return std::nullopt;
  return static_cast<double>(z.expectedCampers) / *c;
}
std::optional<int> campingCamperShortfall(const CampingZone& z) {
  auto c = campingCapacityPersons(z);
  if (!c || z.expectedCampers <= 0) return std::nullopt;
  return std::max(0, z.expectedCampers - *c);
}
std::optional<int> campingPitchesRequired(const CampingZone& z) {
  if (z.expectedCampers <= 0 || z.personsPerPitch <= 0) return std::nullopt;
  return ceilExact(static_cast<double>(z.expectedCampers) / z.personsPerPitch);
}
std::optional<int> campingPitchShortfall(const CampingZone& z) {
  auto r = campingPitchesRequired(z);
  if (!r || z.pitches <= 0) return std::nullopt;
  return std::max(0, *r - z.pitches);
}
std::optional<double> campingAreaPerCamperM2(const CampingZone& z) {
  if (z.expectedCampers <= 0) return std::nullopt;
  return campingFootprintM2(z) / z.expectedCampers;
}
std::optional<double> campingCamperNights(const CampingZone& z) {
  if (z.expectedCampers <= 0 || z.nights <= 0) return std::nullopt;
  return z.expectedCampers * z.nights;
}
std::optional<double> campingWaterLitres(const CampingZone& z) {
  auto n = campingCamperNights(z);
  if (!n || z.waterLitresPerCamperNight <= 0) return std::nullopt;
  return *n * z.waterLitresPerCamperNight;
}
std::optional<int> campingTankfulsRequired(const CampingZone& z) {
  auto w = campingWaterLitres(z);
  if (!w || z.tankLitres <= 0) return std::nullopt;
  return ceilExact(*w / z.tankLitres);
}
std::optional<double> campingEnergyKwh(const CampingZone& z) {
  if (z.powerKw <= 0 || z.hoursPerNight <= 0 || z.nights <= 0) return std::nullopt;
  return z.powerKw * z.hoursPerNight * z.nights;
}
std::optional<int> campingHookupsRequired(const CampingZone& z) {
  if (z.pitches <= 0 || z.hookupsPerPitch <= 0) return std::nullopt;
  return ceilExact(z.pitches * z.hookupsPerPitch);
}
std::optional<int> campingHookupShortfall(const CampingZone& z) {
  auto r = campingHookupsRequired(z);
  if (!r || z.hookupsEntered <= 0) return std::nullopt;
  return std::max(0, *r - z.hookupsEntered);
}
std::optional<double> campingTotalMassKg(const CampingZone& z) {
  if (z.infrastructureMassKg <= 0 || z.fitoutMassKg <= 0) return std::nullopt;
  return z.infrastructureMassKg + z.fitoutMassKg;
}

const char* toString(CampingUtilisationStatus s) {
  switch (s) { case CampingUtilisationStatus::Unknown: return "Unknown";
    case CampingUtilisationStatus::WithinEnteredMax: return "Within entered max";
    case CampingUtilisationStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
CampingUtilisationStatus campingUtilisationStatus(const CampingZone& z) {
  auto v = campingUtilisation(z);
  if (!v || z.maxUtilisation <= 0) return CampingUtilisationStatus::Unknown;
  return *v <= z.maxUtilisation ? CampingUtilisationStatus::WithinEnteredMax
                                : CampingUtilisationStatus::OverEnteredMax;
}
const char* toString(CampingAreaStatus s) {
  switch (s) { case CampingAreaStatus::Unknown: return "Unknown";
    case CampingAreaStatus::MeetsEnteredMinimum: return "Meets entered minimum";
    case CampingAreaStatus::BelowEnteredMinimum: return "Below entered minimum"; }
  return "Unknown";
}
CampingAreaStatus campingAreaStatus(const CampingZone& z) {
  auto v = campingAreaPerPitchM2(z);
  if (!v || z.minAreaPerPitchM2 <= 0) return CampingAreaStatus::Unknown;
  return *v >= z.minAreaPerPitchM2 ? CampingAreaStatus::MeetsEnteredMinimum
                                   : CampingAreaStatus::BelowEnteredMinimum;
}
const char* toString(CampingHookupStatus s) {
  switch (s) { case CampingHookupStatus::Unknown: return "Unknown";
    case CampingHookupStatus::MeetsEnteredNeed: return "Meets entered need";
    case CampingHookupStatus::BelowEnteredNeed: return "Below entered need"; }
  return "Unknown";
}
CampingHookupStatus campingHookupStatus(const CampingZone& z) {
  auto s = campingHookupShortfall(z);
  if (!s) return CampingHookupStatus::Unknown;
  return *s == 0 ? CampingHookupStatus::MeetsEnteredNeed
                 : CampingHookupStatus::BelowEnteredNeed;
}
const char* toString(CampingDistanceStatus s) {
  switch (s) { case CampingDistanceStatus::Unknown: return "Unknown";
    case CampingDistanceStatus::WithinEnteredMax: return "Within entered max";
    case CampingDistanceStatus::OverEnteredMax: return "Over entered max"; }
  return "Unknown";
}
CampingDistanceStatus campingDistanceStatus(const CampingZone& z) {
  if (!z.distanceEntered || z.maxDistanceM <= 0)
    return CampingDistanceStatus::Unknown;
  return z.distanceToArenaM <= z.maxDistanceM
             ? CampingDistanceStatus::WithinEnteredMax
             : CampingDistanceStatus::OverEnteredMax;
}
std::string explainCamping(const CampingZone& z) {
  auto cap = campingCapacityPersons(z);
  return std::string(toString(z.kind)) + " '" + z.name + "': " +
         std::to_string(z.pitches) + " pitches, capacity " +
         (cap ? std::to_string(*cap) : "unknown") + " campers, utilisation " +
         optFmt(campingUtilisation(z)) + ", area/pitch " +
         optFmt(campingAreaPerPitchM2(z)) + " m2, water " +
         optFmt(campingWaterLitres(z)) + " L, mass " +
         optFmt(campingTotalMassKg(z)) + " kg, utilisation status " +
         toString(campingUtilisationStatus(z)) + ". " + kCampingDisclaimer + ".";
}

std::vector<CampingDiagnostic> validateCamping(const std::vector<CampingZone>& items) {
  std::vector<CampingDiagnostic> out;
  auto add = [&](const char* code, const char* level, const CampingZone& z,
                 std::string msg) { out.push_back({code, level, z.name, std::move(msg)}); };
  for (size_t i = 0; i < items.size(); ++i) {
    const CampingZone& z = items[i];
    if (!z.finite()) { add("non-finite", "error", z, "non-finite figure"); continue; }
    if (z.name.empty()) add("empty-name", "error", z, "zone has no name");
    if (z.widthM <= 0 || z.depthM <= 0 || z.quantity <= 0 || z.pitches <= 0 ||
        z.personsPerPitch <= 0)
      add("invalid-geometry", "error", z,
          "width/depth/quantity/pitches/persons-per-pitch must be > 0");
    if (z.base.y < 0) add("base-below-ground", "error", z, "base below ground");
    if (z.expectedCampers > 0 && z.nights <= 0)
      add("campers-without-nights", "warning", z,
          "entered campers but no nights; camper-nights/water unknown");
    if (z.waterLitresPerCamperNight > 0 && z.expectedCampers <= 0)
      add("water-rate-without-campers", "warning", z,
          "entered water rate but no expected campers; water unknown");
    if (z.powerKw > 0 && (z.hoursPerNight <= 0 || z.nights <= 0))
      add("power-without-duration", "warning", z,
          "entered power but no hours/nights; energy unknown");
    if (z.hoursPerNight > 24)
      add("hours-per-night-over-24", "warning", z,
          "entered powered hours per night exceed 24");
    if (z.maxUtilisation > 1)
      add("utilisation-ceiling-over-one", "warning", z,
          "entered max utilisation exceeds 1");
    if (auto s = campingCamperShortfall(z); s && *s > 0)
      add("camper-shortfall", "warning", z,
          "entered campers exceed entered pitch capacity");
    if (auto s = campingHookupShortfall(z); s && *s > 0)
      add("hookup-shortfall", "warning", z,
          "entered hookups below the entered hookups-per-pitch need");
    if (campingUtilisationStatus(z) == CampingUtilisationStatus::OverEnteredMax)
      add("utilisation-over-entered-max", "warning", z,
          "utilisation over the entered ceiling");
    if (campingAreaStatus(z) == CampingAreaStatus::BelowEnteredMinimum)
      add("area-below-entered-minimum", "warning", z,
          "area per pitch below the entered minimum");
    if (campingDistanceStatus(z) == CampingDistanceStatus::OverEnteredMax)
      add("distance-over-entered-max", "warning", z,
          "distance to arena over the entered ceiling");
    for (size_t j = i + 1; j < items.size(); ++j) {
      if (lower(items[j].name) == lower(z.name) && !z.name.empty())
        add("duplicate-name", "error", z, "duplicate zone name '" + items[j].name + "'");
      if (items[j].finite() && overlap(z, items[j]))
        add("footprint-overlap", "warning", z,
            "footprint overlaps '" + items[j].name + "'");
    }
  }
  return out;
}

bool CampingBook::add(CampingZone z) {
  if (z.name.empty() || find(z.name)) return false;
  z.id = nextId_++;
  items_.push_back(std::move(z));
  return true;
}
bool CampingBook::remove(const std::string& name) {
  for (size_t i = 0; i < items_.size(); ++i)
    if (lower(items_[i].name) == lower(name)) {
      items_.erase(items_.begin() + static_cast<long>(i));
      return true;
    }
  return false;
}
const CampingZone* CampingBook::find(const std::string& name) const {
  for (auto& z : items_) if (lower(z.name) == lower(name)) return &z;
  return nullptr;
}
std::vector<const CampingZone*> CampingBook::search(const std::string& text) const {
  std::vector<const CampingZone*> out;
  for (auto& z : items_)
    if (text.empty() || modules::containsCi(z.name, text) ||
        modules::containsCi(toString(z.kind), text) ||
        modules::containsCi(campingKindNameIt(z.kind), text) ||
        modules::containsCi(z.notes, text))
      out.push_back(&z);
  return out;
}
std::vector<const CampingZone*> CampingBook::byKind(CampingKind k) const {
  std::vector<const CampingZone*> out;
  for (auto& z : items_) if (z.kind == k) out.push_back(&z);
  return out;
}
int CampingBook::totalQuantity() const {
  int n = 0; for (auto& z : items_) n += std::max(0, z.quantity); return n;
}
int CampingBook::totalPitches() const {
  int n = 0;
  for (auto& z : items_) n += std::max(0, z.pitches) * std::max(0, z.quantity);
  return n;
}
int CampingBook::totalExpectedCampers() const {
  int n = 0;
  for (auto& z : items_)
    n += std::max(0, z.expectedCampers) * std::max(0, z.quantity);
  return n;
}
double CampingBook::totalFootprintM2() const {
  double n = 0;
  for (auto& z : items_) n += campingFootprintM2(z) * std::max(0, z.quantity);
  return n;
}
std::optional<double> CampingBook::totalMassKg() const {
  double n = 0;
  for (auto& z : items_) {
    auto v = campingTotalMassKg(z);
    if (!v) return std::nullopt;
    n += *v * std::max(0, z.quantity);
  }
  return n;
}
std::optional<double> CampingBook::totalCamperNights() const {
  double n = 0;
  for (auto& z : items_) {
    auto v = campingCamperNights(z);
    if (!v) return std::nullopt;
    n += *v * std::max(0, z.quantity);
  }
  return n;
}
std::optional<double> CampingBook::totalWaterLitres() const {
  double n = 0;
  for (auto& z : items_) {
    auto v = campingWaterLitres(z);
    if (!v) return std::nullopt;
    n += *v * std::max(0, z.quantity);
  }
  return n;
}
int CampingBook::unknownMassCount() const {
  int n = 0; for (auto& z : items_) if (!campingTotalMassKg(z)) ++n; return n;
}
int CampingBook::overUtilisedCount() const {
  int n = 0;
  for (auto& z : items_)
    if (campingUtilisationStatus(z) == CampingUtilisationStatus::OverEnteredMax) ++n;
  return n;
}
std::optional<std::string> CampingBook::largestZoneName() const {
  const CampingZone* best = nullptr;
  for (auto& z : items_)
    if (!best || z.pitches > best->pitches) best = &z;
  if (!best) return std::nullopt;
  return best->name;
}
std::string CampingBook::toJson() const {
  using namespace detail;
  std::string out = "{\"version\":1,\"camping\":[";
  bool first = true;
  for (auto& z : items_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(z.name) + ",\"kind\":" + jsonStr(toString(z.kind)) +
           ",\"x\":" + jsonNum(z.base.x) + ",\"y\":" + jsonNum(z.base.y) +
           ",\"z\":" + jsonNum(z.base.z) + ",\"widthM\":" + jsonNum(z.widthM) +
           ",\"depthM\":" + jsonNum(z.depthM) + ",\"pitches\":" + jsonNum(z.pitches) +
           ",\"personsPerPitch\":" + jsonNum(z.personsPerPitch) +
           ",\"quantity\":" + jsonNum(z.quantity) +
           ",\"expectedCampers\":" + jsonNum(z.expectedCampers) +
           ",\"nights\":" + jsonNum(z.nights) +
           ",\"hookupsEntered\":" + jsonNum(z.hookupsEntered) +
           ",\"hookupsPerPitch\":" + jsonNum(z.hookupsPerPitch) +
           ",\"waterLitresPerCamperNight\":" + jsonNum(z.waterLitresPerCamperNight) +
           ",\"tankLitres\":" + jsonNum(z.tankLitres) +
           ",\"powerKw\":" + jsonNum(z.powerKw) +
           ",\"hoursPerNight\":" + jsonNum(z.hoursPerNight) +
           ",\"maxUtilisation\":" + jsonNum(z.maxUtilisation) +
           ",\"minAreaPerPitchM2\":" + jsonNum(z.minAreaPerPitchM2) +
           ",\"maxDistanceM\":" + jsonNum(z.maxDistanceM) +
           ",\"distanceToArenaM\":" + jsonNum(z.distanceToArenaM) +
           ",\"distanceEntered\":" + (z.distanceEntered ? "true" : "false") +
           ",\"infrastructureMassKg\":" + jsonNum(z.infrastructureMassKg) +
           ",\"fitoutMassKg\":" + jsonNum(z.fitoutMassKg) +
           ",\"notes\":" + jsonStr(z.notes) + "}";
  }
  return out + "]}";
}
bool CampingBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("camping");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing 'camping' array";
    return false;
  }
  std::vector<CampingZone> next;
  for (auto& j : arr->arr) {
    CampingZone z;
    z.name = j.getStr("name");
    if (auto k = campingKindFromString(j.getStr("kind"))) z.kind = *k;
    z.base = {j.getNum("x"), j.getNum("y"), j.getNum("z")};
    z.widthM = j.getNum("widthM", z.widthM);
    z.depthM = j.getNum("depthM", z.depthM);
    z.pitches = static_cast<int>(j.getNum("pitches", z.pitches));
    z.personsPerPitch = static_cast<int>(j.getNum("personsPerPitch", z.personsPerPitch));
    z.quantity = static_cast<int>(j.getNum("quantity", z.quantity));
    z.expectedCampers = static_cast<int>(j.getNum("expectedCampers"));
    z.nights = j.getNum("nights");
    z.hookupsEntered = static_cast<int>(j.getNum("hookupsEntered"));
    z.hookupsPerPitch = j.getNum("hookupsPerPitch");
    z.waterLitresPerCamperNight = j.getNum("waterLitresPerCamperNight");
    z.tankLitres = j.getNum("tankLitres");
    z.powerKw = j.getNum("powerKw");
    z.hoursPerNight = j.getNum("hoursPerNight");
    z.maxUtilisation = j.getNum("maxUtilisation");
    z.minAreaPerPitchM2 = j.getNum("minAreaPerPitchM2");
    z.maxDistanceM = j.getNum("maxDistanceM");
    z.distanceToArenaM = j.getNum("distanceToArenaM");
    z.distanceEntered = j.getBool("distanceEntered");
    z.infrastructureMassKg = j.getNum("infrastructureMassKg");
    z.fitoutMassKg = j.getNum("fitoutMassKg");
    z.notes = j.getStr("notes");
    if (z.name.empty()) { if (error) *error = "zone without name"; return false; }
    next.push_back(std::move(z));
  }
  items_ = std::move(next);
  nextId_ = items_.size() + 1;
  for (size_t i = 0; i < items_.size(); ++i) items_[i].id = i + 1;
  return true;
}
std::string CampingBook::scheduleCsv() const {
  std::string out = std::string("# ") + kCampingDisclaimer + "\n";
  out += "name,kind,quantity,pitches,footprint_m2,capacity_persons,"
         "utilisation,utilisation_status,water_litres,mass_kg\n";
  for (auto& z : items_) {
    auto cap = campingCapacityPersons(z);
    out += csvCell(z.name) + "," + csvCell(toString(z.kind)) + "," +
           std::to_string(z.quantity) + "," + std::to_string(z.pitches) + "," +
           fmt(campingFootprintM2(z)) + "," +
           (cap ? std::to_string(*cap) : "unknown") + "," +
           optFmt(campingUtilisation(z)) + "," +
           csvCell(toString(campingUtilisationStatus(z))) + "," +
           optFmt(campingWaterLitres(z)) + "," +
           optFmt(campingTotalMassKg(z)) + "\n";
  }
  return out;
}
}  // namespace lumen::stage20
