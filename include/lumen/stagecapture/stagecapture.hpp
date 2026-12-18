#pragma once
// LUMEN stagecapture — OPTIONAL camera stage capture (multi-view shots ->
// annotated points -> metric reconstruction -> Stage Designer model).
//
// Honesty / scope:
//  * This is geometry over HUMAN (or upstream-detector) annotations. There is
//    no computer-vision / ML detection here and no image decoding: a "shot"
//    is ingest metadata (id, file reference, size, optional camera pose).
//  * Camera is OPTIONAL everywhere. The feature is OFF by default
//    (CaptureConfig::enabled=false, cameraEvaluationEnabled=false). The AI
//    geometry input defaults to the Stage Designer model; camera estimates
//    are evaluated/included only when explicitly enabled (see
//    buildAiGeometryInput). Nothing in LUMEN may require a camera.
//  * Estimates carry confidence + residuals and are never rigging/structural
//    data. Demo mode only; no physical output.
// Coordinates: metres, right-handed, x right, y up, z toward audience
// (same convention as lumen::modules / lumen::stage2).
#include "lumen/modules/common.hpp"
#include "lumen/modules/stage_designer.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stagecapture {
using modules::Aabb;
using modules::Transform;
using modules::Vec3;

struct Vec2 { double x = 0, y = 0; };  // image uv: (0,0) top-left, (1,1) bottom-right

// ------------------------------------------------------------- feature gate
enum class GeometrySource { StageDesigner, CameraCapture };
const char* toString(GeometrySource s);

struct CaptureConfig {
  bool enabled = false;                  // master opt-in for this feature
  bool cameraEvaluationEnabled = false;  // opt-in: let AI look at camera estimates
  // AI primary source. Default Stage Designer; CameraCapture is honoured only
  // when both flags above are on AND a reconstruction exists.
  GeometrySource preferredAiSource = GeometrySource::StageDesigner;
  double groundYM = 0.0;
  bool allowGroundPlaneFallback = true;  // single-view points assumed on ground
  double minExportConfidence = 0.0;      // export skips estimates below this
};
[[nodiscard]] bool captureAvailable(const CaptureConfig& c);       // enabled
[[nodiscard]] bool cameraEvaluationAllowed(const CaptureConfig& c); // enabled && eval

// ------------------------------------------------------------------- ingest
struct CameraPose {
  Vec3 position{0, 2, 14};
  Vec3 target{0, 2, 0};
  double fovVerticalDeg = 50.0;
  double rollDeg = 0.0;
  bool known = false;  // false = unposed shot (annotation only, no triangulation)
};
struct Shot {
  std::uint64_t id = 0;         // 0 = session assigns
  std::string name;             // e.g. "FOH wide"
  std::string fileRef;          // opaque path/URI; never opened by this module
  int widthPx = 0, heightPx = 0;
  std::int64_t capturedAtUnix = 0;  // 0 = unknown
  CameraPose pose{};
  std::string note;
  [[nodiscard]] double aspect() const {
    return (widthPx > 0 && heightPx > 0) ? double(widthPx) / double(heightPx) : 16.0 / 9.0;
  }
};

enum class EntityKind { Fixture, Truss, Tower, StageDeck, Backdrop, Wing, LedWall, Generic };
const char* toString(EntityKind k);
std::optional<EntityKind> entityKindFromString(const std::string& s);

struct CaptureEntity {
  std::uint64_t id = 0;
  std::string name;
  EntityKind kind = EntityKind::Generic;
  std::string fixtureRef;          // Fixture: patch/profile ref (opaque)
  Vec3 nominalSizeM{0.4, 0.4, 0.4};  // fallback size when only a centre is known
  double sectionM = 0.30;          // Truss/Tower cross-section (nominal)
};

enum class PointRole { Center, EndA, EndB, CornerFrontLeft, CornerFrontRight,
                       CornerBackLeft, CornerBackRight, Top, Bottom, Custom };
const char* toString(PointRole r);
std::optional<PointRole> pointRoleFromString(const std::string& s);
// Stable grouping key for an annotation's point ("center", "end_a", custom...).
std::string pointKey(PointRole r, const std::string& customKey);

struct Annotation {
  std::uint64_t id = 0;
  std::uint64_t shotId = 0;
  std::uint64_t entityId = 0;
  PointRole role = PointRole::Center;
  std::string customKey;           // required iff role == Custom
  Vec2 uv{0.5, 0.5};               // normalized image coords, 0..1
  double annotatorConfidence = 1.0;  // 0..1, human/detector self-report
  std::string note;
};

// ------------------------------------------------------- metric references
// A known-size reference anchors the reconstruction to metres. Camera poses
// may be in arbitrary units; the scale factor converts them to metres.
enum class ReferenceKind {
  SegmentBetweenPoints,  // known distance between two annotated points
  HeightAboveGround,     // known height of one annotated point over groundY
  SingleShotSegment      // known length seen in one shot at an assumed depth
};
struct MetricReference {
  std::uint64_t id = 0;
  ReferenceKind kind = ReferenceKind::SegmentBetweenPoints;
  std::string label;               // e.g. "tape on deck", "truss section"
  double knownLengthM = 0.0;       // > 0
  double toleranceM = 0.02;        // measurement tolerance, for weighting/report
  // SegmentBetweenPoints / HeightAboveGround: annotated point identities.
  std::uint64_t entityA = 0; PointRole roleA = PointRole::Center; std::string customA;
  std::uint64_t entityB = 0; PointRole roleB = PointRole::Center; std::string customB;
  // SingleShotSegment:
  std::uint64_t shotId = 0; Vec2 uvA{0.4, 0.5}, uvB{0.6, 0.5};
  double assumedDepthM = 0.0;      // distance camera->segment plane; 0 = unknown
};
struct ReferencePreset { std::string label; double nominalLengthM; std::string caution; };
// Nominal starting points only — the operator must verify the real size.
std::vector<ReferencePreset> referencePresets();

// ---------------------------------------------------------- manual correction
// Corrections are operator overrides. They survive re-estimation (re-applied
// on every reconstruct) and mark the result as manually corrected.
struct Correction {
  std::uint64_t entityId = 0;
  std::string pointKey;                    // empty = whole entity, else one point
  std::optional<Vec3> overridePosition;    // absolute, metres (post-scale)
  Vec3 deltaM{};                           // applied if no overridePosition
  std::optional<double> overrideLengthM;   // entity: rescale EndA/EndB about centre
  std::optional<double> overrideYawDeg;    // entity: rotate endpoints about centre (Y)
  bool locked = false;                     // locked entities refuse new corrections
  std::string note;
};

// ------------------------------------------------------------------- session
struct CaptureResult { bool ok = false; std::string error; std::uint64_t id = 0; };
struct IngestReport {
  std::vector<std::string> errors;    // blocking problems
  std::vector<std::string> warnings;  // usable but weak (unposed, single view...)
  int posedShots = 0, unposedShots = 0;
  int entitiesWithMultiView = 0, entitiesSingleView = 0, entitiesUnannotated = 0;
  [[nodiscard]] bool usable() const { return errors.empty(); }
};

class CaptureSession {
 public:
  CaptureConfig config;  // default: feature OFF
  CaptureResult addShot(Shot s);
  CaptureResult addEntity(CaptureEntity e);
  CaptureResult addAnnotation(Annotation a);
  CaptureResult addReference(MetricReference r);
  bool removeShot(std::uint64_t id);        // also drops its annotations
  bool removeEntity(std::uint64_t id);      // also drops annotations/corrections
  bool removeAnnotation(std::uint64_t id);
  const Shot* findShot(std::uint64_t id) const;
  const CaptureEntity* findEntity(std::uint64_t id) const;
  const std::vector<Shot>& shots() const { return shots_; }
  const std::vector<CaptureEntity>& entities() const { return entities_; }
  const std::vector<Annotation>& annotations() const { return annotations_; }
  const std::vector<MetricReference>& references() const { return references_; }
  IngestReport validate() const;

  // Manual corrections with undo/redo (correction list snapshots).
  CaptureResult applyCorrection(Correction c);  // replaces same entity+pointKey
  bool clearCorrection(std::uint64_t entityId, const std::string& pointKey = "");
  const std::vector<Correction>& corrections() const { return corrections_; }
  bool undoCorrection();
  bool redoCorrection();
  [[nodiscard]] bool canUndoCorrection() const { return !undo_.empty(); }
  [[nodiscard]] bool canRedoCorrection() const { return !redo_.empty(); }

  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
 private:
  std::vector<Shot> shots_;
  std::vector<CaptureEntity> entities_;
  std::vector<Annotation> annotations_;
  std::vector<MetricReference> references_;
  std::vector<Correction> corrections_;
  std::vector<std::vector<Correction>> undo_, redo_;
  std::uint64_t nextId_ = 1;
  void pushCorrectionUndo();
};

// ------------------------------------------------------------- camera geometry
struct CameraBasis { Vec3 right, up, forward; };
std::optional<CameraBasis> cameraBasis(const CameraPose& pose);  // nullopt if degenerate
// Project a world point into a shot. nullopt if behind camera / unposed.
// uv may fall outside 0..1 (point outside frame) — caller decides.
std::optional<Vec2> projectToShot(const Shot& shot, Vec3 world);
struct Ray { Vec3 origin, direction; };  // direction normalized
std::optional<Ray> rayForAnnotation(const Shot& shot, Vec2 uv);

struct Triangulation {
  bool ok = false; std::string error;
  Vec3 point; double residualRmsM = 0;   // RMS perpendicular distance to rays
  double maxRayAngleDeg = 0;             // widest angle between viewing rays
  int viewCount = 0; double confidence = 0;  // heuristic 0..1, see .cpp
};
// Least-squares closest point to >=2 rays. Rejects (near-)parallel ray sets.
Triangulation triangulate(const std::vector<Ray>& rays,
                          const std::vector<double>& weights = {});
// Single-view fallback: intersect one ray with the plane y = groundYM.
std::optional<Vec3> intersectGroundPlane(const Ray& ray, double groundYM);

// ------------------------------------------------------------- scale estimation
struct ScaleObservation { std::uint64_t referenceId = 0; std::string label;
  double measuredUnits = 0, knownLengthM = 0, impliedScale = 0;  // metres per unit
  double residualPct = 0; bool inlier = false; };
struct ScaleEstimate {
  bool ok = false; std::string error;
  double metresPerUnit = 1.0;      // multiply raw reconstruction by this
  bool assumedMetric = false;      // true when no reference: poses taken as metres
  double confidence = 0;
  std::vector<ScaleObservation> observations;
};
// Robust (median + MAD outlier rejection, then weighted mean of inliers).
ScaleEstimate estimateScale(const std::vector<ScaleObservation>& raw);
// Single-shot reference: metres-per-pixel at the reference depth, and the
// size of another segment at (assumed) the same depth. nullopt if unusable.
std::optional<double> metresPerPixelAtReference(const Shot& shot, const MetricReference& ref);
std::optional<double> estimateSegmentLengthM(const Shot& shot, const MetricReference& ref,
                                             Vec2 uvA, Vec2 uvB, double depthScale = 1.0);

// ------------------------------------------------------------- reconstruction
enum class PointMethod { Triangulated, GroundPlane, Manual, Unresolved };
const char* toString(PointMethod m);
struct PointEstimate {
  std::uint64_t entityId = 0; std::string key; PointRole role = PointRole::Center;
  bool resolved = false; Vec3 position;  // metres, post-scale, post-correction
  PointMethod method = PointMethod::Unresolved;
  int viewCount = 0; double residualRmsM = 0, confidence = 0;
  bool manuallyCorrected = false; std::string note;
};
struct EntityEstimate {
  std::uint64_t entityId = 0; std::string name; EntityKind kind = EntityKind::Generic;
  std::string fixtureRef;
  bool resolved = false;
  Vec3 center; Vec3 sizeM{0.4, 0.4, 0.4};
  double yawDeg = 0, pitchDeg = 0, lengthM = 0;  // truss/tower axis (EndA->EndB)
  std::optional<Vec3> endA, endB;
  Aabb bounds;
  double confidence = 0; bool manuallyCorrected = false, locked = false;
  std::vector<PointEstimate> points;
  std::vector<std::string> warnings;
};
struct Reconstruction {
  bool ok = false; std::string error;   // e.g. feature disabled
  ScaleEstimate scale;
  std::vector<EntityEstimate> entities;
  std::vector<std::string> warnings;
  [[nodiscard]] const EntityEstimate* find(std::uint64_t entityId) const;
  [[nodiscard]] int resolvedCount() const;
};
struct ReconstructOptions {
  bool applyCorrections = true;
  Vec3 scaleAnchor{0, 0, 0};   // scale is applied about this point
  double snapGridM = 0.0;      // >0: snap corrected/estimated centres to grid
};
// Full pipeline. Returns ok=false (no estimates) when the feature is disabled:
// camera capture must be opted into, never assumed.
Reconstruction reconstruct(const CaptureSession& session,
                           const ReconstructOptions& opt = {});

// ------------------------------------------------- export to Stage Designer
struct ExportProvenance { std::uint64_t objectId = 0, entityId = 0;
  double confidence = 0; bool manuallyCorrected = false; std::string source; };
struct ExportResult {
  bool ok = false; std::string error;
  modules::StageDesigner designer;      // merged into `into` copy, or fresh
  std::vector<ExportProvenance> provenance;
  std::vector<std::string> warnings;    // skipped entities and why
};
struct ExportOptions {
  bool mergeIntoExisting = true;   // false: start from an empty designer
  std::optional<double> minConfidence;  // default: session config value via caller
  bool lockManualObjects = true;   // manually corrected -> locked in designer
};
// Convert resolved estimates to Stage Designer objects (fixture placeholders,
// trusses, deck, backdrop/wings, LED wall...). Existing designer content is
// preserved when merging; capture never silently replaces the authored stage.
ExportResult exportToStageDesigner(const Reconstruction& rec,
                                   const modules::StageDesigner* into = nullptr,
                                   const ExportOptions& opt = {});

// ------------------------------------------------------------- AI geometry input
struct AiGeometryInput {
  GeometrySource primary = GeometrySource::StageDesigner;
  bool cameraEvaluated = false;   // false unless explicitly enabled
  std::vector<modules::StageObject> designerObjects;   // always the default truth
  std::vector<EntityEstimate> cameraEstimates;         // only if cameraEvaluated
  std::string note;
};
// The ONLY sanctioned way for AI features to consume camera geometry.
// Disabled/unopted => designer only, camera data not even looked at.
AiGeometryInput buildAiGeometryInput(const modules::StageDesigner& designer,
                                     const CaptureConfig& config,
                                     const Reconstruction* reconstruction = nullptr);

}  // namespace lumen::stagecapture
