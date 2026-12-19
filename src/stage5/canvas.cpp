// LUMEN stage5 canvas — see canvas.hpp. Planning/visualization only.
#include "lumen/stage5/canvas.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

namespace lumen::stage5 {
namespace {
using detail::jsonNum;
using detail::jsonStr;
bool finite3(double a, double b, double c) {
  return std::isfinite(a) && std::isfinite(b) && std::isfinite(c);
}
double distToSegmentXZ(Vec3 p, Vec3 a, Vec3 b, double* alongM) {
  double dx = b.x - a.x, dz = b.z - a.z;
  double len2 = dx * dx + dz * dz;
  double t = len2 > 1e-12
      ? std::clamp(((p.x - a.x) * dx + (p.z - a.z) * dz) / len2, 0.0, 1.0) : 0;
  if (alongM) *alongM = t * std::sqrt(len2);
  double ex = a.x + dx * t - p.x, ez = a.z + dz * t - p.z;
  return std::sqrt(ex * ex + ez * ez);
}
std::string vecJson(Vec3 v) {
  return "{\"x\":" + jsonNum(v.x) + ",\"y\":" + jsonNum(v.y) +
         ",\"z\":" + jsonNum(v.z) + "}";
}
} // namespace

StageCanvas::StageCanvas() {
  auto t = findVenueTemplate("proscenium");
  venue_ = *buildVenue(*t);
  rebuildDefaultTruss();
}

void StageCanvas::rebuildDefaultTruss() {
  TrussLayoutParams p;
  p.kind = TrussLayoutKind::Box;
  p.widthM = std::max(2.0, venue_.params.stageWidthM - 2.0);
  p.depthM = std::max(2.0, venue_.params.stageDepthM - 2.0);
  p.trimHeightM = std::min(venue_.params.gridHeightM,
                           venue_.params.ceilingHeightM - 0.5);
  p.center = {0, 0, -venue_.params.stageDepthM / 2.0};
  truss_ = *buildTrussLayout(p, "Main box");
}

bool StageCanvas::setVenue(const std::string& kind, double stageW,
                           double stageD, double roomW, double roomD,
                           double ceiling, double fohDist) {
  auto k = venueKindFromString(kind);
  if (!k) { error_ = "unknown venue kind: " + kind; return false; }
  if (!finite3(stageW, stageD, roomW) || !finite3(roomD, ceiling, fohDist)) {
    error_ = "non-finite venue size"; return false;
  }
  VenueParams p;
  for (const auto& t : venueCatalog())
    if (t.kind == *k) p = t.defaults;
  if (stageW > 0) p.stageWidthM = stageW;
  if (stageD > 0) p.stageDepthM = stageD;
  if (roomW > 0) p.roomWidthM = roomW;
  if (roomD > 0) p.roomDepthM = roomD;
  if (ceiling > 0) { p.ceilingHeightM = ceiling;
                     p.gridHeightM = std::min(p.gridHeightM, ceiling - 0.5); }
  if (fohDist > 0) p.fohDistanceM = fohDist;
  auto v = buildVenue(*k, p);
  if (!v) { error_ = "venue build failed"; return false; }
  venue_ = *v;
  for (auto& [id, pl] : placements_) { (void)id; clampPlacement(pl); }
  error_.clear();
  return true;
}

bool StageCanvas::setTruss(const std::string& kind, double widthM,
                           double depthM, double trimM) {
  auto k = trussLayoutKindFromString(kind);
  if (!k) { error_ = "unknown truss kind: " + kind; return false; }
  if (!finite3(widthM, depthM, trimM)) {
    error_ = "non-finite truss size"; return false;
  }
  TrussLayoutParams p = truss_.params;
  p.kind = *k;
  if (widthM > 0) p.widthM = widthM;
  if (depthM > 0) p.depthM = depthM;
  if (trimM > 0) p.trimHeightM = trimM;
  p.center = {0, 0, -venue_.params.stageDepthM / 2.0};
  auto t = buildTrussLayout(p, truss_.name.empty() ? "Main" : truss_.name);
  if (!t) { error_ = "truss build failed"; return false; }
  truss_ = *t;
  for (auto& [id, pl] : placements_) {
    (void)id;
    if (!pl.hangRun.empty() && !truss_.run(pl.hangRun)) {
      pl.hangRun.clear();
      pl.position.y = floorHeightAt(pl.position.x, pl.position.z);
    } else if (!pl.hangRun.empty()) {
      pl.position.y = truss_.params.trimHeightM;
    }
  }
  error_.clear();
  return true;
}

double StageCanvas::floorHeightAt(double x, double z) const {
  for (const auto& zn : venue_.zones)
    if (zn.kind == ZoneKind::Stage && x >= zn.bounds.min.x &&
        x <= zn.bounds.max.x && z >= zn.bounds.min.z &&
        z <= zn.bounds.max.z)
      return zn.bounds.max.y;
  return 0;
}

void StageCanvas::clampPlacement(Placement& p) const {
  const Aabb& b = venue_.bounds;
  if (b.valid) {
    p.position.x = std::clamp(p.position.x, b.min.x, b.max.x);
    p.position.z = std::clamp(p.position.z, b.min.z, b.max.z);
  }
  if (p.hangRun.empty())
    p.position.y = floorHeightAt(p.position.x, p.position.z);
}

Vec3 StageCanvas::autoPlace(int index, int total) const {
  if (const TrussRun5* front = truss_.run("Front")) {
    auto pts = hangPointsAlong(*front, std::max(1, total), 0.5);
    if (index < int(pts.size())) return pts[size_t(index)];
  }
  double sw = venue_.params.stageWidthM;
  double x = total > 1 ? -sw / 2 + sw * index / (total - 1) : 0;
  return {x, venue_.params.stageHeightM, -venue_.params.stageDepthM / 2};
}

SyncReport StageCanvas::syncPatch(const std::vector<CanvasFixture>& fixtures) {
  SyncReport r;
  std::set<int> incoming;
  for (const auto& f : fixtures) if (f.id > 0) incoming.insert(f.id);
  for (auto it = placements_.begin(); it != placements_.end();) {
    if (!incoming.count(it->first)) {
      fixtures_.erase(it->first);
      it = placements_.erase(it);
      ++r.removed;
    } else ++it;
  }
  int idx = 0;
  for (const auto& f : fixtures) {
    if (f.id <= 0) continue;
    auto it = placements_.find(f.id);
    if (it == placements_.end()) {
      Placement p;
      p.fixtureId = f.id;
      p.position = autoPlace(idx, int(incoming.size()));
      if (truss_.run("Front")) p.hangRun = "Front";
      p.placed = true;
      clampPlacement(p);
      if (!p.hangRun.empty()) p.position.y = truss_.params.trimHeightM;
      placements_[f.id] = p;
      ++r.added;
    } else ++r.kept;
    fixtures_[f.id] = f;  // patch meta always refreshed
    ++idx;
  }
  r.total = int(placements_.size());
  return r;
}

double StageCanvas::snapValue(double v) const {
  if (!snap_ || gridM_ <= 0 || !std::isfinite(v)) return v;
  return std::round(v / gridM_) * gridM_;
}
double StageCanvas::snapYaw(double deg) const {
  if (!std::isfinite(deg)) return 0;
  double d = snap_ && angleStep_ > 0
      ? std::round(deg / angleStep_) * angleStep_ : deg;
  while (d > 180) d -= 360;
  while (d <= -180) d += 360;
  return d;
}
void StageCanvas::setGrid(double gridM, bool enabled, double angleStepDeg) {
  if (std::isfinite(gridM) && gridM > 0) gridM_ = std::clamp(gridM, 0.01, 5.0);
  snap_ = enabled;
  if (std::isfinite(angleStepDeg) && angleStepDeg > 0)
    angleStep_ = std::clamp(angleStepDeg, 1.0, 90.0);
}

bool StageCanvas::moveFixture(int fixtureId, double xM, double zM) {
  auto it = placements_.find(fixtureId);
  if (it == placements_.end()) { error_ = "fixture not on canvas"; return false; }
  if (!std::isfinite(xM) || !std::isfinite(zM)) {
    error_ = "non-finite move"; return false;
  }
  Placement& p = it->second;
  p.position.x = snapValue(xM);
  p.position.z = snapValue(zM);
  // Hang-attach: nearest flown run within 0.6 m in plan view wins.
  p.hangRun.clear();
  double best = 0.6;
  for (const auto& run : truss_.runs) {
    if (!run.flown) continue;
    double d = distToSegmentXZ(p.position, run.start, run.end, nullptr);
    if (d < best) { best = d; p.hangRun = run.name; }
  }
  clampPlacement(p);
  if (!p.hangRun.empty()) p.position.y = truss_.params.trimHeightM;
  p.placed = true;
  error_.clear();
  return true;
}

bool StageCanvas::rotateFixture(int fixtureId, double yawDeg) {
  auto it = placements_.find(fixtureId);
  if (it == placements_.end() || !std::isfinite(yawDeg)) {
    error_ = "rotate: unknown fixture or non-finite yaw"; return false;
  }
  it->second.yawDeg = snapYaw(yawDeg);
  error_.clear();
  return true;
}

bool StageCanvas::hangFixture(int fixtureId, const std::string& runName,
                              double distAlongM) {
  auto it = placements_.find(fixtureId);
  const TrussRun5* run = truss_.run(runName);
  if (it == placements_.end() || !run || !run->flown ||
      !std::isfinite(distAlongM)) {
    error_ = "hang: unknown fixture/run"; return false;
  }
  it->second.position = run->pointAt(snapValue(distAlongM));
  it->second.hangRun = run->name;
  it->second.placed = true;
  error_.clear();
  return true;
}

int StageCanvas::distributeOnRun(const std::string& runName) {
  const TrussRun5* run = truss_.run(runName);
  if (!run || !run->flown || placements_.empty()) return 0;
  auto pts = hangPointsAlong(*run, int(placements_.size()), 0.5);
  int i = 0;
  for (auto& [id, p] : placements_) {
    (void)id;
    p.position = pts[size_t(i++)];
    p.hangRun = run->name;
    p.placed = true;
  }
  return i;
}

std::vector<double> StageCanvas::gridLinesX() const {
  std::vector<double> out;
  if (!venue_.bounds.valid || gridM_ <= 0) return out;
  double step = std::max(gridM_, venue_.bounds.size().x / 200.0);
  for (double x = std::ceil(venue_.bounds.min.x / step) * step;
       x <= venue_.bounds.max.x + 1e-9 && out.size() < 400; x += step)
    out.push_back(x);
  return out;
}
std::vector<double> StageCanvas::gridLinesZ() const {
  std::vector<double> out;
  if (!venue_.bounds.valid || gridM_ <= 0) return out;
  double step = std::max(gridM_, venue_.bounds.size().z / 200.0);
  for (double z = std::ceil(venue_.bounds.min.z / step) * step;
       z <= venue_.bounds.max.z + 1e-9 && out.size() < 400; z += step)
    out.push_back(z);
  return out;
}

const Placement* StageCanvas::placement(int fixtureId) const {
  auto it = placements_.find(fixtureId);
  return it == placements_.end() ? nullptr : &it->second;
}

const GraphNode* StageGraph::node(const std::string& id) const {
  for (const auto& n : nodes) if (n.id == id) return &n;
  return nullptr;
}
std::string StageGraph::toJson() const {
  std::string s = "{\"nodes\":[";
  bool first = true;
  for (const auto& n : nodes) {
    if (!first) s += ",";
    first = false;
    s += "{\"id\":" + jsonStr(n.id) + ",\"kind\":" + jsonStr(n.kind) +
         ",\"label\":" + jsonStr(n.label) + ",\"position\":" +
         vecJson(n.position) + "}";
  }
  s += "],\"edges\":[";
  first = true;
  for (const auto& e : edges) {
    if (!first) s += ",";
    first = false;
    s += "{\"from\":" + jsonStr(e.from) + ",\"to\":" + jsonStr(e.to) +
         ",\"kind\":" + jsonStr(e.kind) + "}";
  }
  return s + "]}";
}

StageGraph StageCanvas::stageGraph() const {
  StageGraph g;
  g.nodes.push_back({"venue", "venue", venue_.name, venue_.bounds.center()});
  for (const auto& z : venue_.zones) {
    std::string id = "zone:" + z.name;
    g.nodes.push_back({id, "zone", z.name, z.bounds.center()});
    g.edges.push_back({"venue", id, "contains"});
  }
  g.nodes.push_back({"foh", "foh", "FOH", venue_.fohPosition});
  g.edges.push_back({"foh", "venue", "aimsAtStage"});
  for (const auto& run : truss_.runs) {
    std::string id = "truss:" + run.name;
    g.nodes.push_back({id, "trussRun", run.name,
                       (run.start + run.end) * 0.5});
    g.edges.push_back({"venue", id, "contains"});
  }
  for (const auto& [fid, p] : placements_) {
    std::string id = "fixture:" + std::to_string(fid);
    auto fit = fixtures_.find(fid);
    g.nodes.push_back({id, "fixture",
                       fit != fixtures_.end() ? fit->second.name : id,
                       p.position});
    if (!p.hangRun.empty())
      g.edges.push_back({id, "truss:" + p.hangRun, "hangsOn"});
    else if (const VenueZone* z = venue_.zoneAt(p.position))
      g.edges.push_back({id, "zone:" + z->name, "inZone"});
    if (fit != fixtures_.end())
      g.edges.push_back({id, "universe:" +
                         std::to_string(fit->second.universe), "patched"});
  }
  std::set<int> universes;
  for (const auto& [fid, f] : fixtures_) { (void)fid; universes.insert(f.universe); }
  for (int u : universes)
    g.nodes.push_back({"universe:" + std::to_string(u), "universe",
                       "Universe " + std::to_string(u), {}});
  return g;
}

std::vector<std::string> StageCanvas::diagnostics() const {
  std::vector<std::string> out;
  for (const auto& d : validateTrussLayout(truss_, &venue_.bounds,
                                           venue_.params.ceilingHeightM))
    out.push_back(d.code + ": " + d.message);
  for (const auto& [fid, p] : placements_) {
    if (!p.placed)
      out.push_back("unplaced fixture " + std::to_string(fid));
    else if (!venue_.containsXZ(p.position))
      out.push_back("fixture " + std::to_string(fid) + " outside venue");
  }
  return out;
}

std::string StageCanvas::toJson() const {
  const VenueParams& vp = venue_.params;
  const TrussLayoutParams& tp = truss_.params;
  std::string s = "{\"version\":1,\"kind\":\"lumen-stage\"";
  s += ",\"venue\":{\"kind\":" + jsonStr(toString(venue_.kind)) +
       ",\"name\":" + jsonStr(venue_.name) +
       ",\"stageWidthM\":" + jsonNum(vp.stageWidthM) +
       ",\"stageDepthM\":" + jsonNum(vp.stageDepthM) +
       ",\"stageHeightM\":" + jsonNum(vp.stageHeightM) +
       ",\"roomWidthM\":" + jsonNum(vp.roomWidthM) +
       ",\"roomDepthM\":" + jsonNum(vp.roomDepthM) +
       ",\"ceilingHeightM\":" + jsonNum(vp.ceilingHeightM) +
       ",\"fohDistanceM\":" + jsonNum(vp.fohDistanceM) + "}";
  s += ",\"truss\":{\"kind\":" + jsonStr(toString(truss_.kind)) +
       ",\"name\":" + jsonStr(truss_.name) +
       ",\"widthM\":" + jsonNum(tp.widthM) +
       ",\"depthM\":" + jsonNum(tp.depthM) +
       ",\"trimHeightM\":" + jsonNum(tp.trimHeightM) + "}";
  s += ",\"grid\":{\"gridM\":" + jsonNum(gridM_) +
       ",\"snap\":" + (snap_ ? "true" : "false") +
       ",\"angleStepDeg\":" + jsonNum(angleStep_) + "}";
  s += ",\"fixtures\":[";
  bool first = true;
  for (const auto& [fid, f] : fixtures_) {
    if (!first) s += ",";
    first = false;
    const Placement& p = placements_.at(fid);
    s += "{\"id\":" + std::to_string(f.id) + ",\"name\":" + jsonStr(f.name) +
         ",\"profile\":" + jsonStr(f.profileId) +
         ",\"mode\":" + jsonStr(f.modeName) +
         ",\"universe\":" + std::to_string(f.universe) +
         ",\"address\":" + std::to_string(f.address) +
         ",\"footprint\":" + std::to_string(f.footprint) +
         ",\"position\":" + vecJson(p.position) +
         ",\"yawDeg\":" + jsonNum(p.yawDeg) +
         ",\"hangRun\":" + jsonStr(p.hangRun) +
         ",\"placed\":" + (p.placed ? "true" : "false") + "}";
  }
  return s + "]}";
}

bool StageCanvas::fromJson(const std::string& text, std::string* error) {
  auto fail = [&](const std::string& e) {
    error_ = e; if (error) *error = e; return false;
  };
  auto root = detail::parseJson(text, error);
  if (!root || root->type != detail::Json::Type::Obj)
    return fail("stage project: not a JSON object");
  if (root->getStr("kind") != "lumen-stage")
    return fail("stage project: wrong kind");
  StageCanvas tmp;  // build aside; commit only on full success
  if (const auto* v = root->find("venue")) {
    if (!tmp.setVenue(v->getStr("kind", "proscenium"),
                      v->getNum("stageWidthM"), v->getNum("stageDepthM"),
                      v->getNum("roomWidthM"), v->getNum("roomDepthM"),
                      v->getNum("ceilingHeightM"), v->getNum("fohDistanceM")))
      return fail(tmp.error_);
    if (v->getNum("stageHeightM") > 0)
      tmp.venue_.params.stageHeightM = v->getNum("stageHeightM");
  }
  if (const auto* t = root->find("truss"))
    if (!tmp.setTruss(t->getStr("kind", "box"), t->getNum("widthM"),
                      t->getNum("depthM"), t->getNum("trimHeightM")))
      return fail(tmp.error_);
  if (const auto* g = root->find("grid"))
    tmp.setGrid(g->getNum("gridM", 0.25), g->getBool("snap", true),
                g->getNum("angleStepDeg", 15));
  if (const auto* fx = root->find("fixtures")) {
    if (fx->type != detail::Json::Type::Arr) return fail("fixtures not array");
    std::vector<CanvasFixture> list;
    for (const auto& e : fx->arr) {
      CanvasFixture f;
      f.id = int(e.getNum("id"));
      f.name = e.getStr("name"); f.profileId = e.getStr("profile");
      f.modeName = e.getStr("mode");
      f.universe = int(e.getNum("universe", 1));
      f.address = int(e.getNum("address", 1));
      f.footprint = int(e.getNum("footprint"));
      if (f.id > 0) list.push_back(f);
    }
    tmp.syncPatch(list);
    for (const auto& e : fx->arr) {
      int id = int(e.getNum("id"));
      auto it = tmp.placements_.find(id);
      if (it == tmp.placements_.end()) continue;
      if (const auto* pos = e.find("position")) {
        it->second.position = {pos->getNum("x"), pos->getNum("y"),
                               pos->getNum("z")};
        if (!finite3(it->second.position.x, it->second.position.y,
                     it->second.position.z))
          return fail("non-finite fixture position");
      }
      it->second.yawDeg = tmp.snapYaw(e.getNum("yawDeg"));
      it->second.hangRun = e.getStr("hangRun");
      if (!it->second.hangRun.empty() && !tmp.truss_.run(it->second.hangRun))
        it->second.hangRun.clear();
      it->second.placed = e.getBool("placed", true);
    }
  }
  *this = std::move(tmp);
  error_.clear();
  return true;
}

bool StageCanvas::saveToFile(const std::string& path,
                             std::string* error) const {
  std::string tmp = path + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    if (!out) { if (error) *error = "cannot open " + tmp; return false; }
    out << toJson() << "\n";
    if (!out) { if (error) *error = "write failed " + tmp; return false; }
  }
  if (std::rename(tmp.c_str(), path.c_str()) != 0) {
    if (error) *error = "rename failed -> " + path;
    return false;
  }
  return true;
}

bool StageCanvas::loadFromFile(const std::string& path, std::string* error) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);  // stat BEFORE reading (F1)
  if (ec) { if (error) *error = "cannot open " + path; return false; }
  if (size > kMaxCanvasFileBytes) {
    if (error) *error =
        "file too large: " + path + " is " + std::to_string(size) +
                " bytes, cap is " + std::to_string(kMaxCanvasFileBytes) +
                " bytes (kMaxCanvasFileBytes)";
    return false;
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) { if (error) *error = "cannot open " + path; return false; }
  std::string text(static_cast<std::size_t>(size), '\0');
  if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
  if (static_cast<std::uintmax_t>(in.gcount()) != size || in.peek() != EOF) {
    if (error) *error = "cannot read " + path;  // truncated or grew after stat
    return false;
  }
  return fromJson(text, error);
}

std::string StageCanvas::stateJson() const {
  const Aabb& b = venue_.bounds;
  std::string s = "{\"available\":true";
  s += ",\"venue\":{\"kind\":" + jsonStr(toString(venue_.kind)) +
       ",\"name\":" + jsonStr(venue_.name) +
       ",\"capacityEstimate\":" + std::to_string(venue_.capacityEstimate) +
       ",\"fohThrowM\":" + jsonNum(venue_.fohThrowM) +
       ",\"stageWidthM\":" + jsonNum(venue_.params.stageWidthM) +
       ",\"stageDepthM\":" + jsonNum(venue_.params.stageDepthM) +
       ",\"roomWidthM\":" + jsonNum(venue_.params.roomWidthM) +
       ",\"roomDepthM\":" + jsonNum(venue_.params.roomDepthM) +
       ",\"ceilingHeightM\":" + jsonNum(venue_.params.ceilingHeightM) +
       ",\"fohDistanceM\":" + jsonNum(venue_.params.fohDistanceM) +
       ",\"foh\":" + vecJson(venue_.fohPosition) +
       ",\"stageCenter\":" + vecJson(venue_.stageCenter) +
       ",\"bounds\":{\"min\":" + vecJson(b.min) + ",\"max\":" +
       vecJson(b.max) + "},\"zones\":[";
  bool first = true;
  for (const auto& z : venue_.zones) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(z.name) + ",\"kind\":" +
         jsonStr(toString(z.kind)) + ",\"min\":" + vecJson(z.bounds.min) +
         ",\"max\":" + vecJson(z.bounds.max) +
         ",\"areaM2\":" + jsonNum(z.areaM2) + "}";
  }
  s += "]},\"truss\":{\"kind\":" + jsonStr(toString(truss_.kind)) +
       ",\"name\":" + jsonStr(truss_.name) +
       ",\"trimHeightM\":" + jsonNum(truss_.params.trimHeightM) +
       ",\"widthM\":" + jsonNum(truss_.params.widthM) +
       ",\"depthM\":" + jsonNum(truss_.params.depthM) +
       ",\"totalMassKg\":" + jsonNum(truss_.totalMassKg) +
       ",\"motorCount\":" + std::to_string(truss_.motorCount) +
       ",\"pieceCount\":" + std::to_string(truss_.pieceCount) +
       ",\"runs\":[";
  first = true;
  for (const auto& r : truss_.runs) {
    if (!first) s += ",";
    first = false;
    s += "{\"name\":" + jsonStr(r.name) + ",\"flown\":" +
         (r.flown ? "true" : "false") + ",\"start\":" + vecJson(r.start) +
         ",\"end\":" + vecJson(r.end) +
         ",\"lengthM\":" + jsonNum(r.lengthM) + "}";
  }
  s += "]},\"grid\":{\"gridM\":" + jsonNum(gridM_) + ",\"snap\":" +
       (snap_ ? "true" : "false") + ",\"angleStepDeg\":" +
       jsonNum(angleStep_) + ",\"linesX\":[";
  first = true;
  for (double x : gridLinesX()) {
    if (!first) s += ",";
    first = false; s += jsonNum(x);
  }
  s += "],\"linesZ\":[";
  first = true;
  for (double z : gridLinesZ()) {
    if (!first) s += ",";
    first = false; s += jsonNum(z);
  }
  s += "]},\"fixtures\":[";
  first = true;
  for (const auto& [fid, f] : fixtures_) {
    if (!first) s += ",";
    first = false;
    const Placement& p = placements_.at(fid);
    s += "{\"id\":" + std::to_string(f.id) + ",\"name\":" + jsonStr(f.name) +
         ",\"profile\":" + jsonStr(f.profileId) +
         ",\"universe\":" + std::to_string(f.universe) +
         ",\"address\":" + std::to_string(f.address) +
         ",\"x\":" + jsonNum(p.position.x) +
         ",\"y\":" + jsonNum(p.position.y) +
         ",\"z\":" + jsonNum(p.position.z) +
         ",\"yawDeg\":" + jsonNum(p.yawDeg) +
         ",\"hangRun\":" + jsonStr(p.hangRun) +
         ",\"placed\":" + (p.placed ? "true" : "false") + "}";
  }
  StageGraph g = stageGraph();
  s += "],\"graph\":{\"nodeCount\":" + std::to_string(g.nodes.size()) +
       ",\"edgeCount\":" + std::to_string(g.edges.size()) + "}";
  s += ",\"diagnostics\":[";
  first = true;
  for (const auto& d : diagnostics()) {
    if (!first) s += ",";
    first = false; s += jsonStr(d);
  }
  s += "],\"disclaimer\":" + jsonStr(venue_.disclaimer) + "}";
  return s;
}

} // namespace lumen::stage5
