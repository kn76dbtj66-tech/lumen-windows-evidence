#pragma once
// LUMEN stage3 — print plot depth (Stage Designer paperwork).
// Paper sizes, standard drawing scales, fit-to-page, tiling, title block,
// legend, scale bar, north/audience arrow, crop marks, deterministic SVG
// rendering of the plot (items + measurements + dimensions), schedule CSV,
// multi-sheet sets and plot validation diagnostics (off-sheet items, tiny
// text, overlapping labels). Pure string generation — no printer/driver I/O.
// Demo/visualization only. No physical output of any kind.
#include "lumen/stage3/layers.hpp"
#include "lumen/stage3/measure.hpp"
#include "lumen/stage3/views.hpp"
#include <string>
#include <vector>

namespace lumen::stage3 {

enum class PaperSize { A0, A1, A2, A3, A4, A5, Letter, Legal, Tabloid };
enum class Orientation { Portrait, Landscape };
struct PaperMm { double w = 297, h = 210; }; // after orientation
PaperMm paperMm(PaperSize p, Orientation o = Orientation::Landscape);
const char* toString(PaperSize p);
std::optional<PaperSize> paperSizeFromString(const std::string& s);

// Standard architectural scales 1:N (metric plot practice).
std::vector<int> standardScaleDenominators();
// Largest standard scale (smallest N) whose drawing of bounds fits the
// printable area; nullopt when even 1:500 does not fit (tile instead).
std::optional<int> fitScaleDenominator(double boundsWM, double boundsHM,
                                       double printableWMm, double printableHMm);
// Actual scale when fitting freely (not snapped): returns denominator N.
double freeFitDenominator(double boundsWM, double boundsHM,
                          double printableWMm, double printableHMm);

// Tiling a too-large drawing over multiple sheets with overlap.
struct TilePlan {
  int cols = 1, rows = 1;
  double tileWorldWM = 0, tileWorldHM = 0;   // world metres per tile (excl. overlap)
  double overlapM = 0;
  int pageCount() const { return cols * rows; }
  // World-plane origin (min corner) of tile (col,row), row 0 = top.
  Vec2 tileOriginM(int col, int row, Vec2 boundsMinM) const;
};
TilePlan planTiles(double boundsWM, double boundsHM, double printableWMm,
                   double printableHMm, int scaleDenominator, double overlapMm = 10);

struct PlotItem {
  std::uint64_t objectId = 0;
  std::string label;               // e.g. fixture id "101"
  std::string kind;                // "fixture","truss","riser","speaker",...
  Vec3 position;
  double radiusM = 0.18;           // symbol size in world metres
  std::uint64_t layerId = 0;
  std::string detail;              // schedule extra: mode/address/...
};

struct TitleBlock {
  std::string showTitle, venue, drawnBy, date, revision = "A";
  std::string sheetNumber = "A-101", sheetTitle = "Lighting Plot";
  std::string notes;
};

struct PlotSheet {
  PaperSize paper = PaperSize::A3;
  Orientation orientation = Orientation::Landscape;
  double marginMm = 10;
  double titleBlockHeightMm = 28;
  OrthoView view = OrthoView::Top;
  int scaleDenominator = 0;        // 0 = auto-fit to standard scale
  bool showGrid = true;
  double gridStepM = 1.0;
  bool showLegend = true;
  bool showScaleBar = true;
  bool showNorthArrow = true;      // audience direction arrow
  bool cropMarks = false;
  double labelTextMm = 2.6;
  TitleBlock title;
  // World-plane centre; nullopt = centre of item bounds.
  std::optional<Vec2> centerPlaneM;
};

struct PlotLayout {
  PaperMm paper;
  double printableXMm = 0, printableYMm = 0, printableWMm = 0, printableHMm = 0;
  double drawingXMm = 0, drawingYMm = 0, drawingWMm = 0, drawingHMm = 0;
  int scaleDenominator = 50;
  double mmPerMetre = 20;          // 1000 / denominator
  Vec2 centerPlaneM;
  // World plane metres -> page mm (y down).
  Vec2 planeToPageMm(Vec2 planeM) const;
  Vec2 worldToPageMm(Vec3 p, OrthoView view) const;
};
// Resolve auto scale + geometry for a sheet over the given world bounds.
PlotLayout layoutSheet(const PlotSheet& sheet, const Aabb& worldBounds);

struct PlotDiagnostic { std::string code; std::string message; std::uint64_t objectId = 0; };
// Off-sheet items, text below legible size, empty plot, label overlaps.
std::vector<PlotDiagnostic> validatePlot(const PlotSheet& sheet,
                                         const std::vector<PlotItem>& items,
                                         const LayerStack* layers = nullptr);

// Deterministic SVG (mm units, viewBox in mm). Hidden/non-printable layers
// are excluded when a stack is given; measurements drawn when provided.
std::string renderPlotSvg(const PlotSheet& sheet, const std::vector<PlotItem>& items,
                          const LayerStack* layers = nullptr,
                          const std::vector<Measurement>* measurements = nullptr);
// Schedule CSV: label,kind,layer,x_m,y_m,z_m,detail (RFC4180 quoting).
std::string scheduleCsv(const std::vector<PlotItem>& items,
                        const LayerStack* layers = nullptr);
// Plain-text sheet summary for paperwork/email.
std::string plotSummaryText(const PlotSheet& sheet, const std::vector<PlotItem>& items,
                            const LayerStack* layers = nullptr);

// Multi-sheet set: Top/Front/Left (+Iso optional) with A-10x numbering.
struct SheetSet { std::vector<PlotSheet> sheets; std::string indexText; };
SheetSet makeSheetSet(PlotSheet base, bool includeIso = false);

std::string xmlEscape(const std::string& s);

} // namespace lumen::stage3
