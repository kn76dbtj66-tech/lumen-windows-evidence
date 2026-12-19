// LUMEN stage5 — truss layouts. Planning model only (see truss.hpp).
#include "lumen/stage5/truss.hpp"
#include "lumen/stage2/stage.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::stage5 {
using namespace detail;
namespace {
bool fin(double v) { return std::isfinite(v); }
std::string fmt(const char* f, double v) {
  char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
std::string csvEsc(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string o = "\"";
  for (char c : s) { if (c == '"') o += "\"\""; else o += c; }
  return o + "\"";
}
double clampNote(double v, double lo, double hi, const char* what,
                 std::vector<std::string>& w) {
  double c = std::clamp(v, lo, hi);
  if (c != v) w.push_back(std::string(what) + " adjusted from " +
                          fmt("%.2f", v) + " to " + fmt("%.2f", c));
  return c;
}
std::string paramsJson(const TrussLayoutParams& p) {
  std::string s = "{\"kind\":" + jsonStr(toString(p.kind));
  auto n = [&](const char* k, double v) {
    s += "," + jsonStr(k) + ":" + jsonNum(v); };
  n("widthM", p.widthM); n("depthM", p.depthM); n("trimHeightM", p.trimHeightM);
  s += ",\"center\":[" + jsonNum(p.center.x) + "," + jsonNum(p.center.y) +
       "," + jsonNum(p.center.z) + "]";
  n("sectionM", p.sectionM); n("massPerMetreKg", p.massPerMetreKg);
  s += ",\"stockM\":[";
  bool first = true;
  for (double v : p.stockM) { if (!first) s += ","; first = false; s += jsonNum(v); }
  s += "]";
  n("supportInsetM", p.supportInsetM);
  n("maxUnsupportedSpanM", p.maxUnsupportedSpanM);
  s += ",\"motorsPerRun\":" + std::to_string(p.motorsPerRun);
  n("cornerMassKg", p.cornerMassKg); n("motorMassKg", p.motorMassKg);
  n("basePlateMassKg", p.basePlateMassKg);
  s += ",\"arcSegments\":" + std::to_string(p.arcSegments);
  n("rungSpacingM", p.rungSpacingM);
  return s + "}";
}
TrussLayoutParams paramsFromJson(const Json& j) {
  TrussLayoutParams p;
  if (auto k = trussLayoutKindFromString(j.getStr("kind"))) p.kind = *k;
  auto g = [&](const char* key, double& v) { v = j.getNum(key, v); };
  g("widthM", p.widthM); g("depthM", p.depthM); g("trimHeightM", p.trimHeightM);
  if (const Json* c = j.find("center"); c && c->type == Json::Type::Arr &&
      c->arr.size() == 3)
    p.center = {c->arr[0].num, c->arr[1].num, c->arr[2].num};
  g("sectionM", p.sectionM); g("massPerMetreKg", p.massPerMetreKg);
  if (const Json* st = j.find("stockM"); st && st->type == Json::Type::Arr) {
    p.stockM.clear();
    for (auto& e : st->arr) if (e.type == Json::Type::Num) p.stockM.push_back(e.num);
  }
  g("supportInsetM", p.supportInsetM);
  g("maxUnsupportedSpanM", p.maxUnsupportedSpanM);
  p.motorsPerRun = int(j.getNum("motorsPerRun", p.motorsPerRun));
  g("cornerMassKg", p.cornerMassKg); g("motorMassKg", p.motorMassKg);
  g("basePlateMassKg", p.basePlateMassKg);
  p.arcSegments = int(j.getNum("arcSegments", p.arcSegments));
  g("rungSpacingM", p.rungSpacingM);
  return p;
}
std::optional<TrussLayout> layoutFromJsonObj(const Json& j) {
  const Json* pj = j.find("params");
  if (!pj) return std::nullopt;
  return buildTrussLayout(paramsFromJson(*pj), j.getStr("name"));
}
} // namespace

bool TrussLayoutParams::finite() const {
  const double v[] = {widthM, depthM, trimHeightM, center.x, center.y,
      center.z, sectionM, massPerMetreKg, supportInsetM, maxUnsupportedSpanM,
      cornerMassKg, motorMassKg, basePlateMassKg, rungSpacingM};
  for (double x : v) if (!fin(x)) return false;
  for (double x : stockM) if (!fin(x)) return false;
  return true;
}
const char* toString(TrussLayoutKind k) {
  switch (k) {
    case TrussLayoutKind::Straight: return "straight";
    case TrussLayoutKind::Goalpost: return "goalpost";
    case TrussLayoutKind::Box: return "box";
    case TrussLayoutKind::UShape: return "u-shape";
    case TrussLayoutKind::TShape: return "t-shape";
    case TrussLayoutKind::Arc: return "arc";
    case TrussLayoutKind::Ladder: return "ladder";
  }
  return "box";
}
const char* toString(TrussRunRole r) {
  switch (r) {
    case TrussRunRole::Front: return "front";
    case TrussRunRole::Back: return "back";
    case TrussRunRole::Side: return "side";
    case TrussRunRole::Spine: return "spine";
    case TrussRunRole::Leg: return "leg";
    case TrussRunRole::Rail: return "rail";
    case TrussRunRole::Rung: return "rung";
    case TrussRunRole::ArcChord: return "arc-chord";
  }
  return "front";
}
std::optional<TrussLayoutKind> trussLayoutKindFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("goal") || has("portale") || has("americana a terra"))
    return TrussLayoutKind::Goalpost;
  if (has("box") || has("quadr") || has("rettangol") || has("grid"))
    return TrussLayoutKind::Box;
  if (has("u-shape") || t == "u" || has("ferro di cavallo"))
    return TrussLayoutKind::UShape;
  if (has("t-shape") || t == "t") return TrussLayoutKind::TShape;
  if (has("arc") || has("curv") || has("semicerch")) return TrussLayoutKind::Arc;
  if (has("ladder") || has("scala")) return TrussLayoutKind::Ladder;
  if (has("straight") || has("dritt") || has("singol") || has("americana"))
    return TrussLayoutKind::Straight;
  return std::nullopt;
}

Vec3 TrussRun5::pointAt(double distM) const {
  if (lengthM < 1e-12) return start;
  double t = std::clamp(distM / lengthM, 0.0, 1.0);
  return start + (end - start) * t;
}
const TrussRun5* TrussLayout::run(const std::string& name) const {
  for (auto& r : runs)
    if (modules::toLower(r.name) == modules::toLower(name)) return &r;
  return nullptr;
}

std::optional<TrussLayout> buildTrussLayout(const TrussLayoutParams& in,
                                            const std::string& name) {
  if (!in.finite()) return std::nullopt;
  TrussLayout L; L.kind = in.kind;
  L.name = name.empty() ? std::string(toString(in.kind)) + " truss" : name;
  TrussLayoutParams p = in;
  auto& w = L.warnings;
  p.widthM = clampNote(p.widthM, 0.5, 200, "width", w);
  bool needsDepth = p.kind != TrussLayoutKind::Straight &&
                    p.kind != TrussLayoutKind::Goalpost;
  p.depthM = clampNote(p.depthM, needsDepth ? 0.5 : 0.0, 100, "depth", w);
  if (p.kind == TrussLayoutKind::Arc)
    p.depthM = clampNote(p.depthM, 0.1, p.widthM, "arc sagitta", w);
  p.trimHeightM = clampNote(p.trimHeightM, 0.5, 60, "trim height", w);
  p.sectionM = clampNote(p.sectionM, 0.05, 2, "section", w);
  p.massPerMetreKg = clampNote(p.massPerMetreKg, 0, 100, "mass per metre", w);
  p.supportInsetM = clampNote(p.supportInsetM, 0, 5, "support inset", w);
  p.maxUnsupportedSpanM = clampNote(p.maxUnsupportedSpanM, 1, 100,
                                    "max unsupported span", w);
  p.cornerMassKg = clampNote(p.cornerMassKg, 0, 1000, "corner mass", w);
  p.motorMassKg = clampNote(p.motorMassKg, 0, 1000, "motor mass", w);
  p.basePlateMassKg = clampNote(p.basePlateMassKg, 0, 1000, "base plate mass", w);
  p.arcSegments = std::clamp(p.arcSegments, 2, 64);
  p.rungSpacingM = clampNote(p.rungSpacingM, 0.25, 20, "rung spacing", w);
  p.motorsPerRun = std::clamp(p.motorsPerRun, 0, 32);
  std::vector<double> stock;
  for (double s : p.stockM) if (s > 0.01) stock.push_back(s);
  if (stock.empty()) {
    stock = {3, 2, 1, 0.5, 0.25};
    w.push_back("no usable stock lengths entered - default stock assumed");
  }
  p.stockM = stock;
  L.params = p;

  const double cx = p.center.x, cz = p.center.z, y = p.trimHeightM;
  const double hw = p.widthM / 2, hd = p.depthM / 2;
  auto addRun = [&](std::string nm, TrussRunRole role, Vec3 a, Vec3 b,
                    bool flown = true) {
    TrussRun5 r; r.name = std::move(nm); r.role = role;
    r.start = a; r.end = b; r.flown = flown;
    r.lengthM = (b - a).length();
    auto split = stage2::splitIntoStock(r.lengthM, p.stockM);
    r.piecesM = split.piecesM; r.remainderM = split.remainderM;
    r.massKg = r.lengthM * p.massPerMetreKg;
    if (r.remainderM > 0.01)
      w.push_back("run '" + r.name + "' needs a custom " +
                  fmt("%.2f", r.remainderM) + " m piece (stock remainder)");
    L.runs.push_back(std::move(r));
  };
  switch (p.kind) {
    case TrussLayoutKind::Straight:
      addRun("Front", TrussRunRole::Front, {cx - hw, y, cz}, {cx + hw, y, cz});
      break;
    case TrussLayoutKind::Goalpost:
      addRun("Front", TrussRunRole::Front, {cx - hw, y, cz}, {cx + hw, y, cz});
      addRun("Leg SR", TrussRunRole::Leg, {cx - hw, 0, cz}, {cx - hw, y, cz}, false);
      addRun("Leg SL", TrussRunRole::Leg, {cx + hw, 0, cz}, {cx + hw, y, cz}, false);
      break;
    case TrussLayoutKind::Box:
      addRun("Front", TrussRunRole::Front, {cx - hw, y, cz + hd}, {cx + hw, y, cz + hd});
      addRun("Back", TrussRunRole::Back, {cx - hw, y, cz - hd}, {cx + hw, y, cz - hd});
      addRun("Side SR", TrussRunRole::Side, {cx - hw, y, cz - hd}, {cx - hw, y, cz + hd});
      addRun("Side SL", TrussRunRole::Side, {cx + hw, y, cz - hd}, {cx + hw, y, cz + hd});
      break;
    case TrussLayoutKind::UShape:
      addRun("Front", TrussRunRole::Front, {cx - hw, y, cz + hd}, {cx + hw, y, cz + hd});
      addRun("Side SR", TrussRunRole::Side, {cx - hw, y, cz - hd}, {cx - hw, y, cz + hd});
      addRun("Side SL", TrussRunRole::Side, {cx + hw, y, cz - hd}, {cx + hw, y, cz + hd});
      break;
    case TrussLayoutKind::TShape:
      addRun("Front", TrussRunRole::Front, {cx - hw, y, cz + hd}, {cx + hw, y, cz + hd});
      addRun("Spine", TrussRunRole::Spine, {cx, y, cz - hd}, {cx, y, cz + hd});
      break;
    case TrussLayoutKind::Arc: {
      double sag = p.depthM;
      double radius = (hw * hw + sag * sag) / (2 * sag);
      double oz = cz + sag - radius;                 // circle centre z
      // Sweep decreasing through +pi/2 (apex at cz+sagitta). Normalizing
      // a0 into [0,2pi) keeps a deep sagitta (> half-chord, arc beyond a
      // semicircle) bulging toward +z instead of wrapping backwards.
      double a0 = std::atan2(cz - oz, -hw);
      if (a0 < 0) a0 += 2 * 3.14159265358979323846;
      double a1 = std::atan2(cz - oz, hw);
      Vec3 prev;
      for (int i = 0; i <= p.arcSegments; ++i) {
        double a = a0 + (a1 - a0) * i / p.arcSegments;
        Vec3 pt{cx + radius * std::cos(a), y, oz + radius * std::sin(a)};
        if (i > 0)
          addRun("Arc " + std::to_string(i), TrussRunRole::ArcChord, prev, pt);
        prev = pt;
      }
      break;
    }
    case TrussLayoutKind::Ladder: {
      addRun("Rail front", TrussRunRole::Rail, {cx - hw, y, cz + hd}, {cx + hw, y, cz + hd});
      addRun("Rail back", TrussRunRole::Rail, {cx - hw, y, cz - hd}, {cx + hw, y, cz - hd});
      int n = std::max(2, int(std::lround(p.widthM / p.rungSpacingM)) + 1);
      for (int i = 0; i < n; ++i) {
        double x = cx - hw + p.widthM * i / (n - 1);
        addRun("Rung " + std::to_string(i + 1), TrussRunRole::Rung,
               {x, y, cz - hd}, {x, y, cz + hd}, false);
      }
      break;
    }
  }

  // Joint nodes: cluster run endpoints; degree counts every run whose
  // segment passes through the point, so T-joints (spine/ladder rungs
  // meeting a run mid-span) count as joints too.
  struct Cluster { Vec3 pos; int degree = 0; };
  std::vector<Cluster> clusters;
  for (auto& r : L.runs)
    for (Vec3 e : {r.start, r.end}) {
      bool found = false;
      for (auto& c : clusters)
        if ((c.pos - e).length() < 0.01) { found = true; break; }
      if (!found) clusters.push_back({e, 0});
    }
  for (auto& c : clusters)
    for (auto& r : L.runs) {
      Vec3 ab = r.end - r.start;
      double len2 = ab.dot(ab);
      double t = len2 > 1e-12
          ? std::clamp((c.pos - r.start).dot(ab) / len2, 0.0, 1.0) : 0;
      if ((r.start + ab * t - c.pos).length() < 0.01) c.degree++;
    }
  int jointNo = 0;
  for (auto& c : clusters) {
    TrussNode node;
    node.kind = c.degree >= 3 ? TrussNodeKind::Tee
              : c.degree == 2 ? TrussNodeKind::Corner : TrussNodeKind::End;
    node.name = "Joint " + std::to_string(++jointNo);
    node.position = c.pos;
    L.nodes.push_back(node);
    if (c.degree >= 2) ++L.cornerCount;
  }

  // Supports. Goalpost legs get base plates instead of motors.
  auto addSupport = [&](Vec3 pos, const std::string& runName, double dist,
                        TrussNodeKind kind) {
    if (kind == TrussNodeKind::Support)
      for (auto& s : L.supports)  // shared corner pick: merge near-dupes
        if (s.kind == TrussNodeKind::Support &&
            (s.position - pos).length() < 0.75) return;
    TrussNode node; node.kind = kind; node.position = pos;
    node.runName = runName; node.distAlongRunM = dist;
    node.name = (kind == TrussNodeKind::BasePlate ? "Base " : "Motor ") +
                std::to_string(L.supports.size() + 1) + " (" + runName + ")";
    L.supports.push_back(node);
  };
  if (p.kind == TrussLayoutKind::Arc) {
    double arcLen = 0;
    for (auto& r : L.runs) arcLen += r.lengthM;
    int motors = p.motorsPerRun > 0 ? p.motorsPerRun
        : std::max(2, int(std::ceil(arcLen / p.maxUnsupportedSpanM)) + 1);
    // Place picks at chord joints nearest to even arc fractions.
    std::vector<double> jointDist{0};
    for (auto& r : L.runs) jointDist.push_back(jointDist.back() + r.lengthM);
    for (int i = 0; i < motors; ++i) {
      double target = motors == 1 ? arcLen / 2
                                  : arcLen * i / (motors - 1);
      size_t best = 0;
      for (size_t j = 1; j < jointDist.size(); ++j)
        if (std::abs(jointDist[j] - target) < std::abs(jointDist[best] - target))
          best = j;
      Vec3 pos = best == 0 ? L.runs.front().start
                 : L.runs[std::min(best, L.runs.size()) - 1].end;
      // distAlongRunM stores arc distance for the merged export span.
      addSupport(pos, "Arc", jointDist[best], TrussNodeKind::Support);
    }
  } else {
    for (auto& r : L.runs) {
      if (r.role == TrussRunRole::Leg) {
        addSupport(r.start, r.name, 0, TrussNodeKind::BasePlate);
        continue;
      }
      if (!r.flown) continue;
      if (p.kind == TrussLayoutKind::Goalpost) continue; // legs carry it
      int motors = p.motorsPerRun;
      if (motors <= 0) {
        motors = 2;
        double inset = std::min(p.supportInsetM, r.lengthM / 4);
        while (motors < 20 &&
               (r.lengthM - 2 * inset) / (motors - 1) > p.maxUnsupportedSpanM)
          ++motors;
      }
      double inset = std::min(p.supportInsetM, r.lengthM / 4);
      for (int i = 0; i < motors; ++i) {
        double dist = motors == 1 ? r.lengthM / 2
            : inset + (r.lengthM - 2 * inset) * i / (motors - 1);
        addSupport(r.pointAt(dist), r.name, dist, TrussNodeKind::Support);
      }
    }
  }

  for (auto& r : L.runs) {
    L.totalRunLengthM += r.lengthM;
    L.trussMassKg += r.massKg;
    L.pieceCount += int(r.piecesM.size());
    L.bounds.expand(r.start); L.bounds.expand(r.end);
  }
  if (L.bounds.valid) {  // section envelope around centrelines
    double h = p.sectionM / 2;
    L.bounds.min = L.bounds.min + Vec3{-h, -h, -h};
    L.bounds.max = L.bounds.max + Vec3{h, h, h};
    if (p.kind == TrussLayoutKind::Goalpost) L.bounds.min.y = 0;
  }
  for (auto& s : L.supports)
    if (s.kind == TrussNodeKind::Support) ++L.motorCount;
  int bases = 0;
  for (auto& s : L.supports)
    if (s.kind == TrussNodeKind::BasePlate) ++bases;
  L.hardwareMassKg = L.cornerCount * p.cornerMassKg +
                     L.motorCount * p.motorMassKg + bases * p.basePlateMassKg;
  L.totalMassKg = L.trussMassKg + L.hardwareMassKg;
  return L;
}

std::vector<BomLine> TrussLayout::billOfMaterials() const {
  std::vector<BomLine> out;
  std::map<int, int> pieces;  // length in cm -> qty
  double remainderTotal = 0; int remainderRuns = 0;
  for (auto& r : runs) {
    for (double piece : r.piecesM) pieces[int(std::lround(piece * 100))]++;
    if (r.remainderM > 0.01) { remainderTotal += r.remainderM; ++remainderRuns; }
  }
  for (auto& [cm, qty] : pieces) {
    double len = cm / 100.0;
    out.push_back({"Truss piece " + fmt("%.2f", len) + " m", qty,
                   len * params.massPerMetreKg,
                   qty * len * params.massPerMetreKg});
  }
  if (remainderRuns > 0)
    out.push_back({"Custom cut piece (stock remainder)", remainderRuns,
                   remainderRuns ? remainderTotal * params.massPerMetreKg / remainderRuns : 0,
                   remainderTotal * params.massPerMetreKg});
  if (cornerCount > 0)
    out.push_back({"Corner/tee block", cornerCount, params.cornerMassKg,
                   cornerCount * params.cornerMassKg});
  if (motorCount > 0)
    out.push_back({"Motor + steel pick (nominal)", motorCount,
                   params.motorMassKg, motorCount * params.motorMassKg});
  int bases = 0;
  for (auto& s : supports) if (s.kind == TrussNodeKind::BasePlate) ++bases;
  if (bases > 0)
    out.push_back({"Base plate", bases, params.basePlateMassKg,
                   bases * params.basePlateMassKg});
  return out;
}

std::vector<TrussDiagnostic> validateTrussLayout(
    const TrussLayout& L, const Aabb* venueBounds, double ceilingHeightM,
    const Aabb* stageBounds) {
  std::vector<TrussDiagnostic> d;
  const auto& p = L.params;
  if (ceilingHeightM > 0 && p.trimHeightM + p.sectionM / 2 > ceilingHeightM)
    d.push_back({"trim-above-ceiling",
        "trim + half section exceeds the ceiling height", true});
  if (venueBounds && venueBounds->valid && L.bounds.valid &&
      (L.bounds.min.x < venueBounds->min.x - 1e-9 ||
       L.bounds.max.x > venueBounds->max.x + 1e-9 ||
       L.bounds.min.z < venueBounds->min.z - 1e-9 ||
       L.bounds.max.z > venueBounds->max.z + 1e-9))
    d.push_back({"outside-venue", "layout footprint extends outside the venue", false});
  for (auto& r : L.runs) {
    if (r.remainderM > 0.01)
      d.push_back({"stock-remainder", "run '" + r.name +
                   "' needs a custom " + fmt("%.2f", r.remainderM) + " m piece", false});
    if (r.role == TrussRunRole::Leg && stageBounds && stageBounds->valid &&
        (r.start.x < stageBounds->min.x || r.start.x > stageBounds->max.x ||
         r.start.z < stageBounds->min.z || r.start.z > stageBounds->max.z))
      d.push_back({"leg-off-stage", "leg '" + r.name +
                   "' lands outside the stage rectangle", false});
  }
  // Unsupported-span planning hint from actual support spacing.
  if (L.kind == TrussLayoutKind::Arc) {
    std::vector<double> dists;
    for (auto& s : L.supports) dists.push_back(s.distAlongRunM);
    std::sort(dists.begin(), dists.end());
    for (size_t i = 1; i < dists.size(); ++i)
      if (dists[i] - dists[i - 1] > p.maxUnsupportedSpanM)
        d.push_back({"unsupported-span", "arc pick spacing " +
                     fmt("%.1f", dists[i] - dists[i - 1]) +
                     " m exceeds the planning hint", false});
  } else if (L.kind != TrussLayoutKind::Goalpost) {
    for (auto& r : L.runs) {
      if (!r.flown) continue;
      std::vector<double> dists;
      for (auto& s : L.supports)
        if (s.kind == TrussNodeKind::Support &&
            modules::toLower(s.runName) == modules::toLower(r.name))
          dists.push_back(s.distAlongRunM);
      if (dists.size() < 2) {
        // Corner picks merged into a neighbouring run still carry this
        // run's ends; only flag when the run itself is very long.
        if (r.lengthM > p.maxUnsupportedSpanM && dists.empty())
          d.push_back({"unsupported-span", "run '" + r.name +
                       "' has no picks of its own and exceeds the span hint", false});
        continue;
      }
      std::sort(dists.begin(), dists.end());
      double worst = std::max(dists.front(), r.lengthM - dists.back());
      for (size_t i = 1; i < dists.size(); ++i)
        worst = std::max(worst, dists[i] - dists[i - 1]);
      if (worst > p.maxUnsupportedSpanM)
        d.push_back({"unsupported-span", "run '" + r.name + "' pick spacing " +
                     fmt("%.1f", worst) + " m exceeds the planning hint", false});
    }
  }
  if (p.massPerMetreKg <= 0)
    d.push_back({"mass-unknown", "truss mass per metre not entered - BOM mass is incomplete", false});
  return d;
}

std::vector<Vec3> hangPointsAlong(const TrussRun5& run, int count,
                                  double marginM) {
  std::vector<Vec3> out;
  if (count <= 0 || !std::isfinite(run.lengthM)) return out;
  if (!std::isfinite(marginM)) marginM = 0;
  double margin = std::clamp(marginM, 0.0, std::max(0.0, run.lengthM / 2));
  if (count == 1) { out.push_back(run.pointAt(run.lengthM / 2)); return out; }
  for (int i = 0; i < count; ++i)
    out.push_back(run.pointAt(margin + (run.lengthM - 2 * margin) * i / (count - 1)));
  return out;
}

std::vector<stage4::HangPosition> exportHangPositions(const TrussLayout& L) {
  std::vector<stage4::HangPosition> out;
  for (auto& r : L.runs) {
    if (!r.flown) continue;
    stage4::HangPosition h;
    h.name = L.name + " " + r.name;
    h.kind = stage4::HangKind::Truss;
    h.start = r.start; h.end = r.end;
    h.trimHeightM = L.params.trimHeightM;
    h.sectionM = L.params.sectionM;
    h.notes = "from stage5 truss layout (planning model)";
    out.push_back(std::move(h));
  }
  return out;
}
std::vector<stage4::RigSpan> exportRigSpans(const TrussLayout& L,
                                            const RigRatings& ratings) {
  std::vector<stage4::RigSpan> out;
  auto fill = [&](stage4::RigSpan& span) {
    span.selfMassPerMKg = L.params.massPerMetreKg;
    span.ratedUdlKgPerM = ratings.udlKgPerM;
    span.ratedPointKg = ratings.pointKg;
    span.ratedMomentKgM = ratings.momentKgM;
  };
  if (L.kind == TrussLayoutKind::Arc && !L.runs.empty()) {
    stage4::RigSpan span;
    span.name = L.name + " Arc (merged chords)";
    span.start = L.runs.front().start; span.end = L.runs.back().end;
    span.lengthM = L.totalRunLengthM;
    fill(span);
    for (auto& s : L.supports)
      if (s.kind == TrussNodeKind::Support)
        span.supports.push_back({s.name, s.distAlongRunM, ratings.supportKg,
                                 L.params.motorMassKg});
    out.push_back(std::move(span));
    return out;
  }
  for (auto& r : L.runs) {
    if (!r.flown) continue;
    stage4::RigSpan span;
    span.name = L.name + " " + r.name;
    span.start = r.start; span.end = r.end; span.lengthM = r.lengthM;
    fill(span);
    for (auto& s : L.supports)
      if (s.kind == TrussNodeKind::Support &&
          modules::toLower(s.runName) == modules::toLower(r.name))
        span.supports.push_back({s.name, s.distAlongRunM, ratings.supportKg,
                                 L.params.motorMassKg});
    // Runs carried by shared corner picks (box sides, U sides, goalpost
    // legs) have fewer than two picks of their own: represent the shared
    // pick at the run end so the span model is complete. Self mass 0 -
    // the motor/leg is already counted on its owning run.
    if (span.supports.size() < 2) {
      for (double endDist : {0.0, r.lengthM}) {
        bool near = false;
        for (auto& s : span.supports)
          if (std::abs(s.positionM - endDist) < 0.75) near = true;
        if (!near)
          span.supports.push_back(
              {"Shared corner pick (" + r.name + ")", endDist,
               ratings.supportKg, 0});
      }
    }
    out.push_back(std::move(span));
  }
  return out;
}

std::string TrussLayout::toJson() const {
  return "{\"schema\":\"lumen.stage5.truss-layout\",\"version\":1,\"name\":" +
      jsonStr(name) + ",\"params\":" + paramsJson(params) + "}";
}
std::optional<TrussLayout> trussLayoutFromJson(const std::string& text,
                                               std::string* error) {
  auto j = parseJson(text, error);
  if (!j || j->type != Json::Type::Obj) {
    if (error && error->empty()) *error = "truss layout JSON must be an object";
    return std::nullopt;
  }
  auto L = layoutFromJsonObj(*j);
  if (!L && error) *error = "missing/invalid params";
  return L;
}
std::string TrussLayout::bomCsv() const {
  std::string s = "# " + std::string(stage4::kRiggingDisclaimer) + "\n";
  s += "item,quantity,unit_mass_kg,total_mass_kg\n";
  for (auto& line : billOfMaterials())
    s += csvEsc(line.item) + "," + std::to_string(line.quantity) + "," +
         fmt("%.2f", line.unitMassKg) + "," + fmt("%.2f", line.totalMassKg) + "\n";
  s += "TOTAL (nominal),,," + fmt("%.2f", totalMassKg) + "\n";
  return s;
}
std::string TrussLayout::runsCsv() const {
  std::string s = "run,role,start_x,start_y,start_z,end_x,end_y,end_z,"
                  "length_m,pieces,remainder_m,mass_kg,flown\n";
  for (auto& r : runs) {
    s += csvEsc(r.name) + "," + toString(r.role);
    auto n = [&](double v) { s += "," + fmt("%.3f", v); };
    n(r.start.x); n(r.start.y); n(r.start.z);
    n(r.end.x); n(r.end.y); n(r.end.z); n(r.lengthM);
    s += "," + std::to_string(r.piecesM.size());
    n(r.remainderM); n(r.massKg);
    s += r.flown ? ",yes\n" : ",no\n";
  }
  return s;
}

// ------------------------------------------------------------------- book
bool TrussBook::addLayout(TrussLayout layout) {
  if (layout.name.empty() || find(layout.name)) return false;
  layouts_.push_back(std::move(layout));
  return true;
}
bool TrussBook::removeLayout(const std::string& name) {
  for (size_t i = 0; i < layouts_.size(); ++i)
    if (modules::toLower(layouts_[i].name) == modules::toLower(name)) {
      layouts_.erase(layouts_.begin() + long(i)); return true;
    }
  return false;
}
const TrussLayout* TrussBook::find(const std::string& name) const {
  for (auto& L : layouts_)
    if (modules::toLower(L.name) == modules::toLower(name)) return &L;
  return nullptr;
}
std::vector<const TrussLayout*> TrussBook::search(const std::string& text) const {
  std::vector<const TrussLayout*> out;
  for (auto& L : layouts_)
    if (text.empty() || modules::containsCi(L.name, text) ||
        modules::containsCi(toString(L.kind), text)) out.push_back(&L);
  return out;
}
double TrussBook::totalMassKg() const {
  double t = 0; for (auto& L : layouts_) t += L.totalMassKg; return t;
}
std::string TrussBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage5.truss-book\",\"version\":1,\"layouts\":[";
  bool first = true;
  for (auto& L : layouts_) { if (!first) s += ","; first = false; s += L.toJson(); }
  return s + "]}";
}
bool TrussBook::fromJson(const std::string& text, std::string* error) {
  auto j = parseJson(text, error);
  if (!j || j->type != Json::Type::Obj) {
    if (error && error->empty()) *error = "truss book JSON must be an object";
    return false;
  }
  const Json* arr = j->find("layouts");
  if (!arr || arr->type != Json::Type::Arr) {
    if (error) *error = "missing layouts array";
    return false;
  }
  std::vector<TrussLayout> loaded;
  for (auto& e : arr->arr) {
    auto L = layoutFromJsonObj(e);
    if (!L || L->name.empty()) {
      if (error) *error = "invalid layout entry";
    return false;
    }
    for (auto& o : loaded)
      if (modules::toLower(o.name) == modules::toLower(L->name)) {
        if (error) *error = "duplicate layout name";
    return false;
      }
    loaded.push_back(std::move(*L));
  }
  layouts_ = std::move(loaded);
  return true;
}

} // namespace lumen::stage5
