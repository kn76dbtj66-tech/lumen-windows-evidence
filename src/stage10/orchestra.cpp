// LUMEN stage10 orchestra — see header. Planning model only.
#include "lumen/stage10/orchestra.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage10 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
  return out + "\"";
}
std::string fmt(const char* f, double v) {
  char buf[64]; std::snprintf(buf, sizeof buf, f, v); return buf;
}
bool ciEq(const std::string& a, const std::string& b) {
  return modules::toLower(a) == modules::toLower(b);
}
bool usable(const Section& s) {
  return s.finite() && s.players > 0 && s.seatsPerRow > 0 &&
         s.firstRowRadiusM > 0 && s.rowSpacingM > 0 && s.seatSpacingM > 0;
}
int seatsInRow(const Section& s, int row) {
  return std::min(s.seatsPerRow, s.players - row * s.seatsPerRow);
}
} // namespace

const char* toString(SectionKind k) {
  switch (k) {
    case SectionKind::Strings: return "Strings";
    case SectionKind::Woodwind: return "Woodwind";
    case SectionKind::Brass: return "Brass";
    case SectionKind::Percussion: return "Percussion";
    case SectionKind::Harp: return "Harp";
    case SectionKind::Keyboard: return "Keyboard";
    case SectionKind::Choir: return "Choir";
    case SectionKind::Soloists: return "Soloists";
  }
  return "Strings";
}
const char* sectionKindNameIt(SectionKind k) {
  switch (k) {
    case SectionKind::Strings: return "Archi";
    case SectionKind::Woodwind: return "Fiati (legni)";
    case SectionKind::Brass: return "Ottoni";
    case SectionKind::Percussion: return "Percussioni";
    case SectionKind::Harp: return "Arpa";
    case SectionKind::Keyboard: return "Tastiere";
    case SectionKind::Choir: return "Coro";
    case SectionKind::Soloists: return "Solisti";
  }
  return "Archi";
}
std::optional<SectionKind> sectionKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "strings" || t == "archi") return SectionKind::Strings;
  if (t == "woodwind" || t == "fiati (legni)" || t == "legni" || t == "fiati")
    return SectionKind::Woodwind;
  if (t == "brass" || t == "ottoni") return SectionKind::Brass;
  if (t == "percussion" || t == "percussioni") return SectionKind::Percussion;
  if (t == "harp" || t == "arpa") return SectionKind::Harp;
  if (t == "keyboard" || t == "tastiere" || t == "pianoforte")
    return SectionKind::Keyboard;
  if (t == "choir" || t == "coro") return SectionKind::Choir;
  if (t == "soloists" || t == "solisti") return SectionKind::Soloists;
  return std::nullopt;
}
std::optional<SectionKind> suggestSectionKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "viol") || containsCi(label, "archi") ||
      containsCi(label, "strings") || containsCi(label, "cell") ||
      containsCi(label, "contrabbass"))
    return SectionKind::Strings;
  if (containsCi(label, "ottoni") || containsCi(label, "brass") ||
      containsCi(label, "tromb") || containsCi(label, "corni"))
    return SectionKind::Brass;
  if (containsCi(label, "legni") || containsCi(label, "woodwind") ||
      containsCi(label, "flaut") || containsCi(label, "oboi") ||
      containsCi(label, "clarinett") || containsCi(label, "fagott"))
    return SectionKind::Woodwind;
  if (containsCi(label, "percuss") || containsCi(label, "timpani"))
    return SectionKind::Percussion;
  if (containsCi(label, "arpa") || containsCi(label, "harp"))
    return SectionKind::Harp;
  if (containsCi(label, "pianoforte") || containsCi(label, "keyboard") ||
      containsCi(label, "tastier") || containsCi(label, "celesta"))
    return SectionKind::Keyboard;
  if (containsCi(label, "coro") || containsCi(label, "choir"))
    return SectionKind::Choir;
  if (containsCi(label, "solist") || containsCi(label, "soloist"))
    return SectionKind::Soloists;
  return std::nullopt;
}
int typicalChairsPerStand(SectionKind k) {
  return (k == SectionKind::Strings || k == SectionKind::Choir) ? 2 : 1;
}

bool Section::finite() const {
  return fin(firstRowRadiusM) && fin(rowSpacingM) && fin(seatSpacingM) &&
         fin(centreAngleDeg) && fin(standOffsetM) && fin(enteredAreaM2);
}
int Section::rowCount() const {
  if (players <= 0 || seatsPerRow <= 0) return 0;
  return (players + seatsPerRow - 1) / seatsPerRow;
}
std::optional<int> Section::standCount() const {
  if (players <= 0 || chairsPerStand <= 0) return std::nullopt;
  return (players + chairsPerStand - 1) / chairsPerStand;
}
std::optional<double> Section::areaPerPlayerM2() const {
  if (players <= 0 || enteredAreaM2 <= 0 || !fin(enteredAreaM2))
    return std::nullopt;
  return enteredAreaM2 / players;
}

std::vector<Seat> generateSeats(const Section& s, Vec3 conductor) {
  std::vector<Seat> out;
  if (!usable(s) || !fin(conductor.x) || !fin(conductor.y) || !fin(conductor.z))
    return out;
  int index = 0;
  for (int row = 0; row < s.rowCount(); ++row) {
    const int n = seatsInRow(s, row);
    const double radius = s.firstRowRadiusM + row * s.rowSpacingM;
    const double stepDeg = modules::rad2deg(s.seatSpacingM / radius);
    for (int i = 0; i < n; ++i, ++index) {
      const double offDeg = (i - (n - 1) / 2.0) * stepDeg;
      const double angDeg = s.centreAngleDeg + offDeg;
      const double a = modules::deg2rad(angDeg);
      // Angle 0 = straight upstage (-Z); positive toward stage-left (+X).
      Vec3 dir{std::sin(a), 0, -std::cos(a)};
      Seat seat;
      seat.section = s.name;
      seat.index = index;
      seat.row = row;
      seat.position = conductor + dir * radius;
      seat.position.y = conductor.y;
      const double standR = std::max(0.0, radius - std::max(0.0, s.standOffsetM));
      seat.standPosition = conductor + dir * standR;
      seat.standPosition.y = conductor.y;
      // Facing the conductor: direction -dir; yaw 0 = +Z, + toward +X.
      seat.facingYawDeg = modules::rad2deg(std::atan2(-dir.x, -dir.z));
      seat.distanceToConductorM = radius;
      seat.angleOffCentreDeg = offDeg;
      out.push_back(seat);
    }
  }
  return out;
}
modules::Aabb seatBounds(const std::vector<Seat>& seats) {
  modules::Aabb b;
  for (const Seat& s : seats) b.expand(s.position);
  return b;
}
std::optional<double> minSeatSpacingM(const std::vector<Seat>& seats) {
  if (seats.size() < 2) return std::nullopt;
  double best = 1e300;
  for (size_t i = 0; i < seats.size(); ++i)
    for (size_t j = i + 1; j < seats.size(); ++j)
      best = std::min(best, (seats[i].position - seats[j].position).length());
  return best;
}
double maxOffCentreDeg(const std::vector<Seat>& seats) {
  double m = 0;
  for (const Seat& s : seats) m = std::max(m, std::abs(s.angleOffCentreDeg));
  return m;
}
std::optional<double> requiredRadiusM(const Section& s, double maxSpanDeg) {
  if (!usable(s) || !fin(maxSpanDeg) || maxSpanDeg <= 0) return std::nullopt;
  const int widest = std::min(s.seatsPerRow, s.players);
  if (widest <= 1) return 0.0;
  return (widest - 1) * s.seatSpacingM / modules::deg2rad(maxSpanDeg);
}
AreaStatus areaStatus(const Section& s, double minAreaPerPlayerM2,
                      double* areaPerPlayer) {
  auto app = s.areaPerPlayerM2();
  if (areaPerPlayer) *areaPerPlayer = app ? *app : 0;
  if (!app || !fin(minAreaPerPlayerM2) || minAreaPerPlayerM2 <= 0)
    return AreaStatus::Unknown;
  return *app >= minAreaPerPlayerM2 ? AreaStatus::Ok : AreaStatus::Crowded;
}
std::string explainSection(const Section& s, Vec3 conductor) {
  auto seats = generateSeats(s, conductor);
  std::string out = s.name + ": " + toString(s.kind) + ", " +
                    std::to_string(s.players) + " players, " +
                    std::to_string(s.rowCount()) + " rows";
  if (auto st = s.standCount()) out += ", " + std::to_string(*st) + " stands";
  else out += ", stands unknown";
  if (!seats.empty())
    out += ", max off-centre " + fmt("%.1f", maxOffCentreDeg(seats)) + " deg";
  return out + " [" + kOrchestraDisclaimer + "]";
}

std::vector<OrchestraDiagnostic> validateOrchestra(
    const std::vector<Section>& sections, Vec3 conductor, double maxSpanDeg) {
  std::vector<OrchestraDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& sec,
                 const std::string& msg) { out.push_back({code, level, sec, msg}); };
  std::vector<std::vector<Seat>> allSeats;
  for (size_t i = 0; i < sections.size(); ++i) {
    const Section& s = sections[i];
    allSeats.push_back(generateSeats(s, conductor));
    if (!s.finite()) { add("non-finite", "error", s.name, "non-finite figure"); continue; }
    if (s.players <= 0) add("no-players", "error", s.name, "players must be > 0");
    if (s.seatsPerRow <= 0 || s.firstRowRadiusM <= 0 || s.rowSpacingM <= 0 ||
        s.seatSpacingM <= 0)
      add("unusable-spacing", "error", s.name,
          "seatsPerRow/radius/spacing must be positive");
    if (s.chairsPerStand <= 0)
      add("stands-unknown", "warning", s.name,
          "chairs per stand not entered; stand count unknown");
    if (s.standOffsetM < 0)
      add("stand-offset-negative", "warning", s.name, "stand offset < 0");
    if (!allSeats.back().empty() && fin(maxSpanDeg) && maxSpanDeg > 0 &&
        2 * maxOffCentreDeg(allSeats.back()) > maxSpanDeg)
      add("arc-too-wide", "warning", s.name,
          "arc span exceeds entered maximum " + fmt("%.0f", maxSpanDeg) + " deg");
    for (const Seat& seat : allSeats.back())
      if (seat.position.z > 0) {
        add("seat-downstage", "info", s.name,
            "a seat sits downstage of the plaster line (z>0)");
        break;
      }
    for (size_t j = i + 1; j < sections.size(); ++j)
      if (ciEq(s.name, sections[j].name))
        add("duplicate-name", "error", s.name, "duplicate section name (ci)");
  }
  for (size_t i = 0; i < sections.size(); ++i) {
    auto a = seatBounds(allSeats[i]);
    if (!a.valid) continue;
    for (size_t j = i + 1; j < sections.size(); ++j) {
      auto b = seatBounds(allSeats[j]);
      // Point bounds: require positive-area overlap, touching arcs are fine.
      if (b.valid && a.min.x < b.max.x && b.min.x < a.max.x &&
          a.min.z < b.max.z && b.min.z < a.max.z)
        add("section-overlap", "warning", sections[i].name,
            "seat bounds overlap section '" + sections[j].name + "'");
    }
  }
  return out;
}

bool OrchestraBook::add(Section s) {
  if (s.name.empty() || !usable(s)) return false;
  for (const Section& q : sections_) if (ciEq(q.name, s.name)) return false;
  s.id = nextId_++;
  sections_.push_back(std::move(s));
  return true;
}
bool OrchestraBook::remove(const std::string& name) {
  for (size_t i = 0; i < sections_.size(); ++i)
    if (ciEq(sections_[i].name, name)) {
      sections_.erase(sections_.begin() + long(i)); return true;
    }
  return false;
}
const Section* OrchestraBook::find(const std::string& name) const {
  for (const Section& s : sections_) if (ciEq(s.name, name)) return &s;
  return nullptr;
}
std::vector<const Section*> OrchestraBook::search(const std::string& text) const {
  std::vector<const Section*> out;
  for (const Section& s : sections_)
    if (text.empty() || modules::containsCi(s.name, text) ||
        modules::containsCi(toString(s.kind), text) ||
        modules::containsCi(s.notes, text))
      out.push_back(&s);
  return out;
}
std::vector<const Section*> OrchestraBook::byKind(SectionKind k) const {
  std::vector<const Section*> out;
  for (const Section& s : sections_) if (s.kind == k) out.push_back(&s);
  return out;
}
int OrchestraBook::totalPlayers() const {
  int t = 0; for (const Section& s : sections_) t += std::max(0, s.players); return t;
}
int OrchestraBook::knownStandCount() const {
  int t = 0;
  for (const Section& s : sections_) if (auto n = s.standCount()) t += *n;
  return t;
}
int OrchestraBook::unknownStandCount() const {
  int n = 0;
  for (const Section& s : sections_) if (!s.standCount()) ++n;
  return n;
}
std::string OrchestraBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage10-orchestra\",\"sections\":[";
  bool first = true;
  for (const Section& q : sections_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(q.name) + ",\"kind\":" + jsonStr(toString(q.kind)) +
         ",\"players\":" + std::to_string(q.players) +
         ",\"seatsPerRow\":" + std::to_string(q.seatsPerRow) +
         ",\"chairsPerStand\":" + std::to_string(q.chairsPerStand) +
         ",\"firstRowRadiusM\":" + jsonNum(q.firstRowRadiusM) +
         ",\"rowSpacingM\":" + jsonNum(q.rowSpacingM) +
         ",\"seatSpacingM\":" + jsonNum(q.seatSpacingM) +
         ",\"centreAngleDeg\":" + jsonNum(q.centreAngleDeg) +
         ",\"standOffsetM\":" + jsonNum(q.standOffsetM) +
         ",\"enteredAreaM2\":" + jsonNum(q.enteredAreaM2) +
         ",\"notes\":" + jsonStr(q.notes) + "}";
  }
  return s + "]}";
}
bool OrchestraBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("sections");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing sections array";
    return false;
  }
  OrchestraBook tmp;
  for (const detail::Json& j : arr->arr) {
    Section s;
    s.name = j.getStr("name");
    auto k = sectionKindFromString(j.getStr("kind", "Strings"));
    if (!k) { if (error) *error = "unknown section kind"; return false; }
    s.kind = *k;
    s.players = static_cast<int>(j.getNum("players"));
    s.seatsPerRow = static_cast<int>(j.getNum("seatsPerRow"));
    s.chairsPerStand = static_cast<int>(j.getNum("chairsPerStand"));
    s.firstRowRadiusM = j.getNum("firstRowRadiusM");
    s.rowSpacingM = j.getNum("rowSpacingM");
    s.seatSpacingM = j.getNum("seatSpacingM");
    s.centreAngleDeg = j.getNum("centreAngleDeg");
    s.standOffsetM = j.getNum("standOffsetM", 0.45);
    s.enteredAreaM2 = j.getNum("enteredAreaM2");
    s.notes = j.getStr("notes");
    if (!tmp.add(s)) { if (error) *error = "invalid or duplicate section"; return false; }
  }
  *this = std::move(tmp);
  return true;
}
std::string OrchestraBook::seatPlotCsv(Vec3 conductor) const {
  std::string s = std::string(kOrchestraDisclaimer) +
      "\nsection,index,row,x_m,z_m,stand_x_m,stand_z_m,facing_yaw_deg,"
      "distance_to_conductor_m,angle_off_centre_deg\n";
  for (const Section& q : sections_)
    for (const Seat& seat : generateSeats(q, conductor))
      s += csvCell(seat.section) + "," + std::to_string(seat.index) + "," +
           std::to_string(seat.row) + "," + fmt("%.3f", seat.position.x) + "," +
           fmt("%.3f", seat.position.z) + "," + fmt("%.3f", seat.standPosition.x) +
           "," + fmt("%.3f", seat.standPosition.z) + "," +
           fmt("%.2f", seat.facingYawDeg) + "," +
           fmt("%.3f", seat.distanceToConductorM) + "," +
           fmt("%.2f", seat.angleOffCentreDeg) + "\n";
  return s;
}

} // namespace lumen::stage10
