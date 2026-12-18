#pragma once
// LUMEN stage3 — designer views depth (Stage Designer).
// Named orthographic views with per-view grid/clip/layer-visibility state,
// viewport pan/zoom-at-cursor/fit, split-pane layouts (single/2/3/quad),
// section clipping, scale-bar computation, view history (back/forward) and
// JSON persistence. Builds on stage2 ortho projections.
// Demo/visualization only. No physical output of any kind.
#include "lumen/modules/common.hpp"
#include "lumen/stage2/stage.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage3 {
using modules::Aabb;
using modules::Vec3;
using stage2::OrthoView;
using stage2::Vec2;

const char* toString(OrthoView v);
std::optional<OrthoView> orthoViewFromString(const std::string& s); // EN+IT

struct GridSettings {
  bool visible = true;
  double minorStepM = 0.25;
  int majorEvery = 4;              // major line every N minor steps
  bool snapToGrid = true;
  bool showRulers = true;
  bool showOriginAxes = true;
};

// Section/clip: keep only geometry on one side of a plane, plus optional
// near/far depth slab in the view direction (front/back clipping offsets).
struct ClipSettings {
  bool enabled = false;
  int axis = 1;                    // 0=x 1=y 2=z
  double positionM = 0;
  bool keepBelow = true;            // keep coordinate <= position
  double depthNearM = -1e9;        // in view-depth space, -inf = off
  double depthFarM = 1e9;
};
bool clipKeepsPoint(const ClipSettings& c, Vec3 p, OrthoView view);
bool clipKeepsBounds(const ClipSettings& c, const Aabb& b, OrthoView view); // any part kept
std::optional<Aabb> clipBounds(const ClipSettings& c, const Aabb& b);       // axis-plane part

struct ViewState {
  std::string name;
  OrthoView view = OrthoView::Top;
  Vec3 center{0, 0, 0};            // world point at viewport centre
  double scalePxPerM = 50;
  GridSettings grid;
  ClipSettings clip;
  std::vector<std::uint64_t> hiddenLayerIds; // per-view layer override
  bool showMeasurements = true;
  bool showLabels = true;
  bool liveOverlay = false;        // intensity/color overlay on the plot
};

class ViewBook {
 public:
  bool save(ViewState v);                       // upsert by name, rejects empty
  bool remove(const std::string& name);
  bool rename(const std::string& from, std::string to);
  bool duplicate(const std::string& name, std::string newName);
  const ViewState* find(const std::string& name) const;
  const std::vector<ViewState>& all() const { return views_; }
  std::vector<const ViewState*> search(const std::string& query) const;
  // Standard designer views fitted to scene bounds: Top/Front/Left/Right/
  // Back/Iso. Does not modify the book.
  std::vector<ViewState> standardViews(const Aabb& scene, double viewportWPx = 1200,
                                       double viewportHPx = 800) const;
  void addStandardViews(const Aabb& scene, double wPx = 1200, double hPx = 800);
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
 private:
  std::vector<ViewState> views_;
};

// ------------------------------------------------------------- viewport
// Screen <-> world mapping for one pane. Screen px origin top-left, y down;
// view-plane metres origin at centre, y up (stage2 projectOrtho space).
struct Viewport {
  ViewState state;
  double widthPx = 1200, heightPx = 800;
  static constexpr double kMinScale = 1.0;      // px per metre
  static constexpr double kMaxScale = 4000.0;
  [[nodiscard]] Vec2 centerPlaneM() const;      // centre in view-plane metres
  [[nodiscard]] Vec2 worldToScreen(Vec3 p) const;
  [[nodiscard]] Vec2 planeToScreen(Vec2 planeM) const;
  [[nodiscard]] Vec2 screenToPlane(Vec2 px) const;
  // Inverse at the centre depth (picking on the view plane through centre).
  [[nodiscard]] Vec3 screenToWorld(Vec2 px) const;
  void panByPx(double dxPx, double dyPx);       // drag content with cursor
  void zoomAtPx(Vec2 cursorPx, double factor);  // world under cursor stays put
  void setScale(double pxPerM);                 // clamped
  void fitBounds(const Aabb& bounds, double marginPx = 32);
  void centerOn(Vec3 p);
  // Visible rectangle in view-plane metres {min,max}.
  [[nodiscard]] std::pair<Vec2, Vec2> visiblePlaneRect() const;
  [[nodiscard]] double metresPerPixel() const { return 1.0 / state.scalePxPerM; }
};

// Scale bar: longest "nice" length (1/2/5x10^n m) fitting targetPx, with
// 5 subdivisions alternating filled/empty (classic plot scale bar).
struct ScaleBar {
  double totalM = 0; double totalPx = 0; int segments = 5;
  double segmentM = 0; std::string label;       // e.g. "5 m"
};
ScaleBar computeScaleBar(double scalePxPerM, double targetPx = 160);

// Audience/north indicator: direction of +Z (toward audience) in screen
// space for a view, degrees clockwise from screen-up; nullopt when +Z is
// perpendicular to the view plane (front/back views: use label instead).
std::optional<double> audienceDirectionDeg(OrthoView view);

// ---------------------------------------------------------- split layout
enum class SplitLayout { Single, TwoVertical, TwoHorizontal, ThreeMainLeft, Quad };
const char* toString(SplitLayout l);
struct PaneRect { double x = 0, y = 0, w = 0, h = 0; int index = 0; };
std::vector<PaneRect> splitPanes(SplitLayout layout, double widthPx, double heightPx,
                                 double gapPx = 4);
int paneAtPoint(const std::vector<PaneRect>& panes, Vec2 px); // -1 = gap/outside
// Default view assignment per layout (Quad = Top/Front/Left/Iso).
std::vector<OrthoView> defaultPaneViews(SplitLayout layout);

// --------------------------------------------------------- view history
// Browser-style back/forward over view states (bounded, dedupes repeats).
class ViewHistory {
 public:
  void push(ViewState v);
  std::optional<ViewState> back();
  std::optional<ViewState> forward();
  const ViewState* current() const;
  bool canBack() const { return index_ > 0; }
  bool canForward() const { return index_ + 1 < (int)entries_.size(); }
  size_t size() const { return entries_.size(); }
  void clear();
 private:
  std::vector<ViewState> entries_;
  int index_ = -1;
  static constexpr size_t kMax = 64;
};

} // namespace lumen::stage3
