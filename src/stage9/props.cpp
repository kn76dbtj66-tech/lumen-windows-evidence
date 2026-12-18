// LUMEN stage9 props — see header. Planning model only.
#include "lumen/stage9/props.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::stage9 {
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
double normYawDelta(double deg) {  // smallest signed turn, -180..180
  double d = std::fmod(deg + 180.0, 360.0);
  if (d < 0) d += 360.0;
  return d - 180.0;
}
} // namespace

const char* toString(PropKind k) {
  switch (k) {
    case PropKind::Furniture: return "Furniture";
    case PropKind::HandProp: return "HandProp";
    case PropKind::SetDressing: return "SetDressing";
    case PropKind::FoodDrink: return "FoodDrink";
    case PropKind::Document: return "Document";
    case PropKind::Instrument: return "Instrument";
    case PropKind::Breakaway: return "Breakaway";
    case PropKind::Consumable: return "Consumable";
  }
  return "Furniture";
}
const char* propKindNameIt(PropKind k) {
  switch (k) {
    case PropKind::Furniture: return "Arredo";
    case PropKind::HandProp: return "Oggetto di scena";
    case PropKind::SetDressing: return "Allestimento";
    case PropKind::FoodDrink: return "Cibo e bevande";
    case PropKind::Document: return "Documento";
    case PropKind::Instrument: return "Strumento";
    case PropKind::Breakaway: return "Oggetto a rottura";
    case PropKind::Consumable: return "Materiale di consumo";
  }
  return "Arredo";
}
std::optional<PropKind> propKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "furniture" || t == "arredo" || t == "arredi") return PropKind::Furniture;
  if (t == "handprop" || t == "hand prop" || t == "oggetto di scena" ||
      t == "attrezzo")
    return PropKind::HandProp;
  if (t == "setdressing" || t == "set dressing" || t == "allestimento")
    return PropKind::SetDressing;
  if (t == "fooddrink" || t == "food" || t == "cibo" || t == "cibo e bevande")
    return PropKind::FoodDrink;
  if (t == "document" || t == "documento" || t == "lettera")
    return PropKind::Document;
  if (t == "instrument" || t == "strumento") return PropKind::Instrument;
  if (t == "breakaway" || t == "oggetto a rottura" || t == "a rottura")
    return PropKind::Breakaway;
  if (t == "consumable" || t == "materiale di consumo" || t == "consumo")
    return PropKind::Consumable;
  return std::nullopt;
}
std::optional<PropKind> suggestPropKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "rottura") || containsCi(label, "breakaway"))
    return PropKind::Breakaway;
  if (containsCi(label, "consumo") || containsCi(label, "consumable") ||
      containsCi(label, "candele") || containsCi(label, "candles"))
    return PropKind::Consumable;
  if (containsCi(label, "lettera") || containsCi(label, "document") ||
      containsCi(label, "libro") || containsCi(label, "book") ||
      containsCi(label, "giornale") || containsCi(label, "newspaper"))
    return PropKind::Document;
  if (containsCi(label, "vino") || containsCi(label, "wine") ||
      containsCi(label, "cibo") || containsCi(label, "food") ||
      containsCi(label, "calice") || containsCi(label, "goblet") ||
      containsCi(label, "piatto") || containsCi(label, "plate"))
    return PropKind::FoodDrink;
  if (containsCi(label, "violino") || containsCi(label, "violin") ||
      containsCi(label, "chitarra") || containsCi(label, "guitar") ||
      containsCi(label, "strumento") || containsCi(label, "instrument"))
    return PropKind::Instrument;
  if (containsCi(label, "tavolo") || containsCi(label, "table") ||
      containsCi(label, "sedia") || containsCi(label, "chair") ||
      containsCi(label, "divano") || containsCi(label, "sofa") ||
      containsCi(label, "letto") || containsCi(label, "bed") ||
      containsCi(label, "armadio") || containsCi(label, "wardrobe"))
    return PropKind::Furniture;
  if (containsCi(label, "tappeto") || containsCi(label, "rug") ||
      containsCi(label, "quadro") || containsCi(label, "painting") ||
      containsCi(label, "allestimento") || containsCi(label, "dressing"))
    return PropKind::SetDressing;
  if (containsCi(label, "spada") || containsCi(label, "sword") ||
      containsCi(label, "chiave") || containsCi(label, "key") ||
      containsCi(label, "telefono") || containsCi(label, "phone"))
    return PropKind::HandProp;
  return std::nullopt;
}
bool isConsumableKind(PropKind k) {
  return k == PropKind::Consumable || k == PropKind::FoodDrink ||
         k == PropKind::Breakaway;
}

bool Prop::finite() const {
  if (!fin(widthM) || !fin(depthM) || !fin(heightM) || !fin(massKgEach) ||
      !fin(unitsPerShow))
    return false;
  for (const Preset& p : presets)
    if (!fin(p.xM) || !fin(p.zM) || !fin(p.yawDeg)) return false;
  return true;
}
double Prop::footprintM2() const {
  if (!finite()) return 0;
  return std::max(0.0, widthM) * std::max(0.0, depthM);
}
std::optional<double> Prop::totalMassKg() const {
  if (!finite() || massKgEach <= 0 || quantity < 1) return std::nullopt;
  return massKgEach * quantity;
}
const Preset* Prop::presetFor(const std::string& scene) const {
  for (const Preset& p : presets) if (ciEq(p.scene, scene)) return &p;
  return nullptr;
}
modules::Aabb Prop::boundsAt(const Preset& p) const {
  modules::Aabb box;
  if (!finite() || widthM <= 0 || depthM <= 0) return box;
  const double y = modules::deg2rad(p.yawDeg);
  const double c = std::cos(y), s = std::sin(y);
  for (double sx : {-0.5, 0.5})
    for (double sz : {-0.5, 0.5}) {
      const double lx = sx * widthM, lz = sz * depthM;
      box.expand(Vec3{p.xM + lx * c + lz * s, 0, p.zM - lx * s + lz * c});
      box.expand(Vec3{p.xM + lx * c + lz * s, heightM, p.zM - lx * s + lz * c});
    }
  return box;
}

std::optional<int> crewForCarry(const Prop& p, double kgPerPerson) {
  if (!p.finite() || p.massKgEach <= 0 || !fin(kgPerPerson) ||
      kgPerPerson <= 0)
    return std::nullopt;
  return std::max(1, int(std::ceil(p.massKgEach / kgPerPerson)));
}
double storageAreaM2(const Prop& p, double clearanceFactor) {
  if (p.quantity < 1) return 0;
  const double f = (fin(clearanceFactor) && clearanceFactor >= 1.0)
                       ? clearanceFactor : 1.0;
  return p.footprintM2() * p.quantity * f;
}
std::optional<int> showsOfStock(const Prop& p) {
  if (!p.finite() || p.stockUnits < 0 || p.unitsPerShow <= 0)
    return std::nullopt;
  return int(std::floor(p.stockUnits / p.unitsPerShow));
}
bool needsReorder(const Prop& p, int warnShows) {
  auto shows = showsOfStock(p);
  return shows && *shows <= warnShows;
}
std::string explainProp(const Prop& p) {
  std::string s = p.name + " (" + propKindNameIt(p.kind) + ") x" +
                  std::to_string(p.quantity) + ", " +
                  std::to_string(p.presets.size()) + " preset(s)";
  auto mass = p.totalMassKg();
  s += mass ? ", " + fmt("%.1f", *mass) + " kg entered total"
            : ", mass unknown";
  if (p.fragile) s += ", fragile";
  return s + " [" + kPropsDisclaimer + "]";
}

const char* toString(MoveKind k) {
  switch (k) {
    case MoveKind::Appears: return "Appears";
    case MoveKind::Disappears: return "Disappears";
    case MoveKind::Moves: return "Moves";
    case MoveKind::Stays: return "Stays";
  }
  return "Stays";
}
std::vector<SceneMove> sceneChange(const std::vector<Prop>& props,
                                   const std::string& fromScene,
                                   const std::string& toScene,
                                   double carrySpeedMps, double handlingS,
                                   double kgPerPerson) {
  std::vector<SceneMove> out;
  const bool timingOk = fin(carrySpeedMps) && carrySpeedMps > 0 &&
                        fin(handlingS) && handlingS >= 0;
  for (const Prop& p : props) {
    const Preset* a = p.presetFor(fromScene);
    const Preset* b = p.presetFor(toScene);
    if (!a && !b) continue;
    SceneMove m;
    m.prop = p.name;
    if (!a) m.kind = MoveKind::Appears;
    else if (!b) m.kind = MoveKind::Disappears;
    else {
      m.distanceM = std::hypot(b->xM - a->xM, b->zM - a->zM);
      m.yawChangeDeg = normYawDelta(b->yawDeg - a->yawDeg);
      m.kind = (m.distanceM > 1e-6 || std::abs(m.yawChangeDeg) > 1e-6)
                   ? MoveKind::Moves : MoveKind::Stays;
      if (m.kind == MoveKind::Stays) { m.distanceM = 0; m.yawChangeDeg = 0; }
    }
    if (m.kind != MoveKind::Stays) {
      auto crew = crewForCarry(p, kgPerPerson);
      if (crew && timingOk && p.quantity >= 1)
        m.crewMinutes = *crew * p.quantity *
                        (m.distanceM / carrySpeedMps + handlingS) / 60.0;
    }
    out.push_back(std::move(m));
  }
  std::sort(out.begin(), out.end(), [](const SceneMove& a, const SceneMove& b) {
    return modules::toLower(a.prop) < modules::toLower(b.prop);
  });
  return out;
}
SceneChangeTotals sceneChangeTotals(const std::vector<SceneMove>& moves) {
  SceneChangeTotals t;
  for (const SceneMove& m : moves) {
    switch (m.kind) {
      case MoveKind::Appears: ++t.appears; break;
      case MoveKind::Disappears: ++t.disappears; break;
      case MoveKind::Moves: ++t.moves; break;
      case MoveKind::Stays: ++t.stays; break;
    }
    t.travelM += m.distanceM;
    if (m.kind != MoveKind::Stays) {
      if (m.crewMinutes) t.knownCrewMinutes += *m.crewMinutes;
      else ++t.unknownCrewMoves;
    }
  }
  return t;
}

std::vector<PropsDiagnostic> validateProps(const std::vector<Prop>& props) {
  std::vector<PropsDiagnostic> out;
  auto add = [&](const char* code, const char* level, const std::string& prop,
                 const std::string& msg) {
    out.push_back({code, level, prop, msg});
  };
  for (size_t i = 0; i < props.size(); ++i) {
    const Prop& p = props[i];
    if (!p.finite()) {
      add("non-finite", "error", p.name, "prop has non-finite figures");
      continue;
    }
    if (p.widthM <= 0 || p.depthM <= 0 || p.heightM <= 0)
      add("non-positive-size", "error", p.name, "prop size must be positive");
    if (p.quantity < 1)
      add("bad-quantity", "error", p.name, "quantity must be at least 1");
    if (p.massKgEach <= 0)
      add("mass-unknown", p.kind == PropKind::Furniture ? "warning" : "info",
          p.name, "mass not entered; crew figures exclude this prop");
    if (isConsumableKind(p.kind) && !showsOfStock(p))
      add("stock-figures-missing", "warning", p.name,
          "consumable without stock/burn figures; shows-of-stock unknown");
    else if (needsReorder(p))
      add("reorder-soon", "warning", p.name,
          "entered stock covers few shows; reorder hint");
    if (p.homeZone.empty())
      add("no-home-zone", "info", p.name, "no offstage home zone entered");
    if (p.presets.empty())
      add("no-presets", "info", p.name, "prop is preset in no scene");
    for (size_t a = 0; a < p.presets.size(); ++a)
      for (size_t b = a + 1; b < p.presets.size(); ++b)
        if (ciEq(p.presets[a].scene, p.presets[b].scene))
          add("duplicate-preset-scene", "error", p.name,
              "two presets for scene '" + p.presets[a].scene + "'");
    for (size_t j = i + 1; j < props.size(); ++j) {
      const Prop& q = props[j];
      if (ciEq(p.name, q.name))
        add("duplicate-name", "error", p.name, "duplicate prop name (ci)");
      for (const Preset& pa : p.presets) {
        const Preset* pb = q.presetFor(pa.scene);
        if (!pb) continue;
        const auto ba = p.boundsAt(pa), bb = q.boundsAt(*pb);
        if (ba.valid && bb.valid && ba.min.x < bb.max.x &&
            bb.min.x < ba.max.x && ba.min.z < bb.max.z && bb.min.z < ba.max.z)
          add("preset-overlap", "warning", p.name,
              "preset footprint overlaps '" + q.name + "' in scene '" +
                  pa.scene + "' (AABB check)");
      }
    }
  }
  return out;
}

// ------------------------------------------------------------------- book
bool PropsBook::add(Prop p) {
  if (p.name.empty() || !p.finite() || p.widthM <= 0 || p.depthM <= 0 ||
      p.heightM <= 0 || p.quantity < 1)
    return false;
  if (find(p.name)) return false;
  for (size_t a = 0; a < p.presets.size(); ++a)
    for (size_t b = a + 1; b < p.presets.size(); ++b)
      if (ciEq(p.presets[a].scene, p.presets[b].scene)) return false;
  p.id = nextId_++;
  props_.push_back(std::move(p));
  return true;
}
bool PropsBook::remove(const std::string& name) {
  auto it = std::find_if(props_.begin(), props_.end(),
                         [&](const Prop& p) { return ciEq(p.name, name); });
  if (it == props_.end()) return false;
  props_.erase(it);
  return true;
}
const Prop* PropsBook::find(const std::string& name) const {
  for (const Prop& p : props_) if (ciEq(p.name, name)) return &p;
  return nullptr;
}
std::vector<const Prop*> PropsBook::search(const std::string& text) const {
  std::vector<const Prop*> out;
  for (const Prop& p : props_)
    if (modules::containsCi(p.name, text) || modules::containsCi(p.notes, text) ||
        modules::containsCi(p.homeZone, text) ||
        modules::containsCi(toString(p.kind), text) ||
        modules::containsCi(propKindNameIt(p.kind), text))
      out.push_back(&p);
  return out;
}
std::vector<const Prop*> PropsBook::byKind(PropKind k) const {
  std::vector<const Prop*> out;
  for (const Prop& p : props_) if (p.kind == k) out.push_back(&p);
  return out;
}
std::vector<std::string> PropsBook::scenes() const {
  std::vector<std::string> out;
  for (const Prop& p : props_)
    for (const Preset& pr : p.presets)
      if (std::none_of(out.begin(), out.end(),
                       [&](const std::string& s) { return ciEq(s, pr.scene); }))
        out.push_back(pr.scene);
  return out;
}
std::vector<const Prop*> PropsBook::inScene(const std::string& scene) const {
  std::vector<const Prop*> out;
  for (const Prop& p : props_) if (p.presetFor(scene)) out.push_back(&p);
  return out;
}
double PropsBook::knownMassKg() const {
  double s = 0;
  for (const Prop& p : props_) if (auto m = p.totalMassKg()) s += *m;
  return s;
}
int PropsBook::unknownMassCount() const {
  int n = 0;
  for (const Prop& p : props_) if (!p.totalMassKg()) ++n;
  return n;
}
double PropsBook::totalStorageM2(double clearanceFactor) const {
  double s = 0;
  for (const Prop& p : props_) s += storageAreaM2(p, clearanceFactor);
  return s;
}
std::string PropsBook::toJson() const {
  using namespace detail;
  std::string s = "{\"kind\":\"lumen-stage9-props\",\"props\":[";
  bool first = true;
  for (const Prop& p : props_) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(p.name) + ",\"propKind\":" +
         jsonStr(toString(p.kind)) +
         ",\"quantity\":" + jsonNum(p.quantity) +
         ",\"widthM\":" + jsonNum(p.widthM) +
         ",\"depthM\":" + jsonNum(p.depthM) +
         ",\"heightM\":" + jsonNum(p.heightM) +
         ",\"massKgEach\":" + jsonNum(p.massKgEach) +
         ",\"homeZone\":" + jsonStr(p.homeZone) +
         ",\"fragile\":" + (p.fragile ? "true" : "false") +
         ",\"stockUnits\":" + jsonNum(p.stockUnits) +
         ",\"unitsPerShow\":" + jsonNum(p.unitsPerShow) +
         ",\"notes\":" + jsonStr(p.notes) + ",\"presets\":[";
    bool fp = true;
    for (const Preset& pr : p.presets) {
      if (!fp) s += ",";
      fp = false;
      s += "{\"scene\":" + jsonStr(pr.scene) + ",\"xM\":" + jsonNum(pr.xM) +
           ",\"zM\":" + jsonNum(pr.zM) + ",\"yawDeg\":" + jsonNum(pr.yawDeg) +
           ",\"zone\":" + jsonStr(pr.zone) + "}";
    }
    s += "]}";
  }
  return s + "]}";
}
bool PropsBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("props");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing props array";
    return false;
  }
  PropsBook tmp;
  for (const auto& j : arr->arr) {
    Prop p;
    p.name = j.getStr("name");
    auto k = propKindFromString(j.getStr("propKind", "Furniture"));
    if (!k) { if (error) *error = "unknown propKind"; return false; }
    p.kind = *k;
    p.quantity = int(j.getNum("quantity", 1));
    p.widthM = j.getNum("widthM", 0.5); p.depthM = j.getNum("depthM", 0.5);
    p.heightM = j.getNum("heightM", 0.5);
    p.massKgEach = j.getNum("massKgEach");
    p.homeZone = j.getStr("homeZone");
    p.fragile = j.getBool("fragile");
    p.stockUnits = int(j.getNum("stockUnits"));
    p.unitsPerShow = j.getNum("unitsPerShow");
    p.notes = j.getStr("notes");
    if (const detail::Json* prs = j.find("presets");
        prs && prs->type == detail::Json::Type::Arr)
      for (const auto& pj : prs->arr) {
        Preset pr;
        pr.scene = pj.getStr("scene");
        pr.xM = pj.getNum("xM"); pr.zM = pj.getNum("zM", -3);
        pr.yawDeg = pj.getNum("yawDeg"); pr.zone = pj.getStr("zone");
        p.presets.push_back(std::move(pr));
      }
    if (!tmp.add(std::move(p))) {
      if (error) *error = "invalid or duplicate prop";
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
namespace {
std::vector<const Prop*> byName(const std::vector<Prop>& props) {
  std::vector<const Prop*> rows;
  for (const Prop& p : props) rows.push_back(&p);
  std::sort(rows.begin(), rows.end(), [](const Prop* a, const Prop* b) {
    return modules::toLower(a->name) < modules::toLower(b->name);
  });
  return rows;
}
} // namespace
std::string PropsBook::scheduleCsv() const {
  std::string s = std::string(kPropsDisclaimer) +
      "\nname,kind,kind_it,quantity,width_m,depth_m,height_m,mass_kg_each,"
      "home_zone,fragile,presets,notes\n";
  for (const Prop* p : byName(props_))
    s += csvCell(p->name) + "," + toString(p->kind) + "," +
         csvCell(propKindNameIt(p->kind)) + "," +
         std::to_string(p->quantity) + "," + fmt("%.3f", p->widthM) + "," +
         fmt("%.3f", p->depthM) + "," + fmt("%.3f", p->heightM) + "," +
         (p->massKgEach > 0 ? fmt("%.2f", p->massKgEach)
                            : std::string("unknown")) +
         "," + csvCell(p->homeZone) + "," + (p->fragile ? "yes" : "no") +
         "," + std::to_string(p->presets.size()) + "," + csvCell(p->notes) +
         "\n";
  return s;
}
std::string PropsBook::presetCsv(const std::string& scene) const {
  std::string s = std::string(kPropsDisclaimer) + "\nscene," + csvCell(scene) +
      "\nname,kind,quantity,x_m,z_m,yaw_deg,zone,home_zone,fragile\n";
  for (const Prop* p : byName(props_)) {
    const Preset* pr = p->presetFor(scene);
    if (!pr) continue;
    s += csvCell(p->name) + "," + toString(p->kind) + "," +
         std::to_string(p->quantity) + "," + fmt("%.3f", pr->xM) + "," +
         fmt("%.3f", pr->zM) + "," + fmt("%.2f", pr->yawDeg) + "," +
         csvCell(pr->zone) + "," + csvCell(p->homeZone) + "," +
         (p->fragile ? "yes" : "no") + "\n";
  }
  return s;
}

} // namespace lumen::stage9
