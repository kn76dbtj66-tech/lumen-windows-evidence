// LUMEN stage8 backstage — see header. Planning model only.
#include "lumen/stage8/backstage.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage8 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
  return out + "\"";
}
bool railKind(SpaceKind k) {
  return k == SpaceKind::DressingRoom || k == SpaceKind::QuickChange ||
         k == SpaceKind::CostumeStore || k == SpaceKind::Makeup;
}
} // namespace

const char* toString(SpaceKind k) {
  switch (k) {
    case SpaceKind::DressingRoom: return "DressingRoom";
    case SpaceKind::QuickChange: return "QuickChange";
    case SpaceKind::Wing: return "Wing";
    case SpaceKind::Crossover: return "Crossover";
    case SpaceKind::PropStore: return "PropStore";
    case SpaceKind::CostumeStore: return "CostumeStore";
    case SpaceKind::GreenRoom: return "GreenRoom";
    case SpaceKind::Makeup: return "Makeup";
    case SpaceKind::Corridor: return "Corridor";
    case SpaceKind::Office: return "Office";
  }
  return "DressingRoom";
}
const char* spaceKindNameIt(SpaceKind k) {
  switch (k) {
    case SpaceKind::DressingRoom: return "Camerino";
    case SpaceKind::QuickChange: return "Cambio rapido";
    case SpaceKind::Wing: return "Quinta";
    case SpaceKind::Crossover: return "Passaggio posteriore";
    case SpaceKind::PropStore: return "Deposito attrezzeria";
    case SpaceKind::CostumeStore: return "Deposito costumi";
    case SpaceKind::GreenRoom: return "Sala comune";
    case SpaceKind::Makeup: return "Trucco";
    case SpaceKind::Corridor: return "Corridoio";
    case SpaceKind::Office: return "Ufficio";
  }
  return "Camerino";
}
std::optional<SpaceKind> spaceKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "dressingroom" || t == "dressing room" || t == "camerino")
    return SpaceKind::DressingRoom;
  if (t == "quickchange" || t == "quick change" || t == "cambio rapido")
    return SpaceKind::QuickChange;
  if (t == "wing" || t == "quinta" || t == "quinte") return SpaceKind::Wing;
  if (t == "crossover" || t == "passaggio posteriore" || t == "passaggio")
    return SpaceKind::Crossover;
  if (t == "propstore" || t == "prop store" || t == "deposito attrezzeria" ||
      t == "attrezzeria")
    return SpaceKind::PropStore;
  if (t == "costumestore" || t == "costume store" ||
      t == "deposito costumi" || t == "sartoria")
    return SpaceKind::CostumeStore;
  if (t == "greenroom" || t == "green room" || t == "sala comune")
    return SpaceKind::GreenRoom;
  if (t == "makeup" || t == "trucco") return SpaceKind::Makeup;
  if (t == "corridor" || t == "corridoio") return SpaceKind::Corridor;
  if (t == "office" || t == "ufficio") return SpaceKind::Office;
  return std::nullopt;
}
std::optional<SpaceKind> suggestSpaceKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "cambio rapido") || containsCi(label, "quick"))
    return SpaceKind::QuickChange;
  if (containsCi(label, "camerino") || containsCi(label, "dressing"))
    return SpaceKind::DressingRoom;
  if (containsCi(label, "trucco") || containsCi(label, "makeup") ||
      containsCi(label, "make-up"))
    return SpaceKind::Makeup;
  if (containsCi(label, "attrezzeria") || containsCi(label, "props"))
    return SpaceKind::PropStore;
  if (containsCi(label, "costumi") || containsCi(label, "costume") ||
      containsCi(label, "sartoria") || containsCi(label, "wardrobe"))
    return SpaceKind::CostumeStore;
  if (containsCi(label, "quinta") || containsCi(label, "wing"))
    return SpaceKind::Wing;
  if (containsCi(label, "passaggio") || containsCi(label, "crossover"))
    return SpaceKind::Crossover;
  if (containsCi(label, "corridoio") || containsCi(label, "corridor"))
    return SpaceKind::Corridor;
  if (containsCi(label, "sala comune") || containsCi(label, "green"))
    return SpaceKind::GreenRoom;
  if (containsCi(label, "ufficio") || containsCi(label, "office"))
    return SpaceKind::Office;
  return std::nullopt;
}
double defaultAreaPerOccupantM2(SpaceKind k) {
  switch (k) {
    case SpaceKind::DressingRoom: return 2.0;
    case SpaceKind::QuickChange: return 1.5;
    case SpaceKind::Makeup: return 2.5;
    case SpaceKind::GreenRoom: return 1.5;
    case SpaceKind::Office: return 4.0;
    default: return 0;  // stores/wings/crossover/corridor: not occupancy
  }
}

bool Space::finite() const {
  return fin(centerXM) && fin(centerZM) && fin(widthM) && fin(depthM) &&
         fin(railLengthM);
}
double Space::areaM2() const {
  if (!finite()) return 0;
  return std::max(0.0, widthM) * std::max(0.0, depthM);
}
double Space::clearWidthM() const {
  if (!finite()) return 0;
  return std::min(std::max(0.0, widthM), std::max(0.0, depthM));
}
std::optional<double> Space::areaPerOccupantM2() const {
  if (occupants <= 0 || !finite()) return std::nullopt;
  return areaM2() / occupants;
}
modules::Aabb Space::bounds() const {
  modules::Aabb b;
  if (!finite()) return b;
  b.expand(Vec3{centerXM - std::max(0.0, widthM) / 2, 0,
                centerZM - std::max(0.0, depthM) / 2});
  b.expand(Vec3{centerXM + std::max(0.0, widthM) / 2, 0,
                centerZM + std::max(0.0, depthM) / 2});
  return b;
}

int suggestedOccupants(const Space& s, double areaPerOccupantM2) {
  const double per = areaPerOccupantM2 > 0 && fin(areaPerOccupantM2)
                         ? areaPerOccupantM2
                         : defaultAreaPerOccupantM2(s.kind);
  if (per <= 0 || s.areaM2() <= 0) return 0;
  return static_cast<int>(std::floor(s.areaM2() / per));
}
double railNeededM(int garments, double metresPerGarment) {
  if (garments <= 0 || !fin(metresPerGarment) || metresPerGarment <= 0)
    return 0;
  return garments * metresPerGarment;
}
double corridorWidthHintM(int occupants, double mmPerPerson) {
  if (occupants <= 0 || !fin(mmPerPerson) || mmPerPerson <= 0) return 0;
  return occupants * mmPerPerson / 1000.0;
}

double spaceDistanceM(const Space& a, const Space& b) {
  if (!a.finite() || !b.finite()) return 0;
  const double dx = a.centerXM - b.centerXM, dz = a.centerZM - b.centerZM;
  return std::sqrt(dx * dx + dz * dz);
}
double distanceToEntranceM(const Space& s, Vec3 entrance) {
  if (!s.finite() || !fin(entrance.x) || !fin(entrance.z)) return 0;
  const double dx = s.centerXM - entrance.x, dz = s.centerZM - entrance.z;
  return std::sqrt(dx * dx + dz * dz);
}
const Space* nearestOfKind(const std::vector<Space>& spaces, SpaceKind k,
                           Vec3 from) {
  const Space* best = nullptr;
  double bestD = 0;
  for (const Space& s : spaces) {
    if (s.kind != k || !s.finite()) continue;
    const double d = distanceToEntranceM(s, from);
    if (!best || d < bestD) {
      best = &s;
      bestD = d;
    }
  }
  return best;
}
std::string explainSpace(const Space& s) {
  char buf[320];
  const auto per = s.areaPerOccupantM2();
  if (per)
    std::snprintf(buf, sizeof buf,
                  "%s (%s): %.1f m2, %d occupants = %.2f m2 each, "
                  "suggested %d; %s",
                  s.name.c_str(), spaceKindNameIt(s.kind), s.areaM2(),
                  s.occupants, *per, suggestedOccupants(s),
                  kBackstageDisclaimer);
  else
    std::snprintf(buf, sizeof buf, "%s (%s): %.1f m2, no occupants "
                                   "assigned, suggested %d; %s",
                  s.name.c_str(), spaceKindNameIt(s.kind), s.areaM2(),
                  suggestedOccupants(s), kBackstageDisclaimer);
  return buf;
}

std::vector<BackstageDiagnostic> checkCompanyNeeds(
    const std::vector<Space>& spaces, const CompanyNeeds& needs) {
  std::vector<BackstageDiagnostic> out;
  if (needs.castCount > 0) {
    int cap = 0;
    for (const Space& s : spaces)
      if (s.kind == SpaceKind::DressingRoom || s.kind == SpaceKind::Makeup)
        cap += suggestedOccupants(s);
    if (cap < needs.castCount)
      out.push_back({"dressing-shortfall", "warning", "",
                     "suggested dressing capacity " + std::to_string(cap) +
                         " is below the entered cast of " +
                         std::to_string(needs.castCount)});
    else
      out.push_back({"dressing-ok", "info", "",
                     "suggested dressing capacity covers the entered cast"});
  }
  if (needs.quickChangeBooths > 0) {
    int n = 0;
    for (const Space& s : spaces)
      if (s.kind == SpaceKind::QuickChange) ++n;
    if (n < needs.quickChangeBooths)
      out.push_back({"quickchange-shortfall", "warning", "",
                     "quick-change booths " + std::to_string(n) + " of " +
                         std::to_string(needs.quickChangeBooths) + " wanted"});
    else
      out.push_back({"quickchange-ok", "info", "",
                     "quick-change booths cover the entered need"});
  }
  if (needs.railNeededM > 0 && fin(needs.railNeededM)) {
    double rail = 0;
    for (const Space& s : spaces)
      if (railKind(s.kind)) rail += std::max(0.0, s.railLengthM);
    if (rail < needs.railNeededM)
      out.push_back({"rail-shortfall", "warning", "",
                     "fitted costume rail is below the entered need"});
    else
      out.push_back(
          {"rail-ok", "info", "", "fitted costume rail covers the need"});
  }
  if (needs.propStoreM2 > 0) {
    double area = 0;
    for (const Space& s : spaces)
      if (s.kind == SpaceKind::PropStore) area += s.areaM2();
    if (area < needs.propStoreM2)
      out.push_back({"propstore-shortfall", "warning", "",
                     "prop-store area is below the entered need"});
    else
      out.push_back(
          {"propstore-ok", "info", "", "prop-store area covers the need"});
  }
  return out;
}

std::vector<SpaceOverlap> spaceOverlaps(const std::vector<Space>& spaces) {
  std::vector<SpaceOverlap> out;
  for (size_t i = 0; i < spaces.size(); ++i)
    for (size_t j = i + 1; j < spaces.size(); ++j) {
      const modules::Aabb a = spaces[i].bounds(), b = spaces[j].bounds();
      if (!a.valid || !b.valid) continue;
      const double ox =
          std::min(a.max.x, b.max.x) - std::max(a.min.x, b.min.x);
      const double oz =
          std::min(a.max.z, b.max.z) - std::max(a.min.z, b.min.z);
      if (ox > 1e-9 && oz > 1e-9)
        out.push_back({spaces[i].name, spaces[j].name, ox * oz});
    }
  return out;
}

std::vector<BackstageDiagnostic> validateBackstage(
    const std::vector<Space>& spaces) {
  std::vector<BackstageDiagnostic> out;
  for (const Space& s : spaces) {
    if (!s.finite()) {
      out.push_back(
          {"non-finite", "error", s.name, "space has non-finite values"});
      continue;
    }
    if (s.areaM2() <= 0)
      out.push_back({"area-empty", "error", s.name, "space has no area"});
    if (s.occupants < 0)
      out.push_back(
          {"occupants-negative", "error", s.name, "occupants is negative"});
    const int sug = suggestedOccupants(s);
    if (sug > 0 && s.occupants > sug)
      out.push_back({"occupants-over-suggested", "warning", s.name,
                     "assigned occupants exceed the suggested occupancy "
                     "for the entered area figure"});
    if (s.kind == SpaceKind::Corridor && s.occupants > 0 &&
        s.clearWidthM() < corridorWidthHintM(s.occupants))
      out.push_back({"corridor-narrow", "warning", s.name,
                     "clear width is below the entered-factor planning "
                     "hint for its occupants (not an egress check)"});
    if (s.kind == SpaceKind::QuickChange && s.railLengthM <= 0)
      out.push_back({"quickchange-no-rail", "info", s.name,
                     "quick-change booth has no costume rail entered"});
    if (s.railLengthM < 0)
      out.push_back(
          {"rail-negative", "error", s.name, "rail length is negative"});
  }
  for (size_t i = 0; i < spaces.size(); ++i)
    for (size_t j = i + 1; j < spaces.size(); ++j)
      if (modules::toLower(spaces[i].name) ==
          modules::toLower(spaces[j].name))
        out.push_back({"duplicate-name", "error", spaces[j].name,
                       "duplicate space name (case-insensitive)"});
  for (const auto& o : spaceOverlaps(spaces)) {
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s overlaps %s by %.2f m2",
                  o.a.c_str(), o.b.c_str(), o.overlapAreaM2);
    out.push_back({"space-overlap", "warning", o.a, buf});
  }
  return out;
}

// ------------------------------------------------------------------- book
bool BackstageBook::add(Space s) {
  if (s.name.empty() || !s.finite() || s.areaM2() <= 0) return false;
  if (find(s.name)) return false;
  s.id = nextId_++;
  spaces_.push_back(std::move(s));
  return true;
}
bool BackstageBook::remove(const std::string& name) {
  const std::string t = modules::toLower(name);
  for (auto it = spaces_.begin(); it != spaces_.end(); ++it)
    if (modules::toLower(it->name) == t) {
      spaces_.erase(it);
      return true;
    }
  return false;
}
const Space* BackstageBook::find(const std::string& name) const {
  const std::string t = modules::toLower(name);
  for (const Space& s : spaces_)
    if (modules::toLower(s.name) == t) return &s;
  return nullptr;
}
std::vector<const Space*> BackstageBook::search(
    const std::string& text) const {
  std::vector<const Space*> out;
  for (const Space& s : spaces_)
    if (modules::containsCi(s.name, text) ||
        modules::containsCi(s.notes, text) ||
        modules::containsCi(toString(s.kind), text) ||
        modules::containsCi(spaceKindNameIt(s.kind), text))
      out.push_back(&s);
  return out;
}
std::vector<const Space*> BackstageBook::byKind(SpaceKind k) const {
  std::vector<const Space*> out;
  for (const Space& s : spaces_)
    if (s.kind == k) out.push_back(&s);
  return out;
}
double BackstageBook::totalAreaM2() const {
  double t = 0;
  for (const Space& s : spaces_) t += s.areaM2();
  return t;
}
double BackstageBook::areaByKindM2(SpaceKind k) const {
  double t = 0;
  for (const Space& s : spaces_)
    if (s.kind == k) t += s.areaM2();
  return t;
}
double BackstageBook::totalRailM() const {
  double t = 0;
  for (const Space& s : spaces_)
    if (railKind(s.kind)) t += std::max(0.0, s.railLengthM);
  return t;
}
int BackstageBook::totalOccupants() const {
  int t = 0;
  for (const Space& s : spaces_) t += std::max(0, s.occupants);
  return t;
}
int BackstageBook::suggestedDressingCapacity() const {
  int t = 0;
  for (const Space& s : spaces_)
    if (s.kind == SpaceKind::DressingRoom || s.kind == SpaceKind::Makeup)
      t += suggestedOccupants(s);
  return t;
}

std::string BackstageBook::toJson() const {
  using namespace detail;
  std::string out = "{\"spaces\":[";
  bool first = true;
  for (const Space& s : spaces_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(s.name) +
           ",\"kind\":" + jsonStr(toString(s.kind)) +
           ",\"centerXM\":" + jsonNum(s.centerXM) +
           ",\"centerZM\":" + jsonNum(s.centerZM) +
           ",\"widthM\":" + jsonNum(s.widthM) +
           ",\"depthM\":" + jsonNum(s.depthM) +
           ",\"occupants\":" + std::to_string(s.occupants) +
           ",\"railLengthM\":" + jsonNum(s.railLengthM) +
           ",\"notes\":" + jsonStr(s.notes) + "}";
  }
  return out + "]}";
}
bool BackstageBook::fromJson(const std::string& text, std::string* error) {
  const auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("spaces");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing spaces array";
    return false;
  }
  BackstageBook tmp;
  for (const detail::Json& j : arr->arr) {
    Space s;
    s.name = j.getStr("name");
    const auto k = spaceKindFromString(j.getStr("kind", "DressingRoom"));
    if (!k) {
      if (error) *error = "unknown space kind";
      return false;
    }
    s.kind = *k;
    s.centerXM = j.getNum("centerXM", 10);
    s.centerZM = j.getNum("centerZM", -4);
    s.widthM = j.getNum("widthM", 4);
    s.depthM = j.getNum("depthM", 3);
    s.occupants = static_cast<int>(j.getNum("occupants"));
    s.railLengthM = j.getNum("railLengthM");
    s.notes = j.getStr("notes");
    if (!tmp.add(s)) {
      if (error) *error = "invalid or duplicate space: " + s.name;
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string BackstageBook::scheduleCsv() const {
  std::vector<const Space*> sorted;
  for (const Space& s : spaces_) sorted.push_back(&s);
  std::sort(sorted.begin(), sorted.end(), [](const Space* a, const Space* b) {
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  std::string out = std::string(kBackstageDisclaimer) + "\n";
  out += "name,kind,center_x_m,center_z_m,area_m2,occupants,suggested,"
         "rail_m,notes\n";
  for (const Space* s : sorted) {
    char buf[256];
    std::snprintf(buf, sizeof buf, "%.2f,%.2f,%.2f,%d,%d,%.2f", s->centerXM,
                  s->centerZM, s->areaM2(), s->occupants,
                  suggestedOccupants(*s), s->railLengthM);
    out += csvCell(s->name) + "," + toString(s->kind) + "," + buf + "," +
           csvCell(s->notes) + "\n";
  }
  return out;
}

} // namespace lumen::stage8
