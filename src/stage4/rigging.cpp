// LUMEN stage4 — truss rigging loads model. See rigging.hpp disclaimer:
// planning estimate over user-entered nominal values, NOT certification.
#include "lumen/stage4/rigging.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::stage4 {
namespace {
bool finite3(Vec3 v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
std::string num(double v) { return detail::jsonNum(v); }
std::string str(const std::string& s) { return detail::jsonStr(s); }
std::string fmt(const char* f, double v) {
  char buf[64]; std::snprintf(buf, sizeof buf, f, v); return buf;
}
std::string csvField(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
  return out + "\"";
}

// Factored load list unified as point masses + UDL segments (self included).
struct LoadModel {
  double lengthM = 0;
  std::vector<RigSupport> supports;                    // sorted
  std::vector<std::pair<double, double>> points;       // (x, kg factored)
  std::vector<RigDistributedLoad> udls;                // kgPerM factored
  double totalKg = 0, momentAboutStartKgM = 0;         // for CG / statics
};
LoadModel buildModel(const RigSpan& span, double designFactor) {
  LoadModel m;
  m.lengthM = span.spanLengthM();
  double df = std::max(0.0, designFactor);
  m.supports = span.supports;
  std::sort(m.supports.begin(), m.supports.end(),
            [](const RigSupport& a, const RigSupport& b) { return a.positionM < b.positionM; });
  if (span.selfMassPerMKg > 0)
    m.udls.push_back({"truss self", 0, m.lengthM, span.selfMassPerMKg * df});
  for (auto& d : span.distributedLoads) {
    double from = std::min(d.fromM, d.toM), to = std::max(d.fromM, d.toM);
    if (to > from && d.kgPerM > 0) m.udls.push_back({d.label, from, to, d.kgPerM * df});
  }
  for (auto& p : span.pointLoads)
    m.points.push_back({p.positionM, p.massKg * std::max(0.0, p.dynamicFactor) * df});
  for (auto& [x, w] : m.points) { m.totalKg += w; m.momentAboutStartKgM += w * x; }
  for (auto& d : m.udls) {
    double w = d.kgPerM * (d.toM - d.fromM);
    m.totalKg += w;
    m.momentAboutStartKgM += w * (d.fromM + d.toM) / 2;
  }
  return m;
}
// Reactions (kg) per support, same order as model.supports.
std::vector<double> reactions(const LoadModel& m) {
  size_t n = m.supports.size();
  std::vector<double> r(n, 0);
  if (n == 0) return r;
  if (n == 1) { r[0] = m.totalKg; return r; }
  if (n == 2) {
    double a = m.supports[0].positionM, b = m.supports[1].positionM;
    if (std::abs(b - a) < 1e-9) { r[0] = r[1] = m.totalKg / 2; return r; }
    double rb = (m.momentAboutStartKgM - m.totalKg * a) / (b - a);
    r[1] = rb;
    r[0] = m.totalKg - rb;
    return r;
  }
  // >2 supports is statically indeterminate: tributary-area estimate.
  // Boundaries at midpoints; end supports take everything beyond.
  std::vector<double> bounds;
  for (size_t i = 0; i + 1 < n; ++i)
    bounds.push_back((m.supports[i].positionM + m.supports[i + 1].positionM) / 2);
  auto owner = [&](double x) {
    size_t i = 0;
    while (i < bounds.size() && x > bounds[i]) ++i;
    return i;
  };
  for (auto& [x, w] : m.points) r[owner(x)] += w;
  for (auto& d : m.udls) {
    double lo = d.fromM;
    while (lo < d.toM - 1e-12) {
      size_t i = owner(lo + 1e-9);
      double hi = i < bounds.size() ? std::min(d.toM, bounds[i]) : d.toM;
      if (hi <= lo) hi = d.toM;
      r[i] += d.kgPerM * (hi - lo);
      lo = hi;
    }
  }
  return r;
}
double shearModel(const LoadModel& m, const std::vector<double>& r, double x) {
  double v = 0;
  for (size_t i = 0; i < m.supports.size(); ++i)
    if (m.supports[i].positionM < x) v += r[i];
  for (auto& [px, w] : m.points) if (px < x) v -= w;
  for (auto& d : m.udls) {
    double covered = modules::clampd(x, d.fromM, d.toM) - d.fromM;
    if (covered > 0) v -= d.kgPerM * covered;
  }
  return v;
}
double momentModel(const LoadModel& m, const std::vector<double>& r, double x) {
  double mom = 0;
  for (size_t i = 0; i < m.supports.size(); ++i)
    if (x > m.supports[i].positionM) mom += r[i] * (x - m.supports[i].positionM);
  for (auto& [px, w] : m.points) if (x > px) mom -= w * (x - px);
  for (auto& d : m.udls) {
    double hi = modules::clampd(x, d.fromM, d.toM);
    if (hi > d.fromM) {
      // Integral of w*(x-t) dt for t in [from,hi].
      mom -= d.kgPerM * (x * (hi - d.fromM) - (hi * hi - d.fromM * d.fromM) / 2);
    }
  }
  return mom;
}
LoadStatus statusFor(double util01, double nearLimit01) {
  if (util01 < 0) return LoadStatus::Unknown;
  if (util01 > 1.0) return LoadStatus::OverRatings;
  if (util01 >= nearLimit01) return LoadStatus::NearLimit;
  return LoadStatus::WithinRatings;
}
int severityRank(LoadStatus s) { // for worst-of aggregation (Over worst)
  switch (s) {
    case LoadStatus::OverRatings: return 3;
    case LoadStatus::NearLimit: return 2;
    case LoadStatus::Unknown: return 1;
    case LoadStatus::WithinRatings: return 0;
  }
  return 1;
}
} // namespace

double RigSpan::spanLengthM() const {
  return lengthM > 0 ? lengthM : (end - start).length();
}
bool RigSpan::valid() const {
  if (name.empty() || !finite3(start) || !finite3(end)) return false;
  if (spanLengthM() <= 1e-6) return false;
  if (selfMassPerMKg < 0 || ratedUdlKgPerM < 0 || ratedPointKg < 0 ||
      ratedMomentKgM < 0) return false;
  for (auto& s : supports)
    if (!std::isfinite(s.positionM) || s.ratedKg < 0 || s.selfMassKg < 0) return false;
  for (auto& p : pointLoads)
    if (!std::isfinite(p.positionM) || p.massKg < 0 || p.dynamicFactor < 0) return false;
  for (auto& d : distributedLoads)
    if (!std::isfinite(d.fromM) || !std::isfinite(d.toM) || d.kgPerM < 0) return false;
  return true;
}
const char* toString(LoadStatus s) {
  switch (s) {
    case LoadStatus::Unknown: return "unknown";
    case LoadStatus::WithinRatings: return "within-entered-ratings";
    case LoadStatus::NearLimit: return "near-entered-limit";
    case LoadStatus::OverRatings: return "over-entered-ratings";
  }
  return "unknown";
}

SpanLoadReport analyzeSpan(const RigSpan& span, double designFactor, double nearLimit01) {
  SpanLoadReport rep;
  rep.spanId = span.id;
  rep.name = span.name;
  rep.lengthM = span.spanLengthM();
  double df = std::max(0.0, designFactor);
  LoadModel m = buildModel(span, df);
  auto r = reactions(m);
  rep.staticallyDeterminate = m.supports.size() == 2;
  rep.trussSelfKg = span.selfMassPerMKg * rep.lengthM * df;
  for (auto& p : span.pointLoads) {
    double w = p.massKg * std::max(0.0, p.dynamicFactor) * df;
    rep.pointLoadKg += w;
    rep.worstPointLoadKg = std::max(rep.worstPointLoadKg, w);
    if (p.massKg == 0)
      rep.warnings.push_back("point load '" + p.label +
                             "' has unknown mass (0 kg) - total under-reports");
    if (p.positionM < 0 || p.positionM > rep.lengthM)
      rep.warnings.push_back("point load '" + p.label + "' at " + fmt("%.2f", p.positionM) +
                             " m is outside the span length");
  }
  for (auto& d : span.distributedLoads)
    rep.distributedKg += d.kgPerM * std::abs(d.toM - d.fromM) * df;
  rep.totalSuspendedKg = m.totalKg;
  rep.equivalentUdlKgPerM = rep.lengthM > 0 ? m.totalKg / rep.lengthM : 0;
  rep.centerOfGravityM = m.totalKg > 0 ? m.momentAboutStartKgM / m.totalKg : rep.lengthM / 2;

  LoadStatus worst = LoadStatus::WithinRatings;
  auto consider = [&](LoadStatus s) {
    if (severityRank(s) > severityRank(worst)) worst = s;
  };
  if (m.supports.empty()) {
    rep.warnings.push_back("no supports defined - reactions cannot be estimated");
    consider(LoadStatus::Unknown);
  }
  if (m.supports.size() == 1) {
    rep.warnings.push_back("single support: reaction assumes the load balances "
                           "on that point; check centre of gravity vs support");
    if (std::abs(rep.centerOfGravityM - m.supports[0].positionM) > 0.05 &&
        m.totalKg > 0)
      rep.warnings.push_back("centre of gravity is " +
          fmt("%.2f", std::abs(rep.centerOfGravityM - m.supports[0].positionM)) +
          " m from the single support - unbalanced in this model");
  }
  if (m.supports.size() > 2)
    rep.warnings.push_back("more than 2 supports is statically indeterminate; "
                           "reactions are a tributary-area estimate only");
  for (size_t i = 0; i < m.supports.size(); ++i) {
    SupportReaction sr;
    sr.name = m.supports[i].name;
    sr.positionM = m.supports[i].positionM;
    sr.reactionKg = r[i];
    sr.totalAtPointKg = r[i] + m.supports[i].selfMassKg * df;
    sr.ratedKg = m.supports[i].ratedKg;
    sr.uplift = r[i] < -1e-9;
    if (sr.ratedKg > 0) sr.utilization01 = sr.totalAtPointKg / sr.ratedKg;
    sr.status = sr.uplift ? LoadStatus::OverRatings
                          : statusFor(sr.utilization01, nearLimit01);
    if (sr.uplift)
      rep.warnings.push_back("support '" + sr.name + "' reaction is negative (" +
          fmt("%.1f", sr.reactionKg) + " kg): overhang uplift in this model");
    if (sr.ratedKg <= 0)
      rep.warnings.push_back("support '" + sr.name +
                             "' has no entered rating - utilization unknown");
    consider(sr.status);
    rep.reactions.push_back(sr);
  }
  // Shear / moment peaks: dense sampling plus exact candidate abscissae.
  if (!m.supports.empty() && rep.lengthM > 0) {
    std::vector<double> cand;
    for (int i = 0; i <= 400; ++i) cand.push_back(rep.lengthM * i / 400);
    for (auto& s : m.supports) cand.push_back(s.positionM);
    for (auto& [x, w] : m.points) { (void)w; cand.push_back(x); }
    for (auto& d : m.udls) { cand.push_back(d.fromM); cand.push_back(d.toM); }
    for (double x : cand) {
      if (x < 0 || x > rep.lengthM) continue;
      double mom = momentModel(m, r, x);
      if (std::abs(mom) > std::abs(rep.maxMomentKgM)) {
        rep.maxMomentKgM = mom; rep.maxMomentAtM = x;
      }
      for (double dx : {-1e-6, 1e-6}) {
        double xx = modules::clampd(x + dx, 0, rep.lengthM);
        double v = shearModel(m, r, xx);
        if (std::abs(v) > std::abs(rep.maxShearKg)) {
          rep.maxShearKg = v; rep.maxShearAtM = xx;
        }
      }
    }
  }
  if (span.ratedUdlKgPerM > 0) {
    rep.udlUtilization01 = rep.equivalentUdlKgPerM / span.ratedUdlKgPerM;
    consider(statusFor(rep.udlUtilization01, nearLimit01));
    rep.warnings.push_back("UDL check compares total/length with the entered UDL "
                           "rating - point-load placement still matters");
  } else {
    rep.warnings.push_back("no entered UDL rating - span utilization unknown");
    consider(LoadStatus::Unknown);
  }
  if (!span.pointLoads.empty()) {
    if (span.ratedPointKg > 0) {
      rep.pointUtilization01 = rep.worstPointLoadKg / span.ratedPointKg;
      consider(statusFor(rep.pointUtilization01, nearLimit01));
    } else {
      rep.warnings.push_back("no entered point-load rating - point utilization unknown");
      consider(LoadStatus::Unknown);
    }
  }
  if (span.ratedMomentKgM > 0) {
    rep.momentUtilization01 = std::abs(rep.maxMomentKgM) / span.ratedMomentKgM;
    consider(statusFor(rep.momentUtilization01, nearLimit01));
  }
  if (df != 1.0)
    rep.warnings.push_back("design factor " + fmt("%.2f", df) +
                           " applied to all loads before comparison");
  rep.status = worst;
  return rep;
}

double shearAtKg(const RigSpan& span, double xM, double designFactor) {
  LoadModel m = buildModel(span, designFactor);
  return shearModel(m, reactions(m), xM);
}
double momentAtKgM(const RigSpan& span, double xM, double designFactor) {
  LoadModel m = buildModel(span, designFactor);
  return momentModel(m, reactions(m), xM);
}
std::vector<DiagramSample> loadDiagram(const RigSpan& span, int samples, double designFactor) {
  std::vector<DiagramSample> out;
  if (samples < 2) samples = 2;
  LoadModel m = buildModel(span, designFactor);
  auto r = reactions(m);
  for (int i = 0; i < samples; ++i) {
    double x = m.lengthM * i / (samples - 1);
    out.push_back({x, shearModel(m, r, x), momentModel(m, r, x)});
  }
  return out;
}

BridleResult analyzeBridle(double loadKg, double apartM, double apexFromAM,
                           double apexDropM, double aYM, double bYM) {
  BridleResult res;
  if (loadKg < 0 || apartM <= 0 || apexDropM <= 0) {
    res.warnings.push_back("invalid bridle geometry (load/apart/drop)");
    return res;
  }
  double apexY = std::min(aYM, bYM) - apexDropM;
  res.apexHeightM = apexY;
  // Unit vectors apex -> picks.
  double ax = 0 - apexFromAM, ay = aYM - apexY;
  double bx = apartM - apexFromAM, by = bYM - apexY;
  double la = std::hypot(ax, ay), lb = std::hypot(bx, by);
  if (la < 1e-9 || lb < 1e-9) { res.warnings.push_back("apex coincides with a pick"); return res; }
  double uax = ax / la, uay = ay / la, ubx = bx / lb, uby = by / lb;
  res.angleADeg = modules::rad2deg(std::acos(modules::clampd(uay, -1, 1)));
  res.angleBDeg = modules::rad2deg(std::acos(modules::clampd(uby, -1, 1)));
  double det = uax * uby - ubx * uay;
  if (std::abs(det) < 1e-9) {
    res.warnings.push_back("bridle legs are collinear - tensions unbounded in this model");
    return res;
  }
  // Solve Ta*ua + Tb*ub = (0, load).
  res.legAKg = (0 * uby - loadKg * ubx) / det;
  res.legBKg = (uax * loadKg - 0 * uay) / det;
  res.valid = res.legAKg >= 0 && res.legBKg >= 0;
  if (!res.valid)
    res.warnings.push_back("apex is outside the pick span: one leg would need to "
                           "push - geometry not riggable as modelled");
  double worstAngle = std::max(res.angleADeg, res.angleBDeg);
  if (worstAngle > 60)
    res.warnings.push_back("leg angle " + fmt("%.0f", worstAngle) +
        " deg from vertical: tension amplification is severe - "
        "check sling/steel ratings with a qualified rigger");
  else if (worstAngle > 45)
    res.warnings.push_back("leg angle " + fmt("%.0f", worstAngle) +
                           " deg from vertical: tension well above load share");
  if (std::max(res.legAKg, res.legBKg) > loadKg && loadKg > 0)
    res.warnings.push_back("a leg tension exceeds the total load (shallow bridle)");
  return res;
}
BridleResult analyzeSymmetricBridle(double loadKg, double legLengthM, double apartM) {
  if (legLengthM <= 0 || apartM < 0 || apartM / 2 >= legLengthM) {
    BridleResult res;
    res.warnings.push_back("legs too short to span the picks");
    return res;
  }
  double drop = std::sqrt(legLengthM * legLengthM - (apartM / 2) * (apartM / 2));
  return analyzeBridle(loadKg, apartM, apartM / 2, drop);
}

std::vector<RigPointLoad> pointLoadsFromPlacements(
    const RigSpan& span, const PlacementBook& book,
    std::vector<std::uint64_t>* unknownMassIds) {
  std::vector<RigPointLoad> out;
  if (span.hangPositionId == 0) return out;
  Vec3 dir = (span.end - span.start).normalized();
  std::uint64_t nextId = 1;
  for (auto* f : book.onHang(span.hangPositionId)) {
    RigPointLoad p;
    p.id = nextId++;
    p.label = f->label;
    p.fixtureId = f->id;
    p.positionM = (f->position - span.start).dot(dir);
    p.massKg = f->massKg;
    if (f->massKg == 0 && unknownMassIds) unknownMassIds->push_back(f->id);
    out.push_back(p);
  }
  return out;
}

// -------------------------------------------------------------------- book
bool RigBook::addSpan(RigSpan s) {
  if (!s.valid()) return false;
  if (s.id == 0) s.id = nextId_;
  if (span(s.id)) return false;
  nextId_ = std::max(nextId_, s.id + 1);
  spans_.push_back(std::move(s));
  return true;
}
bool RigBook::removeSpan(std::uint64_t id) {
  auto it = std::find_if(spans_.begin(), spans_.end(),
                         [&](const RigSpan& s) { return s.id == id; });
  if (it == spans_.end()) return false;
  spans_.erase(it);
  return true;
}
RigSpan* RigBook::span(std::uint64_t id) {
  for (auto& s : spans_) if (s.id == id) return &s;
  return nullptr;
}
const RigSpan* RigBook::span(std::uint64_t id) const {
  for (auto& s : spans_) if (s.id == id) return &s;
  return nullptr;
}
std::vector<SpanLoadReport> RigBook::analyzeAll(double designFactor, double nearLimit01) const {
  std::vector<SpanLoadReport> out;
  for (auto& s : spans_) out.push_back(analyzeSpan(s, designFactor, nearLimit01));
  return out;
}
double RigBook::totalSuspendedKg(double designFactor) const {
  double total = 0;
  for (auto& rep : analyzeAll(designFactor)) total += rep.totalSuspendedKg;
  return total;
}
LoadStatus RigBook::worstStatus(double designFactor, double nearLimit01) const {
  LoadStatus worst = LoadStatus::WithinRatings;
  bool any = false;
  for (auto& rep : analyzeAll(designFactor, nearLimit01)) {
    any = true;
    if (severityRank(rep.status) > severityRank(worst)) worst = rep.status;
  }
  return any ? worst : LoadStatus::Unknown;
}
std::string RigBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage4.rigging\",\"version\":1,\"disclaimer\":" +
                  str(kRiggingDisclaimer) + ",\"spans\":[";
  bool firstSpan = true;
  for (auto& sp : spans_) {
    if (!firstSpan) s += ",";
    firstSpan = false;
    s += "{\"id\":" + std::to_string(sp.id) + ",\"name\":" + str(sp.name) +
         ",\"hangPositionId\":" + std::to_string(sp.hangPositionId) +
         ",\"start\":[" + num(sp.start.x) + "," + num(sp.start.y) + "," + num(sp.start.z) + "]" +
         ",\"end\":[" + num(sp.end.x) + "," + num(sp.end.y) + "," + num(sp.end.z) + "]" +
         ",\"lengthM\":" + num(sp.lengthM) +
         ",\"selfMassPerMKg\":" + num(sp.selfMassPerMKg) +
         ",\"ratedUdlKgPerM\":" + num(sp.ratedUdlKgPerM) +
         ",\"ratedPointKg\":" + num(sp.ratedPointKg) +
         ",\"ratedMomentKgM\":" + num(sp.ratedMomentKgM) + ",\"supports\":[";
    bool first = true;
    for (auto& sup : sp.supports) {
      if (!first) s += ",";
    first = false;
      s += "{\"name\":" + str(sup.name) + ",\"positionM\":" + num(sup.positionM) +
           ",\"ratedKg\":" + num(sup.ratedKg) + ",\"selfMassKg\":" + num(sup.selfMassKg) + "}";
    }
    s += "],\"pointLoads\":[";
    first = true;
    for (auto& p : sp.pointLoads) {
      if (!first) s += ",";
    first = false;
      s += "{\"id\":" + std::to_string(p.id) + ",\"label\":" + str(p.label) +
           ",\"fixtureId\":" + std::to_string(p.fixtureId) +
           ",\"positionM\":" + num(p.positionM) + ",\"massKg\":" + num(p.massKg) +
           ",\"dynamicFactor\":" + num(p.dynamicFactor) + "}";
    }
    s += "],\"distributedLoads\":[";
    first = true;
    for (auto& d : sp.distributedLoads) {
      if (!first) s += ",";
    first = false;
      s += "{\"label\":" + str(d.label) + ",\"fromM\":" + num(d.fromM) +
           ",\"toM\":" + num(d.toM) + ",\"kgPerM\":" + num(d.kgPerM) + "}";
    }
    s += "]}";
  }
  return s + "]}";
}
bool RigBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root || root->type != detail::Json::Type::Obj) {
    if (error && error->empty()) *error = "not a JSON object";
    return false;
  }
  if (root->getStr("schema") != "lumen.stage4.rigging") {
    if (error) *error = "unexpected schema";
    return false;
  }
  RigBook tmp;
  auto vec = [](const detail::Json* j) {
    if (!j || j->type != detail::Json::Type::Arr || j->arr.size() < 3) return Vec3{};
    return Vec3{j->arr[0].num, j->arr[1].num, j->arr[2].num};
  };
  if (const auto* spans = root->find("spans");
      spans && spans->type == detail::Json::Type::Arr) {
    for (auto& sj : spans->arr) {
      RigSpan sp;
      sp.id = std::uint64_t(sj.getNum("id"));
      sp.name = sj.getStr("name");
      sp.hangPositionId = std::uint64_t(sj.getNum("hangPositionId"));
      sp.start = vec(sj.find("start"));
      sp.end = vec(sj.find("end"));
      sp.lengthM = sj.getNum("lengthM");
      sp.selfMassPerMKg = sj.getNum("selfMassPerMKg");
      sp.ratedUdlKgPerM = sj.getNum("ratedUdlKgPerM");
      sp.ratedPointKg = sj.getNum("ratedPointKg");
      sp.ratedMomentKgM = sj.getNum("ratedMomentKgM");
      if (const auto* arr = sj.find("supports");
          arr && arr->type == detail::Json::Type::Arr)
        for (auto& j : arr->arr)
          sp.supports.push_back({j.getStr("name"), j.getNum("positionM"),
                                 j.getNum("ratedKg"), j.getNum("selfMassKg")});
      if (const auto* arr = sj.find("pointLoads");
          arr && arr->type == detail::Json::Type::Arr)
        for (auto& j : arr->arr) {
          RigPointLoad p;
          p.id = std::uint64_t(j.getNum("id"));
          p.label = j.getStr("label");
          p.fixtureId = std::uint64_t(j.getNum("fixtureId"));
          p.positionM = j.getNum("positionM");
          p.massKg = j.getNum("massKg");
          p.dynamicFactor = j.getNum("dynamicFactor", 1.0);
          sp.pointLoads.push_back(p);
        }
      if (const auto* arr = sj.find("distributedLoads");
          arr && arr->type == detail::Json::Type::Arr)
        for (auto& j : arr->arr)
          sp.distributedLoads.push_back({j.getStr("label"), j.getNum("fromM"),
                                         j.getNum("toM"), j.getNum("kgPerM")});
      if (!tmp.addSpan(sp)) { if (error) *error = "invalid span: " + sp.name; return false; }
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string RigBook::reportCsv(double designFactor, double nearLimit01) const {
  std::string s = "# " + std::string(kRiggingDisclaimer) + "\n";
  s += "span,length_m,total_suspended_kg,equiv_udl_kg_per_m,center_of_gravity_m,"
       "max_moment_kgm,max_moment_at_m,worst_point_kg,status,support,"
       "support_position_m,reaction_kg,total_at_point_kg,rated_kg,utilization\n";
  for (auto& rep : analyzeAll(designFactor, nearLimit01)) {
    std::string base = csvField(rep.name) + "," + fmt("%.2f", rep.lengthM) + "," +
        fmt("%.1f", rep.totalSuspendedKg) + "," + fmt("%.2f", rep.equivalentUdlKgPerM) +
        "," + fmt("%.2f", rep.centerOfGravityM) + "," + fmt("%.1f", rep.maxMomentKgM) +
        "," + fmt("%.2f", rep.maxMomentAtM) + "," + fmt("%.1f", rep.worstPointLoadKg) +
        "," + toString(rep.status);
    if (rep.reactions.empty()) { s += base + ",,,,,\n"; continue; }
    for (auto& sr : rep.reactions)
      s += base + "," + csvField(sr.name) + "," + fmt("%.2f", sr.positionM) + "," +
           fmt("%.1f", sr.reactionKg) + "," + fmt("%.1f", sr.totalAtPointKg) + "," +
           fmt("%.1f", sr.ratedKg) + "," +
           (sr.utilization01 < 0 ? std::string("unknown") : fmt("%.3f", sr.utilization01)) +
           "\n";
  }
  return s;
}

} // namespace lumen::stage4
