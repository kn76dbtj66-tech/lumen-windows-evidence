// stagecapture tests: synthetic geometry only (known cameras + known stage,
// projected to annotations, then reconstructed). No images, no CV claims.
#include "lumen/stagecapture/stagecapture.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
using namespace lumen::stagecapture;
using lumen::modules::StageDesigner;
using lumen::modules::StageObject;
using lumen::modules::StageObjectKind;
static int checks = 0, fails = 0;
#define CHECK(c, m) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, m); } } while (0)
#define NEAR(a, b, tol, m) CHECK(std::abs((a) - (b)) <= (tol), m)
static bool contains(const std::string& s, const std::string& w) {
  return s.find(w) != std::string::npos;
}
static double dist(Vec3 a, Vec3 b) { return (a - b).length(); }

static Shot makeShot(const char* name, Vec3 pos, Vec3 target, double fov = 55) {
  Shot s; s.name = name; s.fileRef = std::string(name) + ".jpg";
  s.widthPx = 1920; s.heightPx = 1080;
  s.pose.known = true; s.pose.position = pos; s.pose.target = target;
  s.pose.fovVerticalDeg = fov;
  return s;
}
// Annotate a known world point by projecting it into the shot (synthetic truth).
static bool annotateAt(CaptureSession& ses, std::uint64_t shotId, std::uint64_t ent,
                       PointRole role, Vec3 world, double du = 0, double dv = 0) {
  const Shot* s = ses.findShot(shotId);
  auto uv = projectToShot(*s, world);
  if (!uv) return false;
  Annotation a; a.shotId = shotId; a.entityId = ent; a.role = role;
  a.uv = {uv->x + du, uv->y + dv};
  return ses.addAnnotation(a).ok;
}
struct Scene { CaptureSession ses; std::uint64_t truss, fixL, fixR, deck;
               std::uint64_t cam[3]; };
// scale<1 simulates camera poses measured in arbitrary units.
static Scene makeScene(double scale = 1.0) {
  Scene sc;
  sc.ses.config.enabled = true;
  auto S = [&](Vec3 v) { return v * scale; };
  sc.cam[0] = sc.ses.addShot(makeShot("foh", S({0,3,14}), S({0,3,-2}))).id;
  sc.cam[1] = sc.ses.addShot(makeShot("left", S({-12,4,8}), S({0,3,-2}))).id;
  sc.cam[2] = sc.ses.addShot(makeShot("right", S({12,5,8}), S({0,3,-2}))).id;
  CaptureEntity t; t.name = "front truss"; t.kind = EntityKind::Truss; t.sectionM = 0.3;
  sc.truss = sc.ses.addEntity(t).id;
  CaptureEntity f; f.name = "mover L"; f.kind = EntityKind::Fixture; f.fixtureRef = "patch:1";
  sc.fixL = sc.ses.addEntity(f).id;
  f.name = "mover R"; f.fixtureRef = "patch:2"; sc.fixR = sc.ses.addEntity(f).id;
  CaptureEntity d; d.name = "deck"; d.kind = EntityKind::StageDeck;
  d.nominalSizeM = {10, 0.8, 6}; sc.deck = sc.ses.addEntity(d).id;
  for (auto cam : sc.cam) {
    annotateAt(sc.ses, cam, sc.truss, PointRole::EndA, S({-4,6,-2}));
    annotateAt(sc.ses, cam, sc.truss, PointRole::EndB, S({4,6,-2}));
    annotateAt(sc.ses, cam, sc.fixL, PointRole::Center, S({-3,5.6,-2}));
    annotateAt(sc.ses, cam, sc.fixR, PointRole::Center, S({3,5.6,-2}));
    annotateAt(sc.ses, cam, sc.deck, PointRole::CornerFrontLeft, S({-5,0.8,2}));
    annotateAt(sc.ses, cam, sc.deck, PointRole::CornerFrontRight, S({5,0.8,2}));
    annotateAt(sc.ses, cam, sc.deck, PointRole::CornerBackLeft, S({-5,0.8,-4}));
    annotateAt(sc.ses, cam, sc.deck, PointRole::CornerBackRight, S({5,0.8,-4}));
  }
  return sc;
}

int main() {
  // ---- camera optional: OFF by default, everywhere
  { CaptureSession ses;
    CHECK(!ses.config.enabled && !ses.config.cameraEvaluationEnabled, "capture off by default");
    CHECK(ses.config.preferredAiSource == GeometrySource::StageDesigner,
          "AI defaults to Stage Designer");
    auto rec = reconstruct(ses);
    CHECK(!rec.ok && contains(rec.error, "disabled"), "reconstruct refuses when disabled");
    StageDesigner designer; StageObject o; o.kind = StageObjectKind::Truss; o.name = "authored";
    designer.addObject(o);
    auto ai = buildAiGeometryInput(designer, ses.config, &rec);
    CHECK(!ai.cameraEvaluated && ai.cameraEstimates.empty() &&
          ai.primary == GeometrySource::StageDesigner && ai.designerObjects.size() == 1,
          "AI input designer-only when disabled"); }

  // ---- ingest validation
  { CaptureSession ses; ses.config.enabled = true;
    auto sh = ses.addShot(makeShot("a", {0,2,10}, {0,2,0}));
    CHECK(sh.ok, "add posed shot");
    Shot dup = makeShot("b", {1,2,10}, {0,2,0}); dup.id = sh.id;
    CHECK(!ses.addShot(dup).ok, "duplicate shot id rejected");
    Shot bad = makeShot("c", {0,2,10}, {0,2,10});
    CHECK(!ses.addShot(bad).ok, "degenerate pose rejected");
    CaptureEntity e; e.name = "fx"; e.kind = EntityKind::Fixture;
    auto ent = ses.addEntity(e);
    Annotation a; a.shotId = 9999; a.entityId = ent.id;
    CHECK(!ses.addAnnotation(a).ok, "annotation unknown shot rejected");
    a.shotId = sh.id; a.uv = {1.2, 0.5};
    CHECK(!ses.addAnnotation(a).ok, "annotation uv outside frame rejected");
    a.uv = {0.5, 0.5}; a.role = PointRole::Custom;
    CHECK(!ses.addAnnotation(a).ok, "custom role needs key");
    a.role = PointRole::Center;
    CHECK(ses.addAnnotation(a).ok, "annotation ok");
    a.uv = {0.6, 0.4};
    CHECK(ses.addAnnotation(a).ok && ses.annotations().size() == 1,
          "re-annotating same point replaces");
    NEAR(ses.annotations()[0].uv.x, 0.6, 1e-12, "replacement uv stored");
    Shot unposed; unposed.name = "phone"; unposed.fileRef = "IMG_1.heic";
    ses.addShot(unposed);
    auto rep = ses.validate();
    CHECK(rep.posedShots == 1 && rep.unposedShots == 1, "ingest posed/unposed counts");
    CHECK(rep.entitiesSingleView == 1, "single-view entity reported");
    bool warned = false;
    for (auto& w : rep.warnings) if (contains(w, "no metric reference")) warned = true;
    CHECK(warned, "missing metric reference warned");
    MetricReference r; r.knownLengthM = 0;
    CHECK(!ses.addReference(r).ok, "zero-length reference rejected"); }

  // ---- projection / ray roundtrip + behind camera
  { Shot s = makeShot("foh", {0,3,14}, {0,3,-2}); s.id = 1;
    auto uv = projectToShot(s, {0,3,-2});
    CHECK(uv && std::abs(uv->x - 0.5) < 1e-9 && std::abs(uv->y - 0.5) < 1e-9,
          "target projects to image centre");
    CHECK(!projectToShot(s, {0,3,30}).has_value(), "behind camera not projected");
    auto ray = rayForAnnotation(s, *uv);
    CHECK(ray && dist(ray->origin + ray->direction * 16, {0,3,-2}) < 1e-6,
          "centre ray reaches target");
    Shot unposed = s; unposed.pose.known = false;
    CHECK(!rayForAnnotation(unposed, {0.5,0.5}).has_value(), "unposed shot has no ray"); }

  // ---- triangulation: exact, noisy, parallel, ground plane
  { auto t = triangulate({{{0,0,10},{0,0,-1}}, {{10,0,0},{-1,0,0}}});
    CHECK(t.ok && dist(t.point, {0,0,0}) < 1e-9, "two-ray triangulation exact");
    CHECK(t.confidence > 0.8, "orthogonal rays high confidence");
    auto par = triangulate({{{0,0,10},{0,0,-1}}, {{1,0,10},{0,0,-1}}});
    CHECK(!par.ok, "parallel rays rejected");
    auto one = triangulate({{{0,0,10},{0,0,-1}}});
    CHECK(!one.ok, "single ray cannot triangulate");
    auto g = intersectGroundPlane({{0,5,10}, Vec3{0,-1,-2}.normalized()}, 0);
    CHECK(g && dist(*g, {0,0,0}) < 1e-9, "ground-plane intersection exact");
    CHECK(!intersectGroundPlane({{0,5,10},{0,1,0}}, 0).has_value(),
          "upward ray never reaches ground"); }

  // ---- full synthetic reconstruction (metric poses, no reference)
  { Scene sc = makeScene();
    auto rec = reconstruct(sc.ses);
    CHECK(rec.ok && rec.resolvedCount() == 4, "all entities resolved");
    CHECK(rec.scale.assumedMetric && rec.scale.metresPerUnit == 1,
          "no reference -> assumed metric, flagged");
    auto* truss = rec.find(sc.truss);
    CHECK(truss && truss->endA && dist(*truss->endA, {-4,6,-2}) < 1e-6, "truss end A exact");
    CHECK(truss && truss->endB && dist(*truss->endB, {4,6,-2}) < 1e-6, "truss end B exact");
    NEAR(truss->lengthM, 8, 1e-6, "truss length 8 m");
    NEAR(truss->yawDeg, 0, 1e-6, "truss yaw 0");
    CHECK(dist(rec.find(sc.fixL)->center, {-3,5.6,-2}) < 1e-6, "fixture L exact");
    auto* deck = rec.find(sc.deck);
    NEAR(deck->sizeM.x, 10, 1e-6, "deck width from corners");
    NEAR(deck->sizeM.z, 6, 1e-6, "deck depth from corners");
    NEAR(deck->center.x, 0, 1e-6, "deck centre x");
    CHECK(truss->confidence > 0.7, "multi-view confidence high");
    CHECK(truss->points.size() == 2 && truss->points[0].viewCount == 3, "3 views per point");
    CHECK(truss->points[0].residualRmsM < 1e-6, "exact annotations -> zero residual"); }

  // ---- noisy annotations stay close
  { Scene sc = makeScene();
    // Re-annotate fixture L with small uv noise in every view (replaces).
    const double noise[3][2] = {{0.001,-0.001},{-0.0015,0.0005},{0.0005,0.0015}};
    for (int i = 0; i < 3; i++)
      annotateAt(sc.ses, sc.cam[i], sc.fixL, PointRole::Center, {-3,5.6,-2},
                 noise[i][0], noise[i][1]);
    auto rec = reconstruct(sc.ses);
    double err = dist(rec.find(sc.fixL)->center, {-3,5.6,-2});
    CHECK(err < 0.25, "noisy annotations reconstruct within 25 cm");
    CHECK(rec.find(sc.fixL)->points[0].residualRmsM > 0, "noise shows as residual"); }

  // ---- metric calibration: arbitrary-unit poses + known truss length
  { Scene sc = makeScene(0.5);  // poses/points at half scale
    MetricReference r; r.label = "front truss known 8 m"; r.knownLengthM = 8;
    r.entityA = sc.truss; r.roleA = PointRole::EndA;
    r.entityB = sc.truss; r.roleB = PointRole::EndB;
    CHECK(sc.ses.addReference(r).ok, "add segment reference");
    auto rec = reconstruct(sc.ses);
    CHECK(rec.ok && !rec.scale.assumedMetric, "reference calibrates scale");
    NEAR(rec.scale.metresPerUnit, 2.0, 1e-6, "scale factor 2 m/unit");
    CHECK(dist(rec.find(sc.fixL)->center, {-3,5.6,-2}) < 1e-6,
          "scaled fixture back to true metres");
    NEAR(rec.find(sc.truss)->lengthM, 8, 1e-6, "scaled truss length true"); }

  // ---- height reference + robust scale with outlier
  { Scene sc = makeScene(0.5);
    MetricReference h; h.kind = ReferenceKind::HeightAboveGround;
    h.label = "truss trim 6 m"; h.knownLengthM = 6;
    h.entityA = sc.truss; h.roleA = PointRole::EndA;
    sc.ses.addReference(h);
    auto rec = reconstruct(sc.ses);
    NEAR(rec.scale.metresPerUnit, 2.0, 1e-6, "height reference gives scale");
    std::vector<ScaleObservation> obs;
    for (double known : {8.0, 8.0, 8.0, 20.0}) {  // last = gross outlier
      ScaleObservation o; o.measuredUnits = 4; o.knownLengthM = known; o.label = "r";
      obs.push_back(o);
    }
    auto est = estimateScale(obs);
    CHECK(est.ok, "robust scale ok");
    NEAR(est.metresPerUnit, 2.0, 1e-9, "outlier does not move scale");
    CHECK(!est.observations[3].inlier && est.observations[0].inlier, "outlier flagged");
    CHECK(estimateScale({}).ok == false, "no observations -> no scale"); }

  // ---- single-shot reference: size at depth
  { Shot s = makeShot("foh", {0,3,14}, {0,3,-2}); s.id = 7;
    MetricReference r; r.kind = ReferenceKind::SingleShotSegment; r.shotId = 7;
    r.knownLengthM = 2.0; r.uvA = {0.4, 0.5}; r.uvB = {0.6, 0.5};  // 384 px = 2 m
    auto mpp = metresPerPixelAtReference(s, r);
    CHECK(mpp && std::abs(*mpp - 2.0/384) < 1e-12, "metres per pixel");
    auto len = estimateSegmentLengthM(s, r, {0.25,0.5}, {0.75,0.5});
    CHECK(len && std::abs(*len - 5.0) < 1e-9, "segment size at same depth");
    auto far = estimateSegmentLengthM(s, r, {0.25,0.5}, {0.75,0.5}, 2.0);
    CHECK(far && std::abs(*far - 10.0) < 1e-9, "depth correction doubles size");
    CHECK(referencePresets().size() >= 4, "reference presets offered with cautions"); }

  // ---- single-view ground fallback + unresolved entity
  { CaptureSession ses; ses.config.enabled = true;
    auto cam = ses.addShot(makeShot("foh", {0,3,14}, {0,1,0})).id;
    CaptureEntity e; e.name = "floor mark"; e.kind = EntityKind::Generic;
    auto ent = ses.addEntity(e).id;
    annotateAt(ses, cam, ent, PointRole::Center, {2,0,0});
    CaptureEntity u; u.name = "ghost"; u.kind = EntityKind::Fixture;
    auto ghost = ses.addEntity(u).id;
    auto rec = reconstruct(ses);
    auto* mark = rec.find(ent);
    CHECK(mark->resolved && mark->points[0].method == PointMethod::GroundPlane,
          "single view falls back to ground plane");
    CHECK(dist(mark->center, {2,0,0}) < 1e-6, "ground point exact");
    CHECK(mark->confidence <= 0.4, "ground fallback confidence is low");
    CHECK(!rec.find(ghost)->resolved, "unannotated entity unresolved, not invented");
    ses.config.allowGroundPlaneFallback = false;
    CHECK(!reconstruct(ses).find(ent)->resolved, "fallback can be disabled"); }

  // ---- manual correction: delta, length, yaw, lock, undo/redo, point override
  { Scene sc = makeScene();
    Correction c; c.entityId = sc.fixL; c.deltaM = {0.5, 0.25, 0};
    CHECK(sc.ses.applyCorrection(c).ok, "apply delta correction");
    auto rec = reconstruct(sc.ses);
    CHECK(dist(rec.find(sc.fixL)->center, {-2.5,5.85,-2}) < 1e-6, "delta applied");
    CHECK(rec.find(sc.fixL)->manuallyCorrected, "manual provenance flagged");
    Correction len; len.entityId = sc.truss; len.overrideLengthM = 10;
    sc.ses.applyCorrection(len);
    rec = reconstruct(sc.ses);
    NEAR(rec.find(sc.truss)->lengthM, 10, 1e-9, "length override");
    CHECK(dist(*rec.find(sc.truss)->endA, {-5,6,-2}) < 1e-6, "length rescales about centre");
    Correction yaw; yaw.entityId = sc.truss; yaw.overrideYawDeg = 90;
    sc.ses.applyCorrection(yaw);  // replaces length correction (same entity+key)
    rec = reconstruct(sc.ses);
    NEAR(rec.find(sc.truss)->yawDeg, 90, 1e-9, "yaw override");
    CHECK(std::abs(rec.find(sc.truss)->endB->x) < 1e-6 &&
          std::abs(rec.find(sc.truss)->endB->z - (-6)) < 1e-6,
          "yaw rotates endpoints about centre");
    CHECK(sc.ses.undoCorrection(), "undo correction");
    rec = reconstruct(sc.ses);
    NEAR(rec.find(sc.truss)->lengthM, 10, 1e-9, "undo restores length correction");
    CHECK(sc.ses.redoCorrection(), "redo correction");
    NEAR(reconstruct(sc.ses).find(sc.truss)->yawDeg, 90, 1e-9, "redo restores yaw");
    // Locked entity refuses further correction / clearing.
    Correction lock; lock.entityId = sc.fixR; lock.locked = true;
    lock.overridePosition = Vec3{3, 6, -2};
    sc.ses.applyCorrection(lock);
    Correction move; move.entityId = sc.fixR; move.deltaM = {1,0,0};
    CHECK(!sc.ses.applyCorrection(move).ok, "locked entity refuses correction");
    CHECK(!sc.ses.clearCorrection(sc.fixR), "locked correction cannot be cleared");
    CHECK(dist(reconstruct(sc.ses).find(sc.fixR)->center, {3,6,-2}) < 1e-9,
          "locked override position used");
    // Point override can resolve an otherwise unseen point.
    CaptureEntity extra; extra.name = "manual only"; extra.kind = EntityKind::Fixture;
    auto ex = sc.ses.addEntity(extra).id;
    Correction pc; pc.entityId = ex; pc.pointKey = "center";
    pc.overridePosition = Vec3{0, 4, -1};
    sc.ses.applyCorrection(pc);
    auto* exEst = reconstruct(sc.ses).find(ex);
    CHECK(exEst->resolved && dist(exEst->center, {0,4,-1}) < 1e-9,
          "manual point override resolves entity");
    // Snap grid.
    ReconstructOptions opt; opt.snapGridM = 0.5;
    auto snapped = reconstruct(sc.ses, opt).find(sc.fixL)->center;
    CHECK(std::abs(snapped.x - (-2.5)) < 1e-9 && std::abs(snapped.y - 6.0) < 1e-9,
          "centre snapped to 0.5 m grid"); }

  // ---- export to Stage Designer (merge preserves authored stage)
  { Scene sc = makeScene();
    Correction c; c.entityId = sc.fixL; c.deltaM = {0.1, 0, 0};
    sc.ses.applyCorrection(c);
    auto rec = reconstruct(sc.ses);
    StageDesigner authored;
    StageObject keep; keep.kind = StageObjectKind::Stage; keep.name = "authored stage";
    authored.addObject(keep);
    ExportOptions opt; opt.minConfidence = 0.0;
    auto out = exportToStageDesigner(rec, &authored, opt);
    CHECK(out.ok && out.designer.objects().size() == 5, "merge keeps authored + adds capture");
    CHECK(out.provenance.size() == 4, "provenance per exported object");
    int fixtures = 0, trusses = 0, decks = 0; bool lockedManual = false, refKept = false;
    for (auto& o : out.designer.objects()) {
      if (o.kind == StageObjectKind::FixturePlaceholder) fixtures++;
      if (o.kind == StageObjectKind::Truss) { trusses++; NEAR(o.sizeM.x, 8, 1e-6, "exported truss size"); }
      if (o.kind == StageObjectKind::Pedana) decks++;
      if (o.name == "mover L") { lockedManual = o.locked; refKept = o.fixtureRef == "patch:1"; }
    }
    CHECK(fixtures == 2 && trusses == 1 && decks == 1, "exported kinds mapped");
    CHECK(lockedManual, "manually corrected object locked in designer");
    CHECK(refKept, "fixture patch ref preserved");
    CHECK(contains(out.designer.toJson(), "front truss"), "designer JSON contains capture");
    ExportOptions strict; strict.mergeIntoExisting = false; strict.minConfidence = 0.99;
    auto skipped = exportToStageDesigner(rec, nullptr, strict);
    CHECK(skipped.ok && skipped.designer.objects().size() < 4 &&
          !skipped.warnings.empty(), "low-confidence export skipped with warnings");
    Reconstruction bad; bad.error = "disabled";
    CHECK(!exportToStageDesigner(bad).ok, "export refuses failed reconstruction"); }

  // ---- AI gating: enabled-but-no-eval, eval supplementary, explicit preference
  { Scene sc = makeScene();
    auto rec = reconstruct(sc.ses);
    StageDesigner designer;
    StageObject o; o.kind = StageObjectKind::Truss; o.name = "authored";
    designer.addObject(o);
    CaptureConfig cfg; cfg.enabled = true;  // eval still off
    auto ai = buildAiGeometryInput(designer, cfg, &rec);
    CHECK(!ai.cameraEvaluated && ai.cameraEstimates.empty() &&
          ai.primary == GeometrySource::StageDesigner,
          "enabled without camera-eval: AI stays designer-only");
    cfg.cameraEvaluationEnabled = true;
    ai = buildAiGeometryInput(designer, cfg, &rec);
    CHECK(ai.cameraEvaluated && ai.cameraEstimates.size() == 4 &&
          ai.primary == GeometrySource::StageDesigner,
          "eval on: camera supplementary, designer still primary");
    cfg.preferredAiSource = GeometrySource::CameraCapture;
    ai = buildAiGeometryInput(designer, cfg, &rec);
    CHECK(ai.primary == GeometrySource::CameraCapture && ai.designerObjects.size() == 1,
          "explicit operator preference honoured, designer still included");
    ai = buildAiGeometryInput(designer, cfg, nullptr);
    CHECK(ai.primary == GeometrySource::StageDesigner && ai.cameraEstimates.empty(),
          "no capture -> falls back to designer (camera never required)"); }

  // ---- JSON roundtrip (config opt-ins preserved, default stays off)
  { Scene sc = makeScene();
    sc.ses.config.cameraEvaluationEnabled = true;
    MetricReference r; r.label = "truss 8m"; r.knownLengthM = 8;
    r.entityA = sc.truss; r.roleA = PointRole::EndA;
    r.entityB = sc.truss; r.roleB = PointRole::EndB;
    sc.ses.addReference(r);
    Correction c; c.entityId = sc.fixL; c.deltaM = {0.2, 0, 0}; c.note = "nudged";
    sc.ses.applyCorrection(c);
    std::string js = sc.ses.toJson();
    CaptureSession back; std::string err;
    CHECK(back.fromJson(js, &err), "session JSON parses");
    CHECK(back.shots().size() == 3 && back.entities().size() == 4 &&
          back.annotations().size() == sc.ses.annotations().size() &&
          back.references().size() == 1 && back.corrections().size() == 1,
          "roundtrip counts");
    CHECK(back.config.enabled && back.config.cameraEvaluationEnabled, "opt-ins roundtrip");
    auto rec = reconstruct(back);
    CHECK(rec.ok && dist(rec.find(sc.fixL)->center, {-2.8,5.6,-2}) < 1e-6,
          "roundtripped session reconstructs identically");
    CaptureSession fresh;
    CHECK(!fresh.fromJson("{}", &err), "foreign JSON rejected");
    CHECK(!fresh.fromJson("not json", &err), "garbage JSON rejected");
    CHECK(!fresh.config.enabled, "failed load leaves defaults (capture off)"); }

  // ---- perf smoke: 60 fixtures x 3 views
  { CaptureSession ses; ses.config.enabled = true;
    std::uint64_t cams[3] = {ses.addShot(makeShot("a",{0,3,14},{0,3,-2})).id,
                             ses.addShot(makeShot("b",{-12,4,8},{0,3,-2})).id,
                             ses.addShot(makeShot("c",{12,5,8},{0,3,-2})).id};
    for (int i = 0; i < 60; i++) {
      CaptureEntity e; e.name = "fx" + std::to_string(i); e.kind = EntityKind::Fixture;
      auto id = ses.addEntity(e).id;
      Vec3 p{-5 + (i % 12) * 0.9, 2 + (i / 12) * 0.8, -2};
      for (auto cam : cams) annotateAt(ses, cam, id, PointRole::Center, p);
    }
    auto t0 = std::chrono::steady_clock::now();
    auto rec = reconstruct(ses);
    double ms = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
    std::printf("stagecapture bench: 60 fixtures x3 views reconstruct %.2f ms\n", ms);
    CHECK(rec.resolvedCount() == 60, "bench scene fully resolved");
    CHECK(ms < 1000, "reconstruct well under 1 s"); }

  std::printf("stagecapture tests: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}
