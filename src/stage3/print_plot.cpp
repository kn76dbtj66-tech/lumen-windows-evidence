// LUMEN stage3 — print plot (SVG paperwork). Demo/visualization only.
#include "lumen/stage3/print_plot.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::stage3 {
namespace {
std::string lower(std::string s) {
  for (char& c : s) c = char(std::tolower((unsigned char)c));
  return s;
}
std::string num(double v, int prec = 2) {
  char buf[48];
  std::snprintf(buf, sizeof buf, "%.*f", prec, v);
  return buf;
}
std::string hexColor(ColorRgb c) {
  c = c.clamped();
  char buf[16];
  std::snprintf(buf, sizeof buf, "#%02x%02x%02x", int(std::round(c.r * 255)),
                int(std::round(c.g * 255)), int(std::round(c.b * 255)));
  return buf;
}
bool itemPrintable(const PlotItem& item, const LayerStack* layers) {
  if (!layers || item.layerId == 0) return true;
  const Layer* l = layers->find(item.layerId);
  return l && l->visible && l->printable && l->opacity01 > 0;
}
Aabb itemsBounds(const std::vector<PlotItem>& items, const LayerStack* layers) {
  Aabb b;
  for (const auto& i : items)
    if (itemPrintable(i, layers)) {
      double r = std::max(0.0, i.radiusM);
      b.expand(i.position + Vec3{-r, -r, -r});
      b.expand(i.position + Vec3{r, r, r});
    }
  return b;
}
// Projected plane size (metres) of world bounds in a view.
Vec2 planeSize(const Aabb& b, OrthoView view, Vec2* centerOut = nullptr) {
  if (!b.valid) return {10, 6};
  Vec2 mn{1e300, 1e300}, mx{-1e300, -1e300};
  for (double x : {b.min.x, b.max.x})
    for (double y : {b.min.y, b.max.y})
      for (double z : {b.min.z, b.max.z}) {
        Vec2 s = stage2::projectOrtho({x, y, z}, view).screen;
        mn.x = std::min(mn.x, s.x); mn.y = std::min(mn.y, s.y);
        mx.x = std::max(mx.x, s.x); mx.y = std::max(mx.y, s.y);
      }
  if (centerOut) *centerOut = {(mn.x + mx.x) / 2, (mn.y + mx.y) / 2};
  return {std::max(0.01, mx.x - mn.x), std::max(0.01, mx.y - mn.y)};
}
std::string csvField(const std::string& s) {
  if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
  std::string out = "\"";
  for (char c : s) { if (c == '"') out += "\"\""; else out += c; }
  return out + "\"";
}
} // namespace

std::string xmlEscape(const std::string& s) {
  std::string out;
  for (char c : s)
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&apos;"; break;
      default: out += c;
    }
  return out;
}

PaperMm paperMm(PaperSize p, Orientation o) {
  PaperMm s; // portrait canonical
  switch (p) {
    case PaperSize::A0: s = {841, 1189}; break;
    case PaperSize::A1: s = {594, 841}; break;
    case PaperSize::A2: s = {420, 594}; break;
    case PaperSize::A3: s = {297, 420}; break;
    case PaperSize::A4: s = {210, 297}; break;
    case PaperSize::A5: s = {148, 210}; break;
    case PaperSize::Letter: s = {215.9, 279.4}; break;
    case PaperSize::Legal: s = {215.9, 355.6}; break;
    case PaperSize::Tabloid: s = {279.4, 431.8}; break;
  }
  if (o == Orientation::Landscape && s.w < s.h) std::swap(s.w, s.h);
  if (o == Orientation::Portrait && s.w > s.h) std::swap(s.w, s.h);
  return s;
}
const char* toString(PaperSize p) {
  switch (p) {
    case PaperSize::A0: return "A0"; case PaperSize::A1: return "A1";
    case PaperSize::A2: return "A2"; case PaperSize::A3: return "A3";
    case PaperSize::A4: return "A4"; case PaperSize::A5: return "A5";
    case PaperSize::Letter: return "Letter"; case PaperSize::Legal: return "Legal";
    case PaperSize::Tabloid: return "Tabloid";
  }
  return "A3";
}
std::optional<PaperSize> paperSizeFromString(const std::string& sIn) {
  std::string s = lower(sIn);
  for (auto p : {PaperSize::A0, PaperSize::A1, PaperSize::A2, PaperSize::A3, PaperSize::A4,
                 PaperSize::A5, PaperSize::Letter, PaperSize::Legal, PaperSize::Tabloid})
    if (s == lower(toString(p))) return p;
  if (s == "11x17") return PaperSize::Tabloid;
  return std::nullopt;
}

std::vector<int> standardScaleDenominators() {
  return {10, 20, 25, 50, 75, 100, 125, 150, 200, 250, 300, 400, 500};
}
double freeFitDenominator(double boundsWM, double boundsHM,
                          double printableWMm, double printableHMm) {
  if (boundsWM <= 0 || boundsHM <= 0 || printableWMm <= 0 || printableHMm <= 0) return 0;
  return std::max(boundsWM * 1000.0 / printableWMm, boundsHM * 1000.0 / printableHMm);
}
std::optional<int> fitScaleDenominator(double boundsWM, double boundsHM,
                                       double printableWMm, double printableHMm) {
  double need = freeFitDenominator(boundsWM, boundsHM, printableWMm, printableHMm);
  if (need <= 0) return std::nullopt;
  for (int d : standardScaleDenominators())
    if (d >= need) return d;
  return std::nullopt;
}

TilePlan planTiles(double boundsWM, double boundsHM, double printableWMm,
                   double printableHMm, int scaleDenominator, double overlapMm) {
  TilePlan t;
  if (scaleDenominator <= 0 || printableWMm <= 0 || printableHMm <= 0) return t;
  double mmPerM = 1000.0 / scaleDenominator;
  t.tileWorldWM = printableWMm / mmPerM;
  t.tileWorldHM = printableHMm / mmPerM;
  t.overlapM = std::max(0.0, overlapMm) / mmPerM;
  auto count = [](double total, double tile, double overlap) {
    if (total <= tile) return 1;
    double step = std::max(0.01, tile - overlap);
    return 1 + int(std::ceil((total - tile) / step));
  };
  t.cols = count(boundsWM, t.tileWorldWM, t.overlapM);
  t.rows = count(boundsHM, t.tileWorldHM, t.overlapM);
  return t;
}
Vec2 TilePlan::tileOriginM(int col, int row, Vec2 boundsMinM) const {
  double stepX = std::max(0.01, tileWorldWM - overlapM);
  double stepY = std::max(0.01, tileWorldHM - overlapM);
  // Row 0 is the top row: origin y counts down from the top edge is handled
  // by caller passing min; here y grows with row in plane space from min,
  // and row 0 maps to the highest band via total height unknown -> keep
  // simple documented behaviour: row increases upward in plane coords.
  return {boundsMinM.x + col * stepX, boundsMinM.y + row * stepY};
}

PlotLayout layoutSheet(const PlotSheet& sheet, const Aabb& worldBounds) {
  PlotLayout l;
  l.paper = paperMm(sheet.paper, sheet.orientation);
  double margin = std::max(0.0, sheet.marginMm);
  l.printableXMm = margin; l.printableYMm = margin;
  l.printableWMm = std::max(10.0, l.paper.w - 2 * margin);
  l.printableHMm = std::max(10.0, l.paper.h - 2 * margin);
  double titleH = std::clamp(sheet.titleBlockHeightMm, 0.0, l.printableHMm * 0.5);
  l.drawingXMm = l.printableXMm; l.drawingYMm = l.printableYMm;
  l.drawingWMm = l.printableWMm;
  l.drawingHMm = std::max(10.0, l.printableHMm - titleH);
  Vec2 center{0, 0};
  Vec2 size = planeSize(worldBounds, sheet.view, &center);
  l.centerPlaneM = sheet.centerPlaneM.value_or(center);
  if (sheet.scaleDenominator > 0) l.scaleDenominator = sheet.scaleDenominator;
  else {
    auto fit = fitScaleDenominator(size.x, size.y, l.drawingWMm, l.drawingHMm);
    l.scaleDenominator = fit.value_or(500);
  }
  l.mmPerMetre = 1000.0 / l.scaleDenominator;
  return l;
}
Vec2 PlotLayout::planeToPageMm(Vec2 planeM) const {
  return {drawingXMm + drawingWMm / 2 + (planeM.x - centerPlaneM.x) * mmPerMetre,
          drawingYMm + drawingHMm / 2 - (planeM.y - centerPlaneM.y) * mmPerMetre};
}
Vec2 PlotLayout::worldToPageMm(Vec3 p, OrthoView view) const {
  return planeToPageMm(stage2::projectOrtho(p, view).screen);
}

std::vector<PlotDiagnostic> validatePlot(const PlotSheet& sheet,
                                         const std::vector<PlotItem>& items,
                                         const LayerStack* layers) {
  std::vector<PlotDiagnostic> out;
  Aabb bounds = itemsBounds(items, layers);
  PlotLayout l = layoutSheet(sheet, bounds);
  int printable = 0;
  for (const auto& i : items) if (itemPrintable(i, layers)) ++printable;
  if (printable == 0) out.push_back({"empty-plot", "no printable items on this sheet", 0});
  if (sheet.labelTextMm < 1.8)
    out.push_back({"tiny-text", "label text " + num(sheet.labelTextMm, 1) +
                                "mm is below the 1.8mm legibility floor", 0});
  if (l.scaleDenominator >= 500)
    out.push_back({"scale-too-small", "scale 1:500 or smaller; consider larger paper or tiling", 0});
  struct LabelBox { double x0, y0, x1, y1; const PlotItem* item; };
  std::vector<LabelBox> boxes;
  for (const auto& i : items) {
    if (!itemPrintable(i, layers)) continue;
    Vec2 pg = l.worldToPageMm(i.position, sheet.view);
    double rMm = std::max(0.0, i.radiusM) * l.mmPerMetre;
    if (pg.x - rMm < l.drawingXMm || pg.x + rMm > l.drawingXMm + l.drawingWMm ||
        pg.y - rMm < l.drawingYMm || pg.y + rMm > l.drawingYMm + l.drawingHMm)
      out.push_back({"off-sheet", "item '" + i.label + "' falls outside the drawing area",
                     i.objectId});
    double wMm = sheet.labelTextMm * 0.62 * double(std::max<size_t>(1, i.label.size()));
    boxes.push_back({pg.x - wMm / 2, pg.y + rMm, pg.x + wMm / 2,
                     pg.y + rMm + sheet.labelTextMm, &i});
  }
  for (size_t a = 0; a < boxes.size(); ++a)
    for (size_t b = a + 1; b < boxes.size(); ++b) {
      const auto& A = boxes[a]; const auto& B = boxes[b];
      if (A.x0 < B.x1 && B.x0 < A.x1 && A.y0 < B.y1 && B.y0 < A.y1)
        out.push_back({"label-overlap", "labels '" + A.item->label + "' and '" +
                                        B.item->label + "' overlap at this scale",
                       A.item->objectId});
    }
  return out;
}

std::string renderPlotSvg(const PlotSheet& sheet, const std::vector<PlotItem>& items,
                          const LayerStack* layers,
                          const std::vector<Measurement>* measurements) {
  Aabb bounds = itemsBounds(items, layers);
  PlotLayout l = layoutSheet(sheet, bounds);
  std::string s;
  s.reserve(4096 + items.size() * 220);
  s += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
  s += "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" + num(l.paper.w, 1) +
       "mm\" height=\"" + num(l.paper.h, 1) + "mm\" viewBox=\"0 0 " + num(l.paper.w, 1) +
       " " + num(l.paper.h, 1) + "\">\n";
  s += "<title>" + xmlEscape(sheet.title.showTitle + " — " + sheet.title.sheetTitle) +
       "</title>\n";
  s += "<rect x=\"0\" y=\"0\" width=\"" + num(l.paper.w, 1) + "\" height=\"" +
       num(l.paper.h, 1) + "\" fill=\"#ffffff\"/>\n";
  // Drawing border + clip
  s += "<defs><clipPath id=\"drawing\"><rect x=\"" + num(l.drawingXMm) + "\" y=\"" +
       num(l.drawingYMm) + "\" width=\"" + num(l.drawingWMm) + "\" height=\"" +
       num(l.drawingHMm) + "\"/></clipPath></defs>\n";
  s += "<rect x=\"" + num(l.drawingXMm) + "\" y=\"" + num(l.drawingYMm) + "\" width=\"" +
       num(l.drawingWMm) + "\" height=\"" + num(l.drawingHMm) +
       "\" fill=\"none\" stroke=\"#111318\" stroke-width=\"0.35\"/>\n";
  s += "<g clip-path=\"url(#drawing)\">\n";
  // Grid
  if (sheet.showGrid && sheet.gridStepM > 0) {
    Vec2 mn = l.centerPlaneM, mx = l.centerPlaneM;
    double halfW = l.drawingWMm / 2 / l.mmPerMetre, halfH = l.drawingHMm / 2 / l.mmPerMetre;
    mn = {l.centerPlaneM.x - halfW, l.centerPlaneM.y - halfH};
    mx = {l.centerPlaneM.x + halfW, l.centerPlaneM.y + halfH};
    for (const auto& g : gridLines(mn.x, mx.x, sheet.gridStepM, 5)) {
      Vec2 a = l.planeToPageMm({g.positionM, mn.y});
      Vec2 b = l.planeToPageMm({g.positionM, mx.y});
      s += "<line x1=\"" + num(a.x) + "\" y1=\"" + num(a.y) + "\" x2=\"" + num(b.x) +
           "\" y2=\"" + num(b.y) + "\" stroke=\"" + (g.major ? "#c9ccd6" : "#e6e8ef") +
           "\" stroke-width=\"" + (g.major ? "0.18" : "0.10") + "\"/>\n";
    }
    for (const auto& g : gridLines(mn.y, mx.y, sheet.gridStepM, 5)) {
      Vec2 a = l.planeToPageMm({mn.x, g.positionM});
      Vec2 b = l.planeToPageMm({mx.x, g.positionM});
      s += "<line x1=\"" + num(a.x) + "\" y1=\"" + num(a.y) + "\" x2=\"" + num(b.x) +
           "\" y2=\"" + num(b.y) + "\" stroke=\"" + (g.major ? "#c9ccd6" : "#e6e8ef") +
           "\" stroke-width=\"" + (g.major ? "0.18" : "0.10") + "\"/>\n";
    }
    // Origin axes
    Vec2 o = l.planeToPageMm({0, 0});
    s += "<line x1=\"" + num(l.drawingXMm) + "\" y1=\"" + num(o.y) + "\" x2=\"" +
         num(l.drawingXMm + l.drawingWMm) + "\" y2=\"" + num(o.y) +
         "\" stroke=\"#9aa0b4\" stroke-width=\"0.15\" stroke-dasharray=\"2 1.2\"/>\n";
    s += "<line x1=\"" + num(o.x) + "\" y1=\"" + num(l.drawingYMm) + "\" x2=\"" + num(o.x) +
         "\" y2=\"" + num(l.drawingYMm + l.drawingHMm) +
         "\" stroke=\"#9aa0b4\" stroke-width=\"0.15\" stroke-dasharray=\"2 1.2\"/>\n";
  }
  // Measurements (visible ones only)
  if (measurements)
    for (const auto& m : *measurements) {
      if (!m.visible || m.points.size() < 2) continue;
      s += "<polyline fill=\"none\" stroke=\"" + hexColor(m.color) +
           "\" stroke-width=\"0.25\" points=\"";
      for (Vec3 p : m.points) {
        Vec2 pg = l.worldToPageMm(p, sheet.view);
        s += num(pg.x) + "," + num(pg.y) + " ";
      }
      if (m.closed && !m.points.empty()) {
        Vec2 pg = l.worldToPageMm(m.points.front(), sheet.view);
        s += num(pg.x) + "," + num(pg.y) + " ";
      }
      s += "\"/>\n";
      Vec3 mid = m.points[m.points.size() / 2];
      Vec2 pg = l.worldToPageMm(mid, sheet.view);
      Measurement copy = m; copy.refresh();
      s += "<text x=\"" + num(pg.x) + "\" y=\"" + num(pg.y - 1.2) +
           "\" font-size=\"" + num(sheet.labelTextMm) +
           "\" text-anchor=\"middle\" fill=\"#0e7490\">" + xmlEscape(copy.display) +
           "</text>\n";
    }
  // Items, grouped by layer draw order when a stack is present.
  std::vector<const PlotItem*> ordered;
  for (const auto& i : items) if (itemPrintable(i, layers)) ordered.push_back(&i);
  if (layers) {
    std::map<std::uint64_t, int> order;
    for (const Layer* ly : layers->layersInDrawOrder()) order[ly->id] = ly->order;
    std::stable_sort(ordered.begin(), ordered.end(), [&](const PlotItem* a, const PlotItem* b) {
      return order[a->layerId] < order[b->layerId];
    });
  }
  for (const PlotItem* i : ordered) {
    Vec2 pg = l.worldToPageMm(i->position, sheet.view);
    double rMm = std::max(0.8, i->radiusM * l.mmPerMetre);
    ColorRgb color{0.39, 0.40, 0.95};
    double opacity = 1;
    if (layers) if (const Layer* ly = layers->find(i->layerId)) {
      color = ly->color; opacity = ly->opacity01;
    }
    std::string fill = hexColor(color);
    std::string op = " opacity=\"" + num(opacity) + "\"";
    std::string kind = lower(i->kind);
    if (kind == "truss" || kind == "riser" || kind == "stage" || kind == "led" ||
        kind == "screen")
      s += "<rect x=\"" + num(pg.x - rMm) + "\" y=\"" + num(pg.y - rMm * 0.6) +
           "\" width=\"" + num(2 * rMm) + "\" height=\"" + num(1.2 * rMm) + "\" fill=\"" +
           fill + "\"" + op + " stroke=\"#111318\" stroke-width=\"0.18\"/>\n";
    else
      s += "<circle cx=\"" + num(pg.x) + "\" cy=\"" + num(pg.y) + "\" r=\"" + num(rMm) +
           "\" fill=\"" + fill + "\"" + op +
           " stroke=\"#111318\" stroke-width=\"0.18\"/>\n";
    if (!i->label.empty())
      s += "<text x=\"" + num(pg.x) + "\" y=\"" + num(pg.y + rMm + sheet.labelTextMm) +
           "\" font-size=\"" + num(sheet.labelTextMm) +
           "\" text-anchor=\"middle\" fill=\"#111318\">" + xmlEscape(i->label) + "</text>\n";
  }
  s += "</g>\n";
  // Audience arrow (top-right of drawing area)
  if (sheet.showNorthArrow) {
    if (auto deg = audienceDirectionDeg(sheet.view)) {
      double cx = l.drawingXMm + l.drawingWMm - 9, cy = l.drawingYMm + 10;
      s += "<g transform=\"rotate(" + num(*deg, 1) + " " + num(cx) + " " + num(cy) + ")\">";
      s += "<polygon points=\"" + num(cx) + "," + num(cy - 6) + " " + num(cx - 2) + "," +
           num(cy + 4) + " " + num(cx + 2) + "," + num(cy + 4) +
           "\" fill=\"#111318\"/></g>\n";
      s += "<text x=\"" + num(cx) + "\" y=\"" + num(cy + 9) +
           "\" font-size=\"2.4\" text-anchor=\"middle\" fill=\"#111318\">AUDIENCE</text>\n";
    }
  }
  // Scale bar (bottom-left inside drawing area)
  if (sheet.showScaleBar) {
    ScaleBar bar = computeScaleBar(l.mmPerMetre, 55); // mm treated as px units
    double x = l.drawingXMm + 6, y = l.drawingYMm + l.drawingHMm - 8;
    double segMm = bar.segmentM * l.mmPerMetre;
    for (int i = 0; i < bar.segments; ++i)
      s += "<rect x=\"" + num(x + i * segMm) + "\" y=\"" + num(y) + "\" width=\"" +
           num(segMm) + "\" height=\"1.8\" fill=\"" + (i % 2 ? "#ffffff" : "#111318") +
           "\" stroke=\"#111318\" stroke-width=\"0.15\"/>\n";
    s += "<text x=\"" + num(x) + "\" y=\"" + num(y - 1.2) +
         "\" font-size=\"2.4\" fill=\"#111318\">0</text>\n";
    s += "<text x=\"" + num(x + bar.segments * segMm) + "\" y=\"" + num(y - 1.2) +
         "\" font-size=\"2.4\" text-anchor=\"end\" fill=\"#111318\">" +
         xmlEscape(bar.label) + "</text>\n";
  }
  // Legend (top-left)
  if (sheet.showLegend && layers) {
    double x = l.drawingXMm + 5, y = l.drawingYMm + 6;
    s += "<g font-size=\"2.6\" fill=\"#111318\">\n";
    for (const Layer* ly : layers->layersInDrawOrder()) {
      size_t count = 0;
      for (const auto& i : items) if (i.layerId == ly->id && itemPrintable(i, layers)) ++count;
      if (count == 0) continue;
      s += "<rect x=\"" + num(x) + "\" y=\"" + num(y - 2.4) + "\" width=\"4\" height=\"3\" "
           "fill=\"" + hexColor(ly->color) + "\" stroke=\"#111318\" stroke-width=\"0.12\"/>";
      s += "<text x=\"" + num(x + 5.5) + "\" y=\"" + num(y) + "\">" +
           xmlEscape(ly->name) + " (" + std::to_string(count) + ")</text>\n";
      y += 4.6;
    }
    s += "</g>\n";
  }
  // Title block
  double tbY = l.drawingYMm + l.drawingHMm;
  double tbH = l.printableYMm + l.printableHMm - tbY;
  if (tbH > 4) {
    s += "<rect x=\"" + num(l.printableXMm) + "\" y=\"" + num(tbY) + "\" width=\"" +
         num(l.printableWMm) + "\" height=\"" + num(tbH) +
         "\" fill=\"none\" stroke=\"#111318\" stroke-width=\"0.35\"/>\n";
    const TitleBlock& t = sheet.title;
    double x = l.printableXMm + 4;
    s += "<text x=\"" + num(x) + "\" y=\"" + num(tbY + 7) +
         "\" font-size=\"5\" font-weight=\"bold\" fill=\"#111318\">" +
         xmlEscape(t.showTitle.empty() ? "LUMEN Plot" : t.showTitle) + "</text>\n";
    s += "<text x=\"" + num(x) + "\" y=\"" + num(tbY + 12.5) +
         "\" font-size=\"3.2\" fill=\"#333845\">" +
         xmlEscape(t.sheetTitle + (t.venue.empty() ? "" : " · " + t.venue)) + "</text>\n";
    std::string meta = "Sheet " + t.sheetNumber + " · Rev " + t.revision + " · Scale 1:" +
                       std::to_string(l.scaleDenominator) + " · " +
                       toString(sheet.paper) + " · View " + toString(sheet.view);
    if (!t.drawnBy.empty()) meta += " · Drawn " + t.drawnBy;
    if (!t.date.empty()) meta += " · " + t.date;
    s += "<text x=\"" + num(x) + "\" y=\"" + num(tbY + 18) +
         "\" font-size=\"3\" fill=\"#333845\">" + xmlEscape(meta) + "</text>\n";
    if (!t.notes.empty())
      s += "<text x=\"" + num(x) + "\" y=\"" + num(tbY + 23) +
           "\" font-size=\"2.6\" fill=\"#555b6e\">" + xmlEscape(t.notes) + "</text>\n";
    s += "<text x=\"" + num(l.printableXMm + l.printableWMm - 4) + "\" y=\"" +
         num(tbY + 7) + "\" font-size=\"4\" font-weight=\"bold\" text-anchor=\"end\" "
         "fill=\"#6366f1\">LUMEN</text>\n";
  }
  if (sheet.cropMarks) {
    double m = std::max(2.0, sheet.marginMm - 3), len = 5;
    auto mark = [&](double x, double y, double dx, double dy) {
      s += "<line x1=\"" + num(x) + "\" y1=\"" + num(y) + "\" x2=\"" + num(x + dx * len) +
           "\" y2=\"" + num(y + dy * len) + "\" stroke=\"#111318\" stroke-width=\"0.15\"/>\n";
    };
    mark(m, m, -1, 0); mark(m, m, 0, -1);
    mark(l.paper.w - m, m, 1, 0); mark(l.paper.w - m, m, 0, -1);
    mark(m, l.paper.h - m, -1, 0); mark(m, l.paper.h - m, 0, 1);
    mark(l.paper.w - m, l.paper.h - m, 1, 0); mark(l.paper.w - m, l.paper.h - m, 0, 1);
  }
  s += "</svg>\n";
  return s;
}

std::string scheduleCsv(const std::vector<PlotItem>& items, const LayerStack* layers) {
  std::string s = "label,kind,layer,x_m,y_m,z_m,detail\n";
  for (const auto& i : items) {
    std::string layerName;
    if (layers) if (const Layer* l = layers->find(i.layerId)) layerName = l->name;
    s += csvField(i.label) + "," + csvField(i.kind) + "," + csvField(layerName) + "," +
         num(i.position.x, 3) + "," + num(i.position.y, 3) + "," + num(i.position.z, 3) +
         "," + csvField(i.detail) + "\n";
  }
  return s;
}
std::string plotSummaryText(const PlotSheet& sheet, const std::vector<PlotItem>& items,
                            const LayerStack* layers) {
  Aabb bounds = itemsBounds(items, layers);
  PlotLayout l = layoutSheet(sheet, bounds);
  int printable = 0;
  std::map<std::string, int> byKind;
  for (const auto& i : items)
    if (itemPrintable(i, layers)) { ++printable; byKind[i.kind]++; }
  std::string s = sheet.title.sheetNumber + " " + sheet.title.sheetTitle + " — " +
                  (sheet.title.showTitle.empty() ? "LUMEN Plot" : sheet.title.showTitle) + "\n";
  s += "Paper " + std::string(toString(sheet.paper)) + " " +
       (sheet.orientation == Orientation::Landscape ? "landscape" : "portrait") +
       " · view " + toString(sheet.view) + " · scale 1:" +
       std::to_string(l.scaleDenominator) + " · rev " + sheet.title.revision + "\n";
  s += "Items on sheet: " + std::to_string(printable) + " of " +
       std::to_string(items.size()) + "\n";
  for (const auto& [kind, count] : byKind)
    s += "  " + kind + ": " + std::to_string(count) + "\n";
  auto diags = validatePlot(sheet, items, layers);
  s += "Diagnostics: " + std::to_string(diags.size()) + "\n";
  for (const auto& d : diags) s += "  [" + d.code + "] " + d.message + "\n";
  return s;
}

SheetSet makeSheetSet(PlotSheet base, bool includeIso) {
  SheetSet set;
  struct Def { OrthoView view; const char* title; };
  std::vector<Def> defs = {{OrthoView::Top, "Lighting Plot — Plan"},
                           {OrthoView::Front, "Lighting Plot — Front Elevation"},
                           {OrthoView::Left, "Lighting Plot — Side Elevation"}};
  if (includeIso) defs.push_back({OrthoView::Isometric, "Lighting Plot — Isometric"});
  int n = 101;
  for (Def d : defs) {
    PlotSheet sheet = base;
    sheet.view = d.view;
    sheet.title.sheetTitle = d.title;
    sheet.title.sheetNumber = "A-" + std::to_string(n++);
    set.sheets.push_back(sheet);
  }
  set.indexText = "Sheet index — " +
                  (base.title.showTitle.empty() ? "LUMEN Plot" : base.title.showTitle) + "\n";
  for (const auto& sh : set.sheets)
    set.indexText += sh.title.sheetNumber + "  " + sh.title.sheetTitle + "  (rev " +
                     sh.title.revision + ")\n";
  return set;
}

} // namespace lumen::stage3
