// LUMEN stagecapture implementation. See header for scope/honesty rules.
#include "lumen/stagecapture/stagecapture.hpp"
#include "lumen/core/json.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>

namespace lumen::stagecapture {
namespace {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
using modules::kPi;
using modules::rad2deg;
bool finite(double v) { return std::isfinite(v); }
bool finite(Vec3 v) { return finite(v.x) && finite(v.y) && finite(v.z); }
Vec3 cross(Vec3 a, Vec3 b) { return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x}; }
std::string lower(std::string s) { return modules::toLower(std::move(s)); }
bool hasImageExt(const std::string& f) {
  std::string s = lower(f);
  for (const char* e : {".jpg",".jpeg",".png",".heic",".heif",".webp",".tif",".tiff",".bmp"})
    if (s.size() >= std::string(e).size() &&
        s.compare(s.size()-std::string(e).size(), std::string::npos, e) == 0) return true;
  return false;
}
double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  size_t n = v.size();
  return n % 2 ? v[n/2] : 0.5*(v[n/2-1]+v[n/2]);
}
// Solve 3x3 A x = b (Gaussian elimination, partial pivot). false if singular.
bool solve3(double A[3][3], double b[3], Vec3& x) {
  double m[3][4];
  for (int i=0;i<3;i++){ for(int j=0;j<3;j++) m[i][j]=A[i][j]; m[i][3]=b[i]; }
  for (int c=0;c<3;c++){
    int piv=c; for(int r=c+1;r<3;r++) if(std::abs(m[r][c])>std::abs(m[piv][c])) piv=r;
    if (std::abs(m[piv][c]) < 1e-12) return false;
    if (piv!=c) for(int j=0;j<4;j++) std::swap(m[c][j],m[piv][j]);
    for(int r=0;r<3;r++){ if(r==c) continue; double f=m[r][c]/m[c][c];
      for(int j=c;j<4;j++) m[r][j]-=f*m[c][j]; }
  }
  x = {m[0][3]/m[0][0], m[1][3]/m[1][1], m[2][3]/m[2][2]};
  return finite(x);
}
Vec3 rotateY(Vec3 v, double deg) {
  double a=deg2rad(deg), c=std::cos(a), s=std::sin(a);
  return {v.x*c+v.z*s, v.y, -v.x*s+v.z*c};  // matches modules::rotateEulerXyz Y step
}
double snap(double v, double grid) { return grid>0 ? std::round(v/grid)*grid : v; }
}  // namespace

const char* toString(GeometrySource s) {
  return s == GeometrySource::CameraCapture ? "camera_capture" : "stage_designer";
}
bool captureAvailable(const CaptureConfig& c) { return c.enabled; }
bool cameraEvaluationAllowed(const CaptureConfig& c) {
  return c.enabled && c.cameraEvaluationEnabled;
}
const char* toString(EntityKind k) {
  switch (k) { case EntityKind::Fixture: return "fixture"; case EntityKind::Truss: return "truss";
    case EntityKind::Tower: return "tower"; case EntityKind::StageDeck: return "stage_deck";
    case EntityKind::Backdrop: return "backdrop"; case EntityKind::Wing: return "wing";
    case EntityKind::LedWall: return "led_wall"; default: return "generic"; }
}
std::optional<EntityKind> entityKindFromString(const std::string& s) {
  std::string v = lower(s);
  for (auto k : {EntityKind::Fixture,EntityKind::Truss,EntityKind::Tower,EntityKind::StageDeck,
                 EntityKind::Backdrop,EntityKind::Wing,EntityKind::LedWall,EntityKind::Generic})
    if (v == toString(k)) return k;
  if (v=="deck"||v=="pedana"||v=="riser") return EntityKind::StageDeck;
  if (v=="fondale") return EntityKind::Backdrop;
  if (v=="quinta") return EntityKind::Wing;
  return std::nullopt;
}
const char* toString(PointRole r) {
  switch (r) { case PointRole::Center: return "center"; case PointRole::EndA: return "end_a";
    case PointRole::EndB: return "end_b"; case PointRole::CornerFrontLeft: return "corner_fl";
    case PointRole::CornerFrontRight: return "corner_fr";
    case PointRole::CornerBackLeft: return "corner_bl";
    case PointRole::CornerBackRight: return "corner_br";
    case PointRole::Top: return "top"; case PointRole::Bottom: return "bottom";
    default: return "custom"; }
}
std::optional<PointRole> pointRoleFromString(const std::string& s) {
  std::string v = lower(s);
  for (auto r : {PointRole::Center,PointRole::EndA,PointRole::EndB,PointRole::CornerFrontLeft,
                 PointRole::CornerFrontRight,PointRole::CornerBackLeft,PointRole::CornerBackRight,
                 PointRole::Top,PointRole::Bottom,PointRole::Custom})
    if (v == toString(r)) return r;
  return std::nullopt;
}
std::string pointKey(PointRole r, const std::string& customKey) {
  return r == PointRole::Custom ? ("custom:" + customKey) : toString(r);
}
const char* toString(PointMethod m) {
  switch (m) { case PointMethod::Triangulated: return "triangulated";
    case PointMethod::GroundPlane: return "ground_plane";
    case PointMethod::Manual: return "manual"; default: return "unresolved"; }
}
std::vector<ReferencePreset> referencePresets() {
  return {
    {"Tape measure on deck (enter measured length)", 5.0, "read the tape, do not assume"},
    {"Truss section width (nominal 300 mm class)", 0.30, "nominal only: verify your truss"},
    {"Door leaf height (nominal)", 2.04, "nominal only: measure the actual door"},
    {"Stage deck module width (nominal 2 m class)", 2.0, "nominal only: verify module size"},
    {"Person height (enter known height)", 1.75, "only if that person's height is known"},
  };
}

// ------------------------------------------------------------------ session
CaptureResult CaptureSession::addShot(Shot s) {
  if (s.widthPx < 0 || s.heightPx < 0) return {false, "negative image size", 0};
  if (s.pose.known) {
    if (!finite(s.pose.position) || !finite(s.pose.target)) return {false, "non-finite pose", 0};
    if ((s.pose.target - s.pose.position).length() < 1e-6)
      return {false, "camera target equals position", 0};
    if (!(s.pose.fovVerticalDeg > 1 && s.pose.fovVerticalDeg < 179))
      return {false, "fov out of range (1..179 deg)", 0};
  }
  if (s.id != 0 && findShot(s.id)) return {false, "duplicate shot id", 0};
  if (s.id == 0) s.id = nextId_++; else nextId_ = std::max(nextId_, s.id + 1);
  if (s.name.empty()) s.name = "shot-" + std::to_string(s.id);
  shots_.push_back(std::move(s));
  return {true, "", shots_.back().id};
}
CaptureResult CaptureSession::addEntity(CaptureEntity e) {
  if (!finite(e.nominalSizeM) || e.nominalSizeM.x < 0 || e.nominalSizeM.y < 0 ||
      e.nominalSizeM.z < 0) return {false, "invalid nominal size", 0};
  if (e.id != 0 && findEntity(e.id)) return {false, "duplicate entity id", 0};
  if (e.id == 0) e.id = nextId_++; else nextId_ = std::max(nextId_, e.id + 1);
  if (e.name.empty()) e.name = std::string(toString(e.kind)) + "-" + std::to_string(e.id);
  entities_.push_back(std::move(e));
  return {true, "", entities_.back().id};
}
CaptureResult CaptureSession::addAnnotation(Annotation a) {
  if (!findShot(a.shotId)) return {false, "annotation references unknown shot", 0};
  if (!findEntity(a.entityId)) return {false, "annotation references unknown entity", 0};
  if (!finite(a.uv.x) || !finite(a.uv.y) || a.uv.x < 0 || a.uv.x > 1 || a.uv.y < 0 || a.uv.y > 1)
    return {false, "annotation uv outside 0..1", 0};
  if (a.role == PointRole::Custom && a.customKey.empty())
    return {false, "custom point role needs a customKey", 0};
  // One annotation per (shot, entity, point): re-annotating replaces in place.
  std::string key = pointKey(a.role, a.customKey);
  for (auto& old : annotations_)
    if (old.shotId == a.shotId && old.entityId == a.entityId &&
        pointKey(old.role, old.customKey) == key) {
      std::uint64_t id = old.id; old = a; old.id = id;
      old.annotatorConfidence = clamp01(old.annotatorConfidence);
      return {true, "", id};
    }
  if (a.id == 0) a.id = nextId_++; else nextId_ = std::max(nextId_, a.id + 1);
  a.annotatorConfidence = clamp01(a.annotatorConfidence);
  annotations_.push_back(a);
  return {true, "", a.id};
}
CaptureResult CaptureSession::addReference(MetricReference r) {
  if (!(r.knownLengthM > 0) || !finite(r.knownLengthM))
    return {false, "reference known length must be > 0", 0};
  if (r.kind == ReferenceKind::SegmentBetweenPoints &&
      (!findEntity(r.entityA) || !findEntity(r.entityB)))
    return {false, "reference references unknown entity", 0};
  if (r.kind == ReferenceKind::HeightAboveGround && !findEntity(r.entityA))
    return {false, "reference references unknown entity", 0};
  if (r.kind == ReferenceKind::SingleShotSegment && !findShot(r.shotId))
    return {false, "reference references unknown shot", 0};
  if (r.id == 0) r.id = nextId_++; else nextId_ = std::max(nextId_, r.id + 1);
  references_.push_back(std::move(r));
  return {true, "", references_.back().id};
}
bool CaptureSession::removeShot(std::uint64_t id) {
  auto it = std::remove_if(shots_.begin(), shots_.end(),
                           [&](const Shot& s){ return s.id == id; });
  if (it == shots_.end()) return false;
  shots_.erase(it, shots_.end());
  annotations_.erase(std::remove_if(annotations_.begin(), annotations_.end(),
      [&](const Annotation& a){ return a.shotId == id; }), annotations_.end());
  return true;
}
bool CaptureSession::removeEntity(std::uint64_t id) {
  auto it = std::remove_if(entities_.begin(), entities_.end(),
                           [&](const CaptureEntity& e){ return e.id == id; });
  if (it == entities_.end()) return false;
  entities_.erase(it, entities_.end());
  annotations_.erase(std::remove_if(annotations_.begin(), annotations_.end(),
      [&](const Annotation& a){ return a.entityId == id; }), annotations_.end());
  corrections_.erase(std::remove_if(corrections_.begin(), corrections_.end(),
      [&](const Correction& c){ return c.entityId == id; }), corrections_.end());
  return true;
}
bool CaptureSession::removeAnnotation(std::uint64_t id) {
  auto it = std::remove_if(annotations_.begin(), annotations_.end(),
                           [&](const Annotation& a){ return a.id == id; });
  if (it == annotations_.end()) return false;
  annotations_.erase(it, annotations_.end());
  return true;
}
const Shot* CaptureSession::findShot(std::uint64_t id) const {
  for (auto& s : shots_) if (s.id == id) return &s;
  return nullptr;
}
const CaptureEntity* CaptureSession::findEntity(std::uint64_t id) const {
  for (auto& e : entities_) if (e.id == id) return &e;
  return nullptr;
}
IngestReport CaptureSession::validate() const {
  IngestReport rep;
  std::map<std::uint64_t, std::set<std::uint64_t>> posedViews;  // entity -> shots
  std::map<std::uint64_t, int> annPerEntity, annPerShot;
  for (auto& s : shots_) {
    if (s.pose.known) rep.posedShots++; else {
      rep.unposedShots++;
      rep.warnings.push_back("shot '" + s.name + "' has no camera pose: annotations on it "
                             "cannot be triangulated");
    }
    if (s.widthPx == 0 || s.heightPx == 0)
      rep.warnings.push_back("shot '" + s.name + "' has unknown image size (16:9 assumed)");
    if (!s.fileRef.empty() && !hasImageExt(s.fileRef))
      rep.warnings.push_back("shot '" + s.name + "' file reference is not a known image type");
  }
  for (auto& a : annotations_) {
    annPerEntity[a.entityId]++; annPerShot[a.shotId]++;
    const Shot* s = findShot(a.shotId);
    if (s && s->pose.known) posedViews[a.entityId].insert(a.shotId);
  }
  for (auto& s : shots_)
    if (!annPerShot[s.id]) rep.warnings.push_back("shot '" + s.name + "' has no annotations");
  for (auto& e : entities_) {
    size_t v = posedViews[e.id].size();
    if (!annPerEntity[e.id]) { rep.entitiesUnannotated++;
      rep.warnings.push_back("entity '" + e.name + "' has no annotations"); }
    else if (v >= 2) rep.entitiesWithMultiView++;
    else { rep.entitiesSingleView++;
      rep.warnings.push_back("entity '" + e.name + "' seen from <2 posed shots: "
                             "ground-plane fallback or unresolved"); }
  }
  if (references_.empty())
    rep.warnings.push_back("no metric reference: camera poses are assumed to already be "
                           "in metres (scale unverified)");
  if (!config.enabled)
    rep.warnings.push_back("stage capture feature is disabled (opt-in required)");
  return rep;
}
void CaptureSession::pushCorrectionUndo() {
  undo_.push_back(corrections_); redo_.clear();
  if (undo_.size() > 100) undo_.erase(undo_.begin());
}
CaptureResult CaptureSession::applyCorrection(Correction c) {
  if (!findEntity(c.entityId)) return {false, "correction references unknown entity", 0};
  if (c.overridePosition && !finite(*c.overridePosition))
    return {false, "non-finite correction position", 0};
  if (c.overrideLengthM && !(*c.overrideLengthM > 0))
    return {false, "override length must be > 0", 0};
  for (auto& old : corrections_)
    if (old.entityId == c.entityId && old.pointKey.empty() && old.locked && !c.locked)
      return {false, "entity is locked by a manual correction", 0};
  pushCorrectionUndo();
  for (auto& old : corrections_)
    if (old.entityId == c.entityId && old.pointKey == c.pointKey) { old = c; return {true,"",c.entityId}; }
  corrections_.push_back(c);
  return {true, "", c.entityId};
}
bool CaptureSession::clearCorrection(std::uint64_t entityId, const std::string& key) {
  for (auto& c : corrections_)
    if (c.entityId == entityId && c.pointKey == key && c.locked) return false;
  pushCorrectionUndo();
  auto it = std::remove_if(corrections_.begin(), corrections_.end(),
      [&](const Correction& c){ return c.entityId == entityId && c.pointKey == key; });
  if (it == corrections_.end()) { undo_.pop_back(); return false; }
  corrections_.erase(it, corrections_.end());
  return true;
}
bool CaptureSession::undoCorrection() {
  if (undo_.empty()) return false;
  redo_.push_back(corrections_); corrections_ = undo_.back(); undo_.pop_back(); return true;
}
bool CaptureSession::redoCorrection() {
  if (redo_.empty()) return false;
  undo_.push_back(corrections_); corrections_ = redo_.back(); redo_.pop_back(); return true;
}

// ---------------------------------------------------------- camera geometry
std::optional<CameraBasis> cameraBasis(const CameraPose& pose) {
  if (!pose.known || !finite(pose.position) || !finite(pose.target)) return std::nullopt;
  Vec3 fwd = (pose.target - pose.position).normalized();
  if (fwd.length() < 0.5) return std::nullopt;
  Vec3 right = cross(fwd, {0,1,0});
  if (right.length() < 1e-6) right = cross(fwd, {1,0,0});  // looking straight up/down
  right = right.normalized();
  Vec3 up = cross(right, fwd).normalized();
  if (std::abs(pose.rollDeg) > 1e-12) {
    double a = deg2rad(pose.rollDeg), c = std::cos(a), s = std::sin(a);
    Vec3 r = right * c + up * s, u = up * c - right * s;
    right = r.normalized(); up = u.normalized();
  }
  return CameraBasis{right, up, fwd};
}
std::optional<Vec2> projectToShot(const Shot& shot, Vec3 world) {
  auto b = cameraBasis(shot.pose);
  if (!b || !finite(world)) return std::nullopt;
  Vec3 d = world - shot.pose.position;
  double zc = d.dot(b->forward);
  if (zc <= 1e-9) return std::nullopt;  // behind camera
  double tanV = std::tan(deg2rad(shot.pose.fovVerticalDeg) * 0.5);
  double tanH = tanV * shot.aspect();
  double ndcX = d.dot(b->right) / (zc * tanH);
  double ndcY = d.dot(b->up) / (zc * tanV);
  return Vec2{(ndcX + 1) * 0.5, (1 - ndcY) * 0.5};
}
std::optional<Ray> rayForAnnotation(const Shot& shot, Vec2 uv) {
  auto b = cameraBasis(shot.pose);
  if (!b || !finite(uv.x) || !finite(uv.y)) return std::nullopt;
  double tanV = std::tan(deg2rad(shot.pose.fovVerticalDeg) * 0.5);
  double tanH = tanV * shot.aspect();
  double ndcX = uv.x * 2 - 1, ndcY = 1 - uv.y * 2;
  Vec3 dir = (b->forward + b->right * (ndcX * tanH) + b->up * (ndcY * tanV)).normalized();
  if (dir.length() < 0.5) return std::nullopt;
  return Ray{shot.pose.position, dir};
}
Triangulation triangulate(const std::vector<Ray>& rays, const std::vector<double>& weights) {
  Triangulation t; t.viewCount = (int)rays.size();
  if (rays.size() < 2) { t.error = "triangulation needs >=2 views"; return t; }
  double A[3][3] = {}; double b[3] = {};
  double wsum = 0;
  for (size_t i = 0; i < rays.size(); i++) {
    Vec3 d = rays[i].direction.normalized();
    if (d.length() < 0.5 || !finite(rays[i].origin)) { t.error = "degenerate ray"; return t; }
    double w = (i < weights.size() && weights[i] > 0) ? weights[i] : 1.0;
    wsum += w;
    double dv[3] = {d.x, d.y, d.z}, ov[3] = {rays[i].origin.x, rays[i].origin.y, rays[i].origin.z};
    for (int r = 0; r < 3; r++) {
      double projO = 0; for (int c = 0; c < 3; c++) projO += dv[c] * ov[c];
      for (int c = 0; c < 3; c++)
        A[r][c] += w * ((r == c ? 1.0 : 0.0) - dv[r] * dv[c]);
      b[r] += w * (ov[r] - dv[r] * projO);
    }
  }
  Vec3 x;
  if (!solve3(A, b, x)) { t.error = "viewing rays are (near-)parallel"; return t; }
  // Reject solutions behind any camera (annotation/pose inconsistency).
  for (auto& r : rays)
    if ((x - r.origin).dot(r.direction.normalized()) <= 0) {
      t.error = "triangulated point lies behind a camera"; return t;
    }
  double ss = 0;
  for (size_t i = 0; i < rays.size(); i++) {
    Vec3 d = rays[i].direction.normalized();
    Vec3 rel = x - rays[i].origin;
    Vec3 perp = rel - d * rel.dot(d);
    double w = (i < weights.size() && weights[i] > 0) ? weights[i] : 1.0;
    ss += w * perp.dot(perp);
  }
  t.residualRmsM = std::sqrt(ss / std::max(wsum, 1e-12));
  for (size_t i = 0; i < rays.size(); i++)
    for (size_t j = i + 1; j < rays.size(); j++) {
      double c = clampd(rays[i].direction.normalized().dot(rays[j].direction.normalized()), -1, 1);
      t.maxRayAngleDeg = std::max(t.maxRayAngleDeg, rad2deg(std::acos(c)));
    }
  if (t.maxRayAngleDeg < 2.0) { t.error = "viewing rays too parallel (<2 deg separation)"; return t; }
  t.point = x; t.ok = true;
  // Heuristic confidence: ray separation (depth observability), residual
  // relative to distance, and view count. Documented, not a probability.
  double dist = 0; for (auto& r : rays) dist += (x - r.origin).length();
  dist /= rays.size();
  double angleScore = clamp01(t.maxRayAngleDeg / 45.0);
  double residScore = clamp01(1.0 - (t.residualRmsM / std::max(dist, 1e-6)) / 0.02);
  double viewScore = clamp01(0.55 + 0.15 * (double)rays.size());  // 2->0.85, 3+->1
  t.confidence = clamp01(0.45 * angleScore + 0.35 * residScore + 0.20 * viewScore);
  return t;
}
std::optional<Vec3> intersectGroundPlane(const Ray& ray, double groundYM) {
  Vec3 d = ray.direction.normalized();
  if (std::abs(d.y) < 1e-9) return std::nullopt;
  double t = (groundYM - ray.origin.y) / d.y;
  if (t <= 0) return std::nullopt;
  return ray.origin + d * t;
}

// ------------------------------------------------------------- scale estimation
ScaleEstimate estimateScale(const std::vector<ScaleObservation>& raw) {
  ScaleEstimate est;
  std::vector<ScaleObservation> obs;
  for (auto o : raw) {
    if (o.measuredUnits > 1e-9 && o.knownLengthM > 0) {
      o.impliedScale = o.knownLengthM / o.measuredUnits;
      obs.push_back(o);
    }
  }
  if (obs.empty()) { est.error = "no usable metric reference"; return est; }
  std::vector<double> ratios;
  for (auto& o : obs) ratios.push_back(o.impliedScale);
  double med = median(ratios);
  std::vector<double> devs;
  for (double r : ratios) devs.push_back(std::abs(r - med));
  double mad = median(devs);
  // Inlier band: robust MAD band, floored at 2% so identical references with
  // one gross outlier still reject the outlier.
  double band = std::max(3.0 * 1.4826 * mad, 0.02 * med);
  double wsum = 0, acc = 0;
  for (auto& o : obs) {
    o.inlier = std::abs(o.impliedScale - med) <= band;
    if (o.inlier) {
      double w = std::max(o.knownLengthM, 0.05);  // longer references weigh more
      acc += w * o.impliedScale; wsum += w;
    }
  }
  if (wsum <= 0) { est.error = "all metric references rejected as outliers"; return est; }
  est.metresPerUnit = acc / wsum;
  int inliers = 0;
  for (auto& o : obs) {
    o.residualPct = 100.0 * (o.impliedScale - est.metresPerUnit) / est.metresPerUnit;
    if (o.inlier) inliers++;
  }
  est.observations = obs;
  est.ok = true;
  double spread = 0;
  for (auto& o : obs) if (o.inlier) spread = std::max(spread, std::abs(o.residualPct));
  est.confidence = clamp01(0.45 + 0.15 * inliers - 0.02 * spread);  // heuristic
  if (inliers == 1) est.confidence = std::min(est.confidence, 0.6);
  return est;
}
std::optional<double> metresPerPixelAtReference(const Shot& shot, const MetricReference& ref) {
  if (ref.kind != ReferenceKind::SingleShotSegment || ref.knownLengthM <= 0 ||
      shot.widthPx <= 0 || shot.heightPx <= 0) return std::nullopt;
  double dx = (ref.uvB.x - ref.uvA.x) * shot.widthPx;
  double dy = (ref.uvB.y - ref.uvA.y) * shot.heightPx;
  double px = std::hypot(dx, dy);
  if (px < 1e-6) return std::nullopt;
  return ref.knownLengthM / px;
}
std::optional<double> estimateSegmentLengthM(const Shot& shot, const MetricReference& ref,
                                             Vec2 uvA, Vec2 uvB, double depthScale) {
  auto mpp = metresPerPixelAtReference(shot, ref);
  if (!mpp || depthScale <= 0) return std::nullopt;
  double px = std::hypot((uvB.x-uvA.x)*shot.widthPx, (uvB.y-uvA.y)*shot.heightPx);
  // depthScale = target depth / reference depth (perspective correction).
  return px * *mpp * depthScale;
}

// ------------------------------------------------------------- reconstruction
const EntityEstimate* Reconstruction::find(std::uint64_t entityId) const {
  for (auto& e : entities) if (e.entityId == entityId) return &e;
  return nullptr;
}
int Reconstruction::resolvedCount() const {
  int n = 0; for (auto& e : entities) if (e.resolved) n++; return n;
}

Reconstruction reconstruct(const CaptureSession& session, const ReconstructOptions& opt) {
  Reconstruction rec;
  if (!captureAvailable(session.config)) {
    rec.error = "stage capture is disabled: enable it explicitly (camera is optional)";
    return rec;
  }
  auto report = session.validate();
  rec.warnings = report.warnings;
  // 1) Raw point estimates (camera-pose units, pre-scale).
  struct Raw { PointEstimate p; };
  std::map<std::pair<std::uint64_t,std::string>, Raw> raw;
  std::map<std::pair<std::uint64_t,std::string>, std::vector<const Annotation*>> groups;
  for (auto& a : session.annotations())
    groups[{a.entityId, pointKey(a.role, a.customKey)}].push_back(&a);
  for (auto& [key, anns] : groups) {
    PointEstimate p; p.entityId = key.first; p.key = key.second; p.role = anns[0]->role;
    std::vector<Ray> rays; std::vector<double> weights;
    for (auto* a : anns) {
      const Shot* s = session.findShot(a->shotId);
      if (!s) continue;
      if (auto r = rayForAnnotation(*s, a->uv)) {
        rays.push_back(*r);
        weights.push_back(0.1 + a->annotatorConfidence);
      }
    }
    p.viewCount = (int)rays.size();
    if (rays.size() >= 2) {
      auto t = triangulate(rays, weights);
      if (t.ok) {
        p.resolved = true; p.position = t.point; p.method = PointMethod::Triangulated;
        p.residualRmsM = t.residualRmsM; p.confidence = t.confidence;
      } else p.note = t.error;
    }
    if (!p.resolved && rays.size() == 1 && session.config.allowGroundPlaneFallback) {
      if (auto g = intersectGroundPlane(rays[0], session.config.groundYM)) {
        p.resolved = true; p.position = *g; p.method = PointMethod::GroundPlane;
        p.confidence = 0.35;  // single view + ground assumption: weak by design
        p.note = "single view, assumed on ground plane";
      } else p.note = "single view ray does not reach ground plane";
    }
    if (!p.resolved && p.note.empty())
      p.note = rays.empty() ? "no posed shot annotates this point"
                            : "not enough views to triangulate";
    raw[key] = {p};
  }
  // 2) Metric scale from references (segment / height). Single-shot references
  //    calibrate size-at-depth only; they cannot rescale the whole scene.
  std::vector<ScaleObservation> obs;
  for (auto& r : session.references()) {
    ScaleObservation o; o.referenceId = r.id; o.label = r.label; o.knownLengthM = r.knownLengthM;
    if (r.kind == ReferenceKind::SegmentBetweenPoints) {
      auto ia = raw.find({r.entityA, pointKey(r.roleA, r.customA)});
      auto ib = raw.find({r.entityB, pointKey(r.roleB, r.customB)});
      if (ia != raw.end() && ib != raw.end() && ia->second.p.resolved && ib->second.p.resolved) {
        o.measuredUnits = (ia->second.p.position - ib->second.p.position).length();
        obs.push_back(o);
      } else rec.warnings.push_back("metric reference '" + r.label +
                                    "' endpoints unresolved: ignored for scale");
    } else if (r.kind == ReferenceKind::HeightAboveGround) {
      auto ia = raw.find({r.entityA, pointKey(r.roleA, r.customA)});
      if (ia != raw.end() && ia->second.p.resolved) {
        o.measuredUnits = ia->second.p.position.y - session.config.groundYM;
        if (o.measuredUnits > 1e-9) obs.push_back(o);
        else rec.warnings.push_back("metric reference '" + r.label +
                                    "' point is not above ground: ignored");
      } else rec.warnings.push_back("metric reference '" + r.label +
                                    "' point unresolved: ignored for scale");
    }
  }
  if (!obs.empty()) {
    rec.scale = estimateScale(obs);
    if (!rec.scale.ok) { rec.warnings.push_back("scale estimation failed: " + rec.scale.error +
                                                " (poses assumed metric)");
      rec.scale.metresPerUnit = 1; rec.scale.assumedMetric = true; rec.scale.ok = true; }
    for (auto& o : rec.scale.observations)
      if (!o.inlier) rec.warnings.push_back("metric reference '" + o.label +
          "' rejected as scale outlier (residual " + std::to_string(o.residualPct) + "%)");
  } else {
    rec.scale.ok = true; rec.scale.metresPerUnit = 1; rec.scale.assumedMetric = true;
    rec.scale.confidence = 0.3;
  }
  double s = rec.scale.metresPerUnit;
  auto scaled = [&](Vec3 v){ return opt.scaleAnchor + (v - opt.scaleAnchor) * s; };
  // 3) Point corrections (absolute/delta, post-scale metres).
  std::map<std::uint64_t, const Correction*> entityCorr;
  if (opt.applyCorrections)
    for (auto& c : session.corrections()) {
      if (c.pointKey.empty()) { entityCorr[c.entityId] = &c; continue; }
      auto it = raw.find({c.entityId, c.pointKey});
      if (it == raw.end()) {
        PointEstimate p; p.entityId = c.entityId; p.key = c.pointKey;
        raw[{c.entityId, c.pointKey}] = {p}; it = raw.find({c.entityId, c.pointKey});
      }
      PointEstimate& p = it->second.p;
      if (c.overridePosition) { p.position = *c.overridePosition; p.resolved = true; }
      else if (p.resolved) p.position = scaled(p.position) + c.deltaM;
      if (p.resolved) { p.method = PointMethod::Manual; p.manuallyCorrected = true;
                        p.confidence = std::max(p.confidence, 0.9); }
    }
  for (auto& [key, r] : raw)
    if (r.p.resolved && !r.p.manuallyCorrected) {
      r.p.position = scaled(r.p.position);
      r.p.residualRmsM *= s;
    }
  // 4) Aggregate entities.
  for (auto& e : session.entities()) {
    EntityEstimate est; est.entityId = e.id; est.name = e.name; est.kind = e.kind;
    est.fixtureRef = e.fixtureRef; est.sizeM = e.nominalSizeM;
    std::map<std::string, const PointEstimate*> pts;
    for (auto& [key, r] : raw) if (key.first == e.id) {
      est.points.push_back(r.p);
      if (r.p.resolved) pts[key.second] = &est.points.back();
    }
    auto get = [&](PointRole role) -> const PointEstimate* {
      auto it = pts.find(pointKey(role, "")); return it == pts.end() ? nullptr : it->second;
    };
    const PointEstimate* center = get(PointRole::Center);
    const PointEstimate* endA = get(PointRole::EndA);
    const PointEstimate* endB = get(PointRole::EndB);
    std::vector<Vec3> corners;
    for (auto role : {PointRole::CornerFrontLeft, PointRole::CornerFrontRight,
                      PointRole::CornerBackLeft, PointRole::CornerBackRight})
      if (auto* c = get(role)) corners.push_back(c->position);
    if (endA) est.endA = endA->position;
    if (endB) est.endB = endB->position;
    if (center) { est.resolved = true; est.center = center->position; }
    else if (endA && endB) { est.resolved = true;
      est.center = (endA->position + endB->position) * 0.5; }
    else if (corners.size() >= 3) { est.resolved = true; Vec3 c{};
      for (auto& v : corners) c = c + v;
      est.center = c * (1.0 / corners.size()); }
    else if (auto* top = get(PointRole::Top)) { est.resolved = true; est.center = top->position; }
    if (endA && endB) {
      Vec3 axis = endB->position - endA->position;
      est.lengthM = axis.length();
      est.yawDeg = rad2deg(std::atan2(-axis.z, axis.x));
      est.pitchDeg = est.lengthM > 1e-9 ? rad2deg(std::asin(clampd(axis.y/est.lengthM,-1,1))) : 0;
      if (e.kind == EntityKind::Truss || e.kind == EntityKind::Tower)
        est.sizeM = {est.lengthM, e.sectionM, e.sectionM};
    }
    if (corners.size() >= 3) {
      Aabb b; for (auto& v : corners) b.expand(v);
      double h = e.nominalSizeM.y;
      if (auto* top = get(PointRole::Top)) h = std::max(0.0, top->position.y - b.min.y);
      est.sizeM = {std::max(b.size().x, 0.01), std::max(h, 0.01), std::max(b.size().z, 0.01)};
      if (!center) est.center.y = b.min.y + est.sizeM.y * 0.5;
    }
    // Confidence: mean of resolved points, penalised when centre is inferred.
    double csum = 0; int cn = 0;
    for (auto& p : est.points) if (p.resolved) { csum += p.confidence; cn++; }
    est.confidence = cn ? csum / cn : 0;
    if (!center && est.resolved) est.confidence *= 0.9;
    if (rec.scale.assumedMetric) est.confidence *= 0.85;  // unverified scale
    // 5) Whole-entity manual correction.
    auto cit = entityCorr.find(e.id);
    if (cit != entityCorr.end()) {
      const Correction& c = *cit->second;
      est.locked = c.locked;
      if (est.resolved || c.overridePosition) {
        Vec3 target = c.overridePosition ? *c.overridePosition : est.center + c.deltaM;
        Vec3 shift = target - est.center;
        est.center = target; est.resolved = true;
        if (est.endA) est.endA = *est.endA + shift;
        if (est.endB) est.endB = *est.endB + shift;
        if (c.overrideYawDeg && est.endA && est.endB) {
          double dYaw = *c.overrideYawDeg - est.yawDeg;
          est.endA = est.center + rotateY(*est.endA - est.center, dYaw);
          est.endB = est.center + rotateY(*est.endB - est.center, dYaw);
          est.yawDeg = *c.overrideYawDeg;
        }
        if (c.overrideLengthM && est.endA && est.endB && est.lengthM > 1e-9) {
          double f = *c.overrideLengthM / est.lengthM;
          est.endA = est.center + (*est.endA - est.center) * f;
          est.endB = est.center + (*est.endB - est.center) * f;
          est.lengthM = *c.overrideLengthM;
          if (e.kind == EntityKind::Truss || e.kind == EntityKind::Tower)
            est.sizeM.x = est.lengthM;
        }
        est.manuallyCorrected = true;
        est.confidence = std::max(est.confidence, 0.9);
      }
    }
    if (est.resolved && opt.snapGridM > 0) {
      Vec3 snapped{snap(est.center.x, opt.snapGridM), snap(est.center.y, opt.snapGridM),
                   snap(est.center.z, opt.snapGridM)};
      Vec3 shift = snapped - est.center; est.center = snapped;
      if (est.endA) est.endA = *est.endA + shift;
      if (est.endB) est.endB = *est.endB + shift;
    }
    if (est.resolved) {
      Vec3 half = est.sizeM * 0.5;
      // Bounds from endpoints when present (yaw-aware), else centre +- size/2.
      if (est.endA && est.endB) { est.bounds.expand(*est.endA); est.bounds.expand(*est.endB);
        est.bounds.min.y -= e.sectionM/2; est.bounds.max.y += e.sectionM/2; }
      else { est.bounds.expand(est.center - half); est.bounds.expand(est.center + half); }
      if (est.center.y < session.config.groundYM - 0.5)
        est.warnings.push_back("centre is below ground: check annotations/pose");
      if (est.center.length() > 200)
        est.warnings.push_back("centre is >200 m from origin: implausible for a stage");
      if ((e.kind == EntityKind::Truss) && est.lengthM > 60)
        est.warnings.push_back("truss length >60 m: implausible, check scale reference");
    } else {
      est.warnings.push_back("unresolved: needs >=2 posed views of a point, "
                             "a ground-plane point, or a manual correction");
    }
    rec.entities.push_back(std::move(est));
  }
  rec.ok = true;
  return rec;
}

// ------------------------------------------------- export to Stage Designer
ExportResult exportToStageDesigner(const Reconstruction& rec,
                                   const modules::StageDesigner* into,
                                   const ExportOptions& opt) {
  ExportResult out;
  if (!rec.ok) { out.error = "nothing to export: " + rec.error; return out; }
  if (opt.mergeIntoExisting && into) out.designer = *into;
  double minConf = opt.minConfidence.value_or(0.0);
  for (auto& e : rec.entities) {
    if (!e.resolved) { out.warnings.push_back("skipped unresolved entity '" + e.name + "'"); continue; }
    if (e.confidence < minConf) {
      out.warnings.push_back("skipped low-confidence entity '" + e.name + "' (" +
                             std::to_string(e.confidence) + " < " + std::to_string(minConf) + ")");
      continue;
    }
    modules::StageObject obj;
    obj.name = e.name;
    obj.transform.position = e.center;
    obj.transform.rotationDeg = {0, e.yawDeg, e.pitchDeg};
    obj.sizeM = e.sizeM;
    obj.fixtureRef = e.fixtureRef;
    obj.locked = opt.lockManualObjects && (e.manuallyCorrected || e.locked);
    switch (e.kind) {
      case EntityKind::Fixture: obj.kind = modules::StageObjectKind::FixturePlaceholder; break;
      case EntityKind::Truss: obj.kind = modules::StageObjectKind::Truss; break;
      case EntityKind::Tower: obj.kind = modules::StageObjectKind::Tower; break;
      case EntityKind::StageDeck: obj.kind = modules::StageObjectKind::Pedana; break;
      case EntityKind::Backdrop: case EntityKind::LedWall:
        obj.kind = modules::StageObjectKind::LedWall; break;
      case EntityKind::Wing: obj.kind = modules::StageObjectKind::Quinta; break;
      default: obj.kind = modules::StageObjectKind::Generic; break;
    }
    if (e.kind == EntityKind::Backdrop) obj.kind = modules::StageObjectKind::Quinta;
    auto r = out.designer.addObject(obj);
    if (!r.ok) { out.warnings.push_back("export of '" + e.name + "' failed: " + r.error); continue; }
    out.provenance.push_back({r.id, e.entityId, e.confidence, e.manuallyCorrected,
                              e.manuallyCorrected ? "camera_capture+manual" : "camera_capture"});
  }
  out.ok = true;
  return out;
}

// ------------------------------------------------------------- AI geometry input
AiGeometryInput buildAiGeometryInput(const modules::StageDesigner& designer,
                                     const CaptureConfig& config,
                                     const Reconstruction* reconstruction) {
  AiGeometryInput in;
  in.designerObjects = designer.objects();
  in.primary = GeometrySource::StageDesigner;
  if (!cameraEvaluationAllowed(config)) {
    in.cameraEvaluated = false;
    in.note = config.enabled
        ? "camera evaluation not enabled: AI uses Stage Designer geometry only"
        : "stage capture disabled: AI uses Stage Designer geometry only";
    return in;  // reconstruction deliberately not inspected
  }
  in.cameraEvaluated = true;
  if (reconstruction && reconstruction->ok) {
    for (auto& e : reconstruction->entities) if (e.resolved) in.cameraEstimates.push_back(e);
  }
  if (config.preferredAiSource == GeometrySource::CameraCapture &&
      !in.cameraEstimates.empty()) {
    in.primary = GeometrySource::CameraCapture;
    in.note = "camera capture explicitly enabled and preferred by operator; "
              "Stage Designer geometry still included";
  } else {
    in.primary = GeometrySource::StageDesigner;
    in.note = in.cameraEstimates.empty()
        ? "camera evaluation enabled but no resolved capture: Stage Designer only"
        : "Stage Designer is primary; camera estimates are supplementary";
  }
  return in;
}

// --------------------------------------------------------------------- JSON
namespace {
using core::json::Value;
Value vec3Json(Vec3 v) { return Value(Value::Array{Value(v.x), Value(v.y), Value(v.z)}); }
Vec3 vec3From(const Value* v, Vec3 fb = {}) {
  if (!v || !v->isArray() || v->asArray().size() != 3) return fb;
  return {v->asArray()[0].asNumber(fb.x), v->asArray()[1].asNumber(fb.y),
          v->asArray()[2].asNumber(fb.z)};
}
Value vec2Json(Vec2 v) { return Value(Value::Array{Value(v.x), Value(v.y)}); }
Vec2 vec2From(const Value* v, Vec2 fb = {0.5, 0.5}) {
  if (!v || !v->isArray() || v->asArray().size() != 2) return fb;
  return {v->asArray()[0].asNumber(fb.x), v->asArray()[1].asNumber(fb.y)};
}
double num(const Value& o, const char* k, double fb = 0) {
  const Value* v = o.find(k); return v ? v->asNumber(fb) : fb;
}
std::string str(const Value& o, const char* k, const std::string& fb = {}) {
  const Value* v = o.find(k); return v ? v->asString(fb) : fb;
}
bool boolean(const Value& o, const char* k, bool fb = false) {
  const Value* v = o.find(k); return v ? v->asBool(fb) : fb;
}
}  // namespace

std::string CaptureSession::toJson() const {
  Value root(Value::Object{});
  root.set("format", Value("lumen-stagecapture"));
  root.set("version", Value(1));
  Value cfg(Value::Object{});
  cfg.set("enabled", Value(config.enabled));
  cfg.set("camera_evaluation_enabled", Value(config.cameraEvaluationEnabled));
  cfg.set("preferred_ai_source", Value(toString(config.preferredAiSource)));
  cfg.set("ground_y_m", Value(config.groundYM));
  cfg.set("allow_ground_plane_fallback", Value(config.allowGroundPlaneFallback));
  cfg.set("min_export_confidence", Value(config.minExportConfidence));
  root.set("config", cfg);
  Value shots(Value::Array{});
  for (auto& s : shots_) {
    Value o(Value::Object{});
    o.set("id", Value((double)s.id)); o.set("name", Value(s.name));
    o.set("file_ref", Value(s.fileRef));
    o.set("width_px", Value(s.widthPx)); o.set("height_px", Value(s.heightPx));
    o.set("captured_at_unix", Value((double)s.capturedAtUnix));
    o.set("note", Value(s.note));
    Value p(Value::Object{});
    p.set("known", Value(s.pose.known));
    p.set("position", vec3Json(s.pose.position)); p.set("target", vec3Json(s.pose.target));
    p.set("fov_vertical_deg", Value(s.pose.fovVerticalDeg));
    p.set("roll_deg", Value(s.pose.rollDeg));
    o.set("pose", p); shots.push(o);
  }
  root.set("shots", shots);
  Value ents(Value::Array{});
  for (auto& e : entities_) {
    Value o(Value::Object{});
    o.set("id", Value((double)e.id)); o.set("name", Value(e.name));
    o.set("kind", Value(toString(e.kind))); o.set("fixture_ref", Value(e.fixtureRef));
    o.set("nominal_size_m", vec3Json(e.nominalSizeM)); o.set("section_m", Value(e.sectionM));
    ents.push(o);
  }
  root.set("entities", ents);
  Value anns(Value::Array{});
  for (auto& a : annotations_) {
    Value o(Value::Object{});
    o.set("id", Value((double)a.id)); o.set("shot_id", Value((double)a.shotId));
    o.set("entity_id", Value((double)a.entityId)); o.set("role", Value(toString(a.role)));
    o.set("custom_key", Value(a.customKey)); o.set("uv", vec2Json(a.uv));
    o.set("annotator_confidence", Value(a.annotatorConfidence)); o.set("note", Value(a.note));
    anns.push(o);
  }
  root.set("annotations", anns);
  Value refs(Value::Array{});
  for (auto& r : references_) {
    Value o(Value::Object{});
    o.set("id", Value((double)r.id));
    o.set("kind", Value(r.kind == ReferenceKind::SegmentBetweenPoints ? "segment"
                        : r.kind == ReferenceKind::HeightAboveGround ? "height" : "single_shot"));
    o.set("label", Value(r.label)); o.set("known_length_m", Value(r.knownLengthM));
    o.set("tolerance_m", Value(r.toleranceM));
    o.set("entity_a", Value((double)r.entityA)); o.set("role_a", Value(toString(r.roleA)));
    o.set("custom_a", Value(r.customA));
    o.set("entity_b", Value((double)r.entityB)); o.set("role_b", Value(toString(r.roleB)));
    o.set("custom_b", Value(r.customB));
    o.set("shot_id", Value((double)r.shotId));
    o.set("uv_a", vec2Json(r.uvA)); o.set("uv_b", vec2Json(r.uvB));
    o.set("assumed_depth_m", Value(r.assumedDepthM));
    refs.push(o);
  }
  root.set("references", refs);
  Value corrs(Value::Array{});
  for (auto& c : corrections_) {
    Value o(Value::Object{});
    o.set("entity_id", Value((double)c.entityId)); o.set("point_key", Value(c.pointKey));
    if (c.overridePosition) o.set("override_position", vec3Json(*c.overridePosition));
    o.set("delta_m", vec3Json(c.deltaM));
    if (c.overrideLengthM) o.set("override_length_m", Value(*c.overrideLengthM));
    if (c.overrideYawDeg) o.set("override_yaw_deg", Value(*c.overrideYawDeg));
    o.set("locked", Value(c.locked)); o.set("note", Value(c.note));
    corrs.push(o);
  }
  root.set("corrections", corrs);
  return root.dump(true);
}

bool CaptureSession::fromJson(const std::string& text, std::string* error) {
  auto parsed = core::json::parse(text);
  if (!parsed.ok || !parsed.value.isObject()) {
    if (error) *error = "invalid JSON: " + parsed.error;
    return false;
  }
  const Value& root = parsed.value;
  if (str(root, "format") != "lumen-stagecapture") {
    if (error) *error = "not a lumen-stagecapture document";
    return false;
  }
  CaptureSession fresh;
  if (const Value* cfg = root.find("config"); cfg && cfg->isObject()) {
    fresh.config.enabled = boolean(*cfg, "enabled");
    fresh.config.cameraEvaluationEnabled = boolean(*cfg, "camera_evaluation_enabled");
    fresh.config.preferredAiSource =
        str(*cfg, "preferred_ai_source") == "camera_capture"
            ? GeometrySource::CameraCapture : GeometrySource::StageDesigner;
    fresh.config.groundYM = num(*cfg, "ground_y_m");
    fresh.config.allowGroundPlaneFallback = boolean(*cfg, "allow_ground_plane_fallback", true);
    fresh.config.minExportConfidence = num(*cfg, "min_export_confidence");
  }
  auto each = [&](const char* key, auto&& fn) -> bool {
    const Value* arr = root.find(key);
    if (!arr) return true;
    if (!arr->isArray()) { if (error) *error = std::string(key) + " is not an array"; return false; }
    for (auto& item : arr->asArray()) if (!fn(item)) return false;
    return true;
  };
  bool ok = each("shots", [&](const Value& o) {
    Shot s; s.id = (std::uint64_t)num(o, "id"); s.name = str(o, "name");
    s.fileRef = str(o, "file_ref"); s.widthPx = (int)num(o, "width_px");
    s.heightPx = (int)num(o, "height_px");
    s.capturedAtUnix = (std::int64_t)num(o, "captured_at_unix"); s.note = str(o, "note");
    if (const Value* p = o.find("pose"); p && p->isObject()) {
      s.pose.known = boolean(*p, "known");
      s.pose.position = vec3From(p->find("position"), s.pose.position);
      s.pose.target = vec3From(p->find("target"), s.pose.target);
      s.pose.fovVerticalDeg = num(*p, "fov_vertical_deg", 50);
      s.pose.rollDeg = num(*p, "roll_deg");
    }
    auto r = fresh.addShot(s);
    if (!r.ok && error) *error = "shot: " + r.error;
    return r.ok;
  });
  ok = ok && each("entities", [&](const Value& o) {
    CaptureEntity e; e.id = (std::uint64_t)num(o, "id"); e.name = str(o, "name");
    e.kind = entityKindFromString(str(o, "kind")).value_or(EntityKind::Generic);
    e.fixtureRef = str(o, "fixture_ref");
    e.nominalSizeM = vec3From(o.find("nominal_size_m"), e.nominalSizeM);
    e.sectionM = num(o, "section_m", 0.3);
    auto r = fresh.addEntity(e);
    if (!r.ok && error) *error = "entity: " + r.error;
    return r.ok;
  });
  ok = ok && each("annotations", [&](const Value& o) {
    Annotation a; a.id = (std::uint64_t)num(o, "id");
    a.shotId = (std::uint64_t)num(o, "shot_id");
    a.entityId = (std::uint64_t)num(o, "entity_id");
    a.role = pointRoleFromString(str(o, "role")).value_or(PointRole::Center);
    a.customKey = str(o, "custom_key"); a.uv = vec2From(o.find("uv"));
    a.annotatorConfidence = num(o, "annotator_confidence", 1); a.note = str(o, "note");
    auto r = fresh.addAnnotation(a);
    if (!r.ok && error) *error = "annotation: " + r.error;
    return r.ok;
  });
  ok = ok && each("references", [&](const Value& o) {
    MetricReference r; r.id = (std::uint64_t)num(o, "id");
    std::string k = str(o, "kind");
    r.kind = k == "height" ? ReferenceKind::HeightAboveGround
             : k == "single_shot" ? ReferenceKind::SingleShotSegment
                                  : ReferenceKind::SegmentBetweenPoints;
    r.label = str(o, "label"); r.knownLengthM = num(o, "known_length_m");
    r.toleranceM = num(o, "tolerance_m", 0.02);
    r.entityA = (std::uint64_t)num(o, "entity_a");
    r.roleA = pointRoleFromString(str(o, "role_a")).value_or(PointRole::Center);
    r.customA = str(o, "custom_a");
    r.entityB = (std::uint64_t)num(o, "entity_b");
    r.roleB = pointRoleFromString(str(o, "role_b")).value_or(PointRole::Center);
    r.customB = str(o, "custom_b");
    r.shotId = (std::uint64_t)num(o, "shot_id");
    r.uvA = vec2From(o.find("uv_a"), r.uvA); r.uvB = vec2From(o.find("uv_b"), r.uvB);
    r.assumedDepthM = num(o, "assumed_depth_m");
    auto res = fresh.addReference(r);
    if (!res.ok && error) *error = "reference: " + res.error;
    return res.ok;
  });
  ok = ok && each("corrections", [&](const Value& o) {
    Correction c; c.entityId = (std::uint64_t)num(o, "entity_id");
    c.pointKey = str(o, "point_key");
    if (o.find("override_position")) c.overridePosition = vec3From(o.find("override_position"));
    c.deltaM = vec3From(o.find("delta_m"));
    if (o.find("override_length_m")) c.overrideLengthM = num(o, "override_length_m");
    if (o.find("override_yaw_deg")) c.overrideYawDeg = num(o, "override_yaw_deg");
    c.locked = boolean(o, "locked"); c.note = str(o, "note");
    auto r = fresh.applyCorrection(c);
    if (!r.ok && error) *error = "correction: " + r.error;
    return r.ok;
  });
  if (!ok) return false;
  fresh.undo_.clear(); fresh.redo_.clear();
  *this = std::move(fresh);
  return true;
}

}  // namespace lumen::stagecapture
