// LUMEN stage7 — fly system / line sets. See fly.hpp.
// Planning/paperwork only; never drives machinery, never certifies rigging.
#include "lumen/stage7/fly.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage7 {
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string csvCell(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
  return out + "\"";
}
std::string num(double v) {
  char buf[40]; std::snprintf(buf, sizeof buf, "%.3f", v); return buf;
}
using detail::jsonNum;
using detail::jsonStr;
bool eqCi(const std::string& a, const std::string& b) {
  return modules::toLower(a) == modules::toLower(b);
}
std::string setJson(const LineSet& s) {
  return "{\"name\":" + jsonStr(s.name) +
         ",\"number\":" + std::to_string(s.number) +
         ",\"kind\":" + jsonStr(toString(s.kind)) +
         ",\"loadKind\":" + jsonStr(toString(s.loadKind)) +
         ",\"loadLabel\":" + jsonStr(s.loadLabel) +
         ",\"positionFromPlasterM\":" + jsonNum(s.positionFromPlasterM) +
         ",\"battenLengthM\":" + jsonNum(s.battenLengthM) +
         ",\"battenMassKg\":" + jsonNum(s.battenMassKg) +
         ",\"loadMassKg\":" + jsonNum(s.loadMassKg) +
         ",\"lowTrimM\":" + jsonNum(s.lowTrimM) +
         ",\"highTrimM\":" + jsonNum(s.highTrimM) +
         ",\"currentTrimM\":" + jsonNum(s.currentTrimM) +
         ",\"capacityKg\":" + jsonNum(s.capacityKg) +
         ",\"liftLines\":" + std::to_string(s.liftLines) +
         ",\"notes\":" + jsonStr(s.notes) + "}";
}
bool setFrom(const detail::Json& j, LineSet& s, std::string* error) {
  s.name = j.getStr("name");
  s.number = static_cast<int>(j.getNum("number", 0));
  auto kind = lineSetKindFromString(j.getStr("kind", "Counterweight"));
  if (!kind) { if (error) *error = "unknown line-set kind"; return false; }
  s.kind = *kind;
  auto load = flyLoadKindFromString(j.getStr("loadKind", "Empty"));
  if (!load) { if (error) *error = "unknown fly load kind"; return false; }
  s.loadKind = *load;
  s.loadLabel = j.getStr("loadLabel");
  s.positionFromPlasterM = j.getNum("positionFromPlasterM", s.positionFromPlasterM);
  s.battenLengthM = j.getNum("battenLengthM", s.battenLengthM);
  s.battenMassKg = j.getNum("battenMassKg", s.battenMassKg);
  s.loadMassKg = j.getNum("loadMassKg", s.loadMassKg);
  s.lowTrimM = j.getNum("lowTrimM", s.lowTrimM);
  s.highTrimM = j.getNum("highTrimM", s.highTrimM);
  s.currentTrimM = j.getNum("currentTrimM", s.currentTrimM);
  s.capacityKg = j.getNum("capacityKg", s.capacityKg);
  s.liftLines = static_cast<int>(j.getNum("liftLines", 0));
  s.notes = j.getStr("notes");
  return true;
}
} // namespace

const char* toString(LineSetKind k) {
  switch (k) {
    case LineSetKind::Counterweight: return "Counterweight";
    case LineSetKind::DeadHang: return "Dead hang";
    case LineSetKind::Motorized: return "Motorized";
    case LineSetKind::Hemp: return "Hemp";
  }
  return "Counterweight";
}
const char* lineSetKindNameIt(LineSetKind k) {
  switch (k) {
    case LineSetKind::Counterweight: return "Contrappesi";
    case LineSetKind::DeadHang: return "Fisso";
    case LineSetKind::Motorized: return "Motorizzato";
    case LineSetKind::Hemp: return "Canapa";
  }
  return "Contrappesi";
}
std::optional<LineSetKind> lineSetKindFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("counter") || has("contrappes") || has("arbor") || has("culla"))
    return LineSetKind::Counterweight;
  if (has("motor") || has("winch") || has("argano") || has("verricello"))
    return LineSetKind::Motorized;
  if (has("hemp") || has("canapa") || has("rope"))
    return LineSetKind::Hemp;
  if (has("dead") || has("fisso") || has("fixed") || has("static"))
    return LineSetKind::DeadHang;
  return std::nullopt;
}

const char* toString(FlyLoadKind k) {
  switch (k) {
    case FlyLoadKind::Empty: return "Empty";
    case FlyLoadKind::SoftGood: return "Soft good";
    case FlyLoadKind::Scenery: return "Scenery";
    case FlyLoadKind::Lighting: return "Lighting";
    case FlyLoadKind::Speaker: return "Speaker";
    case FlyLoadKind::Video: return "Video";
  }
  return "Empty";
}
const char* flyLoadKindNameIt(FlyLoadKind k) {
  switch (k) {
    case FlyLoadKind::Empty: return "Vuoto";
    case FlyLoadKind::SoftGood: return "Tessuto";
    case FlyLoadKind::Scenery: return "Scenografia";
    case FlyLoadKind::Lighting: return "Luci";
    case FlyLoadKind::Speaker: return "Audio";
    case FlyLoadKind::Video: return "Video";
  }
  return "Vuoto";
}
std::optional<FlyLoadKind> flyLoadKindFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("soft") || has("tessut") || has("drape") || has("curtain") ||
      has("sipario") || has("fondale") || has("backdrop") || has("border") ||
      has("mantovana") || has("leg") || has("quinta") || has("cyc") ||
      has("ciclorama") || has("scrim"))
    return FlyLoadKind::SoftGood;
  if (has("light") || has("luci") || has("lx") || has("electric"))
    return FlyLoadKind::Lighting;
  if (has("speak") || has("audio") || has("array") || has("cassa") ||
      has("diffusor"))
    return FlyLoadKind::Speaker;
  if (has("video") || has("led wall") || has("screen") || has("schermo"))
    return FlyLoadKind::Video;
  if (has("scener") || has("scenograf") || has("set piece") || has("flat") ||
      has("parete") || has("sign") || has("insegna"))
    return FlyLoadKind::Scenery;
  if (has("empty") || has("vuoto") || has("spare") || has("libero"))
    return FlyLoadKind::Empty;
  return std::nullopt;
}
FlyLoadKind suggestFlyLoadKind(const std::string& label) {
  auto k = flyLoadKindFromString(label);
  return k ? *k : FlyLoadKind::Empty;
}

bool LineSet::finite() const {
  return fin(positionFromPlasterM) && fin(battenLengthM) && fin(battenMassKg) &&
         fin(loadMassKg) && fin(lowTrimM) && fin(highTrimM) &&
         fin(currentTrimM) && fin(capacityKg);
}
double LineSet::travelM() const {
  if (!fin(lowTrimM) || !fin(highTrimM)) return 0;
  return std::max(0.0, highTrimM - lowTrimM);
}
double LineSet::totalMassKg() const {
  if (!fin(battenMassKg) || !fin(loadMassKg)) return 0;
  return battenMassKg + loadMassKg;
}

int suggestedLiftLines(double battenLengthM, double maxSpacingM) {
  if (!fin(battenLengthM) || !fin(maxSpacingM) || battenLengthM <= 0 ||
      maxSpacingM <= 0)
    return 0;
  int lines = static_cast<int>(std::ceil(battenLengthM / maxSpacingM)) + 1;
  return std::max(2, lines);
}
double liftLineSpacingM(double battenLengthM, int liftLines) {
  if (!fin(battenLengthM) || battenLengthM <= 0 || liftLines < 2) return 0;
  return battenLengthM / (liftLines - 1);
}
int effectiveLiftLines(const LineSet& s, double maxSpacingM) {
  if (s.liftLines > 0) return s.liftLines;
  return suggestedLiftLines(s.battenLengthM, maxSpacingM);
}

ArborPlan planArbor(const LineSet& s, double brickMassKg) {
  ArborPlan p;
  p.brickMassKg = brickMassKg;
  if (!s.finite() || !fin(brickMassKg)) {
    p.warnings.push_back("non-finite line set or brick mass");
    return p;
  }
  if (s.kind != LineSetKind::Counterweight) {
    p.warnings.push_back(std::string(toString(s.kind)) +
                         " set has no counterweight arbor");
    return p;
  }
  if (brickMassKg <= 0) {
    p.warnings.push_back("brick mass must be positive");
    return p;
  }
  p.totalKg = std::max(0.0, s.totalMassKg());
  if (s.totalMassKg() < 0)
    p.warnings.push_back("negative entered mass treated as zero");
  p.bricks = static_cast<int>(std::ceil(p.totalKg / brickMassKg - 1e-9));
  p.arborLoadKg = p.bricks * brickMassKg;
  p.imbalanceKg = p.arborLoadKg - p.totalKg;
  p.valid = true;
  return p;
}

const char* toString(FlyStatus s) {
  switch (s) {
    case FlyStatus::Unknown: return "Unknown";
    case FlyStatus::WithinEntered: return "Within entered capacity";
    case FlyStatus::NearEntered: return "Near entered capacity";
    case FlyStatus::OverEntered: return "Over entered capacity";
  }
  return "Unknown";
}
std::optional<double> flyUtilization(const LineSet& s) {
  if (!s.finite() || s.capacityKg <= 0) return std::nullopt;
  return s.totalMassKg() / s.capacityKg;
}
FlyStatus flyStatus(const LineSet& s, double nearLimit01) {
  auto u = flyUtilization(s);
  if (!u) return FlyStatus::Unknown;
  if (*u > 1.0) return FlyStatus::OverEntered;
  if (*u >= nearLimit01) return FlyStatus::NearEntered;
  return FlyStatus::WithinEntered;
}
std::string explainFlyStatus(const LineSet& s) {
  char buf[256];
  auto u = flyUtilization(s);
  if (!u) {
    std::snprintf(buf, sizeof buf,
                  "%s: %.1f kg entered, capacity unknown - status Unknown "
                  "(never Ok without an entered rating)",
                  s.name.c_str(), s.totalMassKg());
  } else {
    std::snprintf(buf, sizeof buf,
                  "%s: %.1f kg of %.1f kg entered capacity (%.0f%%) - %s; "
                  "planning figure only, not a rigging approval",
                  s.name.c_str(), s.totalMassKg(), s.capacityKg, *u * 100.0,
                  toString(flyStatus(s)));
  }
  return buf;
}

std::vector<FlyDiagnostic> validateLineSet(const LineSet& s,
                                           const FlyHouse& house) {
  std::vector<FlyDiagnostic> out;
  auto add = [&](const char* code, const char* level, std::string msg) {
    out.push_back({code, level, s.name, std::move(msg)});
  };
  if (!s.finite()) {
    add("non-finite", "error", "line set has non-finite values");
    return out;
  }
  if (s.name.empty()) add("empty-name", "error", "line set has no name");
  if (s.battenLengthM <= 0)
    add("batten-length", "error", "batten length must be positive");
  if (s.positionFromPlasterM < 0)
    add("position-front", "warning",
        "batten is downstage of the plaster line (over the audience/pit)");
  if (fin(house.stageDepthM) && house.stageDepthM > 0 &&
      s.positionFromPlasterM > house.stageDepthM)
    add("position-beyond-depth", "warning",
        "batten is beyond the entered stage depth (behind the back wall)");
  if (s.lowTrimM < 0)
    add("low-trim-negative", "error", "low trim is below stage level");
  if (s.highTrimM < s.lowTrimM)
    add("trims-inverted", "error", "high trim is below low trim");
  if (fin(house.gridHeightM) && house.gridHeightM > 0 &&
      s.highTrimM > house.gridHeightM)
    add("high-trim-above-grid", "warning",
        "high trim exceeds the entered grid height");
  if (fin(house.stageWidthM) && house.stageWidthM > 0 &&
      s.battenLengthM > house.stageWidthM)
    add("batten-wider-than-stage", "warning",
        "batten is wider than the entered stage width");
  if (s.loadKind == FlyLoadKind::Empty && s.loadMassKg > 0)
    add("empty-with-mass", "warning",
        "set is marked Empty but carries an entered load mass");
  if (s.loadKind != FlyLoadKind::Empty && s.loadMassKg <= 0)
    add("load-mass-unknown", "info",
        "load kind is set but no load mass was entered");
  switch (flyStatus(s)) {
    case FlyStatus::OverEntered:
      add("over-entered-capacity", "error",
          "entered mass exceeds the entered capacity");
      break;
    case FlyStatus::NearEntered:
      add("near-entered-capacity", "warning",
          "entered mass is near the entered capacity");
      break;
    case FlyStatus::Unknown:
      add("capacity-unknown", "info",
          "no entered capacity - status Unknown, never Ok");
      break;
    case FlyStatus::WithinEntered:
      break;
  }
  int lines = effectiveLiftLines(s);
  double spacing = liftLineSpacingM(s.battenLengthM, lines);
  if (s.liftLines > 0 && spacing > 3.0)
    add("lift-line-spacing", "warning",
        "entered lift lines give spacing above the 3 m planning hint");
  return out;
}

std::vector<FlyDiagnostic> validateFlySchedule(
    const std::vector<LineSet>& sets, const FlyHouse& house) {
  std::vector<FlyDiagnostic> out;
  for (const auto& s : sets) {
    auto d = validateLineSet(s, house);
    out.insert(out.end(), d.begin(), d.end());
  }
  for (std::size_t i = 0; i < sets.size(); ++i) {
    for (std::size_t j = i + 1; j < sets.size(); ++j) {
      if (!sets[i].name.empty() && eqCi(sets[i].name, sets[j].name))
        out.push_back({"duplicate-name", "error", sets[j].name,
                       "duplicate line-set name"});
      if (sets[i].number > 0 && sets[i].number == sets[j].number)
        out.push_back({"duplicate-number", "error", sets[j].name,
                       "duplicate line-set number " +
                           std::to_string(sets[j].number)});
    }
  }
  auto sorted = sortedFlySchedule(sets);
  double minGap = fin(house.minBattenSpacingM) ? house.minBattenSpacingM : 0;
  for (std::size_t i = 1; i < sorted.size(); ++i) {
    if (!sorted[i].finite() || !sorted[i - 1].finite()) continue;
    double gap = sorted[i].positionFromPlasterM -
                 sorted[i - 1].positionFromPlasterM;
    if (gap < minGap - 1e-9)
      out.push_back({"batten-too-close", "warning", sorted[i].name,
                     "battens '" + sorted[i - 1].name + "' and '" +
                         sorted[i].name + "' are " + num(gap) +
                         " m apart, below the entered minimum spacing"});
  }
  return out;
}

std::vector<LineSet> sortedFlySchedule(std::vector<LineSet> sets) {
  std::stable_sort(sets.begin(), sets.end(), [](const LineSet& a,
                                                 const LineSet& b) {
    double pa = fin(a.positionFromPlasterM) ? a.positionFromPlasterM : 1e18;
    double pb = fin(b.positionFromPlasterM) ? b.positionFromPlasterM : 1e18;
    if (pa != pb) return pa < pb;
    if (a.number != b.number) return a.number < b.number;
    return modules::toLower(a.name) < modules::toLower(b.name);
  });
  return sets;
}
int renumberByPosition(std::vector<LineSet>& sets, int start, int step) {
  if (step <= 0) return 0;
  std::vector<std::size_t> order(sets.size());
  for (std::size_t i = 0; i < sets.size(); ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
    double pa = fin(sets[a].positionFromPlasterM)
                    ? sets[a].positionFromPlasterM : 1e18;
    double pb = fin(sets[b].positionFromPlasterM)
                    ? sets[b].positionFromPlasterM : 1e18;
    if (pa != pb) return pa < pb;
    return modules::toLower(sets[a].name) < modules::toLower(sets[b].name);
  });
  int n = start;
  for (std::size_t idx : order) {
    sets[idx].number = n;
    n += step;
  }
  return static_cast<int>(order.size());
}

TrimPreset captureTrims(const std::vector<LineSet>& sets,
                        const std::string& name) {
  TrimPreset p;
  p.name = name;
  for (const auto& s : sets) p.entries.push_back({s.name, s.currentTrimM});
  return p;
}
TrimRecallReport recallTrims(std::vector<LineSet>& sets,
                             const TrimPreset& preset) {
  TrimRecallReport r;
  for (const auto& [name, trim] : preset.entries) {
    if (!fin(trim)) {
      r.warnings.push_back("non-finite trim for '" + name + "' skipped");
      continue;
    }
    LineSet* target = nullptr;
    for (auto& s : sets)
      if (eqCi(s.name, name)) { target = &s; break; }
    if (!target) {
      ++r.missing;
      r.warnings.push_back("no line set named '" + name + "'");
      continue;
    }
    double lo = std::min(target->lowTrimM, target->highTrimM);
    double hi = std::max(target->lowTrimM, target->highTrimM);
    double clamped = modules::clampd(trim, lo, hi);
    if (clamped != trim) ++r.clamped;
    target->currentTrimM = clamped;
    ++r.applied;
  }
  return r;
}
std::optional<double> maxTrimDiffM(const TrimPreset& a, const TrimPreset& b) {
  std::optional<double> best;
  for (const auto& [name, trim] : a.entries) {
    if (!fin(trim)) continue;
    for (const auto& [nameB, trimB] : b.entries) {
      if (!fin(trimB) || !eqCi(name, nameB)) continue;
      double d = std::abs(trim - trimB);
      if (!best || d > *best) best = d;
    }
  }
  return best;
}

FlyCuePlan planFlyCue(const std::vector<FlyMove>& moves, bool parallel) {
  FlyCuePlan p;
  p.parallel = parallel;
  if (moves.empty()) {
    p.warnings.push_back("fly cue has no moves");
    return p;
  }
  double slowest = -1;
  for (const auto& m : moves) {
    if (!fin(m.fromTrimM) || !fin(m.toTrimM) || !fin(m.speedMps) ||
        m.speedMps <= 0) {
      p.warnings.push_back("move for '" + m.lineSet +
                           "' has invalid trim or speed");
      p.moveDurationsS.clear();
      return p;
    }
    double d = std::abs(m.toTrimM - m.fromTrimM) / m.speedMps;
    p.moveDurationsS.push_back(d);
    if (d > slowest) {
      slowest = d;
      p.criticalLineSet = m.lineSet;
    }
    p.totalS += d;
  }
  if (parallel) p.totalS = slowest;
  p.valid = true;
  return p;
}

// ------------------------------------------------------------------- book
bool FlyBook::add(LineSet s) {
  if (s.name.empty() || !s.finite()) return false;
  for (const auto& e : sets_) {
    if (eqCi(e.name, s.name)) return false;
    if (s.number > 0 && e.number == s.number) return false;
  }
  s.id = nextId_++;
  sets_.push_back(std::move(s));
  return true;
}
bool FlyBook::remove(const std::string& name) {
  for (auto it = sets_.begin(); it != sets_.end(); ++it) {
    if (eqCi(it->name, name)) { sets_.erase(it); return true; }
  }
  return false;
}
const LineSet* FlyBook::find(const std::string& name) const {
  for (const auto& s : sets_)
    if (eqCi(s.name, name)) return &s;
  return nullptr;
}
const LineSet* FlyBook::findByNumber(int number) const {
  if (number <= 0) return nullptr;
  for (const auto& s : sets_)
    if (s.number == number) return &s;
  return nullptr;
}
std::vector<const LineSet*> FlyBook::search(const std::string& text) const {
  std::vector<const LineSet*> out;
  for (const auto& s : sets_) {
    if (text.empty() || modules::containsCi(s.name, text) ||
        modules::containsCi(s.loadLabel, text) ||
        modules::containsCi(s.notes, text) ||
        modules::containsCi(toString(s.loadKind), text) ||
        modules::containsCi(flyLoadKindNameIt(s.loadKind), text))
      out.push_back(&s);
  }
  return out;
}
std::vector<const LineSet*> FlyBook::byLoadKind(FlyLoadKind k) const {
  std::vector<const LineSet*> out;
  for (const auto& s : sets_)
    if (s.loadKind == k) out.push_back(&s);
  return out;
}
double FlyBook::totalLoadKg() const {
  double t = 0;
  for (const auto& s : sets_) t += s.totalMassKg();
  return t;
}
std::string FlyBook::toJson() const {
  std::string out = "{\"format\":\"lumen-stage7-fly\",\"version\":1,\"sets\":[";
  for (std::size_t i = 0; i < sets_.size(); ++i) {
    if (i) out += ",";
    out += setJson(sets_[i]);
  }
  return out + "]}";
}
bool FlyBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const detail::Json* arr = root->find("sets");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing sets array";
    return false;
  }
  FlyBook tmp;
  for (const auto& j : arr->arr) {
    LineSet s;
    if (!setFrom(j, s, error)) return false;
    if (!tmp.add(s)) {
      if (error) *error = "duplicate or invalid line set '" + s.name + "'";
      return false;
    }
  }
  sets_ = tmp.sets_;
  nextId_ = tmp.nextId_;
  return true;
}
std::string FlyBook::scheduleCsv(const FlyHouse& house) const {
  (void)house;
  std::string out = std::string("# ") + kFlyDisclaimer + "\n";
  out += "number,name,kind,load_kind,load_label,position_from_plaster_m,"
         "batten_length_m,batten_kg,load_kg,total_kg,capacity_kg,status,"
         "low_trim_m,high_trim_m,lift_lines\n";
  for (const auto& s : sortedFlySchedule(sets_)) {
    out += std::to_string(s.number) + "," + csvCell(s.name) + "," +
           toString(s.kind) + "," + toString(s.loadKind) + "," +
           csvCell(s.loadLabel) + "," + num(s.positionFromPlasterM) + "," +
           num(s.battenLengthM) + "," + num(s.battenMassKg) + "," +
           num(s.loadMassKg) + "," + num(s.totalMassKg()) + "," +
           num(s.capacityKg) + "," + csvCell(toString(flyStatus(s))) + "," +
           num(s.lowTrimM) + "," + num(s.highTrimM) + "," +
           std::to_string(effectiveLiftLines(s)) + "\n";
  }
  return out;
}
std::string FlyBook::arborCsv(double brickMassKg) const {
  std::string out = std::string("# ") + kFlyDisclaimer + "\n";
  out += "number,name,total_kg,brick_kg,bricks,arbor_kg,imbalance_kg\n";
  for (const auto& s : sortedFlySchedule(sets_)) {
    if (s.kind != LineSetKind::Counterweight) continue;
    ArborPlan p = planArbor(s, brickMassKg);
    out += std::to_string(s.number) + "," + csvCell(s.name) + "," +
           num(p.totalKg) + "," + num(p.brickMassKg) + "," +
           std::to_string(p.bricks) + "," + num(p.arborLoadKg) + "," +
           num(p.imbalanceKg) + "\n";
  }
  return out;
}

} // namespace lumen::stage7
