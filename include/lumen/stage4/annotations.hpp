#pragma once
// LUMEN stage4 — plot annotations (Stage Designer depth 4).
// Text notes, leader callouts, arrows, flag symbols, highlight shapes,
// revision clouds and freehand strokes on the lighting plot; attachment to
// plot objects, per-view visibility, hit-testing, search/filter, numbering,
// SVG fragment export, CSV + JSON persistence.
// Demo/visualization only. Coordinates: metres (stage2 convention); text
// metrics are a deterministic estimate for layout/hit-test, not font shaping.
#include "lumen/modules/common.hpp"
#include "lumen/stage2/stage.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage4 {
using modules::Aabb;
using modules::ColorRgb;
using modules::Vec3;
using stage2::OrthoView;
using stage2::Vec2;

enum class AnnotationKind { Text, Callout, Arrow, Flag, HighlightRect,
                            HighlightCircle, RevisionCloud, Freehand, NoteBox };
const char* toString(AnnotationKind k);
std::optional<AnnotationKind> annotationKindFromString(const std::string& s);

// Which ortho views an annotation shows in (bitmask).
enum ViewMask : unsigned {
  ViewNone = 0, ViewTop = 1, ViewFront = 2, ViewBack = 4, ViewLeft = 8,
  ViewRight = 16, ViewBottom = 32, ViewIso = 64, ViewAll = 127
};
unsigned viewMaskFor(OrthoView v);
std::string viewMaskName(unsigned mask);
std::optional<unsigned> viewMaskFromString(const std::string& s); // "top,front"/"all"

struct PlotAnnotation {
  std::uint64_t id = 0;
  AnnotationKind kind = AnnotationKind::Text;
  std::string text;                   // label / note body (Flag: short tag)
  Vec3 anchor;                        // world anchor (leader target for Callout)
  Vec3 labelPos;                      // world label position (Callout/Text)
  std::vector<Vec3> points;           // Arrow: [from,to]; shapes: corners/ring;
                                      // Freehand/RevisionCloud: polyline
  std::uint64_t attachedObjectId = 0; // fixture/hang/focus id, 0 = free
  Vec3 attachOffset;                  // anchor = object pos + offset when attached
  unsigned views = ViewAll;
  std::uint64_t layerId = 0;          // stage3 layers link, 0 = unassigned
  int zOrder = 0;
  ColorRgb color{0.95, 0.80, 0.25};
  double fontSizePt = 11;
  double rotationDeg = 0;             // label rotation in its view plane
  double lineWidthM = 0.02;           // stroke width in plot metres
  bool visible = true, locked = false, resolved = false;
  std::string author;
  std::string category;               // e.g. "rigging", "focus", "safety", "note"
  int revision = 1;
  [[nodiscard]] bool valid() const;
  // Estimated label size in plot metres at a given plot scale (pt -> m via
  // 1pt = 0.3528mm on paper, divided by scale01 e.g. 0.02 for 1:50).
  [[nodiscard]] Vec2 labelSizeM(double plotScale01 = 0.02) const;
  [[nodiscard]] Aabb bounds(double plotScale01 = 0.02) const;
};

struct AnnotationFilter {
  std::string text;                   // ci substring over text/category/author
  std::optional<AnnotationKind> kind;
  std::string category;               // ci exact-ish substring, empty = any
  std::optional<OrthoView> view;      // only annotations visible in this view
  bool onlyUnresolved = false, onlyVisible = false;
  std::uint64_t attachedObjectId = 0; // 0 = any
};

class AnnotationBook {
 public:
  bool add(PlotAnnotation a);         // assigns id; Flag auto-numbers text if empty
  bool remove(std::uint64_t id);
  PlotAnnotation* get(std::uint64_t id);
  const PlotAnnotation* get(std::uint64_t id) const;
  const std::vector<PlotAnnotation>& all() const { return items_; }
  // Sorted for drawing: layer, then zOrder, then id (stable).
  std::vector<const PlotAnnotation*> drawOrder(std::optional<OrthoView> view = std::nullopt) const;
  std::vector<const PlotAnnotation*> filter(const AnnotationFilter& f) const;

  // Convenience constructors (return new id, 0 on invalid input).
  std::uint64_t addText(Vec3 pos, std::string text, std::string category = "note");
  std::uint64_t addCallout(Vec3 anchor, Vec3 labelPos, std::string text,
                           std::uint64_t attachedObjectId = 0);
  std::uint64_t addArrow(Vec3 from, Vec3 to, std::string text = "");
  std::uint64_t addFlag(Vec3 pos, std::string tag = ""); // auto "1","2",...
  std::uint64_t addHighlightRect(Vec3 cornerA, Vec3 cornerB, std::string text = "");
  std::uint64_t addHighlightCircle(Vec3 center, double radiusM, std::string text = "");

  int move(const std::vector<std::uint64_t>& ids, Vec3 delta, bool includeLocked = false);
  int setResolved(const std::vector<std::uint64_t>& ids, bool resolved);
  // Follow attached objects: caller supplies current object positions;
  // annotations whose object vanished keep their last anchor and are counted
  // in the return of dangling() instead of being deleted silently.
  int refreshAttachments(const std::vector<std::pair<std::uint64_t, Vec3>>& objectPositions);
  std::vector<std::uint64_t> dangling(
      const std::vector<std::pair<std::uint64_t, Vec3>>& objectPositions) const;
  // Renumber flags in draw order ("1".."N"), skipping locked.
  int renumberFlags();

  // Hit test in a view: topmost (last in draw order) annotation whose label
  // box / shape / stroke (within toleranceM) contains the world point
  // projected into `view`. Returns id or 0.
  std::uint64_t hitTest(Vec3 worldPoint, OrthoView view, double toleranceM = 0.10,
                        double plotScale01 = 0.02) const;
  Aabb bounds(std::optional<OrthoView> view = std::nullopt) const;
  std::vector<std::string> categories() const; // sorted unique

  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string toCsv() const;
  // Deterministic SVG fragment (elements only, no <svg> wrapper) projecting
  // annotations into `view` with a stage3-style fit. Text is XML-escaped.
  std::string toSvgFragment(OrthoView view, const stage2::ViewFit& fit) const;

 private:
  std::vector<PlotAnnotation> items_;
  std::uint64_t nextId_ = 1;
};

std::string xmlEscape(const std::string& s);

} // namespace lumen::stage4
