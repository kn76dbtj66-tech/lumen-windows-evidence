// LUMEN stage8 cable — see header. Planning model only.
#include "lumen/stage8/cable.hpp"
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
} // namespace

const char* toString(CableKind k) {
  switch (k) {
    case CableKind::Power: return "Power";
    case CableKind::Dmx: return "Dmx";
    case CableKind::Ethernet: return "Ethernet";
    case CableKind::Audio: return "Audio";
    case CableKind::Speaker: return "Speaker";
    case CableKind::Video: return "Video";
    case CableKind::Fiber: return "Fiber";
  }
  return "Power";
}
const char* cableKindNameIt(CableKind k) {
  switch (k) {
    case CableKind::Power: return "Alimentazione";
    case CableKind::Dmx: return "DMX";
    case CableKind::Ethernet: return "Ethernet";
    case CableKind::Audio: return "Audio";
    case CableKind::Speaker: return "Diffusori";
    case CableKind::Video: return "Video";
    case CableKind::Fiber: return "Fibra ottica";
  }
  return "Alimentazione";
}
std::optional<CableKind> cableKindFromString(const std::string& s) {
  const std::string t = modules::toLower(s);
  if (t == "power" || t == "alimentazione" || t == "corrente")
    return CableKind::Power;
  if (t == "dmx") return CableKind::Dmx;
  if (t == "ethernet" || t == "rete" || t == "cat") return CableKind::Ethernet;
  if (t == "audio" || t == "segnale") return CableKind::Audio;
  if (t == "speaker" || t == "diffusori" || t == "casse")
    return CableKind::Speaker;
  if (t == "video" || t == "sdi" || t == "hdmi") return CableKind::Video;
  if (t == "fiber" || t == "fibra" || t == "fibra ottica")
    return CableKind::Fiber;
  return std::nullopt;
}
std::optional<CableKind> suggestCableKind(const std::string& label) {
  using modules::containsCi;
  if (containsCi(label, "dmx")) return CableKind::Dmx;
  if (containsCi(label, "fibra") || containsCi(label, "fiber") ||
      containsCi(label, "fibre"))
    return CableKind::Fiber;
  if (containsCi(label, "ethernet") || containsCi(label, "cat5") ||
      containsCi(label, "cat6") || containsCi(label, "rete"))
    return CableKind::Ethernet;
  if (containsCi(label, "sdi") || containsCi(label, "hdmi") ||
      containsCi(label, "video"))
    return CableKind::Video;
  if (containsCi(label, "diffusor") || containsCi(label, "speaker") ||
      containsCi(label, "cassa") || containsCi(label, "speakon"))
    return CableKind::Speaker;
  if (containsCi(label, "alimentazione") || containsCi(label, "power") ||
      containsCi(label, "dimmer") || containsCi(label, "corrente") ||
      containsCi(label, "pwr"))
    return CableKind::Power;
  if (containsCi(label, "audio") || containsCi(label, "xlr") ||
      containsCi(label, "segnale") || containsCi(label, "microfono"))
    return CableKind::Audio;
  return std::nullopt;
}
double nominalMassKgPerM(CableKind k) {
  switch (k) {
    case CableKind::Power: return 0.25;
    case CableKind::Dmx: return 0.05;
    case CableKind::Ethernet: return 0.04;
    case CableKind::Audio: return 0.05;
    case CableKind::Speaker: return 0.20;
    case CableKind::Video: return 0.06;
    case CableKind::Fiber: return 0.03;
  }
  return 0.05;
}

bool CableRun::finite() const {
  if (!fin(slackPct) || !fin(serviceLoopPerEndM) || !fin(massKgPerM) ||
      !fin(currentA) || !fin(conductorMm2) || !fin(supplyV))
    return false;
  for (const Vec3& p : waypoints)
    if (!fin(p.x) || !fin(p.y) || !fin(p.z)) return false;
  return true;
}
double CableRun::routeLengthM() const {
  if (waypoints.size() < 2 || !finite()) return 0;
  double t = 0;
  for (size_t i = 1; i < waypoints.size(); ++i)
    t += (waypoints[i] - waypoints[i - 1]).length();
  return t;
}
double CableRun::requiredLengthM() const {
  const double route = routeLengthM();
  if (route <= 0) return 0;
  const double slack = std::max(0.0, slackPct);
  const double loop = std::max(0.0, serviceLoopPerEndM);
  return route * (1.0 + slack / 100.0) + 2 * loop;
}
double CableRun::effectiveMassKgPerM() const {
  return massKgPerM > 0 && fin(massKgPerM) ? massKgPerM
                                            : nominalMassKgPerM(kind);
}
double CableRun::massKg() const {
  return requiredLengthM() * effectiveMassKgPerM();
}

std::optional<double> chooseStockLength(
    double requiredM, const std::vector<double>& stockLengthsM) {
  if (!fin(requiredM) || requiredM < 0) return std::nullopt;
  std::optional<double> best;
  for (double s : stockLengthsM)
    if (fin(s) && s >= requiredM && (!best || s < *best)) best = s;
  return best;
}
std::vector<double> builtinStockLengths(CableKind k) {
  switch (k) {
    case CableKind::Power:
    case CableKind::Speaker:
      return {5, 10, 15, 20, 25, 30, 50};
    case CableKind::Fiber:
      return {10, 20, 30, 50, 75, 100};
    default:
      return {3, 5, 10, 15, 20, 30, 50};
  }
}
std::vector<StockChoice> planStock(
    const std::vector<CableRun>& runs,
    const std::vector<double>& stockLengthsM) {
  std::vector<StockChoice> out;
  for (const CableRun& r : runs) {
    StockChoice c;
    c.run = r.name;
    c.requiredM = r.requiredLengthM();
    c.stockM = chooseStockLength(
        c.requiredM,
        stockLengthsM.empty() ? builtinStockLengths(r.kind) : stockLengthsM);
    if (c.stockM) c.wasteM = *c.stockM - c.requiredM;
    out.push_back(c);
  }
  return out;
}
std::vector<std::pair<std::string, int>> stockCounts(
    const std::vector<CableRun>& runs,
    const std::vector<double>& stockLengthsM) {
  std::vector<std::pair<std::string, int>> out;
  const auto plan = planStock(runs, stockLengthsM);
  for (size_t i = 0; i < runs.size(); ++i) {
    char buf[96];
    if (plan[i].stockM)
      std::snprintf(buf, sizeof buf, "%s %.0fm", toString(runs[i].kind),
                    *plan[i].stockM);
    else
      std::snprintf(buf, sizeof buf, "%s NO-STOCK", toString(runs[i].kind));
    bool found = false;
    for (auto& kv : out)
      if (kv.first == buf) {
        ++kv.second;
        found = true;
        break;
      }
    if (!found) out.push_back({buf, 1});
  }
  return out;
}

std::vector<Loom> groupLooms(const std::vector<CableRun>& runs) {
  std::vector<Loom> out;
  for (const CableRun& r : runs) {
    Loom* loom = nullptr;
    for (Loom& l : out)
      if (modules::toLower(l.fromLabel) == modules::toLower(r.fromLabel) &&
          modules::toLower(l.toLabel) == modules::toLower(r.toLabel)) {
        loom = &l;
        break;
      }
    if (!loom) {
      out.push_back(Loom{r.fromLabel, r.toLabel, {}, 0, 0});
      loom = &out.back();
    }
    loom->runs.push_back(r.name);
    loom->longestRequiredM =
        std::max(loom->longestRequiredM, r.requiredLengthM());
    loom->totalMassKg += r.massKg();
  }
  return out;
}

VoltageDrop voltageDrop(const CableRun& r, double hintPct) {
  VoltageDrop v;
  const double len = r.requiredLengthM();
  if (!r.finite() || len <= 0 || r.currentA <= 0 || r.conductorMm2 <= 0 ||
      r.supplyV <= 0)
    return v;
  constexpr double kRhoCopper = 0.0175;  // ohm*mm2/m, nominal
  v.valid = true;
  v.dropV = 2 * len * r.currentA * kRhoCopper / r.conductorMm2;
  v.dropPct = v.dropV / r.supplyV * 100.0;
  v.overHint = fin(hintPct) && v.dropPct > hintPct;
  return v;
}

std::vector<CableDiagnostic> validateCables(
    const std::vector<CableRun>& runs,
    const std::vector<double>& stockLengthsM) {
  std::vector<CableDiagnostic> out;
  const auto plan = planStock(runs, stockLengthsM);
  for (size_t i = 0; i < runs.size(); ++i) {
    const CableRun& r = runs[i];
    auto add = [&](const char* code, const char* level, std::string msg) {
      out.push_back({code, level, r.name, std::move(msg)});
    };
    if (!r.finite()) {
      add("non-finite", "error", "run has non-finite values");
      continue;
    }
    if (r.waypoints.size() < 2)
      add("route-missing", "warning",
          "fewer than 2 waypoints; route not drawn yet");
    else if (r.routeLengthM() <= 0)
      add("route-zero", "warning", "waypoints give a zero-length route");
    if (r.fromLabel.empty() || r.toLabel.empty())
      add("endpoint-missing", "warning", "from/to label not entered");
    if (r.slackPct < 0)
      add("slack-negative", "error", "slack percent is negative");
    else if (r.slackPct > 50)
      add("slack-high", "info", "slack above 50% of the route");
    if (r.serviceLoopPerEndM < 0)
      add("service-loop-negative", "error", "service loop is negative");
    if (r.requiredLengthM() > 0 && !plan[i].stockM)
      add("no-stock-fits", "error",
          "no stock length covers the required length; join or re-route, "
          "never undersize");
    if (r.kind == CableKind::Power && r.requiredLengthM() > 0) {
      if (r.currentA <= 0 || r.conductorMm2 <= 0)
        add("power-figures-missing", "info",
            "current/conductor not entered; voltage drop unknown");
      else if (voltageDrop(r).overHint)
        add("voltage-drop-high", "warning",
            "voltage drop is above the entered planning hint (not an "
            "electrical compliance check)");
    }
  }
  for (size_t i = 0; i < runs.size(); ++i)
    for (size_t j = i + 1; j < runs.size(); ++j)
      if (modules::toLower(runs[i].name) == modules::toLower(runs[j].name))
        out.push_back({"duplicate-name", "error", runs[j].name,
                       "duplicate run name (case-insensitive)"});
  return out;
}
std::string explainCableRun(const CableRun& r) {
  char buf[384];
  const auto stock = chooseStockLength(r.requiredLengthM(),
                                       builtinStockLengths(r.kind));
  if (stock)
    std::snprintf(buf, sizeof buf,
                  "%s (%s) %s -> %s: route %.1f m, required %.1f m, "
                  "stock %.0f m, nominal %.1f kg; %s",
                  r.name.c_str(), cableKindNameIt(r.kind),
                  r.fromLabel.c_str(), r.toLabel.c_str(), r.routeLengthM(),
                  r.requiredLengthM(), *stock, r.massKg(),
                  kCableDisclaimer);
  else
    std::snprintf(buf, sizeof buf,
                  "%s (%s) %s -> %s: route %.1f m, required %.1f m, "
                  "NO stock length fits; %s",
                  r.name.c_str(), cableKindNameIt(r.kind),
                  r.fromLabel.c_str(), r.toLabel.c_str(), r.routeLengthM(),
                  r.requiredLengthM(), kCableDisclaimer);
  return buf;
}

// ------------------------------------------------------------------- book
bool CableBook::add(CableRun r) {
  if (r.name.empty() || !r.finite()) return false;
  if (find(r.name)) return false;
  r.id = nextId_++;
  runs_.push_back(std::move(r));
  return true;
}
bool CableBook::remove(const std::string& name) {
  const std::string t = modules::toLower(name);
  for (auto it = runs_.begin(); it != runs_.end(); ++it)
    if (modules::toLower(it->name) == t) {
      runs_.erase(it);
      return true;
    }
  return false;
}
const CableRun* CableBook::find(const std::string& name) const {
  const std::string t = modules::toLower(name);
  for (const CableRun& r : runs_)
    if (modules::toLower(r.name) == t) return &r;
  return nullptr;
}
std::vector<const CableRun*> CableBook::search(
    const std::string& text) const {
  std::vector<const CableRun*> out;
  for (const CableRun& r : runs_)
    if (modules::containsCi(r.name, text) ||
        modules::containsCi(r.fromLabel, text) ||
        modules::containsCi(r.toLabel, text) ||
        modules::containsCi(r.notes, text) ||
        modules::containsCi(toString(r.kind), text) ||
        modules::containsCi(cableKindNameIt(r.kind), text))
      out.push_back(&r);
  return out;
}
std::vector<const CableRun*> CableBook::byKind(CableKind k) const {
  std::vector<const CableRun*> out;
  for (const CableRun& r : runs_)
    if (r.kind == k) out.push_back(&r);
  return out;
}
double CableBook::totalRequiredM() const {
  double t = 0;
  for (const CableRun& r : runs_) t += r.requiredLengthM();
  return t;
}
double CableBook::totalMassKg() const {
  double t = 0;
  for (const CableRun& r : runs_) t += r.massKg();
  return t;
}

std::string CableBook::toJson() const {
  using namespace detail;
  std::string out = "{\"runs\":[";
  bool first = true;
  for (const CableRun& r : runs_) {
    if (!first) out += ",";
    first = false;
    out += "{\"name\":" + jsonStr(r.name) +
           ",\"kind\":" + jsonStr(toString(r.kind)) +
           ",\"fromLabel\":" + jsonStr(r.fromLabel) +
           ",\"toLabel\":" + jsonStr(r.toLabel) + ",\"waypoints\":[";
    bool fp = true;
    for (const Vec3& p : r.waypoints) {
      if (!fp) out += ",";
      fp = false;
      out += "[" + jsonNum(p.x) + "," + jsonNum(p.y) + "," + jsonNum(p.z) +
             "]";
    }
    out += "],\"slackPct\":" + jsonNum(r.slackPct) +
           ",\"serviceLoopPerEndM\":" + jsonNum(r.serviceLoopPerEndM) +
           ",\"massKgPerM\":" + jsonNum(r.massKgPerM) +
           ",\"currentA\":" + jsonNum(r.currentA) +
           ",\"conductorMm2\":" + jsonNum(r.conductorMm2) +
           ",\"supplyV\":" + jsonNum(r.supplyV) +
           ",\"notes\":" + jsonStr(r.notes) + "}";
  }
  return out + "]}";
}
bool CableBook::fromJson(const std::string& text, std::string* error) {
  const auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("runs");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing runs array";
    return false;
  }
  CableBook tmp;
  for (const detail::Json& j : arr->arr) {
    CableRun r;
    r.name = j.getStr("name");
    const auto k = cableKindFromString(j.getStr("kind", "Power"));
    if (!k) {
      if (error) *error = "unknown cable kind";
      return false;
    }
    r.kind = *k;
    r.fromLabel = j.getStr("fromLabel");
    r.toLabel = j.getStr("toLabel");
    if (const detail::Json* wp = j.find("waypoints");
        wp && wp->type == detail::Json::Type::Arr) {
      for (const detail::Json& p : wp->arr) {
        if (p.type != detail::Json::Type::Arr || p.arr.size() != 3) {
          if (error) *error = "waypoint must be [x,y,z]";
          return false;
        }
        r.waypoints.push_back(
            {p.arr[0].num, p.arr[1].num, p.arr[2].num});
      }
    }
    r.slackPct = j.getNum("slackPct", 10);
    r.serviceLoopPerEndM = j.getNum("serviceLoopPerEndM", 1);
    r.massKgPerM = j.getNum("massKgPerM");
    r.currentA = j.getNum("currentA");
    r.conductorMm2 = j.getNum("conductorMm2");
    r.supplyV = j.getNum("supplyV", 230);
    r.notes = j.getStr("notes");
    if (!tmp.add(r)) {
      if (error) *error = "invalid or duplicate run: " + r.name;
      return false;
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string CableBook::pullSheetCsv() const {
  std::vector<const CableRun*> sorted;
  for (const CableRun& r : runs_) sorted.push_back(&r);
  std::sort(sorted.begin(), sorted.end(),
            [](const CableRun* a, const CableRun* b) {
              if (a->kind != b->kind)
                return static_cast<int>(a->kind) < static_cast<int>(b->kind);
              return modules::toLower(a->name) < modules::toLower(b->name);
            });
  std::string out = std::string(kCableDisclaimer) + "\n";
  out += "name,kind,from,to,route_m,required_m,stock_m,mass_kg,notes\n";
  for (const CableRun* r : sorted) {
    const auto stock =
        chooseStockLength(r->requiredLengthM(), builtinStockLengths(r->kind));
    char buf[256];
    std::snprintf(buf, sizeof buf, "%.2f,%.2f,%s,%.2f", r->routeLengthM(),
                  r->requiredLengthM(),
                  stock ? std::to_string(static_cast<int>(*stock)).c_str()
                        : "NO-STOCK",
                  r->massKg());
    out += csvCell(r->name) + "," + toString(r->kind) + "," +
           csvCell(r->fromLabel) + "," + csvCell(r->toLabel) + "," + buf +
           "," + csvCell(r->notes) + "\n";
  }
  return out;
}

} // namespace lumen::stage8
