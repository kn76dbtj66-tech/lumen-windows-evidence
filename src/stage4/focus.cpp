// LUMEN stage4 — focus points. See focus.hpp.
#include "lumen/stage4/focus.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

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
double circleOverlapArea(double r1, double r2, double d) {
  if (d >= r1 + r2) return 0;
  double rMin = std::min(r1, r2);
  if (d <= std::abs(r1 - r2)) return modules::kPi * rMin * rMin;
  double a1 = r1 * r1 * std::acos(modules::clampd((d * d + r1 * r1 - r2 * r2) / (2 * d * r1), -1, 1));
  double a2 = r2 * r2 * std::acos(modules::clampd((d * d + r2 * r2 - r1 * r1) / (2 * d * r2), -1, 1));
  double a3 = 0.5 * std::sqrt(std::max(0.0, (-d + r1 + r2) * (d + r1 - r2) *
                                            (d - r1 + r2) * (d + r1 + r2)));
  return a1 + a2 - a3;
}
} // namespace

const char* toString(FocusKind k) {
  switch (k) {
    case FocusKind::Actor: return "actor";
    case FocusKind::Musician: return "musician";
    case FocusKind::Dancer: return "dancer";
    case FocusKind::Speaker: return "speaker";
    case FocusKind::Scenic: return "scenic";
    case FocusKind::Aerial: return "aerial";
    case FocusKind::Audience: return "audience";
    case FocusKind::Custom: return "custom";
  }
  return "custom";
}
std::optional<FocusKind> focusKindFromString(const std::string& s) {
  std::string v = modules::toLower(s);
  if (v == "actor" || v == "attore") return FocusKind::Actor;
  if (v == "musician" || v == "musicista") return FocusKind::Musician;
  if (v == "dancer" || v == "ballerino" || v == "danza") return FocusKind::Dancer;
  if (v == "speaker" || v == "relatore" || v == "oratore") return FocusKind::Speaker;
  if (v == "scenic" || v == "scenografia") return FocusKind::Scenic;
  if (v == "aerial" || v == "aereo") return FocusKind::Aerial;
  if (v == "audience" || v == "pubblico" || v == "sala") return FocusKind::Audience;
  if (v == "custom" || v == "altro") return FocusKind::Custom;
  return std::nullopt;
}
bool FocusPoint::valid() const {
  return !name.empty() && finite3(position) && std::isfinite(targetHeightM) &&
         targetHeightM >= 0 && std::isfinite(radiusM) && radiusM > 0;
}

FocusSolution solveFocus(const PlacedFixture& fixture, const FocusPoint& focus,
                         const HeadLimits& limits) {
  FocusSolution sol;
  sol.fixtureId = fixture.id;
  sol.focusId = focus.id;
  Vec3 lens = fixture.lensPosition();
  Vec3 aim = focus.aimPoint();
  Vec3 d = aim - lens;
  sol.throwM = d.length();
  sol.horizontalM = std::hypot(d.x, d.z);
  if (sol.throwM < 1e-6) {
    sol.warnings.push_back("fixture lens coincides with the focus aim point");
    return sol;
  }
  sol.valid = true;
  sol.panDeg = aimYawDeg(lens, aim);
  sol.panRelativeDeg = wrapDeg180(sol.panDeg - fixture.yawDeg);
  sol.tiltDeg = aimTiltDeg(lens, aim);
  // Pan reachability allows equivalent angles (pan range may exceed +-180).
  sol.panReachable = false;
  for (double k : {-360.0, 0.0, 360.0}) {
    double p = sol.panRelativeDeg + k;
    if (p >= limits.panMinDeg && p <= limits.panMaxDeg) sol.panReachable = true;
  }
  sol.tiltReachable = sol.tiltDeg >= limits.tiltMinDeg && sol.tiltDeg <= limits.tiltMaxDeg;
  if (!sol.panReachable)
    sol.warnings.push_back("pan " + fmt("%.0f", sol.panRelativeDeg) +
                           " deg outside head limits");
  if (!sol.tiltReachable)
    sol.warnings.push_back("tilt " + fmt("%.0f", sol.tiltDeg) +
                           " deg outside head limits");
  if (limits.beamAngleDeg > 0 && limits.beamAngleDeg < 180) {
    sol.beamDiameterM = 2 * sol.throwM *
                        std::tan(modules::deg2rad(limits.beamAngleDeg) / 2);
    double sinTilt = std::abs(std::sin(modules::deg2rad(sol.tiltDeg)));
    sol.poolMinorM = sol.beamDiameterM;
    // Floor-pool elongation at shallow angles (cone/floor intersection approx).
    sol.poolDiameterM = sinTilt > 0.05 ? sol.beamDiameterM / sinTilt
                                       : sol.beamDiameterM / 0.05;
    sol.coversRadius = sol.poolMinorM / 2 >= focus.radiusM;
    if (!sol.coversRadius)
      sol.warnings.push_back("beam pool " + fmt("%.2f", sol.poolMinorM) +
          " m does not cover focus radius " + fmt("%.2f", focus.radiusM) + " m");
  } else {
    sol.warnings.push_back("beam angle unknown - pool size not computed");
  }
  sol.incidenceDeg = 90 - std::abs(sol.tiltDeg); // vs floor normal
  sol.relativeIlluminance = 100.0 / (sol.throwM * sol.throwM); // 1.0 at 10 m
  if (sol.throwM < 1.0)
    sol.warnings.push_back("very short throw (<1 m) - check placement");
  return sol;
}

// -------------------------------------------------------------------- book
bool FocusBook::addPoint(FocusPoint p) {
  if (!p.valid() || pointByName(p.name)) return false;
  if (p.id == 0) p.id = nextId_;
  if (point(p.id)) return false;
  nextId_ = std::max(nextId_, p.id + 1);
  points_.push_back(std::move(p));
  return true;
}
bool FocusBook::removePoint(std::uint64_t id) {
  auto it = std::find_if(points_.begin(), points_.end(),
                         [&](const FocusPoint& p) { return p.id == id; });
  if (it == points_.end()) return false;
  points_.erase(it);
  assignments_.erase(std::remove_if(assignments_.begin(), assignments_.end(),
      [&](const FocusAssignment& a) { return a.focusId == id; }), assignments_.end());
  return true;
}
FocusPoint* FocusBook::point(std::uint64_t id) {
  for (auto& p : points_) if (p.id == id) return &p;
  return nullptr;
}
const FocusPoint* FocusBook::point(std::uint64_t id) const {
  for (auto& p : points_) if (p.id == id) return &p;
  return nullptr;
}
const FocusPoint* FocusBook::pointByName(const std::string& name) const {
  std::string n = modules::toLower(name);
  for (auto& p : points_) if (modules::toLower(p.name) == n) return &p;
  return nullptr;
}
std::vector<const FocusPoint*> FocusBook::search(const std::string& text) const {
  std::vector<const FocusPoint*> out;
  for (auto& p : points_)
    if (text.empty() || modules::containsCi(p.name, text) ||
        modules::containsCi(p.notes, text) ||
        modules::containsCi(toString(p.kind), text))
      out.push_back(&p);
  return out;
}
std::vector<std::uint64_t> FocusBook::addStageMarks(double stageWidthM, double stageDepthM,
                                                    double downstageZM, int cols, int rows) {
  std::vector<std::uint64_t> ids;
  if (stageWidthM <= 0 || stageDepthM <= 0) return ids;
  cols = std::clamp(cols, 1, 9);
  rows = std::clamp(rows, 1, 9);
  // Stage left (actor's left facing audience) is +X in plot coordinates.
  const char* colNames[3] = {"SR", "C", "SL"}; // x from -w/2 to +w/2
  const char* rowNames[3] = {"US", "CS", "DS"}; // z upstage -> downstage
  for (int r = 0; r < rows; ++r) {
    double tz = rows == 1 ? 0.5 : double(r) / (rows - 1);
    double z = downstageZM - stageDepthM + stageDepthM * tz;
    for (int c = 0; c < cols; ++c) {
      double tx = cols == 1 ? 0.5 : double(c) / (cols - 1);
      double x = -stageWidthM / 2 + stageWidthM * tx;
      FocusPoint p;
      if (cols == 3 && rows == 3) {
        // e.g. USL, CSC(=CS), DSR; centre column drops the extra C.
        p.name = std::string(rowNames[r]) +
                 (c == 1 ? (r == 1 ? "" : "C") : std::string(colNames[c]).substr(1));
        if (r == 1 && c != 1) p.name = std::string("CS") + colNames[c][1];
      } else {
        p.name = "M" + std::to_string(r + 1) + "-" + std::to_string(c + 1);
      }
      p.position = {x, 0, z};
      if (addPoint(p)) ids.push_back(points_.back().id);
    }
  }
  return ids;
}
bool FocusBook::assign(FocusAssignment a) {
  if (!point(a.focusId) || a.fixtureId == 0) return false;
  for (auto& e : assignments_)
    if (e.fixtureId == a.fixtureId && e.focusId == a.focusId) { e = a; return true; }
  assignments_.push_back(a);
  return true;
}
bool FocusBook::unassign(std::uint64_t fixtureId, std::uint64_t focusId) {
  auto it = std::find_if(assignments_.begin(), assignments_.end(),
      [&](const FocusAssignment& a) {
        return a.fixtureId == fixtureId && a.focusId == focusId;
      });
  if (it == assignments_.end()) return false;
  assignments_.erase(it);
  return true;
}
int FocusBook::unassignFixture(std::uint64_t fixtureId) {
  size_t before = assignments_.size();
  assignments_.erase(std::remove_if(assignments_.begin(), assignments_.end(),
      [&](const FocusAssignment& a) { return a.fixtureId == fixtureId; }),
      assignments_.end());
  return int(before - assignments_.size());
}
std::vector<const FocusAssignment*> FocusBook::forFocus(std::uint64_t focusId) const {
  std::vector<const FocusAssignment*> out;
  for (auto& a : assignments_) if (a.focusId == focusId) out.push_back(&a);
  return out;
}
std::vector<const FocusAssignment*> FocusBook::forFixture(std::uint64_t fixtureId) const {
  std::vector<const FocusAssignment*> out;
  for (auto& a : assignments_) if (a.fixtureId == fixtureId) out.push_back(&a);
  return out;
}
std::vector<FocusSolution> FocusBook::solveAll(const PlacementBook& book) const {
  std::vector<FocusSolution> out;
  for (auto& a : assignments_) {
    const PlacedFixture* f = book.fixture(a.fixtureId);
    const FocusPoint* p = point(a.focusId);
    if (!f || !p) {
      FocusSolution sol;
      sol.fixtureId = a.fixtureId; sol.focusId = a.focusId;
      sol.warnings.push_back(!f ? "assigned fixture no longer exists"
                                : "assigned focus point no longer exists");
      out.push_back(sol);
      continue;
    }
    out.push_back(solveFocus(*f, *p, a.limits));
  }
  return out;
}
FocusCoverage FocusBook::coverage(std::uint64_t focusId, const PlacementBook& book) const {
  FocusCoverage cov;
  cov.focusId = focusId;
  const FocusPoint* p = point(focusId);
  if (!p) { cov.warnings.push_back("focus point does not exist"); return cov; }
  for (auto* a : forFocus(focusId)) {
    ++cov.assigned;
    const PlacedFixture* f = book.fixture(a->fixtureId);
    if (!f) { cov.warnings.push_back("an assigned fixture no longer exists"); continue; }
    FocusSolution sol = solveFocus(*f, *p, a->limits);
    if (sol.valid && sol.panReachable && sol.tiltReachable) {
      ++cov.reachable;
      cov.bestPoolDiameterM = std::max(cov.bestPoolDiameterM, sol.poolMinorM);
      cov.totalRelativeIlluminance += sol.relativeIlluminance;
      if (sol.coversRadius) cov.covered = true;
    }
  }
  if (cov.assigned == 0) cov.warnings.push_back("no fixture assigned to this focus");
  else if (!cov.covered)
    cov.warnings.push_back("no reachable assigned fixture covers the focus radius");
  return cov;
}
std::vector<PoolOverlap> FocusBook::poolOverlaps(const PlacementBook& book) const {
  // Best (largest) pool radius per focus from reachable assignments.
  std::vector<std::pair<const FocusPoint*, double>> pools;
  for (auto& p : points_) {
    double bestR = 0;
    for (auto* a : forFocus(p.id)) {
      const PlacedFixture* f = book.fixture(a->fixtureId);
      if (!f) continue;
      FocusSolution sol = solveFocus(*f, p, a->limits);
      if (sol.valid && sol.panReachable && sol.tiltReachable)
        bestR = std::max(bestR, sol.poolMinorM / 2);
    }
    if (bestR > 0) pools.push_back({&p, bestR});
  }
  std::vector<PoolOverlap> out;
  for (size_t i = 0; i < pools.size(); ++i)
    for (size_t j = i + 1; j < pools.size(); ++j) {
      double dx = pools[i].first->position.x - pools[j].first->position.x;
      double dz = pools[i].first->position.z - pools[j].first->position.z;
      double d = std::hypot(dx, dz);
      double area = circleOverlapArea(pools[i].second, pools[j].second, d);
      if (area <= 0) continue;
      double smaller = modules::kPi *
          std::pow(std::min(pools[i].second, pools[j].second), 2);
      out.push_back({pools[i].first->id, pools[j].first->id, d,
                     smaller > 0 ? area / smaller : 0});
    }
  return out;
}
std::vector<FocusBook::Suggestion> FocusBook::suggestAssignments(
    const PlacementBook& book, const HeadLimits& limits) const {
  std::vector<Suggestion> out;
  std::set<std::uint64_t> usedFixtures;
  for (auto& a : assignments_) usedFixtures.insert(a.fixtureId);
  for (auto& p : points_) {
    if (coverage(p.id, book).covered) continue;
    const PlacedFixture* best = nullptr;
    double bestThrow = 1e18;
    for (auto& f : book.fixtures()) {
      if (usedFixtures.count(f.id) || !f.visible) continue;
      FocusSolution sol = solveFocus(f, p, limits);
      if (!sol.valid || !sol.panReachable || !sol.tiltReachable) continue;
      if (sol.throwM < bestThrow) { bestThrow = sol.throwM; best = &f; }
    }
    if (best) {
      out.push_back({p.id, best->id, bestThrow});
      usedFixtures.insert(best->id);
    }
  }
  return out;
}
int FocusBook::applyPoses(PlacementBook& book) const {
  int n = 0;
  for (auto& a : assignments_) {
    PlacedFixture* f = book.fixture(a.fixtureId);
    const FocusPoint* p = point(a.focusId);
    if (!f || !p || f->locked) continue;
    FocusSolution sol = solveFocus(*f, *p, a.limits);
    if (!sol.valid) continue;
    f->panDeg = sol.panRelativeDeg;
    f->tiltDeg = sol.tiltDeg;
    ++n;
  }
  return n;
}

// -------------------------------------------------------------- persistence
std::string FocusBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage4.focus\",\"version\":1,\"points\":[";
  bool first = true;
  for (auto& p : points_) {
    if (!first) s += ",";
    first = false;
    s += "{\"id\":" + std::to_string(p.id) + ",\"name\":" + str(p.name) +
         ",\"kind\":" + str(toString(p.kind)) +
         ",\"position\":[" + num(p.position.x) + "," + num(p.position.y) + "," +
         num(p.position.z) + "]" +
         ",\"targetHeightM\":" + num(p.targetHeightM) +
         ",\"radiusM\":" + num(p.radiusM) +
         ",\"color\":[" + num(p.color.r) + "," + num(p.color.g) + "," + num(p.color.b) + "]" +
         ",\"visible\":" + (p.visible ? "true" : "false") +
         ",\"locked\":" + (p.locked ? "true" : "false") +
         ",\"notes\":" + str(p.notes) + "}";
  }
  s += "],\"assignments\":[";
  first = true;
  for (auto& a : assignments_) {
    if (!first) s += ",";
    first = false;
    s += "{\"fixtureId\":" + std::to_string(a.fixtureId) +
         ",\"focusId\":" + std::to_string(a.focusId) +
         ",\"panMinDeg\":" + num(a.limits.panMinDeg) +
         ",\"panMaxDeg\":" + num(a.limits.panMaxDeg) +
         ",\"tiltMinDeg\":" + num(a.limits.tiltMinDeg) +
         ",\"tiltMaxDeg\":" + num(a.limits.tiltMaxDeg) +
         ",\"beamAngleDeg\":" + num(a.limits.beamAngleDeg) +
         ",\"gelOrColor\":" + str(a.gelOrColor) +
         ",\"notes\":" + str(a.notes) + "}";
  }
  return s + "]}";
}
bool FocusBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root || root->type != detail::Json::Type::Obj) {
    if (error && error->empty()) *error = "not a JSON object";
    return false;
  }
  if (root->getStr("schema") != "lumen.stage4.focus") {
    if (error) *error = "unexpected schema";
    return false;
  }
  FocusBook tmp;
  auto vec = [](const detail::Json* j, Vec3 dflt) {
    if (!j || j->type != detail::Json::Type::Arr || j->arr.size() < 3) return dflt;
    return Vec3{j->arr[0].num, j->arr[1].num, j->arr[2].num};
  };
  if (const auto* pts = root->find("points");
      pts && pts->type == detail::Json::Type::Arr) {
    for (auto& pj : pts->arr) {
      FocusPoint p;
      p.id = std::uint64_t(pj.getNum("id"));
      p.name = pj.getStr("name");
      p.kind = focusKindFromString(pj.getStr("kind", "actor")).value_or(FocusKind::Custom);
      p.position = vec(pj.find("position"), {});
      p.targetHeightM = pj.getNum("targetHeightM", 1.6);
      p.radiusM = pj.getNum("radiusM", 0.75);
      Vec3 c = vec(pj.find("color"), {1, 0.85, 0.3});
      p.color = {c.x, c.y, c.z};
      p.visible = pj.getBool("visible", true);
      p.locked = pj.getBool("locked", false);
      p.notes = pj.getStr("notes");
      if (!tmp.addPoint(p)) { if (error) *error = "invalid focus point: " + p.name; return false; }
    }
  }
  if (const auto* arr = root->find("assignments");
      arr && arr->type == detail::Json::Type::Arr) {
    for (auto& aj : arr->arr) {
      FocusAssignment a;
      a.fixtureId = std::uint64_t(aj.getNum("fixtureId"));
      a.focusId = std::uint64_t(aj.getNum("focusId"));
      a.limits.panMinDeg = aj.getNum("panMinDeg", -270);
      a.limits.panMaxDeg = aj.getNum("panMaxDeg", 270);
      a.limits.tiltMinDeg = aj.getNum("tiltMinDeg", -135);
      a.limits.tiltMaxDeg = aj.getNum("tiltMaxDeg", 135);
      a.limits.beamAngleDeg = aj.getNum("beamAngleDeg", 20);
      a.gelOrColor = aj.getStr("gelOrColor");
      a.notes = aj.getStr("notes");
      if (!tmp.assign(a)) { if (error) *error = "assignment to unknown focus"; return false; }
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string FocusBook::chartCsv(const PlacementBook& book) const {
  std::string s = "fixture_label,unit,channel,focus,pan_deg,tilt_deg,throw_m,"
                  "pool_diameter_m,reachable,gel_or_color,notes\n";
  std::vector<const FocusAssignment*> rows;
  for (auto& a : assignments_) rows.push_back(&a);
  std::sort(rows.begin(), rows.end(), [&](const FocusAssignment* a, const FocusAssignment* b) {
    const PlacedFixture* fa = book.fixture(a->fixtureId);
    const PlacedFixture* fb = book.fixture(b->fixtureId);
    int ua = fa ? fa->unitNumber : 0, ub = fb ? fb->unitNumber : 0;
    return ua < ub;
  });
  for (auto* a : rows) {
    const PlacedFixture* f = book.fixture(a->fixtureId);
    const FocusPoint* p = point(a->focusId);
    if (!f || !p) continue;
    FocusSolution sol = solveFocus(*f, *p, a->limits);
    s += csvField(f->label) + "," + std::to_string(f->unitNumber) + "," +
         std::to_string(f->channel) + "," + csvField(p->name) + "," +
         fmt("%.1f", sol.panRelativeDeg) + "," + fmt("%.1f", sol.tiltDeg) + "," +
         fmt("%.2f", sol.throwM) + "," + fmt("%.2f", sol.poolMinorM) + "," +
         (sol.panReachable && sol.tiltReachable ? "yes" : "no") + "," +
         csvField(a->gelOrColor) + "," + csvField(a->notes) + "\n";
  }
  return s;
}

} // namespace lumen::stage4
