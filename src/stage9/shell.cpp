// LUMEN stage9 shell — see header. Planning model only.
#include "lumen/stage9/shell.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage9 {
namespace {
bool fin(double v) { return std::isfinite(v); }
bool fin3(Vec3 v) { return fin(v.x) && fin(v.y) && fin(v.z); }
Vec3 cross(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) out += (c == '"') ? "\"\"" : std::string(1, c);
  return out + "\"";
}
std::string fmt(const char* f, double v) {
  char buf[64]; std::snprintf(buf, sizeof buf, f, v); return buf;
}
} // namespace

const char* toString(PanelKind k) {
  switch (k) {
    case PanelKind::Tower: return "Tower";
    case PanelKind::Ceiling: return "Ceiling";
    case PanelKind::SideWall: return "SideWall";
    case PanelKind::RearWall: return "RearWall";
    case PanelKind::Canopy: return "Canopy";
    case PanelKind::Diffuser: return "Diffuser";
  }
  return "Tower";
}
const char* panelKindNameIt(PanelKind k) {
  switch (k) {
    case PanelKind::Tower: return "Torre acustica";
    case PanelKind::Ceiling: return "Riflettore soffitto";
    case PanelKind::SideWall: return "Parete laterale";
    case PanelKind::RearWall: return "Parete di fondo";
    case PanelKind::Canopy: return "Baldacchino acustico";
    case PanelKind::Diffuser: return "Diffusore";
  }
  return "Torre acustica";
}
std::optional<PanelKind> panelKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "tower" || t == "torre" || t == "torre acustica") return PanelKind::Tower;
  if (t == "ceiling" || t == "soffitto" || t == "riflettore soffitto")
    return PanelKind::Ceiling;
  if (t == "sidewall" || t == "side wall" || t == "parete laterale")
    return PanelKind::SideWall;
  if (t == "rearwall" || t == "rear wall" || t == "parete di fondo" ||
      t == "fondo")
    return PanelKind::RearWall;
  if (t == "canopy" || t == "baldacchino" || t == "baldacchino acustico")
    return PanelKind::Canopy;
  if (t == "diffuser" || t == "diffusore") return PanelKind::Diffuser;
  return std::nullopt;
}
std::optional<PanelKind> suggestPanelKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "diffus")) return PanelKind::Diffuser;
  if (containsCi(label, "baldacchino") || containsCi(label, "canopy"))
    return PanelKind::Canopy;
  if (containsCi(label, "soffitto") || containsCi(label, "ceiling") ||
      containsCi(label, "riflettore"))
    return PanelKind::Ceiling;
  if (containsCi(label, "laterale") || containsCi(label, "side wall") ||
      containsCi(label, "sidewall"))
    return PanelKind::SideWall;
  if (containsCi(label, "fondo") || containsCi(label, "rear"))
    return PanelKind::RearWall;
  if (containsCi(label, "torre") || containsCi(label, "tower"))
    return PanelKind::Tower;
  return std::nullopt;
}
std::pair<double, double> typicalTiltBandDeg(PanelKind k) {
  switch (k) {
    case PanelKind::Ceiling: return {5.0, 45.0};
    case PanelKind::Canopy: return {0.0, 35.0};
    case PanelKind::Diffuser: return {-30.0, 30.0};
    default: return {-10.0, 15.0};  // towers / walls near vertical
  }
}

bool Panel::finite() const {
  return fin3(center) && fin(widthM) && fin(heightM) && fin(yawDeg) &&
         fin(tiltDeg) && fin(thicknessM) && fin(massKg);
}
double Panel::areaM2() const {
  if (!finite()) return 0;
  return std::max(0.0, widthM) * std::max(0.0, heightM);
}
Vec3 Panel::normal() const {
  if (!fin(yawDeg) || !fin(tiltDeg)) return {};
  const double y = modules::deg2rad(yawDeg), t = modules::deg2rad(tiltDeg);
  return {std::sin(y) * std::cos(t), -std::sin(t), std::cos(y) * std::cos(t)};
}
modules::Aabb Panel::bounds() const {
  modules::Aabb box;
  if (!finite() || widthM <= 0 || heightM <= 0) return box;
  const double y = modules::deg2rad(yawDeg);
  const Vec3 u{std::cos(y), 0, -std::sin(y)};       // width axis
  const Vec3 v = cross(normal(), u);                 // height axis
  const Vec3 n = normal();
  const double halfT = std::max(0.0, thicknessM) / 2;
  for (double su : {-0.5, 0.5})
    for (double sv : {-0.5, 0.5})
      for (double sn : {-1.0, 1.0})
        box.expand(center + u * (su * widthM) + v * (sv * heightM) +
                   n * (sn * halfT));
  return box;
}
std::optional<double> Panel::massPerAreaKgM2() const {
  if (!finite() || massKg <= 0 || areaM2() <= 0) return std::nullopt;
  return massKg / areaM2();
}

std::optional<Vec3> reflectedDirection(const Panel& p, Vec3 source) {
  if (!p.finite() || !fin3(source)) return std::nullopt;
  const Vec3 d = p.center - source;
  if (d.length() < 1e-9) return std::nullopt;
  const Vec3 dn = d.normalized(), n = p.normal();
  if (dn.dot(n) >= 0) return std::nullopt;  // source behind the face
  return (dn - n * (2.0 * dn.dot(n))).normalized();
}
std::optional<double> reflectionMissDeg(const Panel& p, Vec3 source,
                                        Vec3 listener) {
  auto r = reflectedDirection(p, source);
  if (!r || !fin3(listener)) return std::nullopt;
  const Vec3 to = listener - p.center;
  if (to.length() < 1e-9) return std::nullopt;
  const double c = modules::clampd(r->dot(to.normalized()), -1.0, 1.0);
  return modules::rad2deg(std::acos(c));
}
double reflectionPathM(const Panel& p, Vec3 source, Vec3 listener) {
  if (!p.finite() || !fin3(source) || !fin3(listener)) return 0;
  return (p.center - source).length() + (listener - p.center).length();
}
double reflectionDelayMs(const Panel& p, Vec3 source, Vec3 listener,
                         double speedOfSoundMps) {
  if (!fin(speedOfSoundMps) || speedOfSoundMps <= 0) return 0;
  const double path = reflectionPathM(p, source, listener);
  if (path <= 0) return 0;
  const double direct = (listener - source).length();
  return (path - direct) / speedOfSoundMps * 1000.0;
}
const char* delayClass(double delayMs, double earlyThresholdMs) {
  if (!fin(delayMs) || delayMs < 0 || !fin(earlyThresholdMs) ||
      earlyThresholdMs < 0)
    return "invalid";
  return delayMs <= earlyThresholdMs ? "early" : "late";
}
std::optional<AimSolution> aimPanelAt(const Panel& p, Vec3 source,
                                      Vec3 listener) {
  if (!p.finite() || !fin3(source) || !fin3(listener)) return std::nullopt;
  const Vec3 d = p.center - source, r = listener - p.center;
  if (d.length() < 1e-9 || r.length() < 1e-9) return std::nullopt;
  const Vec3 nRaw = r.normalized() - d.normalized();  // r = d - 2(d.n)n
  if (nRaw.length() < 1e-9) return std::nullopt;  // straight through
  const Vec3 n = nRaw.normalized();
  AimSolution a;
  a.tiltDeg = modules::rad2deg(std::asin(modules::clampd(-n.y, -1.0, 1.0)));
  a.yawDeg = (std::abs(n.x) < 1e-12 && std::abs(n.z) < 1e-12)
                 ? 0.0
                 : modules::rad2deg(std::atan2(n.x, n.z));
  return a;
}
double listenerCoverage(const std::vector<Panel>& panels, Vec3 source,
                        const std::vector<Vec3>& listeners,
                        double toleranceDeg) {
  if (listeners.empty() || !fin(toleranceDeg) || toleranceDeg < 0) return 0;
  int hit = 0;
  for (Vec3 l : listeners)
    for (const Panel& p : panels) {
      auto miss = reflectionMissDeg(p, source, l);
      if (miss && *miss <= toleranceDeg) { ++hit; break; }
    }
  return double(hit) / double(listeners.size());
}
const Panel* bestPanelFor(const std::vector<Panel>& panels, Vec3 source,
                          Vec3 listener) {
  const Panel* best = nullptr;
  double bestMiss = 0;
  for (const Panel& p : panels) {
    auto miss = reflectionMissDeg(p, source, listener);
    if (miss && (!best || *miss < bestMiss)) { best = &p; bestMiss = *miss; }
  }
  return best;
}
std::string explainPanel(const Panel& p) {
  std::string s = p.name + " (" + panelKindNameIt(p.kind) + ") " +
                  fmt("%.2f", p.widthM) + "x" + fmt("%.2f", p.heightM) +
                  " m, yaw " + fmt("%.1f", p.yawDeg) + " deg, tilt " +
                  fmt("%.1f", p.tiltDeg) + " deg";
  s += p.massKg > 0 ? ", " + fmt("%.1f", p.massKg) + " kg entered"
                     : ", mass unknown";
  return s + " [" + kShellDisclaimer + "]";
}

StoragePlan storagePlan(const std::vector<Panel>& panels, double gapM) {
  StoragePlan plan;
  const double gap = (fin(gapM) && gapM > 0) ? gapM : 0.0;
  for (const Panel& p : panels) {
    if (!p.finite() || p.widthM <= 0 || p.heightM <= 0) continue;
    ++plan.panelCount;
    plan.footprintM2 = std::max(plan.footprintM2, p.areaM2());
    plan.stackHeightM += std::max(0.0, p.thicknessM);
  }
  if (plan.panelCount > 1) plan.stackHeightM += gap * (plan.panelCount - 1);
  plan.volumeM3 = plan.footprintM2 * plan.stackHeightM;
  return plan;
}

LoadStatus shellLoadStatus(double totalMassKg, double capacityKg,
                           double* utilization) {
  if (utilization) *utilization = 0;
  if (!fin(totalMassKg) || !fin(capacityKg) || totalMassKg <= 0 ||
      capacityKg <= 0)
    return LoadStatus::Unknown;
  const double u = totalMassKg / capacityKg;
  if (utilization) *utilization = u;
  return u > 1.0 ? LoadStatus::Over : LoadStatus::Ok;
}

std::vector<ShellDiagnostic> validateShell(const std::vector<Panel>& panels) {
  std::vector<ShellDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& panel,
                 const std::string& msg) {
    out.push_back({code, level, panel, msg});
  };
  for (size_t i = 0; i < panels.size(); ++i) {
    const Panel& p = panels[i];
    if (!p.finite()) {
      add("non-finite", "error", p.name, "panel has non-finite figures");
      continue;
    }
    if (p.widthM <= 0 || p.heightM <= 0)
      add("non-positive-face", "error", p.name, "panel face must be positive");
    const auto band = typicalTiltBandDeg(p.kind);
    if (p.tiltDeg < band.first || p.tiltDeg > band.second)
      add("tilt-outside-band", "warning", p.name,
          "tilt outside the typical band for this kind (planning hint)");
    if ((p.kind == PanelKind::Ceiling || p.kind == PanelKind::Canopy) &&
        p.center.y - p.heightM / 2 <= 0.5)
      add("ceiling-too-low", "warning", p.name,
          "ceiling/canopy reflector reaches near floor level");
    if (p.kind == PanelKind::Tower && p.center.y - p.heightM / 2 > 0.05)
      add("tower-floating", "warning", p.name,
          "tower base is above the floor; check support/trim entered");
    if (p.massKg <= 0)
      add("mass-unknown", "info", p.name,
          "mass not entered; load totals exclude this panel");
    if (p.center.z > 0)
      add("downstage-of-plaster", "warning", p.name,
          "panel centre is downstage of the plaster line (z>0)");
    for (size_t j = i + 1; j < panels.size(); ++j) {
      const Panel& q = panels[j];
      if (modules::toLower(p.name) == modules::toLower(q.name))
        add("duplicate-name", "error", p.name, "duplicate panel name (ci)");
      const auto a = p.bounds(), b = q.bounds();
      if (a.valid && b.valid && a.min.x < b.max.x && b.min.x < a.max.x &&
          a.min.y < b.max.y && b.min.y < a.max.y && a.min.z < b.max.z &&
          b.min.z < a.max.z)
        add("panel-overlap", "warning", p.name,
            "panel bounds overlap '" + q.name + "' (AABB check)");
    }
  }
  return out;
}

// ------------------------------------------------------------------- book
bool ShellBook::add(Panel p) {
  if (p.name.empty() || !p.finite() || p.widthM <= 0 || p.heightM <= 0)
    return false;
  if (find(p.name)) return false;
  p.id = nextId_++;
  panels_.push_back(std::move(p));
  return true;
}
bool ShellBook::remove(const std::string& name) {
  const std::string t = modules::toLower(name);
  auto it = std::find_if(panels_.begin(), panels_.end(), [&](const Panel& p) {
    return modules::toLower(p.name) == t;
  });
  if (it == panels_.end()) return false;
  panels_.erase(it);
  return true;
}
const Panel* ShellBook::find(const std::string& name) const {
  const std::string t = modules::toLower(name);
  for (const Panel& p : panels_)
    if (modules::toLower(p.name) == t) return &p;
  return nullptr;
}
std::vector<const Panel*> ShellBook::search(const std::string& text) const {
  std::vector<const Panel*> out;
  for (const Panel& p : panels_)
    if (modules::containsCi(p.name, text) || modules::containsCi(p.notes, text) ||
        modules::containsCi(toString(p.kind), text) ||
        modules::containsCi(panelKindNameIt(p.kind), text))
      out.push_back(&p);
  return out;
}
std::vector<const Panel*> ShellBook::byKind(PanelKind k) const {
  std::vector<const Panel*> out;
  for (const Panel& p : panels_) if (p.kind == k) out.push_back(&p);
  return out;
}
double ShellBook::totalAreaM2() const {
  double s = 0; for (const Panel& p : panels_) s += p.areaM2(); return s;
}
double ShellBook::knownMassKg() const {
  double s = 0;
  for (const Panel& p : panels_) if (p.finite() && p.massKg > 0) s += p.massKg;
  return s;
}
int ShellBook::unknownMassCount() const {
  int n = 0;
  for (const Panel& p : panels_) if (!(p.finite() && p.massKg > 0)) ++n;
  return n;
}
std::string ShellBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage9-shell\",\"panels\":[";
  bool first = true;
  for (const Panel& p : panels_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(p.name) + ",\"panelKind\":" +
         jsonStr(toString(p.kind)) + ",\"cx\":" + jsonNum(p.center.x) +
         ",\"cy\":" + jsonNum(p.center.y) + ",\"cz\":" + jsonNum(p.center.z) +
         ",\"widthM\":" + jsonNum(p.widthM) +
         ",\"heightM\":" + jsonNum(p.heightM) +
         ",\"yawDeg\":" + jsonNum(p.yawDeg) +
         ",\"tiltDeg\":" + jsonNum(p.tiltDeg) +
         ",\"thicknessM\":" + jsonNum(p.thicknessM) +
         ",\"massKg\":" + jsonNum(p.massKg) +
         ",\"notes\":" + jsonStr(p.notes) + "}";
  }
  return s + "]}";
}
bool ShellBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("panels");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing panels array";
    return false;
  }
  ShellBook tmp;
  for (const auto& j : arr->arr) {
    Panel p;
    p.name = j.getStr("name");
    auto k = panelKindFromString(j.getStr("panelKind", "Tower"));
    if (!k) { if (error) *error = "unknown panelKind"; return false; }
    p.kind = *k;
    p.center = {j.getNum("cx"), j.getNum("cy", 3), j.getNum("cz", -6)};
    p.widthM = j.getNum("widthM", 2); p.heightM = j.getNum("heightM", 4);
    p.yawDeg = j.getNum("yawDeg"); p.tiltDeg = j.getNum("tiltDeg");
    p.thicknessM = j.getNum("thicknessM", 0.08);
    p.massKg = j.getNum("massKg"); p.notes = j.getStr("notes");
    if (!tmp.add(std::move(p))) {
      if (error) *error = "invalid or duplicate panel";
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string ShellBook::scheduleCsv() const {
  std::vector<const Panel*> rows;
  for (const Panel& p : panels_) rows.push_back(&p);
  std::sort(rows.begin(), rows.end(), [](const Panel* a, const Panel* b) {
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  std::string s = std::string(kShellDisclaimer) +
      "\nname,kind,kind_it,cx_m,cy_m,cz_m,width_m,height_m,area_m2,"
      "yaw_deg,tilt_deg,mass_kg,notes\n";
  for (const Panel* p : rows)
    s += csvCell(p->name) + "," + toString(p->kind) + "," +
         csvCell(panelKindNameIt(p->kind)) + "," + fmt("%.3f", p->center.x) +
         "," + fmt("%.3f", p->center.y) + "," + fmt("%.3f", p->center.z) +
         "," + fmt("%.3f", p->widthM) + "," + fmt("%.3f", p->heightM) + "," +
         fmt("%.3f", p->areaM2()) + "," + fmt("%.2f", p->yawDeg) + "," +
         fmt("%.2f", p->tiltDeg) + "," +
         (p->massKg > 0 ? fmt("%.2f", p->massKg) : std::string("unknown")) +
         "," + csvCell(p->notes) + "\n";
  return s;
}

} // namespace lumen::stage9
