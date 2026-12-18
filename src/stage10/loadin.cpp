// LUMEN stage10 loadin — see header. Planning model only.
#include "lumen/stage10/loadin.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <array>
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
} // namespace

const char* toString(SegmentKind k) {
  switch (k) {
    case SegmentKind::Door: return "Door";
    case SegmentKind::Corridor: return "Corridor";
    case SegmentKind::Ramp: return "Ramp";
    case SegmentKind::Lift: return "Lift";
    case SegmentKind::Stairs: return "Stairs";
    case SegmentKind::Turn: return "Turn";
    case SegmentKind::Dock: return "Dock";
  }
  return "Door";
}
const char* segmentKindNameIt(SegmentKind k) {
  switch (k) {
    case SegmentKind::Door: return "Porta";
    case SegmentKind::Corridor: return "Corridoio";
    case SegmentKind::Ramp: return "Rampa";
    case SegmentKind::Lift: return "Montacarichi";
    case SegmentKind::Stairs: return "Scale";
    case SegmentKind::Turn: return "Svolta";
    case SegmentKind::Dock: return "Banchina di carico";
  }
  return "Porta";
}
std::optional<SegmentKind> segmentKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "door" || t == "porta") return SegmentKind::Door;
  if (t == "corridor" || t == "corridoio") return SegmentKind::Corridor;
  if (t == "ramp" || t == "rampa") return SegmentKind::Ramp;
  if (t == "lift" || t == "montacarichi" || t == "ascensore")
    return SegmentKind::Lift;
  if (t == "stairs" || t == "scale" || t == "scala") return SegmentKind::Stairs;
  if (t == "turn" || t == "svolta" || t == "curva") return SegmentKind::Turn;
  if (t == "dock" || t == "banchina di carico" || t == "banchina")
    return SegmentKind::Dock;
  return std::nullopt;
}
std::optional<SegmentKind> suggestSegmentKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "montacarichi") || containsCi(label, "lift") ||
      containsCi(label, "ascensore"))
    return SegmentKind::Lift;
  if (containsCi(label, "rampa") || containsCi(label, "ramp"))
    return SegmentKind::Ramp;
  if (containsCi(label, "scale") || containsCi(label, "stairs") ||
      containsCi(label, "scala"))
    return SegmentKind::Stairs;
  if (containsCi(label, "banchina") || containsCi(label, "dock") ||
      containsCi(label, "carico"))
    return SegmentKind::Dock;
  if (containsCi(label, "svolta") || containsCi(label, "turn") ||
      containsCi(label, "curva"))
    return SegmentKind::Turn;
  if (containsCi(label, "corridoio") || containsCi(label, "corridor"))
    return SegmentKind::Corridor;
  if (containsCi(label, "porta") || containsCi(label, "door"))
    return SegmentKind::Door;
  return std::nullopt;
}

bool RouteSegment::finite() const {
  return fin(clearWidthM) && fin(clearHeightM) && fin(lengthM) && fin(riseM) &&
         fin(capacityKg) && fin(handlingSeconds);
}
std::optional<double> RouteSegment::slopeDeg() const {
  if ((kind != SegmentKind::Ramp && kind != SegmentKind::Stairs) || !finite() ||
      lengthM <= 0 || std::abs(riseM) >= lengthM)
    return std::nullopt;
  return modules::rad2deg(std::asin(riseM / lengthM));
}
std::optional<double> RouteSegment::gradientPercent() const {
  if ((kind != SegmentKind::Ramp && kind != SegmentKind::Stairs) || !finite() ||
      lengthM <= 0 || std::abs(riseM) >= lengthM)
    return std::nullopt;
  const double run = std::sqrt(lengthM * lengthM - riseM * riseM);
  return 100.0 * riseM / run;
}

bool CaseItem::finite() const {
  return fin(widthM) && fin(depthM) && fin(heightM) && fin(massKg);
}
double CaseItem::footprintM2() const {
  return (widthM > 0 && depthM > 0) ? widthM * depthM : 0;
}
double CaseItem::volumeM3() const {
  return (widthM > 0 && depthM > 0 && heightM > 0) ? widthM * depthM * heightM : 0;
}
double CaseItem::minFootprintM2() const {
  if (!finite() || widthM <= 0 || depthM <= 0 || heightM <= 0) return 0;
  return std::min({widthM * depthM, widthM * heightM, depthM * heightM});
}
double CaseItem::longestM() const {
  if (!finite()) return 0;
  return std::max({widthM, depthM, heightM});
}

bool caseFitsSegment(const CaseItem& c, const RouteSegment& s) {
  if (!c.finite() || !s.finite() || c.widthM <= 0 || c.depthM <= 0 ||
      c.heightM <= 0 || s.clearWidthM <= 0)
    return false;
  const std::array<double, 3> d{c.widthM, c.depthM, c.heightM};
  for (int w = 0; w < 3; ++w)
    for (int h = 0; h < 3; ++h) {
      if (w == h) continue;
      if (d[w] <= s.clearWidthM &&
          (s.clearHeightM <= 0 || d[h] <= s.clearHeightM))
        return true;
    }
  return false;
}
const RouteSegment* firstBlockingSegment(const CaseItem& c,
                                         const std::vector<RouteSegment>& route) {
  for (const RouteSegment& s : route)
    if (!caseFitsSegment(c, s)) return &s;
  return nullptr;
}
bool caseFitsRoute(const CaseItem& c, const std::vector<RouteSegment>& route) {
  return firstBlockingSegment(c, route) == nullptr;
}
std::optional<std::pair<double, std::string>> routeBottleneckWidth(
    const std::vector<RouteSegment>& route) {
  std::optional<std::pair<double, std::string>> best;
  for (const RouteSegment& s : route)
    if (fin(s.clearWidthM) && s.clearWidthM > 0 &&
        (!best || s.clearWidthM < best->first))
      best = std::pair{s.clearWidthM, s.name};
  return best;
}
std::optional<std::pair<double, std::string>> routeBottleneckHeight(
    const std::vector<RouteSegment>& route) {
  std::optional<std::pair<double, std::string>> best;
  for (const RouteSegment& s : route)
    if (fin(s.clearHeightM) && s.clearHeightM > 0 &&
        (!best || s.clearHeightM < best->first))
      best = std::pair{s.clearHeightM, s.name};
  return best;
}
double routeLengthM(const std::vector<RouteSegment>& route) {
  double t = 0;
  for (const RouteSegment& s : route) if (fin(s.lengthM) && s.lengthM > 0) t += s.lengthM;
  return t;
}
std::optional<double> routeTravelSeconds(const std::vector<RouteSegment>& route,
                                         double speedMps) {
  if (!fin(speedMps) || speedMps <= 0) return std::nullopt;
  double handling = 0;
  for (const RouteSegment& s : route)
    if (fin(s.handlingSeconds) && s.handlingSeconds > 0) handling += s.handlingSeconds;
  return routeLengthM(route) / speedMps + handling;
}
std::optional<double> rampPushForceN(const CaseItem& c, const RouteSegment& s) {
  auto slope = s.slopeDeg();
  if (!slope || !c.finite() || c.massKg <= 0) return std::nullopt;
  return c.massKg * kGravityMps2 * std::sin(modules::deg2rad(*slope));
}
LiftStatus liftStatus(double loadKg, double capacityKg, double* utilization) {
  if (utilization)
    *utilization = (fin(loadKg) && fin(capacityKg) && capacityKg > 0)
                       ? loadKg / capacityKg : 0;
  if (!fin(loadKg) || !fin(capacityKg) || loadKg <= 0 || capacityKg <= 0)
    return LiftStatus::Unknown;
  return loadKg <= capacityKg ? LiftStatus::Ok : LiftStatus::Over;
}
PackPlan packPlan(const std::vector<CaseItem>& cases, double truckFloorAreaM2,
                  int stackLayers) {
  PackPlan p;
  const int layers = std::max(1, stackLayers);
  for (const CaseItem& c : cases) {
    if (!c.finite() || c.quantity < 1) continue;
    p.totalCases += c.quantity;
    const int stacks = c.stackable
        ? (c.quantity + layers - 1) / layers : c.quantity;
    p.floorAreaUsedM2 += stacks * c.footprintM2();
    if (c.massKg > 0) p.knownMassKg += c.massKg * c.quantity;
    else p.unknownMassCases += c.quantity;
  }
  if (fin(truckFloorAreaM2) && truckFloorAreaM2 > 0) {
    p.floorUtilization = p.floorAreaUsedM2 / truckFloorAreaM2;
    p.fitsFloor = p.floorAreaUsedM2 <= truckFloorAreaM2;
  }
  return p;
}
std::string explainCase(const CaseItem& c) {
  std::string s = c.name + ": " + fmt("%.2f", c.widthM) + "x" +
                  fmt("%.2f", c.depthM) + "x" + fmt("%.2f", c.heightM) + " m, " +
                  std::to_string(std::max(0, c.quantity)) + " pcs, " +
                  (c.massKg > 0 ? fmt("%.1f kg each", c.massKg)
                                : std::string("mass unknown"));
  return s + " [" + kLoadInDisclaimer + "]";
}

std::vector<LoadInDiagnostic> validateRoute(
    const std::vector<RouteSegment>& route, const std::vector<CaseItem>& cases,
    double maxSlopeDeg) {
  std::vector<LoadInDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& subj,
                 const std::string& msg) { out.push_back({code, level, subj, msg}); };
  bool hasStairs = false;
  for (size_t i = 0; i < route.size(); ++i) {
    const RouteSegment& s = route[i];
    if (s.kind == SegmentKind::Stairs) hasStairs = true;
    if (!s.finite()) { add("non-finite", "error", s.name, "non-finite figure"); continue; }
    if (s.clearWidthM <= 0)
      add("clear-width-unknown", "warning", s.name,
          "clear width not entered; nothing can be planned through it");
    if (s.lengthM < 0)
      add("bad-length", "error", s.name, "segment length < 0");
    if ((s.kind == SegmentKind::Ramp || s.kind == SegmentKind::Stairs) &&
        s.lengthM > 0 && std::abs(s.riseM) >= s.lengthM)
      add("rise-exceeds-length", "error", s.name,
          "|rise| >= length: slope undefined");
    if (auto slope = s.slopeDeg();
        slope && fin(maxSlopeDeg) && maxSlopeDeg > 0 &&
        std::abs(*slope) > maxSlopeDeg)
      add("slope-steep", "warning", s.name,
          "slope " + fmt("%.1f", std::abs(*slope)) +
              " deg exceeds entered planning maximum " +
              fmt("%.1f", maxSlopeDeg) + " deg");
    if ((s.kind == SegmentKind::Lift || s.kind == SegmentKind::Dock) &&
        s.capacityKg <= 0)
      add("capacity-unknown", "warning", s.name,
          "entered capacity missing; lift status Unknown, never Ok");
    for (size_t j = i + 1; j < route.size(); ++j)
      if (ciEq(s.name, route[j].name))
        add("duplicate-segment", "error", s.name, "duplicate segment name (ci)");
  }
  for (size_t i = 0; i < cases.size(); ++i) {
    const CaseItem& c = cases[i];
    if (!c.finite()) { add("non-finite", "error", c.name, "non-finite figure"); continue; }
    if (c.widthM <= 0 || c.depthM <= 0 || c.heightM <= 0)
      add("bad-size", "error", c.name, "case dimensions must be positive");
    if (c.quantity < 1)
      add("bad-quantity", "error", c.name, "quantity must be >= 1");
    if (c.massKg <= 0)
      add("mass-unknown", "warning", c.name,
          "mass not entered; push force / lift load unknown");
    if (const RouteSegment* block = firstBlockingSegment(c, route))
      add("case-blocked", "error", c.name,
          "does not fit segment '" + block->name + "' in any orientation");
    if (c.wheeled && hasStairs)
      add("wheeled-on-stairs", "warning", c.name,
          "wheeled case meets stairs on the route: plan a carry or reroute");
    if (c.massKg > 0)
      for (const RouteSegment& s : route)
        if ((s.kind == SegmentKind::Lift || s.kind == SegmentKind::Dock) &&
            liftStatus(c.massKg, s.capacityKg) == LiftStatus::Over)
          add("over-lift-capacity", "error", c.name,
              "single case exceeds entered capacity of '" + s.name + "'");
    for (size_t j = i + 1; j < cases.size(); ++j)
      if (ciEq(c.name, cases[j].name))
        add("duplicate-case", "error", c.name, "duplicate case name (ci)");
  }
  return out;
}

bool LoadInBook::addSegment(RouteSegment s) {
  if (s.name.empty() || !s.finite()) return false;
  for (const RouteSegment& q : route_) if (ciEq(q.name, s.name)) return false;
  s.id = nextId_++;
  route_.push_back(std::move(s));
  return true;
}
bool LoadInBook::addCase(CaseItem c) {
  if (c.name.empty() || !c.finite() || c.widthM <= 0 || c.depthM <= 0 ||
      c.heightM <= 0 || c.quantity < 1)
    return false;
  for (const CaseItem& q : cases_) if (ciEq(q.name, c.name)) return false;
  c.id = nextId_++;
  cases_.push_back(std::move(c));
  return true;
}
bool LoadInBook::removeSegment(const std::string& name) {
  for (size_t i = 0; i < route_.size(); ++i)
    if (ciEq(route_[i].name, name)) { route_.erase(route_.begin() + long(i)); return true; }
  return false;
}
bool LoadInBook::removeCase(const std::string& name) {
  for (size_t i = 0; i < cases_.size(); ++i)
    if (ciEq(cases_[i].name, name)) { cases_.erase(cases_.begin() + long(i)); return true; }
  return false;
}
const RouteSegment* LoadInBook::findSegment(const std::string& name) const {
  for (const RouteSegment& s : route_) if (ciEq(s.name, name)) return &s;
  return nullptr;
}
const CaseItem* LoadInBook::findCase(const std::string& name) const {
  for (const CaseItem& c : cases_) if (ciEq(c.name, name)) return &c;
  return nullptr;
}
std::vector<const CaseItem*> LoadInBook::searchCases(const std::string& text) const {
  std::vector<const CaseItem*> out;
  for (const CaseItem& c : cases_)
    if (text.empty() || modules::containsCi(c.name, text) ||
        modules::containsCi(c.notes, text))
      out.push_back(&c);
  return out;
}
int LoadInBook::totalCases() const {
  int t = 0; for (const CaseItem& c : cases_) t += std::max(0, c.quantity); return t;
}
double LoadInBook::knownMassKg() const {
  double t = 0;
  for (const CaseItem& c : cases_)
    if (c.massKg > 0) t += c.massKg * std::max(0, c.quantity);
  return t;
}
int LoadInBook::unknownMassCases() const {
  int t = 0;
  for (const CaseItem& c : cases_)
    if (c.massKg <= 0) t += std::max(0, c.quantity);
  return t;
}
std::string LoadInBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage10-loadin\",\"route\":[";
  bool first = true;
  for (const RouteSegment& q : route_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(q.name) + ",\"kind\":" + jsonStr(toString(q.kind)) +
         ",\"clearWidthM\":" + jsonNum(q.clearWidthM) +
         ",\"clearHeightM\":" + jsonNum(q.clearHeightM) +
         ",\"lengthM\":" + jsonNum(q.lengthM) + ",\"riseM\":" + jsonNum(q.riseM) +
         ",\"capacityKg\":" + jsonNum(q.capacityKg) +
         ",\"handlingSeconds\":" + jsonNum(q.handlingSeconds) +
         ",\"notes\":" + jsonStr(q.notes) + "}";
  }
  s += "],\"cases\":[";
  first = true;
  for (const CaseItem& c : cases_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(c.name) + ",\"widthM\":" + jsonNum(c.widthM) +
         ",\"depthM\":" + jsonNum(c.depthM) + ",\"heightM\":" + jsonNum(c.heightM) +
         ",\"massKg\":" + jsonNum(c.massKg) +
         ",\"quantity\":" + std::to_string(c.quantity) +
         ",\"stackable\":" + (c.stackable ? "true" : "false") +
         ",\"wheeled\":" + (c.wheeled ? "true" : "false") +
         ",\"notes\":" + jsonStr(c.notes) + "}";
  }
  return s + "]}";
}
bool LoadInBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* route = root->find("route");
  const detail::Json* cases = root->find("cases");
  if (!route || route->type != detail::Json::Type::Arr || !cases ||
      cases->type != detail::Json::Type::Arr) {
    if (error) *error = "missing route/cases arrays";
    return false;
  }
  LoadInBook tmp;
  for (const detail::Json& j : route->arr) {
    RouteSegment s;
    s.name = j.getStr("name");
    auto k = segmentKindFromString(j.getStr("kind", "Door"));
    if (!k) { if (error) *error = "unknown segment kind"; return false; }
    s.kind = *k;
    s.clearWidthM = j.getNum("clearWidthM");
    s.clearHeightM = j.getNum("clearHeightM");
    s.lengthM = j.getNum("lengthM");
    s.riseM = j.getNum("riseM");
    s.capacityKg = j.getNum("capacityKg");
    s.handlingSeconds = j.getNum("handlingSeconds");
    s.notes = j.getStr("notes");
    if (!tmp.addSegment(s)) { if (error) *error = "invalid or duplicate segment"; return false; }
  }
  for (const detail::Json& j : cases->arr) {
    CaseItem c;
    c.name = j.getStr("name");
    c.widthM = j.getNum("widthM"); c.depthM = j.getNum("depthM");
    c.heightM = j.getNum("heightM"); c.massKg = j.getNum("massKg");
    c.quantity = static_cast<int>(j.getNum("quantity", 1));
    c.stackable = j.getBool("stackable", true);
    c.wheeled = j.getBool("wheeled", true);
    c.notes = j.getStr("notes");
    if (!tmp.addCase(c)) { if (error) *error = "invalid or duplicate case"; return false; }
  }
  *this = std::move(tmp);
  return true;
}
std::string LoadInBook::routeCsv() const {
  std::string s = std::string(kLoadInDisclaimer) +
      "\nsegment,kind,clear_width_m,clear_height_m,length_m,rise_m,slope_deg,"
      "capacity_kg\n";
  for (const RouteSegment& q : route_) {
    auto slope = q.slopeDeg();
    s += csvCell(q.name) + "," + toString(q.kind) + "," +
         (q.clearWidthM > 0 ? fmt("%.3f", q.clearWidthM) : std::string("unknown")) +
         "," +
         (q.clearHeightM > 0 ? fmt("%.3f", q.clearHeightM) : std::string("unknown")) +
         "," + fmt("%.3f", q.lengthM) + "," + fmt("%.3f", q.riseM) + "," +
         (slope ? fmt("%.2f", *slope) : std::string("n/a")) + "," +
         (q.capacityKg > 0 ? fmt("%.1f", q.capacityKg) : std::string("unknown")) +
         "\n";
  }
  s += "case,width_m,depth_m,height_m,mass_kg,quantity,stackable,wheeled,fits_route\n";
  for (const CaseItem& c : cases_)
    s += csvCell(c.name) + "," + fmt("%.3f", c.widthM) + "," + fmt("%.3f", c.depthM) +
         "," + fmt("%.3f", c.heightM) + "," +
         (c.massKg > 0 ? fmt("%.1f", c.massKg) : std::string("unknown")) + "," +
         std::to_string(c.quantity) + "," + (c.stackable ? "yes" : "no") + "," +
         (c.wheeled ? "yes" : "no") + "," +
         (caseFitsRoute(c, route_) ? "yes" : "no") + "\n";
  return s;
}

} // namespace lumen::stage10
