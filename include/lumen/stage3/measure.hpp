#pragma once
// LUMEN stage3 — measurement tools depth (Stage Designer).
// Tape / polyline / area / angle / radius / clearance measurements, unit
// parsing+formatting (metric + imperial, IT decimal comma), dimension-line
// annotation geometry, chain dimensions, two-point scale calibration,
// ruler/grid generation and a persistent measurement book.
// Demo/visualization only: measurements describe the plot model, they are
// NOT rigging/structural certification. No physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience (stage2 convention).
#include "lumen/modules/common.hpp"
#include "lumen/stage2/stage.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage3 {
using modules::Aabb;
using modules::ColorRgb;
using modules::Vec3;
using stage2::OrthoView;
using stage2::Vec2;

// ------------------------------------------------------------------- units
enum class LengthUnit { Metre, Centimetre, Millimetre, Foot, Inch, FootInch };
const char* toString(LengthUnit u);
std::optional<LengthUnit> lengthUnitFromString(const std::string& s); // EN+IT aliases
double unitToMetres(LengthUnit u);            // FootInch -> foot factor
// "3.50 m" / "350 cm" / "10' 6\"" / "10 ft 6 in" / "2,5m" (IT comma).
// Bare number = metres. Rejects garbage, negatives only if allowNegative.
std::optional<double> parseLengthM(const std::string& text, bool allowNegative = false);
std::string formatLength(double metres, LengthUnit u = LengthUnit::Metre, int precision = 2);
std::string formatArea(double m2, LengthUnit u = LengthUnit::Metre, int precision = 2);
std::string formatAngleDeg(double deg, int precision = 1);

// ------------------------------------------------------------ measurements
enum class MeasureKind { Distance, Polyline, Area, Angle, Radius, Level, Clearance };
const char* toString(MeasureKind k);
std::optional<MeasureKind> measureKindFromString(const std::string& s);

struct DistanceResult {
  double lengthM = 0;          // 3D
  double horizontalM = 0;      // XZ plane
  double verticalM = 0;        // signed dy (b.y - a.y)
  double deltaXM = 0, deltaZM = 0;
  double bearingDeg = 0;       // azimuth in XZ: 0 = +Z (toward audience), CW seen from above
  double slopeDeg = 0;         // elevation angle of a->b
  Vec3 midpoint;
};
DistanceResult measureDistance(Vec3 a, Vec3 b);

struct PolylineResult {
  std::vector<double> segmentLengthsM;
  double totalM = 0;
  double closureErrorM = 0;    // |last-first| (0 when explicitly closed)
  Vec3 centroid;               // length-weighted
  Aabb bounds;
};
PolylineResult measurePolyline(const std::vector<Vec3>& pts, bool closed = false);

struct AreaResult {
  double areaM2 = 0;           // projected on the view plane (shoelace)
  double perimeterM = 0;       // 3D perimeter of the closed ring
  Vec3 centroid;               // polygon centroid lifted back to 3D (mean depth)
  bool selfIntersecting = false; // bow-tie detection in projection
  bool valid = false;          // >=3 pts and non-degenerate area
};
AreaResult measureArea(const std::vector<Vec3>& pts, OrthoView view = OrthoView::Top);

// Angle at vertex between a-vertex and b-vertex, degrees [0,180].
double measureAngleDeg(Vec3 a, Vec3 vertex, Vec3 b);
// Signed angle in a view plane, degrees (-180,180], CCW in screen space.
double measureSignedAngleDeg(Vec3 a, Vec3 vertex, Vec3 b, OrthoView view);

struct RadiusResult {
  bool valid = false;          // false when points are (near-)collinear
  Vec3 center; double radiusM = 0, diameterM = 0, circumferenceM = 0;
  double arcDeg = 0;           // minor arc a..c through b side, degrees
};
// Circumcircle of 3 points (full 3D).
RadiusResult measureRadius(Vec3 a, Vec3 b, Vec3 c);

// Height/level check against a datum (e.g. stage deck = 0).
struct LevelResult { double heightM = 0; double deltaFromDatumM = 0; bool aboveDatum = true; };
LevelResult measureLevel(Vec3 p, double datumYM = 0);

// Minimum clearance between two boxes (0 when overlapping, overlap depth <0
// reported separately so a clash is never silently "0 gap").
struct ClearanceResult {
  double gapM = 0;             // Euclidean min distance, 0 if touching/overlapping
  double overlapDepthM = 0;    // >0 only when boxes interpenetrate (min axis)
  Vec3 closestOnA, closestOnB;
  bool overlapping = false;
};
ClearanceResult measureClearance(const Aabb& a, const Aabb& b);
double pointToSegmentM(Vec3 p, Vec3 a, Vec3 b, Vec3* closest = nullptr);
double pointToPolylineM(Vec3 p, const std::vector<Vec3>& pts, int* segIndex = nullptr);

// ------------------------------------------------------- measurement book
struct Measurement {
  std::uint64_t id = 0;
  MeasureKind kind = MeasureKind::Distance;
  std::string label;
  std::vector<Vec3> points;
  bool closed = false;
  bool visible = true;
  bool locked = false;
  std::uint64_t layerId = 0;   // 0 = unassigned (layers.hpp owns the stack)
  ColorRgb color{0.13, 0.83, 0.93}; // cyan annotation
  OrthoView view = OrthoView::Top;  // plane the measurement was authored in
  // Derived values, recomputed by refresh() — never trusted from disk.
  double primaryValue = 0;     // length m / area m2 / angle deg / radius m
  std::string display;         // formatted with the book's unit at refresh time
  void refresh(LengthUnit unit = LengthUnit::Metre);
  [[nodiscard]] bool valid() const; // enough points for its kind, finite
};

class MeasurementBook {
 public:
  // Adds (assigns id when 0, auto-labels "M1".. when empty). Rejects invalid.
  std::optional<std::uint64_t> add(Measurement m, std::string* error = nullptr);
  bool remove(std::uint64_t id);                 // locked measurements refuse
  bool rename(std::uint64_t id, std::string label);
  bool setVisible(std::uint64_t id, bool v);
  bool setLocked(std::uint64_t id, bool v);
  bool setLayer(std::uint64_t id, std::uint64_t layerId);
  void clearUnlocked();
  const Measurement* find(std::uint64_t id) const;
  const std::vector<Measurement>& all() const { return items_; }
  std::vector<const Measurement*> search(const std::string& query) const; // label/kind, ci
  std::vector<const Measurement*> visibleInLayer(std::uint64_t layerId) const;
  double totalLengthM() const;                   // Distance+Polyline kinds only
  Aabb bounds(bool visibleOnly = true) const;
  void refreshAll(LengthUnit unit);
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
 private:
  std::vector<Measurement> items_;
  std::uint64_t nextId_ = 1;
};

// Tape-measure interaction state machine (click points, undo, finish/cancel).
enum class TapeState { Idle, Placing };
class TapeMeasure {
 public:
  void begin(MeasureKind kind = MeasureKind::Distance);
  // Returns false when the point is a duplicate of the previous one.
  bool addPoint(Vec3 p);
  bool undoPoint();
  bool redoPoint();
  void cancel();
  [[nodiscard]] TapeState state() const { return state_; }
  [[nodiscard]] const std::vector<Vec3>& points() const { return pts_; }
  [[nodiscard]] bool canFinish() const;          // enough points for kind
  // Live preview value with a rubber-band cursor point appended.
  double previewValue(Vec3 cursor) const;
  std::optional<Measurement> finish(std::string label = ""); // -> Idle
 private:
  TapeState state_ = TapeState::Idle;
  MeasureKind kind_ = MeasureKind::Distance;
  std::vector<Vec3> pts_, redo_;
};

// ------------------------------------------------- dimension annotations
// 2D (view-plane metres) dimension line geometry ready to draw/print.
struct DimensionAnnotation {
  Vec2 extA0, extA1, extB0, extB1;   // extension lines (gap at measured point)
  Vec2 lineA, lineB;                 // dimension line endpoints
  std::vector<Vec2> arrowA, arrowB;  // filled arrowhead polygons (3 pts)
  Vec2 labelPos; double labelAngleDeg = 0; // normalized to readable [-90,90]
  double lengthM = 0; std::string label;
  bool arrowsOutside = false;        // short dimension: arrows flipped out
};
struct DimensionStyle {
  double offsetM = 0.6;        // distance from measured segment
  double extensionGapM = 0.08;
  double extensionOverrunM = 0.12;
  double arrowLengthM = 0.18;
  double arrowWidthM = 0.06;
  LengthUnit unit = LengthUnit::Metre;
  int precision = 2;
};
// side: +1 = left of a->b in screen space, -1 = right.
DimensionAnnotation dimensionAnnotation(Vec2 a, Vec2 b, int side = +1,
                                        const DimensionStyle& style = {});
DimensionAnnotation dimensionAnnotation3d(Vec3 a, Vec3 b, OrthoView view, int side = +1,
                                          const DimensionStyle& style = {});

// Chain (running) dimensions along one axis: sorts, dedupes closer than
// minGapM, emits one annotation per bay plus optional overall dimension.
struct ChainDimension {
  std::vector<double> stationsM;              // sorted unique positions
  std::vector<DimensionAnnotation> bays;
  std::optional<DimensionAnnotation> overall;
};
ChainDimension chainDimensions(std::vector<double> positionsM, double fixedCoordM,
                               bool horizontal = true, double minGapM = 0.01,
                               const DimensionStyle& style = {});

// --------------------------------------------------- calibration & rulers
// Two-point scale calibration from a reference image/plan: known real length
// between two pixel points -> pixels per metre. Degenerate input rejected.
struct ScaleCalibration {
  bool valid = false; double pxPerMetre = 0; double metresPerPx = 0;
  double referenceM = 0, referencePx = 0;
};
ScaleCalibration calibrateScale(Vec2 pxA, Vec2 pxB, double knownMetres);
double pxToMetres(const ScaleCalibration& c, double px);
double metresToPx(const ScaleCalibration& c, double m);

// "Nice" ruler step (1/2/5 x 10^n metres) so ticks are >= minTickPx apart.
double niceStepM(double pxPerMetre, double minTickPx = 48);
struct RulerTick { double positionM = 0; double positionPx = 0; std::string label; bool major = false; };
// Ticks covering [startM,endM] at the nice step (minor = step/5 when roomy).
std::vector<RulerTick> rulerTicks(double startM, double endM, double pxPerMetre,
                                  LengthUnit unit = LengthUnit::Metre);
struct GridLine { double positionM = 0; bool major = false; };
std::vector<GridLine> gridLines(double startM, double endM, double minorStepM, int majorEvery = 5);

// Snap a dragged measure point: grid first, then angle increments around an
// anchor (tape-measure constraint), documented priority angle > grid when
// both are within threshold of the raw point.
struct MeasureSnapSettings {
  double gridM = 0.05; bool useGrid = true;
  double angleStepDeg = 15; bool useAngle = true;
  double thresholdM = 0.12;
};
Vec3 snapMeasurePoint(Vec3 raw, std::optional<Vec3> anchor, OrthoView view,
                      const MeasureSnapSettings& s = {});

} // namespace lumen::stage3
