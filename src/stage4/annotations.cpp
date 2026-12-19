// LUMEN stage4 — plot annotations. See annotations.hpp.
#include "lumen/stage4/annotations.hpp"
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
double distSeg2(Vec2 p, Vec2 a, Vec2 b) {
  Vec2 ab = b - a;
  double len2 = ab.x * ab.x + ab.y * ab.y;
  double t = len2 < 1e-12 ? 0 : modules::clamp01(((p - a).x * ab.x + (p - a).y * ab.y) / len2);
  return (p - (a + ab * t)).length();
}
std::string hexColor(ColorRgb c) {
  c = c.clamped();
  char buf[8];
  std::snprintf(buf, sizeof buf, "#%02x%02x%02x", int(c.r * 255 + 0.5),
                int(c.g * 255 + 0.5), int(c.b * 255 + 0.5));
  return buf;
}
} // namespace

std::string xmlEscape(const std::string& s) {
  std::string out;
  for (char c : s) {
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&apos;"; break;
      default: out += c;
    }
  }
  return out;
}

const char* toString(AnnotationKind k) {
  switch (k) {
    case AnnotationKind::Text: return "text";
    case AnnotationKind::Callout: return "callout";
    case AnnotationKind::Arrow: return "arrow";
    case AnnotationKind::Flag: return "flag";
    case AnnotationKind::HighlightRect: return "highlight-rect";
    case AnnotationKind::HighlightCircle: return "highlight-circle";
    case AnnotationKind::RevisionCloud: return "revision-cloud";
    case AnnotationKind::Freehand: return "freehand";
    case AnnotationKind::NoteBox: return "note-box";
  }
  return "text";
}
std::optional<AnnotationKind> annotationKindFromString(const std::string& s) {
  std::string v = modules::toLower(s);
  if (v == "text" || v == "testo" || v == "nota") return AnnotationKind::Text;
  if (v == "callout" || v == "richiamo") return AnnotationKind::Callout;
  if (v == "arrow" || v == "freccia") return AnnotationKind::Arrow;
  if (v == "flag" || v == "bandierina" || v == "marcatore") return AnnotationKind::Flag;
  if (v == "highlight-rect" || v == "rettangolo") return AnnotationKind::HighlightRect;
  if (v == "highlight-circle" || v == "cerchio") return AnnotationKind::HighlightCircle;
  if (v == "revision-cloud" || v == "nuvola") return AnnotationKind::RevisionCloud;
  if (v == "freehand" || v == "mano-libera") return AnnotationKind::Freehand;
  if (v == "note-box" || v == "riquadro") return AnnotationKind::NoteBox;
  return std::nullopt;
}
unsigned viewMaskFor(OrthoView v) {
  switch (v) {
    case OrthoView::Top: return ViewTop;
    case OrthoView::Front: return ViewFront;
    case OrthoView::Back: return ViewBack;
    case OrthoView::Left: return ViewLeft;
    case OrthoView::Right: return ViewRight;
    case OrthoView::Bottom: return ViewBottom;
    case OrthoView::Isometric: return ViewIso;
  }
  return ViewAll;
}
std::string viewMaskName(unsigned mask) {
  if (mask == ViewAll) return "all";
  if (mask == ViewNone) return "none";
  std::string out;
  auto add = [&](unsigned bit, const char* name) {
    if (mask & bit) { if (!out.empty()) out += ","; out += name; }
  };
  add(ViewTop, "top"); add(ViewFront, "front"); add(ViewBack, "back");
  add(ViewLeft, "left"); add(ViewRight, "right"); add(ViewBottom, "bottom");
  add(ViewIso, "iso");
  return out;
}
std::optional<unsigned> viewMaskFromString(const std::string& s) {
  std::string v = modules::toLower(s);
  if (v == "all" || v == "tutte") return ViewAll;
  if (v == "none" || v == "nessuna") return ViewNone;
  unsigned mask = 0;
  size_t pos = 0;
  while (pos <= v.size()) {
    size_t comma = v.find_first_of(",; ", pos);
    std::string tok = v.substr(pos, comma == std::string::npos ? comma : comma - pos);
    if (!tok.empty()) {
      if (tok == "top" || tok == "pianta") mask |= ViewTop;
      else if (tok == "front" || tok == "fronte") mask |= ViewFront;
      else if (tok == "back" || tok == "retro") mask |= ViewBack;
      else if (tok == "left" || tok == "sinistra") mask |= ViewLeft;
      else if (tok == "right" || tok == "destra") mask |= ViewRight;
      else if (tok == "bottom" || tok == "sotto") mask |= ViewBottom;
      else if (tok == "iso" || tok == "isometric") mask |= ViewIso;
      else return std::nullopt;
    }
    if (comma == std::string::npos) break;
    pos = comma + 1;
  }
  return mask;
}

bool PlotAnnotation::valid() const {
  if (!finite3(anchor) || !finite3(labelPos) || !std::isfinite(fontSizePt) ||
      fontSizePt <= 0 || lineWidthM < 0) return false;
  for (auto& p : points) if (!finite3(p)) return false;
  switch (kind) {
    case AnnotationKind::Text:
    case AnnotationKind::Callout:
    case AnnotationKind::NoteBox:
      return !text.empty();
    case AnnotationKind::Arrow: return points.size() >= 2;
    case AnnotationKind::HighlightRect:
    case AnnotationKind::HighlightCircle: return points.size() >= 2;
    case AnnotationKind::Freehand:
    case AnnotationKind::RevisionCloud: return points.size() >= 2;
    case AnnotationKind::Flag: return true; // text auto-numbered by the book
  }
  return true;
}
Vec2 PlotAnnotation::labelSizeM(double plotScale01) const {
  double scale = plotScale01 > 0 ? plotScale01 : 0.02;
  // Paper size of the font, converted back to plot metres at this scale.
  double fontM = fontSizePt * 0.0003528 / scale;
  size_t longest = 0;
  int lines = 1;
  size_t cur = 0;
  for (char c : text) {
    if (c == '\n') { longest = std::max(longest, cur); cur = 0; ++lines; }
    else ++cur;
  }
  longest = std::max(longest, cur);
  double w = std::max(1.0, double(longest)) * 0.55 * fontM;
  double h = lines * 1.25 * fontM;
  if (kind == AnnotationKind::Flag) { w = std::max(w, h); }
  return {w, h};
}
Aabb PlotAnnotation::bounds(double plotScale01) const {
  Aabb b;
  b.expand(anchor);
  for (auto& p : points) b.expand(p);
  if (!text.empty() || kind == AnnotationKind::Flag) {
    Vec2 sz = labelSizeM(plotScale01);
    Vec3 c = (kind == AnnotationKind::Callout || kind == AnnotationKind::Text ||
              kind == AnnotationKind::NoteBox || kind == AnnotationKind::Flag)
                 ? labelPos : anchor;
    b.expand(Vec3{c.x - sz.x / 2, c.y - sz.y / 2, c.z - sz.x / 2});
    b.expand(Vec3{c.x + sz.x / 2, c.y + sz.y / 2, c.z + sz.x / 2});
  }
  return b;
}

// -------------------------------------------------------------------- book
bool AnnotationBook::add(PlotAnnotation a) {
  if (a.kind == AnnotationKind::Flag && a.text.empty()) {
    int n = 0;
    for (auto& e : items_) if (e.kind == AnnotationKind::Flag) ++n;
    a.text = std::to_string(n + 1);
    if (a.labelPos == Vec3{}) a.labelPos = a.anchor;
  }
  if (a.labelPos == Vec3{} && a.kind != AnnotationKind::Callout) a.labelPos = a.anchor;
  if (!a.valid()) return false;
  if (a.id == 0) a.id = nextId_;
  if (get(a.id)) return false;
  nextId_ = std::max(nextId_, a.id + 1);
  items_.push_back(std::move(a));
  return true;
}
bool AnnotationBook::remove(std::uint64_t id) {
  auto it = std::find_if(items_.begin(), items_.end(),
                         [&](const PlotAnnotation& a) { return a.id == id; });
  if (it == items_.end()) return false;
  items_.erase(it);
  return true;
}
PlotAnnotation* AnnotationBook::get(std::uint64_t id) {
  for (auto& a : items_) if (a.id == id) return &a;
  return nullptr;
}
const PlotAnnotation* AnnotationBook::get(std::uint64_t id) const {
  for (auto& a : items_) if (a.id == id) return &a;
  return nullptr;
}
std::vector<const PlotAnnotation*> AnnotationBook::drawOrder(
    std::optional<OrthoView> view) const {
  std::vector<const PlotAnnotation*> out;
  for (auto& a : items_) {
    if (view && !(a.views & viewMaskFor(*view))) continue;
    out.push_back(&a);
  }
  std::sort(out.begin(), out.end(), [](const PlotAnnotation* a, const PlotAnnotation* b) {
    if (a->layerId != b->layerId) return a->layerId < b->layerId;
    if (a->zOrder != b->zOrder) return a->zOrder < b->zOrder;
    return a->id < b->id;
  });
  return out;
}
std::vector<const PlotAnnotation*> AnnotationBook::filter(const AnnotationFilter& f) const {
  std::vector<const PlotAnnotation*> out;
  for (auto* a : drawOrder(f.view)) {
    if (f.kind && a->kind != *f.kind) continue;
    if (f.onlyUnresolved && a->resolved) continue;
    if (f.onlyVisible && !a->visible) continue;
    if (f.attachedObjectId && a->attachedObjectId != f.attachedObjectId) continue;
    if (!f.category.empty() && !modules::containsCi(a->category, f.category)) continue;
    if (!f.text.empty() && !modules::containsCi(a->text, f.text) &&
        !modules::containsCi(a->category, f.text) &&
        !modules::containsCi(a->author, f.text)) continue;
    out.push_back(a);
  }
  return out;
}
std::uint64_t AnnotationBook::addText(Vec3 pos, std::string text, std::string category) {
  PlotAnnotation a;
  a.kind = AnnotationKind::Text; a.anchor = pos; a.labelPos = pos;
  a.text = std::move(text); a.category = std::move(category);
  return add(a) ? items_.back().id : 0;
}
std::uint64_t AnnotationBook::addCallout(Vec3 anchor, Vec3 labelPos, std::string text,
                                         std::uint64_t attachedObjectId) {
  PlotAnnotation a;
  a.kind = AnnotationKind::Callout; a.anchor = anchor; a.labelPos = labelPos;
  a.text = std::move(text); a.attachedObjectId = attachedObjectId;
  return add(a) ? items_.back().id : 0;
}
std::uint64_t AnnotationBook::addArrow(Vec3 from, Vec3 to, std::string text) {
  PlotAnnotation a;
  a.kind = AnnotationKind::Arrow; a.anchor = to; a.labelPos = from;
  a.points = {from, to}; a.text = std::move(text);
  return add(a) ? items_.back().id : 0;
}
std::uint64_t AnnotationBook::addFlag(Vec3 pos, std::string tag) {
  PlotAnnotation a;
  a.kind = AnnotationKind::Flag; a.anchor = pos; a.labelPos = pos;
  a.text = std::move(tag);
  return add(a) ? items_.back().id : 0;
}
std::uint64_t AnnotationBook::addHighlightRect(Vec3 cornerA, Vec3 cornerB, std::string text) {
  PlotAnnotation a;
  a.kind = AnnotationKind::HighlightRect; a.anchor = cornerA; a.labelPos = cornerA;
  a.points = {cornerA, cornerB}; a.text = std::move(text);
  return add(a) ? items_.back().id : 0;
}
std::uint64_t AnnotationBook::addHighlightCircle(Vec3 center, double radiusM, std::string text) {
  if (radiusM <= 0) return 0;
  PlotAnnotation a;
  a.kind = AnnotationKind::HighlightCircle; a.anchor = center; a.labelPos = center;
  a.points = {center, center + Vec3{radiusM, 0, 0}}; a.text = std::move(text);
  return add(a) ? items_.back().id : 0;
}
int AnnotationBook::move(const std::vector<std::uint64_t>& ids, Vec3 delta, bool includeLocked) {
  int n = 0;
  for (auto id : ids) {
    PlotAnnotation* a = get(id);
    if (!a || (a->locked && !includeLocked)) continue;
    a->anchor = a->anchor + delta;
    a->labelPos = a->labelPos + delta;
    for (auto& p : a->points) p = p + delta;
    ++n;
  }
  return n;
}
int AnnotationBook::setResolved(const std::vector<std::uint64_t>& ids, bool resolved) {
  int n = 0;
  for (auto id : ids) if (PlotAnnotation* a = get(id)) { a->resolved = resolved; ++n; }
  return n;
}
int AnnotationBook::refreshAttachments(
    const std::vector<std::pair<std::uint64_t, Vec3>>& objectPositions) {
  int n = 0;
  for (auto& a : items_) {
    if (a.attachedObjectId == 0) continue;
    for (auto& [oid, pos] : objectPositions) {
      if (oid != a.attachedObjectId) continue;
      Vec3 newAnchor = pos + a.attachOffset;
      Vec3 delta = newAnchor - a.anchor;
      a.anchor = newAnchor;
      // Callout labels stay where the author put them; the leader stretches.
      if (a.kind != AnnotationKind::Callout) {
        a.labelPos = a.labelPos + delta;
        for (auto& p : a.points) p = p + delta;
      }
      ++n;
      break;
    }
  }
  return n;
}
std::vector<std::uint64_t> AnnotationBook::dangling(
    const std::vector<std::pair<std::uint64_t, Vec3>>& objectPositions) const {
  std::set<std::uint64_t> known;
  for (auto& [oid, pos] : objectPositions) { (void)pos; known.insert(oid); }
  std::vector<std::uint64_t> out;
  for (auto& a : items_)
    if (a.attachedObjectId != 0 && !known.count(a.attachedObjectId)) out.push_back(a.id);
  return out;
}
int AnnotationBook::renumberFlags() {
  int n = 0, counter = 1;
  for (auto* ca : drawOrder()) {
    if (ca->kind != AnnotationKind::Flag) continue;
    PlotAnnotation* a = get(ca->id);
    if (!a || a->locked) { ++counter; continue; }
    a->text = std::to_string(counter++);
    ++n;
  }
  return n;
}
std::uint64_t AnnotationBook::hitTest(Vec3 worldPoint, OrthoView view, double toleranceM,
                                      double plotScale01) const {
  Vec2 p = stage2::projectOrtho(worldPoint, view).screen;
  auto order = drawOrder(view);
  for (auto it = order.rbegin(); it != order.rend(); ++it) {
    const PlotAnnotation& a = **it;
    if (!a.visible) continue;
    bool hit = false;
    // Label box (text-bearing kinds).
    if (!a.text.empty()) {
      Vec2 c = stage2::projectOrtho(a.labelPos, view).screen;
      Vec2 sz = a.labelSizeM(plotScale01);
      Vec2 rel = p - c;
      if (a.rotationDeg != 0) {
        double rad = modules::deg2rad(-a.rotationDeg);
        rel = {rel.x * std::cos(rad) - rel.y * std::sin(rad),
               rel.x * std::sin(rad) + rel.y * std::cos(rad)};
      }
      hit = std::abs(rel.x) <= sz.x / 2 + toleranceM &&
            std::abs(rel.y) <= sz.y / 2 + toleranceM;
    }
    if (!hit && a.kind == AnnotationKind::Callout) {
      Vec2 la = stage2::projectOrtho(a.labelPos, view).screen;
      Vec2 lb = stage2::projectOrtho(a.anchor, view).screen;
      hit = distSeg2(p, la, lb) <= toleranceM;
    }
    if (!hit && (a.kind == AnnotationKind::Arrow || a.kind == AnnotationKind::Freehand ||
                 a.kind == AnnotationKind::RevisionCloud)) {
      for (size_t i = 0; i + 1 < a.points.size() && !hit; ++i)
        hit = distSeg2(p, stage2::projectOrtho(a.points[i], view).screen,
                       stage2::projectOrtho(a.points[i + 1], view).screen) <= toleranceM;
      if (!hit && a.kind == AnnotationKind::RevisionCloud && a.points.size() > 2)
        hit = distSeg2(p, stage2::projectOrtho(a.points.back(), view).screen,
                       stage2::projectOrtho(a.points.front(), view).screen) <= toleranceM;
    }
    if (!hit && a.kind == AnnotationKind::HighlightRect && a.points.size() >= 2) {
      Vec2 c1 = stage2::projectOrtho(a.points[0], view).screen;
      Vec2 c2 = stage2::projectOrtho(a.points[1], view).screen;
      hit = p.x >= std::min(c1.x, c2.x) - toleranceM &&
            p.x <= std::max(c1.x, c2.x) + toleranceM &&
            p.y >= std::min(c1.y, c2.y) - toleranceM &&
            p.y <= std::max(c1.y, c2.y) + toleranceM;
    }
    if (!hit && a.kind == AnnotationKind::HighlightCircle && a.points.size() >= 2) {
      double r = (a.points[1] - a.points[0]).length();
      Vec2 c = stage2::projectOrtho(a.points[0], view).screen;
      hit = (p - c).length() <= r + toleranceM;
    }
    if (hit) return a.id;
  }
  return 0;
}
Aabb AnnotationBook::bounds(std::optional<OrthoView> view) const {
  Aabb b;
  for (auto* a : drawOrder(view)) if (a->visible) b.expand(a->bounds());
  return b;
}
std::vector<std::string> AnnotationBook::categories() const {
  std::set<std::string> cats;
  for (auto& a : items_) if (!a.category.empty()) cats.insert(a.category);
  return {cats.begin(), cats.end()};
}

// -------------------------------------------------------------- persistence
std::string AnnotationBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage4.annotations\",\"version\":1,\"annotations\":[";
  bool first = true;
  auto vec = [](Vec3 v) {
    return "[" + num(v.x) + "," + num(v.y) + "," + num(v.z) + "]";
  };
  for (auto& a : items_) {
    if (!first) s += ",";
    first = false;
    s += "{\"id\":" + std::to_string(a.id) + ",\"kind\":" + str(toString(a.kind)) +
         ",\"text\":" + str(a.text) + ",\"anchor\":" + vec(a.anchor) +
         ",\"labelPos\":" + vec(a.labelPos) + ",\"points\":[";
    bool fp = true;
    for (auto& p : a.points) { if (!fp) s += ","; fp = false; s += vec(p); }
    s += "],\"attachedObjectId\":" + std::to_string(a.attachedObjectId) +
         ",\"attachOffset\":" + vec(a.attachOffset) +
         ",\"views\":" + str(viewMaskName(a.views)) +
         ",\"layerId\":" + std::to_string(a.layerId) +
         ",\"zOrder\":" + std::to_string(a.zOrder) +
         ",\"color\":[" + num(a.color.r) + "," + num(a.color.g) + "," + num(a.color.b) + "]" +
         ",\"fontSizePt\":" + num(a.fontSizePt) +
         ",\"rotationDeg\":" + num(a.rotationDeg) +
         ",\"lineWidthM\":" + num(a.lineWidthM) +
         ",\"visible\":" + (a.visible ? "true" : "false") +
         ",\"locked\":" + (a.locked ? "true" : "false") +
         ",\"resolved\":" + (a.resolved ? "true" : "false") +
         ",\"author\":" + str(a.author) + ",\"category\":" + str(a.category) +
         ",\"revision\":" + std::to_string(a.revision) + "}";
  }
  return s + "]}";
}
bool AnnotationBook::fromJson(const std::string& text, std::string* error) {
  auto root = detail::parseJson(text, error);
  if (!root || root->type != detail::Json::Type::Obj) {
    if (error && error->empty()) *error = "not a JSON object";
    return false;
  }
  if (root->getStr("schema") != "lumen.stage4.annotations") {
    if (error) *error = "unexpected schema";
    return false;
  }
  AnnotationBook tmp;
  auto vec = [](const detail::Json* j) {
    if (!j || j->type != detail::Json::Type::Arr || j->arr.size() < 3) return Vec3{};
    return Vec3{j->arr[0].num, j->arr[1].num, j->arr[2].num};
  };
  if (const auto* arr = root->find("annotations");
      arr && arr->type == detail::Json::Type::Arr) {
    for (auto& aj : arr->arr) {
      PlotAnnotation a;
      a.id = std::uint64_t(aj.getNum("id"));
      a.kind = annotationKindFromString(aj.getStr("kind", "text"))
                   .value_or(AnnotationKind::Text);
      a.text = aj.getStr("text");
      a.anchor = vec(aj.find("anchor"));
      a.labelPos = vec(aj.find("labelPos"));
      if (const auto* pts = aj.find("points");
          pts && pts->type == detail::Json::Type::Arr)
        for (auto& pj : pts->arr) a.points.push_back(vec(&pj));
      a.attachedObjectId = std::uint64_t(aj.getNum("attachedObjectId"));
      a.attachOffset = vec(aj.find("attachOffset"));
      a.views = viewMaskFromString(aj.getStr("views", "all")).value_or(ViewAll);
      a.layerId = std::uint64_t(aj.getNum("layerId"));
      a.zOrder = int(aj.getNum("zOrder"));
      Vec3 c = vec(aj.find("color"));
      if (aj.find("color")) a.color = {c.x, c.y, c.z};
      a.fontSizePt = aj.getNum("fontSizePt", 11);
      a.rotationDeg = aj.getNum("rotationDeg");
      a.lineWidthM = aj.getNum("lineWidthM", 0.02);
      a.visible = aj.getBool("visible", true);
      a.locked = aj.getBool("locked", false);
      a.resolved = aj.getBool("resolved", false);
      a.author = aj.getStr("author");
      a.category = aj.getStr("category");
      a.revision = int(aj.getNum("revision", 1));
      if (!tmp.add(a)) { if (error) *error = "invalid annotation id " + std::to_string(a.id); return false; }
    }
  }
  *this = std::move(tmp);
  return true;
}
std::string AnnotationBook::toCsv() const {
  std::string s = "id,kind,text,category,author,views,attached_object,resolved,"
                  "anchor_x_m,anchor_y_m,anchor_z_m,revision\n";
  for (auto* a : drawOrder())
    s += std::to_string(a->id) + "," + toString(a->kind) + "," + csvField(a->text) +
         "," + csvField(a->category) + "," + csvField(a->author) + "," +
         viewMaskName(a->views) + "," + std::to_string(a->attachedObjectId) + "," +
         (a->resolved ? "yes" : "no") + "," + fmt("%.3f", a->anchor.x) + "," +
         fmt("%.3f", a->anchor.y) + "," + fmt("%.3f", a->anchor.z) + "," +
         std::to_string(a->revision) + "\n";
  return s;
}
std::string AnnotationBook::toSvgFragment(OrthoView view, const stage2::ViewFit& fit) const {
  std::string s;
  auto px = [&](Vec3 p) { return stage2::applyFit(fit, p); };
  auto pt = [&](Vec2 v) { return fmt("%.2f", v.x) + "," + fmt("%.2f", v.y); };
  for (auto* a : drawOrder(view)) {
    if (!a->visible) continue;
    std::string color = hexColor(a->color);
    double strokePx = std::max(0.5, a->lineWidthM * fit.scalePxPerM);
    std::string common = " data-annotation-id=\"" + std::to_string(a->id) +
        "\" class=\"lumen-annotation lumen-" + toString(a->kind) + "\"";
    switch (a->kind) {
      case AnnotationKind::HighlightRect: {
        if (a->points.size() < 2) break;
        Vec2 c1 = px(a->points[0]), c2 = px(a->points[1]);
        s += "<rect" + common + " x=\"" + fmt("%.2f", std::min(c1.x, c2.x)) +
             "\" y=\"" + fmt("%.2f", std::min(c1.y, c2.y)) +
             "\" width=\"" + fmt("%.2f", std::abs(c2.x - c1.x)) +
             "\" height=\"" + fmt("%.2f", std::abs(c2.y - c1.y)) +
             "\" fill=\"" + color + "\" fill-opacity=\"0.15\" stroke=\"" + color +
             "\" stroke-width=\"" + fmt("%.2f", strokePx) + "\"/>\n";
        break;
      }
      case AnnotationKind::HighlightCircle: {
        if (a->points.size() < 2) break;
        Vec2 c = px(a->points[0]);
        double r = (a->points[1] - a->points[0]).length() * fit.scalePxPerM;
        s += "<circle" + common + " cx=\"" + fmt("%.2f", c.x) + "\" cy=\"" +
             fmt("%.2f", c.y) + "\" r=\"" + fmt("%.2f", r) + "\" fill=\"" + color +
             "\" fill-opacity=\"0.15\" stroke=\"" + color + "\" stroke-width=\"" +
             fmt("%.2f", strokePx) + "\"/>\n";
        break;
      }
      case AnnotationKind::Arrow:
      case AnnotationKind::Freehand:
      case AnnotationKind::RevisionCloud: {
        if (a->points.size() < 2) break;
        s += "<polyline" + common + " points=\"";
        for (size_t i = 0; i < a->points.size(); ++i) {
          if (i) s += " ";
          s += pt(px(a->points[i]));
        }
        if (a->kind == AnnotationKind::RevisionCloud)
          s += " " + pt(px(a->points.front()));
        s += "\" fill=\"none\" stroke=\"" + color + "\" stroke-width=\"" +
             fmt("%.2f", strokePx) + "\"";
        if (a->kind == AnnotationKind::RevisionCloud)
          s += " stroke-dasharray=\"6,4\"";
        s += "/>\n";
        if (a->kind == AnnotationKind::Arrow) {
          // Arrowhead: two barbs at +-150 deg from the shaft direction.
          Vec2 from = px(a->points[a->points.size() - 2]);
          Vec2 to = px(a->points.back());
          Vec2 dir = to - from;
          double len = dir.length();
          if (len > 1e-6) {
            dir = dir * (1 / len);
            double head = std::max(6.0, strokePx * 4);
            for (double angDeg : {150.0, -150.0}) {
              double rad = modules::deg2rad(angDeg);
              Vec2 barb{dir.x * std::cos(rad) - dir.y * std::sin(rad),
                        dir.x * std::sin(rad) + dir.y * std::cos(rad)};
              Vec2 tip = to + barb * head;
              s += "<line" + common + " x1=\"" + fmt("%.2f", to.x) + "\" y1=\"" +
                   fmt("%.2f", to.y) + "\" x2=\"" + fmt("%.2f", tip.x) +
                   "\" y2=\"" + fmt("%.2f", tip.y) + "\" stroke=\"" + color +
                   "\" stroke-width=\"" + fmt("%.2f", strokePx) + "\"/>\n";
            }
          }
        }
        break;
      }
      case AnnotationKind::Callout: {
        Vec2 la = px(a->labelPos), lb = px(a->anchor);
        s += "<line" + common + " x1=\"" + fmt("%.2f", la.x) + "\" y1=\"" +
             fmt("%.2f", la.y) + "\" x2=\"" + fmt("%.2f", lb.x) + "\" y2=\"" +
             fmt("%.2f", lb.y) + "\" stroke=\"" + color + "\" stroke-width=\"" +
             fmt("%.2f", strokePx) + "\"/>\n";
        s += "<circle" + common + " cx=\"" + fmt("%.2f", lb.x) + "\" cy=\"" +
             fmt("%.2f", lb.y) + "\" r=\"3\" fill=\"" + color + "\"/>\n";
        break;
      }
      case AnnotationKind::Flag: {
        Vec2 c = px(a->labelPos);
        double r = std::max(9.0, a->fontSizePt);
        s += "<circle" + common + " cx=\"" + fmt("%.2f", c.x) + "\" cy=\"" +
             fmt("%.2f", c.y) + "\" r=\"" + fmt("%.2f", r) + "\" fill=\"none\" stroke=\"" +
             color + "\" stroke-width=\"" + fmt("%.2f", strokePx) + "\"/>\n";
        break;
      }
      case AnnotationKind::Text:
      case AnnotationKind::NoteBox:
        break;
    }
    if (!a->text.empty() && a->kind != AnnotationKind::Arrow) {
      Vec2 c = px(a->labelPos);
      s += "<text" + common + " x=\"" + fmt("%.2f", c.x) + "\" y=\"" +
           fmt("%.2f", c.y) + "\" fill=\"" + color + "\" font-size=\"" +
           fmt("%.1f", a->fontSizePt * 1.333) +
           "\" text-anchor=\"middle\" dominant-baseline=\"middle\"";
      if (a->rotationDeg != 0)
        s += " transform=\"rotate(" + fmt("%.1f", a->rotationDeg) + " " +
             fmt("%.2f", c.x) + " " + fmt("%.2f", c.y) + ")\"";
      s += ">" + xmlEscape(a->text) + "</text>\n";
    }
  }
  return s;
}

} // namespace lumen::stage4
