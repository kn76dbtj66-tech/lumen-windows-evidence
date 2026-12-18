// LUMEN stage3 — designer views. Demo/visualization only.
#include "lumen/stage3/views.hpp"
#include "detail_json.hpp"
#include "lumen/stage3/measure.hpp" // niceStepM / formatLength
#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::stage3 {
namespace {
std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}
std::string trim(const std::string& s) {
  size_t a = 0, b = s.size();
  while (a < b && std::isspace((unsigned char)s[a])) ++a;
  while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}
double axisCoord(Vec3 p, int axis) { return axis == 0 ? p.x : axis == 1 ? p.y : p.z; }
} // namespace

const char* toString(OrthoView v) {
  switch (v) {
    case OrthoView::Top: return "top";
    case OrthoView::Front: return "front";
    case OrthoView::Back: return "back";
    case OrthoView::Left: return "left";
    case OrthoView::Right: return "right";
    case OrthoView::Bottom: return "bottom";
    case OrthoView::Isometric: return "isometric";
  }
  return "top";
}
std::optional<OrthoView> orthoViewFromString(const std::string& sIn) {
  std::string s = lower(trim(sIn));
  for (auto v : {OrthoView::Top, OrthoView::Front, OrthoView::Back, OrthoView::Left,
                 OrthoView::Right, OrthoView::Bottom, OrthoView::Isometric})
    if (s == toString(v)) return v;
  if (s == "pianta" || s == "dall'alto") return OrthoView::Top;
  if (s == "fronte" || s == "prospetto") return OrthoView::Front;
  if (s == "retro") return OrthoView::Back;
  if (s == "sinistra") return OrthoView::Left;
  if (s == "destra") return OrthoView::Right;
  if (s == "iso" || s == "assonometrica") return OrthoView::Isometric;
  return std::nullopt;
}

// ------------------------------------------------------------------- clip
bool clipKeepsPoint(const ClipSettings& c, Vec3 p, OrthoView view) {
  if (!c.enabled) return true;
  double coord = axisCoord(p, std::clamp(c.axis, 0, 2));
  if (c.keepBelow ? coord > c.positionM : coord < c.positionM) return false;
  double depth = stage2::projectOrtho(p, view).depth;
  return depth >= c.depthNearM && depth <= c.depthFarM;
}
bool clipKeepsBounds(const ClipSettings& c, const Aabb& b, OrthoView view) {
  if (!c.enabled || !b.valid) return true;
  // Any corner kept, or the box straddles the plane/slab.
  for (double x : {b.min.x, b.max.x})
    for (double y : {b.min.y, b.max.y})
      for (double z : {b.min.z, b.max.z})
        if (clipKeepsPoint(c, {x, y, z}, view)) return true;
  int axis = std::clamp(c.axis, 0, 2);
  double lo = axisCoord(b.min, axis), hi = axisCoord(b.max, axis);
  bool straddlesPlane = lo <= c.positionM && hi >= c.positionM;
  return straddlesPlane;
}
std::optional<Aabb> clipBounds(const ClipSettings& c, const Aabb& b) {
  if (!b.valid) return std::nullopt;
  if (!c.enabled) return b;
  Aabb out = b;
  int axis = std::clamp(c.axis, 0, 2);
  double& lo = axis == 0 ? out.min.x : axis == 1 ? out.min.y : out.min.z;
  double& hi = axis == 0 ? out.max.x : axis == 1 ? out.max.y : out.max.z;
  if (c.keepBelow) hi = std::min(hi, c.positionM);
  else lo = std::max(lo, c.positionM);
  if (hi < lo) return std::nullopt;
  return out;
}

// --------------------------------------------------------------- view book
bool ViewBook::save(ViewState v) {
  v.name = trim(v.name);
  if (v.name.empty() || !std::isfinite(v.scalePxPerM) || v.scalePxPerM <= 0) return false;
  for (auto& e : views_)
    if (lower(e.name) == lower(v.name)) { e = std::move(v); return true; }
  views_.push_back(std::move(v));
  return true;
}
bool ViewBook::remove(const std::string& name) {
  for (size_t i = 0; i < views_.size(); ++i)
    if (lower(views_[i].name) == lower(trim(name))) {
      views_.erase(views_.begin() + long(i)); return true;
    }
  return false;
}
bool ViewBook::rename(const std::string& from, std::string to) {
  to = trim(to);
  if (to.empty()) return false;
  const ViewState* clash = find(to);
  const ViewState* src = find(from);
  if (!src || (clash && clash != src)) return false;
  for (auto& e : views_)
    if (lower(e.name) == lower(trim(from))) { e.name = to; return true; }
  return false;
}
bool ViewBook::duplicate(const std::string& name, std::string newName) {
  const ViewState* src = find(name);
  if (!src || find(newName)) return false;
  ViewState copy = *src; copy.name = trim(newName);
  return save(std::move(copy));
}
const ViewState* ViewBook::find(const std::string& name) const {
  std::string q = lower(trim(name));
  for (const auto& e : views_) if (lower(e.name) == q) return &e;
  return nullptr;
}
std::vector<const ViewState*> ViewBook::search(const std::string& query) const {
  std::string q = lower(query);
  std::vector<const ViewState*> out;
  for (const auto& e : views_)
    if (q.empty() || lower(e.name).find(q) != std::string::npos ||
        std::string(toString(e.view)).find(q) != std::string::npos)
      out.push_back(&e);
  return out;
}
std::vector<ViewState> ViewBook::standardViews(const Aabb& scene, double wPx, double hPx) const {
  std::vector<ViewState> out;
  struct Def { const char* name; OrthoView view; };
  for (Def d : {Def{"Top (Pianta)", OrthoView::Top}, {"Front (Fronte)", OrthoView::Front},
                {"Left (Sinistra)", OrthoView::Left}, {"Right (Destra)", OrthoView::Right},
                {"Back (Retro)", OrthoView::Back}, {"Isometric", OrthoView::Isometric}}) {
    Viewport vp; vp.widthPx = wPx; vp.heightPx = hPx;
    vp.state.name = d.name; vp.state.view = d.view;
    if (scene.valid) vp.fitBounds(scene);
    out.push_back(vp.state);
  }
  return out;
}
void ViewBook::addStandardViews(const Aabb& scene, double wPx, double hPx) {
  for (auto& v : standardViews(scene, wPx, hPx)) save(std::move(v));
}
std::string ViewBook::toJson() const {
  using namespace detail;
  std::string s = "{\"version\":1,\"views\":[";
  bool first = true;
  for (const auto& v : views_) {
    if (!first) s += ',';
    first = false;
    s += "{\"name\":" + jsonStr(v.name) + ",\"view\":" + jsonStr(toString(v.view)) +
         ",\"center\":[" + jsonNum(v.center.x) + "," + jsonNum(v.center.y) + "," +
         jsonNum(v.center.z) + "],\"scalePxPerM\":" + jsonNum(v.scalePxPerM) +
         ",\"grid\":{\"visible\":" + (v.grid.visible ? "true" : "false") +
         ",\"minorStepM\":" + jsonNum(v.grid.minorStepM) +
         ",\"majorEvery\":" + jsonNum(v.grid.majorEvery) +
         ",\"snap\":" + (v.grid.snapToGrid ? "true" : "false") +
         ",\"rulers\":" + (v.grid.showRulers ? "true" : "false") + "}" +
         ",\"clip\":{\"enabled\":" + (v.clip.enabled ? "true" : "false") +
         ",\"axis\":" + jsonNum(v.clip.axis) +
         ",\"positionM\":" + jsonNum(v.clip.positionM) +
         ",\"keepBelow\":" + (v.clip.keepBelow ? "true" : "false") + "}" +
         ",\"hiddenLayerIds\":[";
    bool fh = true;
    for (auto id : v.hiddenLayerIds) {
      if (!fh) s += ',';
    fh = false;
      s += jsonNum(double(id));
    }
    s += "],\"showMeasurements\":" + std::string(v.showMeasurements ? "true" : "false") +
         ",\"showLabels\":" + (v.showLabels ? "true" : "false") +
         ",\"liveOverlay\":" + (v.liveOverlay ? "true" : "false") + "}";
  }
  return s + "]}";
}
bool ViewBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root) return false;
  const auto* arr = root->find("views");
  if (!arr || arr->type != detail::Json::Type::Arr) {
    if (error) *error = "missing views array";
    return false;
  }
  ViewBook tmp;
  for (const auto& jv : arr->arr) {
    ViewState v;
    v.name = jv.getStr("name");
    auto view = orthoViewFromString(jv.getStr("view", "top"));
    if (!view) { if (error) *error = "unknown view kind";
    return false; }
    v.view = *view;
    if (const auto* c = jv.find("center"); c && c->arr.size() == 3)
      v.center = {c->arr[0].num, c->arr[1].num, c->arr[2].num};
    v.scalePxPerM = jv.getNum("scalePxPerM", 50);
    if (const auto* g = jv.find("grid")) {
      v.grid.visible = g->getBool("visible", true);
      v.grid.minorStepM = g->getNum("minorStepM", 0.25);
      v.grid.majorEvery = int(g->getNum("majorEvery", 4));
      v.grid.snapToGrid = g->getBool("snap", true);
      v.grid.showRulers = g->getBool("rulers", true);
    }
    if (const auto* c = jv.find("clip")) {
      v.clip.enabled = c->getBool("enabled");
      v.clip.axis = int(c->getNum("axis", 1));
      v.clip.positionM = c->getNum("positionM");
      v.clip.keepBelow = c->getBool("keepBelow", true);
    }
    if (const auto* h = jv.find("hiddenLayerIds"); h && h->type == detail::Json::Type::Arr)
      for (const auto& id : h->arr) v.hiddenLayerIds.push_back(std::uint64_t(id.num));
    v.showMeasurements = jv.getBool("showMeasurements", true);
    v.showLabels = jv.getBool("showLabels", true);
    v.liveOverlay = jv.getBool("liveOverlay");
    if (!tmp.save(std::move(v))) {
      if (error) *error = "invalid view entry (empty name or bad scale)";
    return false;
    }
  }
  *this = std::move(tmp);
  return true;
}

// ---------------------------------------------------------------- viewport
Vec2 Viewport::centerPlaneM() const {
  return stage2::projectOrtho(state.center, state.view).screen;
}
Vec2 Viewport::planeToScreen(Vec2 planeM) const {
  Vec2 c = centerPlaneM();
  return {widthPx / 2 + (planeM.x - c.x) * state.scalePxPerM,
          heightPx / 2 - (planeM.y - c.y) * state.scalePxPerM};
}
Vec2 Viewport::worldToScreen(Vec3 p) const {
  return planeToScreen(stage2::projectOrtho(p, state.view).screen);
}
Vec2 Viewport::screenToPlane(Vec2 px) const {
  Vec2 c = centerPlaneM();
  return {c.x + (px.x - widthPx / 2) / state.scalePxPerM,
          c.y - (px.y - heightPx / 2) / state.scalePxPerM};
}
Vec3 Viewport::screenToWorld(Vec2 px) const {
  double depth = stage2::projectOrtho(state.center, state.view).depth;
  return stage2::unprojectOrtho(screenToPlane(px), depth, state.view);
}
void Viewport::setScale(double pxPerM) {
  if (std::isfinite(pxPerM))
    state.scalePxPerM = modules::clampd(pxPerM, kMinScale, kMaxScale);
}
void Viewport::panByPx(double dxPx, double dyPx) {
  // Dragging content right moves the centre left in plane space.
  Vec2 c = centerPlaneM();
  Vec2 nc{c.x - dxPx / state.scalePxPerM, c.y + dyPx / state.scalePxPerM};
  double depth = stage2::projectOrtho(state.center, state.view).depth;
  state.center = stage2::unprojectOrtho(nc, depth, state.view);
}
void Viewport::zoomAtPx(Vec2 cursorPx, double factor) {
  if (!(factor > 0) || !std::isfinite(factor)) return;
  Vec2 before = screenToPlane(cursorPx);       // world under cursor
  setScale(state.scalePxPerM * factor);
  Vec2 afterPx = planeToScreen(before);        // where it drifted to
  panByPx(cursorPx.x - afterPx.x, cursorPx.y - afterPx.y);
}
void Viewport::fitBounds(const Aabb& bounds, double marginPx) {
  if (!bounds.valid) return;
  Vec2 mn{1e300, 1e300}, mx{-1e300, -1e300};
  for (double x : {bounds.min.x, bounds.max.x})
    for (double y : {bounds.min.y, bounds.max.y})
      for (double z : {bounds.min.z, bounds.max.z}) {
        Vec2 s = stage2::projectOrtho({x, y, z}, state.view).screen;
        mn.x = std::min(mn.x, s.x); mn.y = std::min(mn.y, s.y);
        mx.x = std::max(mx.x, s.x); mx.y = std::max(mx.y, s.y);
      }
  double w = std::max(0.01, mx.x - mn.x), h = std::max(0.01, mx.y - mn.y);
  double availW = std::max(10.0, widthPx - 2 * marginPx);
  double availH = std::max(10.0, heightPx - 2 * marginPx);
  setScale(std::min(availW / w, availH / h));
  Vec2 c{(mn.x + mx.x) / 2, (mn.y + mx.y) / 2};
  double depth = stage2::projectOrtho(bounds.center(), state.view).depth;
  state.center = stage2::unprojectOrtho(c, depth, state.view);
}
void Viewport::centerOn(Vec3 p) { state.center = p; }
std::pair<Vec2, Vec2> Viewport::visiblePlaneRect() const {
  Vec2 a = screenToPlane({0, heightPx});       // bottom-left in plane space
  Vec2 b = screenToPlane({widthPx, 0});        // top-right
  return {{std::min(a.x, b.x), std::min(a.y, b.y)},
          {std::max(a.x, b.x), std::max(a.y, b.y)}};
}

ScaleBar computeScaleBar(double scalePxPerM, double targetPx) {
  ScaleBar bar;
  if (scalePxPerM <= 0 || targetPx <= 0) return bar;
  // Total = 5 segments; pick segment as nice step near targetPx/5, then if
  // the whole bar overshoots the target by >25%, step down one nice level.
  double seg = niceStepM(scalePxPerM, targetPx / bar.segments);
  while (seg * bar.segments * scalePxPerM > targetPx * 1.25 && seg > 1e-6) {
    double smaller = niceStepM(scalePxPerM, seg * scalePxPerM * 0.49);
    if (smaller >= seg) break;
    seg = smaller;
  }
  bar.segmentM = seg;
  bar.totalM = seg * bar.segments;
  bar.totalPx = bar.totalM * scalePxPerM;
  bar.label = formatLength(bar.totalM, LengthUnit::Metre, bar.totalM < 1 ? 2 : 0);
  return bar;
}

std::optional<double> audienceDirectionDeg(OrthoView view) {
  // Screen-space direction of +Z (toward audience).
  Vec2 a = stage2::projectOrtho({0, 0, 0}, view).screen;
  Vec2 b = stage2::projectOrtho({0, 0, 1}, view).screen;
  Vec2 d = b - a;
  if (d.length() < 1e-9) return std::nullopt;  // front/back: pointing at viewer
  // Degrees clockwise from screen-up (0=up, 90=right, 180=down).
  double deg = modules::rad2deg(std::atan2(d.x, d.y));
  return deg < 0 ? deg + 360.0 : deg;
}

// ------------------------------------------------------------- split layout
const char* toString(SplitLayout l) {
  switch (l) {
    case SplitLayout::Single: return "single";
    case SplitLayout::TwoVertical: return "two-vertical";
    case SplitLayout::TwoHorizontal: return "two-horizontal";
    case SplitLayout::ThreeMainLeft: return "three-main-left";
    case SplitLayout::Quad: return "quad";
  }
  return "single";
}
std::vector<PaneRect> splitPanes(SplitLayout layout, double w, double h, double gap) {
  std::vector<PaneRect> out;
  if (w <= 0 || h <= 0) return out;
  gap = std::max(0.0, gap);
  auto add = [&](double x, double y, double pw, double ph) {
    out.push_back({x, y, std::max(0.0, pw), std::max(0.0, ph), int(out.size())});
  };
  switch (layout) {
    case SplitLayout::Single: add(0, 0, w, h); break;
    case SplitLayout::TwoVertical: {
      double pw = (w - gap) / 2;
      add(0, 0, pw, h); add(pw + gap, 0, pw, h); break; }
    case SplitLayout::TwoHorizontal: {
      double ph = (h - gap) / 2;
      add(0, 0, w, ph); add(0, ph + gap, w, ph); break; }
    case SplitLayout::ThreeMainLeft: {
      double mainW = (w - gap) * 0.62, sideW = w - gap - mainW;
      double ph = (h - gap) / 2;
      add(0, 0, mainW, h);
      add(mainW + gap, 0, sideW, ph);
      add(mainW + gap, ph + gap, sideW, ph); break; }
    case SplitLayout::Quad: {
      double pw = (w - gap) / 2, ph = (h - gap) / 2;
      add(0, 0, pw, ph); add(pw + gap, 0, pw, ph);
      add(0, ph + gap, pw, ph); add(pw + gap, ph + gap, pw, ph); break; }
  }
  return out;
}
int paneAtPoint(const std::vector<PaneRect>& panes, Vec2 px) {
  for (const auto& p : panes)
    if (px.x >= p.x && px.x < p.x + p.w && px.y >= p.y && px.y < p.y + p.h) return p.index;
  return -1;
}
std::vector<OrthoView> defaultPaneViews(SplitLayout layout) {
  switch (layout) {
    case SplitLayout::Single: return {OrthoView::Top};
    case SplitLayout::TwoVertical: return {OrthoView::Top, OrthoView::Front};
    case SplitLayout::TwoHorizontal: return {OrthoView::Top, OrthoView::Front};
    case SplitLayout::ThreeMainLeft: return {OrthoView::Top, OrthoView::Front, OrthoView::Left};
    case SplitLayout::Quad:
      return {OrthoView::Top, OrthoView::Front, OrthoView::Left, OrthoView::Isometric};
  }
  return {OrthoView::Top};
}

// ------------------------------------------------------------- view history
void ViewHistory::push(ViewState v) {
  if (const ViewState* cur = current();
      cur && cur->name == v.name && cur->view == v.view && cur->center == v.center &&
      cur->scalePxPerM == v.scalePxPerM)
    return;                                    // dedupe identical consecutive
  entries_.erase(entries_.begin() + (index_ + 1), entries_.end()); // drop forward branch
  entries_.push_back(std::move(v));
  if (entries_.size() > kMax) entries_.erase(entries_.begin());
  index_ = int(entries_.size()) - 1;
}
std::optional<ViewState> ViewHistory::back() {
  if (!canBack()) return std::nullopt;
  return entries_[size_t(--index_)];
}
std::optional<ViewState> ViewHistory::forward() {
  if (!canForward()) return std::nullopt;
  return entries_[size_t(++index_)];
}
const ViewState* ViewHistory::current() const {
  return index_ >= 0 ? &entries_[size_t(index_)] : nullptr;
}
void ViewHistory::clear() { entries_.clear(); index_ = -1; }

} // namespace lumen::stage3
