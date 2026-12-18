#pragma once
// LUMEN stage2 — parametric stage construction depth (wave 3).
// Demo/visualization only: load annotations are VISUAL labels, never a
// structural/rigging calculation. No physical output of any kind.
// Coordinates: metres, right-handed, x right, y up, z toward audience
// (same convention as lumen::modules).
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage2 {
using modules::Aabb;
using modules::ColorRgb;
using modules::Transform;
using modules::Vec3;

struct Vec2 { double x = 0, y = 0; Vec2 operator+(Vec2 o) const { return {x+o.x,y+o.y}; }
  Vec2 operator-(Vec2 o) const { return {x-o.x,y-o.y}; } Vec2 operator*(double s) const { return {x*s,y*s}; }
  double length() const; };

// ------------------------------------------------------------------ truss
enum class TrussMemberKind { Chord, Brace, EndFrame, Connector, CornerStub };
struct TrussMember { TrussMemberKind kind; Vec3 from, to; double radiusM = 0.025;
  [[nodiscard]] double lengthM() const { return (to-from).length(); } };

struct BoxTrussParams {
  double lengthM = 3.0;
  double sectionWM = 0.30, sectionHM = 0.30;   // outer section
  double chordDiaM = 0.050, braceDiaM = 0.025;
  double bayLengthM = 0.50;                    // brace pitch target
  bool endFrames = true, connectors = true;
  double massPerMetreKg = 6.5;                 // nominal, annotation only
};
struct TrussSegment {
  BoxTrussParams params; Transform transform{}; // local axis = +X along length
  std::vector<TrussMember> members;             // world-space endpoints
  Aabb bounds; double tubeLengthM = 0, nominalMassKg = 0; int bayCount = 0;
};
// Straight box truss from origin along +X, then transformed.
TrussSegment generateBoxTruss(const BoxTrussParams& p, const Transform& t = {});
// Greedy stock-length split (descending stock), remainder reported.
struct StockSplit { std::vector<double> piecesM; double remainderM = 0; };
StockSplit splitIntoStock(double totalM, std::vector<double> stockM = {3,2,1,0.5,0.25});

enum class CornerKind { TwoWay90, ThreeWayT, FourWayCross, SixWayCube, TwoWayStraight };
struct TrussCorner { CornerKind kind; std::vector<Vec3> stubDirections; // unit, local
  std::vector<TrussMember> members; Aabb bounds; };
TrussCorner generateCorner(CornerKind k, const BoxTrussParams& section, double stubLengthM = 0.5,
                           const Transform& t = {});

// Visual-only load annotation (NOT structural engineering).
struct LoadAnnotation { Vec3 position; double massKg = 0; std::string label;
  ColorRgb color{0.2,0.9,0.4}; double severity01 = 0; // vs. user-set visual threshold
  std::string disclaimer = "visual annotation only - not a rigging calculation"; };
LoadAnnotation annotateLoad(Vec3 pos, double massKg, std::string label,
                            double visualWarnKg = 100.0, double visualMaxKg = 250.0);

// Polyline run: straight segments between waypoints + a corner at each
// interior vertex. Returns segments and corners in world space.
struct TrussRun { std::vector<TrussSegment> segments; std::vector<TrussCorner> corners;
  Aabb bounds; double totalLengthM = 0, nominalMassKg = 0; };
TrussRun generateTrussRun(const std::vector<Vec3>& waypoints, const BoxTrussParams& p);

// ---------------------------------------------------------- stage elements
enum class ElementKind { Pedana /*platform/riser*/, Scala /*stairs*/, Rampa /*ramp*/,
                         Quinta /*wing/flat*/, Fondale /*backdrop*/, GenericBox };
const char* toString(ElementKind k);
std::optional<ElementKind> elementKindFromString(const std::string& s); // IT + EN names

struct ElementParams {
  double widthM = 2.0, depthM = 1.0, heightM = 0.4; // footprint + top height
  double thicknessM = 0.05;                          // deck/panel thickness
  int legs = 4;                                      // pedana
  double treadDepthM = 0.28;                         // scala target
  int pleats = 12;                                   // fondale curtain folds
  bool framed = true;                                // quinta/fondale frame
};
struct BoxPart { std::string name; Vec3 center; Vec3 sizeM; double rotationYDeg = 0;
  ColorRgb color{0.35,0.36,0.42}; };
struct StageElement {
  ElementKind kind; ElementParams params; Transform transform{};
  std::vector<BoxPart> parts; Aabb bounds;       // parts/bounds in world space
  double topHeightM = 0;                          // walkable top (0 = vertical)
  int stepCount = 0; double riserM = 0, treadM = 0;   // scala
  double slopeDeg = 0, slopeLengthM = 0;              // rampa
  double footprintAreaM2 = 0;
};
StageElement generateElement(ElementKind k, const ElementParams& p, const Transform& t = {});
struct ElementCatalogEntry { ElementKind kind; std::string nameIt, nameEn; ElementParams defaults;
  std::string description; };
std::vector<ElementCatalogEntry> elementCatalog();
std::optional<ElementCatalogEntry> findElement(const std::string& query); // IT/EN, ci substring

// ------------------------------------------------------------------ prefab
struct PrefabItem { ElementKind kind = ElementKind::GenericBox; std::string name;
  Transform local{}; ElementParams params{}; bool isTruss = false; BoxTrussParams truss{}; };
struct Prefab { std::string name; std::string description; std::vector<PrefabItem> items; };
struct PlacedPrefabItem { std::string name; ElementKind kind; bool isTruss = false;
  Transform world{}; std::optional<StageElement> element; std::optional<TrussSegment> truss; };
struct PrefabInstance { std::string prefabName; std::vector<PlacedPrefabItem> items; Aabb bounds; };
// Instantiate; mirrorX flips local x (and negates yaw) for symmetric builds.
PrefabInstance instantiatePrefab(const Prefab& pf, const Transform& at, bool mirrorX = false);
std::vector<Prefab> builtinPrefabs(); // drum riser, goalpost, backdrop+wings, stair+deck
std::string prefabToJson(const Prefab& pf);
std::optional<Prefab> prefabFromJson(const std::string& text, std::string* error = nullptr);

// ------------------------------------------------------- anchor / snap solver
enum class AnchorKind { Corner, EdgeMid, Center, Top, HangPoint, Custom };
struct AnchorPoint { std::uint64_t objectId = 0; std::string name; AnchorKind kind = AnchorKind::Custom;
  Vec3 world; Vec3 normal{0,1,0}; };
// Anchors of an axis-aligned box (8 corners, 6 face centres, top centre hang point).
std::vector<AnchorPoint> boxAnchors(std::uint64_t objectId, const Aabb& b, bool hangPoint = false);

struct SnapSettings { double gridM = 0.25; double thresholdM = 0.15; double angleStepDeg = 15;
  bool useGrid = true, useAnchors = true, useAxisLines = true; };
enum class SnapSource { None, Grid, Anchor, AxisLine };
struct SnapResult { Vec3 point; SnapSource source = SnapSource::None; double distanceM = 0;
  std::string anchorName; std::uint64_t anchorObjectId = 0;
  std::vector<std::pair<Vec3,Vec3>> guides; }; // guide line segments for display
// Best snap for a dragged point: nearest anchor within threshold wins over
// axis-line alignment, which wins over plain grid (documented priority when
// distances are comparable: anchor distance is discounted by 0.5).
SnapResult solveSnap(Vec3 dragged, const std::vector<AnchorPoint>& anchors,
                     const SnapSettings& s = {});
double snapAngle(double deg, double stepDeg);           // nearest multiple, (-180,180]
Transform snapTransform(const Transform& t, const SnapSettings& s = {});
// Translation that makes anchor A coincide with anchor B (rigid move).
Vec3 alignTranslation(const AnchorPoint& moving, const AnchorPoint& target);
// Iteratively satisfy coincidence constraints between named anchor pairs on
// movable objects (Gauss-Seidel, fixed objects never move). Returns residual.
struct Coincidence { std::uint64_t aObj, bObj; Vec3 aLocal, bLocal; bool aFixed=false, bFixed=false; };
double solveCoincidences(std::vector<std::pair<std::uint64_t,Vec3>>& positions,
                         const std::vector<Coincidence>& cons, int iterations = 64);

// ------------------------------------------------------------- distribution
struct Placement { Vec3 position; double rotationYDeg = 0; int index = 0; };
std::vector<Placement> distributeLinear(Vec3 start, Vec3 step, int count);
std::vector<Placement> distributeSpan(Vec3 a, Vec3 b, int count); // endpoints inclusive
enum class ArcFacing { Outward, Inward, Tangent, Fixed };
std::vector<Placement> distributeArc(Vec3 center, double radiusM, double startDeg,
                                     double endDeg, int count, ArcFacing facing = ArcFacing::Inward,
                                     double fixedYawDeg = 0);
std::vector<Placement> distributeCircle(Vec3 center, double radiusM, int count,
                                        ArcFacing facing = ArcFacing::Inward, double phaseDeg = 0);
std::vector<Placement> distributeGrid(Vec3 origin, int cols, int rows, double dxM, double dzM,
                                      bool serpentine = false);
std::vector<Placement> distributePolyline(const std::vector<Vec3>& path, int count); // arc-length even
std::vector<Placement> mirrorPlacements(const std::vector<Placement>& in, double mirrorX = 0);

// ------------------------------------------------- orthographic projections
enum class OrthoView { Top, Front, Back, Left, Right, Bottom, Isometric };
struct OrthoBasis { Vec3 u, v, depth; }; // screen x, screen y, toward viewer
OrthoBasis orthoBasis(OrthoView view);
struct Projected { Vec2 screen; double depth = 0; };
Projected projectOrtho(Vec3 p, OrthoView view);
Vec3 unprojectOrtho(Vec2 screen, double depth, OrthoView view);
// Fit world bounds into a viewport (px) preserving aspect; returns scale+offset.
struct ViewFit { double scalePxPerM = 50; Vec2 offsetPx; OrthoView view = OrthoView::Top; };
ViewFit fitOrtho(const Aabb& bounds, OrthoView view, double viewportWPx, double viewportHPx,
                 double marginPx = 24);
Vec2 applyFit(const ViewFit& f, Vec3 p);
Vec3 pickOrtho(const ViewFit& f, Vec2 px, double depth); // inverse of applyFit at depth
// Dimension annotation between two points in a view (length + label anchor).
struct DimensionLine { Vec2 a, b; Vec2 labelPos; double lengthM = 0; std::string label; };
DimensionLine dimensionLine(Vec3 a, Vec3 b, OrthoView view, const ViewFit& fit);

// ------------------------------------------------------------ saved cameras
struct Camera2 { std::string name; Vec3 position{0,2,12}, target{0,1.5,0};
  double fovDeg = 45, rollDeg = 0;
  [[nodiscard]] Vec3 forward() const { return (target-position).normalized(); }
  [[nodiscard]] double distanceM() const { return (target-position).length(); } };
class CameraBook {
 public:
  bool save(Camera2 cam);                    // upsert by name, rejects empty name
  bool remove(const std::string& name);
  const Camera2* find(const std::string& name) const;
  const std::vector<Camera2>& all() const { return cams_; }
  std::vector<Camera2> standardViews(const Aabb& scene) const; // FOH/top/front/side/iso fitted
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
 private: std::vector<Camera2> cams_;
};
// Smooth move between cameras: smoothstep easing, fov/roll lerped.
Camera2 interpolateCamera(const Camera2& a, const Camera2& b, double t01);
Camera2 orbitCamera(const Camera2& c, double yawDeg, double pitchDeg); // around target, pitch clamped
Camera2 dollyCamera(const Camera2& c, double factor);                  // >1 closer
Camera2 panCamera(const Camera2& c, double rightM, double upM);
// Perspective projection of a point through a camera (NDC + depth); nullopt behind.
struct PerspectivePoint { Vec2 ndc; double depthM = 0; };
std::optional<PerspectivePoint> projectPerspective(const Camera2& c, Vec3 p, double aspect = 16.0/9.0);

} // namespace lumen::stage2
