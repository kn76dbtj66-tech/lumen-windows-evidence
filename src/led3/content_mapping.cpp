// LUMEN led3 content mapping implementation. Demo/planning only.
#include "lumen/led3/content_mapping.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace lumen::led3 {
namespace {
constexpr double kPi = 3.14159265358979323846;
// Column widths / row heights: max footprint in that column/row, so mixed
// panel sizes still tile deterministically. Also validates the grid.
struct GridLayout {
    std::vector<std::int64_t> colW, rowH, colX, rowY;
    std::int64_t gapXPx = 0, gapYPx = 0;
    IssueList issues;
};
GridLayout layoutGrid(const WallSpec& wall, const std::vector<PanelTile>& tiles) {
    GridLayout g;
    if (wall.cols <= 0 || wall.rows <= 0) {
        addIssue(g.issues, Severity::Error, "wall.grid_invalid", "cols/rows must be positive");
        return g;
    }
    if (!positiveFinite(wall.panelWidthMm) || !positiveFinite(wall.panelHeightMm))
        addIssue(g.issues, Severity::Error, "wall.panel_mm_invalid",
                 "panel physical size must be positive");
    if (wall.gapXMm < 0 || wall.gapYMm < 0 || !std::isfinite(wall.gapXMm) ||
        !std::isfinite(wall.gapYMm))
        addIssue(g.issues, Severity::Error, "wall.gap_invalid", "gaps must be >= 0");
    g.colW.assign(static_cast<std::size_t>(wall.cols), 0);
    g.rowH.assign(static_cast<std::size_t>(wall.rows), 0);
    std::set<std::pair<int, int>> cells;
    std::set<std::string> ids;
    double pitchSum = 0;
    std::size_t pitchCount = 0;
    for (const auto& t : tiles) {
        if (t.id.empty() || !ids.insert(t.id).second)
            addIssue(g.issues, Severity::Error, "tile.duplicate_id",
                     "duplicate or empty tile id", t.id);
        if (t.col < 0 || t.col >= wall.cols || t.row < 0 || t.row >= wall.rows) {
            addIssue(g.issues, Severity::Error, "tile.outside_grid",
                     "tile position outside wall grid", t.id);
            continue;
        }
        if (!cells.emplace(t.row, t.col).second)
            addIssue(g.issues, Severity::Error, "tile.duplicate_cell",
                     "two tiles claim the same grid cell", t.id);
        if (t.widthPx <= 0 || t.heightPx <= 0) {
            addIssue(g.issues, Severity::Error, "tile.size_invalid",
                     "panel pixel size must be positive", t.id);
            continue;
        }
        g.colW[static_cast<std::size_t>(t.col)] =
            std::max(g.colW[static_cast<std::size_t>(t.col)], t.footprintW());
        g.rowH[static_cast<std::size_t>(t.row)] =
            std::max(g.rowH[static_cast<std::size_t>(t.row)], t.footprintH());
        if (positiveFinite(wall.panelWidthMm)) {
            pitchSum += wall.panelWidthMm / static_cast<double>(t.widthPx);
            ++pitchCount;
        }
    }
    if (static_cast<std::int64_t>(cells.size()) !=
        static_cast<std::int64_t>(wall.cols) * wall.rows)
        addIssue(g.issues, Severity::Error, "wall.grid_incomplete",
                 "tiles do not cover every grid cell exactly once");
    // Gap in canvas pixels via mean pitch (only when compensating).
    const double pitch = pitchCount ? pitchSum / static_cast<double>(pitchCount) : 0.0;
    if (wall.bezelCompensation && pitch > 0) {
        g.gapXPx = static_cast<std::int64_t>(std::llround(wall.gapXMm / pitch));
        const double pitchY = wall.panelHeightMm > 0 && !tiles.empty()
                                  ? wall.panelHeightMm / static_cast<double>(tiles[0].heightPx)
                                  : pitch;
        g.gapYPx = pitchY > 0 ? static_cast<std::int64_t>(std::llround(wall.gapYMm / pitchY)) : 0;
    }
    g.colX.assign(static_cast<std::size_t>(wall.cols), 0);
    g.rowY.assign(static_cast<std::size_t>(wall.rows), 0);
    for (int c = 1; c < wall.cols; ++c)
        g.colX[static_cast<std::size_t>(c)] = g.colX[static_cast<std::size_t>(c - 1)] +
                                              g.colW[static_cast<std::size_t>(c - 1)] + g.gapXPx;
    for (int r = 1; r < wall.rows; ++r)
        g.rowY[static_cast<std::size_t>(r)] = g.rowY[static_cast<std::size_t>(r - 1)] +
                                              g.rowH[static_cast<std::size_t>(r - 1)] + g.gapYPx;
    return g;
}
} // namespace

int rotationDegrees(Rotation r) noexcept {
    switch (r) {
        case Rotation::Deg0: return 0;
        case Rotation::Deg90: return 90;
        case Rotation::Deg180: return 180;
        case Rotation::Deg270: return 270;
    }
    return 0;
}
bool rotationSwapsAxes(Rotation r) noexcept {
    return r == Rotation::Deg90 || r == Rotation::Deg270;
}

WallGeometry computeWallGeometry(const WallSpec& wall, const std::vector<PanelTile>& tiles) {
    WallGeometry geo;
    const GridLayout g = layoutGrid(wall, tiles);
    geo.issues = g.issues;
    geo.gapXPx = g.gapXPx;
    geo.gapYPx = g.gapYPx;
    if (!g.colW.empty()) {
        geo.canvasWidth = g.colX.back() + g.colW.back();
        geo.canvasHeight = g.rowY.back() + g.rowH.back();
    }
    double pitchX = 0, pitchY = 0;
    std::size_t n = 0;
    for (const auto& t : tiles) {
        if (t.present) {
            ++geo.presentPanels;
            geo.presentPixels += t.footprintW() * t.footprintH();
        } else {
            ++geo.missingPanels;
        }
        if (t.widthPx > 0 && t.heightPx > 0 && positiveFinite(wall.panelWidthMm) &&
            positiveFinite(wall.panelHeightMm)) {
            pitchX += wall.panelWidthMm / static_cast<double>(t.widthPx);
            pitchY += wall.panelHeightMm / static_cast<double>(t.heightPx);
            ++n;
        }
    }
    if (n) geo.pixelPitchMm = 0.5 * (pitchX + pitchY) / static_cast<double>(n);
    geo.physicalWidthM = (wall.cols * wall.panelWidthMm +
                          std::max(0, wall.cols - 1) * wall.gapXMm) / 1000.0;
    geo.physicalHeightM = (wall.rows * wall.panelHeightMm +
                           std::max(0, wall.rows - 1) * wall.gapYMm) / 1000.0;
    const std::int64_t canvasArea = geo.canvasWidth * geo.canvasHeight;
    geo.coveragePct = canvasArea > 0
                          ? 100.0 * static_cast<double>(geo.presentPixels) /
                                static_cast<double>(canvasArea)
                          : 0.0;
    if (geo.presentPanels == 0)
        addIssue(geo.issues, Severity::Error, "wall.no_panels", "wall has no present panels");
    if (wall.curveRadiusM < 0 || (wall.curveRadiusM > 0 && wall.curveRadiusM < 0.5))
        addIssue(geo.issues, Severity::Warning, "wall.curve_radius_unusual",
                 "curve radius below 0.5 m is not physically plausible for LED panels");
    return geo;
}

std::vector<PanelTile> makeGridTiles(int cols, int rows, std::int64_t panelW,
                                     std::int64_t panelH, const std::string& idPrefix) {
    std::vector<PanelTile> out;
    if (cols <= 0 || rows <= 0) return out;
    out.reserve(static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows));
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            PanelTile t;
            t.id = idPrefix + std::to_string(r) + "-" + std::to_string(c);
            t.row = r; t.col = c; t.widthPx = panelW; t.heightPx = panelH;
            out.push_back(std::move(t));
        }
    return out;
}

const char* toString(FitMode f) noexcept {
    switch (f) {
        case FitMode::Fit: return "fit";
        case FitMode::Fill: return "fill";
        case FitMode::Stretch: return "stretch";
        case FitMode::OneToOne: return "1:1";
        case FitMode::CenterCrop: return "center-crop";
    }
    return "fit";
}

Placement computePlacement(const ContentSpec& content, std::int64_t canvasWidth,
                           std::int64_t canvasHeight, FitMode fit, double alignX, double alignY) {
    Placement p;
    p.fit = fit;
    if (content.width <= 0 || content.height <= 0 || canvasWidth <= 0 || canvasHeight <= 0) {
        addIssue(p.issues, Severity::Error, "placement.size_invalid",
                 "content and canvas sizes must be positive");
        return p;
    }
    const double ax = clamp01(alignX), ay = clamp01(alignY);
    const double cw = static_cast<double>(content.width), ch = static_cast<double>(content.height);
    const double W = static_cast<double>(canvasWidth), H = static_cast<double>(canvasHeight);
    switch (fit) {
        case FitMode::Fit: {
            const double s = std::min(W / cw, H / ch);
            p.scaleX = p.scaleY = s;
            break;
        }
        case FitMode::Fill:
        case FitMode::CenterCrop: {
            const double s = std::max(W / cw, H / ch);
            p.scaleX = p.scaleY = s;
            break;
        }
        case FitMode::Stretch:
            p.scaleX = W / cw;
            p.scaleY = H / ch;
            break;
        case FitMode::OneToOne:
            p.scaleX = p.scaleY = 1.0;
            break;
    }
    p.offsetX = (W - cw * p.scaleX) * ax;
    p.offsetY = (H - ch * p.scaleY) * ay;
    // Visible source = content intersected with what lands on the canvas.
    const auto [vx0, vy0] = p.toContent(0, 0);
    const auto [vx1, vy1] = p.toContent(W, H);
    const double ix0 = std::max(0.0, std::min(vx0, vx1)), ix1 = std::min(cw, std::max(vx0, vx1));
    const double iy0 = std::max(0.0, std::min(vy0, vy1)), iy1 = std::min(ch, std::max(vy0, vy1));
    p.visibleSrc = {ix0, iy0, std::max(0.0, ix1 - ix0), std::max(0.0, iy1 - iy0)};
    const auto [cx0, cy0] = p.toCanvas(p.visibleSrc.x, p.visibleSrc.y);
    p.coveredCanvas = {cx0, cy0, p.visibleSrc.w * p.scaleX, p.visibleSrc.h * p.scaleY};
    p.distortionPct = p.scaleY > 0 ? std::abs(p.scaleX / p.scaleY - 1.0) * 100.0 : 0.0;
    p.letterboxPct = 100.0 * (1.0 - p.coveredCanvas.area() / (W * H));
    p.croppedPct = 100.0 * (1.0 - p.visibleSrc.area() / (cw * ch));
    if (p.distortionPct > 2.0)
        addIssue(p.issues, Severity::Warning, "placement.distortion",
                 "aspect distortion " + num(p.distortionPct) + "%");
    if (p.croppedPct > 25.0)
        addIssue(p.issues, Severity::Warning, "placement.heavy_crop",
                 num(p.croppedPct) + "% of the content is cropped away");
    if (p.letterboxPct > 25.0)
        addIssue(p.issues, Severity::Warning, "placement.heavy_letterbox",
                 num(p.letterboxPct) + "% of the canvas stays empty");
    return p;
}

const PanelMapping* MappingResult::find(const std::string& panelId) const {
    for (const auto& p : panels)
        if (p.panelId == panelId) return &p;
    return nullptr;
}

MappingResult buildMapping(const WallSpec& wall, const std::vector<PanelTile>& tiles,
                           const ContentSpec& content, FitMode fit, double alignX, double alignY) {
    MappingResult m;
    m.geometry = computeWallGeometry(wall, tiles);
    m.issues = m.geometry.issues;
    m.placement = computePlacement(content, m.geometry.canvasWidth, m.geometry.canvasHeight,
                                   fit, alignX, alignY);
    for (const auto& i : m.placement.issues) m.issues.push_back(i);
    const GridLayout g = layoutGrid(wall, tiles);
    for (const auto& t : tiles) {
        PanelMapping pm;
        pm.panelId = t.id; pm.row = t.row; pm.col = t.col;
        pm.rotation = t.rotation; pm.flipH = t.flipH; pm.flipV = t.flipV;
        pm.present = t.present;
        if (t.col >= 0 && t.col < wall.cols && t.row >= 0 && t.row < wall.rows) {
            // Centre the footprint in its cell when panels are mixed-size.
            const std::int64_t cellW = g.colW[static_cast<std::size_t>(t.col)];
            const std::int64_t cellH = g.rowH[static_cast<std::size_t>(t.row)];
            pm.dstRect = {g.colX[static_cast<std::size_t>(t.col)] + (cellW - t.footprintW()) / 2,
                          g.rowY[static_cast<std::size_t>(t.row)] + (cellH - t.footprintH()) / 2,
                          t.footprintW(), t.footprintH()};
        }
        const auto [sx, sy] = m.placement.toContent(static_cast<double>(pm.dstRect.x),
                                                    static_cast<double>(pm.dstRect.y));
        pm.srcRect = {sx, sy,
                      m.placement.scaleX != 0
                          ? static_cast<double>(pm.dstRect.w) / m.placement.scaleX : 0.0,
                      m.placement.scaleY != 0
                          ? static_cast<double>(pm.dstRect.h) / m.placement.scaleY : 0.0};
        // Visible share: overlap of dst with covered canvas.
        const RectD dst{static_cast<double>(pm.dstRect.x), static_cast<double>(pm.dstRect.y),
                        static_cast<double>(pm.dstRect.w), static_cast<double>(pm.dstRect.h)};
        const double ox = std::max(0.0, std::min(dst.right(), m.placement.coveredCanvas.right()) -
                                            std::max(dst.x, m.placement.coveredCanvas.x));
        const double oy = std::max(0.0, std::min(dst.bottom(), m.placement.coveredCanvas.bottom()) -
                                            std::max(dst.y, m.placement.coveredCanvas.y));
        pm.visiblePct = dst.area() > 0 ? 100.0 * ox * oy / dst.area() : 0.0;
        if (t.present && pm.visiblePct <= 0.0)
            addIssue(m.issues, Severity::Warning, "mapping.panel_dark",
                     "panel receives no content (letterbox/crop)", t.id);
        m.panels.push_back(std::move(pm));
    }
    // Overlap check between present panels (mixed sizes / bad grids).
    for (std::size_t i = 0; i < m.panels.size(); ++i)
        for (std::size_t j = i + 1; j < m.panels.size(); ++j)
            if (m.panels[i].present && m.panels[j].present &&
                overlapArea(m.panels[i].dstRect, m.panels[j].dstRect) > 0)
                addIssue(m.issues, Severity::Error, "mapping.panel_overlap",
                         "panel footprints overlap on the canvas",
                         m.panels[i].panelId + "/" + m.panels[j].panelId);
    return m;
}

std::optional<WallPointHit> mapCanvasPoint(const MappingResult& m, std::int64_t canvasX,
                                           std::int64_t canvasY) {
    for (const auto& p : m.panels) {
        if (!p.present || !p.dstRect.contains(canvasX, canvasY)) continue;
        WallPointHit hit;
        hit.panelId = p.panelId;
        // Footprint-local coordinates, then undo flip, then undo rotation to
        // get the native panel pixel.
        std::int64_t fx = canvasX - p.dstRect.x, fy = canvasY - p.dstRect.y;
        if (p.flipH) fx = p.dstRect.w - 1 - fx;
        if (p.flipV) fy = p.dstRect.h - 1 - fy;
        switch (p.rotation) {
            case Rotation::Deg0: hit.localX = fx; hit.localY = fy; break;
            case Rotation::Deg90: // footprint (x,y) came from native (y, H-1-x)... inverse:
                hit.localX = fy; hit.localY = p.dstRect.w - 1 - fx; break;
            case Rotation::Deg180:
                hit.localX = p.dstRect.w - 1 - fx; hit.localY = p.dstRect.h - 1 - fy; break;
            case Rotation::Deg270:
                hit.localX = p.dstRect.h - 1 - fy; hit.localY = fx; break;
        }
        const auto [cx, cy] = m.placement.toContent(static_cast<double>(canvasX) + 0.5,
                                                    static_cast<double>(canvasY) + 0.5);
        hit.contentX = cx; hit.contentY = cy;
        hit.inContent = m.placement.visibleSrc.contains(cx, cy);
        return hit;
    }
    return std::nullopt;
}
ContentPointHit mapContentPoint(const MappingResult& m, double contentX, double contentY) {
    ContentPointHit hit;
    const auto [cx, cy] = m.placement.toCanvas(contentX, contentY);
    hit.canvasX = cx; hit.canvasY = cy;
    hit.panel = mapCanvasPoint(m, static_cast<std::int64_t>(std::floor(cx)),
                               static_cast<std::int64_t>(std::floor(cy)));
    return hit;
}

IssueList validateZones(const std::vector<Zone>& zones, std::int64_t canvasWidth,
                        std::int64_t canvasHeight, double* uncoveredPct) {
    IssueList issues;
    const RectI canvas{0, 0, canvasWidth, canvasHeight};
    std::set<std::string> ids;
    std::int64_t covered = 0;
    for (const auto& z : zones) {
        if (z.id.empty() || !ids.insert(z.id).second)
            addIssue(issues, Severity::Error, "zone.duplicate_id",
                     "duplicate or empty zone id", z.id);
        if (z.wallRect.area() <= 0)
            addIssue(issues, Severity::Error, "zone.empty", "zone rect is empty", z.id);
        else if (!containsRect(canvas, z.wallRect))
            addIssue(issues, Severity::Error, "zone.outside_canvas",
                     "zone extends outside the canvas", z.id);
        if (z.enabled) covered += overlapArea(z.wallRect, canvas);
    }
    for (std::size_t i = 0; i < zones.size(); ++i)
        for (std::size_t j = i + 1; j < zones.size(); ++j) {
            const auto& a = zones[i];
            const auto& b = zones[j];
            if (a.enabled && b.enabled && a.zOrder == b.zOrder &&
                overlapArea(a.wallRect, b.wallRect) > 0)
                addIssue(issues, Severity::Warning, "zone.overlap_same_z",
                         "enabled zones overlap at the same z-order", a.id + "/" + b.id);
        }
    if (uncoveredPct) {
        const std::int64_t area = canvas.area();
        *uncoveredPct = area > 0
                            ? clampd(100.0 * (1.0 - static_cast<double>(covered) /
                                                        static_cast<double>(area)),
                                     0.0, 100.0)
                            : 100.0;
    }
    return issues;
}

std::vector<WallSpanSlice> spanContentAcrossWalls(
    const ContentSpec& content, const std::vector<std::pair<std::int64_t, std::int64_t>>& walls,
    double gapPx, IssueList* issues) {
    std::vector<WallSpanSlice> out;
    if (content.width <= 0 || content.height <= 0 || walls.empty() || gapPx < 0) {
        if (issues) addIssue(*issues, Severity::Error, "span.invalid",
                             "content/walls/gap invalid for spanning");
        return out;
    }
    double totalW = 0;
    std::int64_t maxH = 0;
    for (const auto& w : walls) {
        if (w.first <= 0 || w.second <= 0) {
            if (issues) addIssue(*issues, Severity::Error, "span.wall_invalid",
                                 "wall canvas size must be positive");
            return {};
        }
        totalW += static_cast<double>(w.first);
        maxH = std::max(maxH, w.second);
    }
    const double gaps = gapPx * static_cast<double>(walls.size() - 1);
    const double usable = static_cast<double>(content.width) - gaps;
    if (usable <= 0) {
        if (issues) addIssue(*issues, Severity::Error, "span.gap_too_large",
                             "hidden gaps consume the whole content width");
        return out;
    }
    double cursor = 0;
    for (std::size_t i = 0; i < walls.size(); ++i) {
        const double sliceW = usable * static_cast<double>(walls[i].first) / totalW;
        const double sliceH = static_cast<double>(content.height) *
                              static_cast<double>(walls[i].second) / static_cast<double>(maxH);
        out.push_back(WallSpanSlice{i, RectD{cursor, 0, sliceW, sliceH}});
        cursor += sliceW + gapPx;
    }
    return out;
}

CurveGeometry curveGeometry(const WallSpec& wall) noexcept {
    CurveGeometry c;
    if (wall.curveRadiusM <= 0 || wall.cols <= 0 || !positiveFinite(wall.panelWidthMm))
        return c;
    c.curved = true;
    const double panelArcM = (wall.panelWidthMm + wall.gapXMm) / 1000.0;
    const double r = wall.curveRadiusM;
    c.panelAngleDeg = panelArcM / r * 180.0 / kPi;
    c.arcWidthM = wall.cols * wall.panelWidthMm / 1000.0 +
                  std::max(0, wall.cols - 1) * wall.gapXMm / 1000.0;
    const double totalRad = c.arcWidthM / r;
    c.totalAngleDeg = totalRad * 180.0 / kPi;
    c.chordWidthM = 2.0 * r * std::sin(totalRad / 2.0);
    c.sagittaM = r * (1.0 - std::cos(totalRad / 2.0));
    c.distortionFactor = c.chordWidthM > 0 ? c.arcWidthM / c.chordWidthM : 1.0;
    return c;
}

double minViewingDistanceM(double pixelPitchMm) noexcept {
    if (!positiveFinite(pixelPitchMm)) return 0.0;
    // Pitch subtends 1 arcminute: d = pitch / tan(1/60 deg).
    return pixelPitchMm / 1000.0 / std::tan(kPi / (180.0 * 60.0));
}
double pixelsPerDegree(double pixelPitchMm, double distanceM) noexcept {
    if (!positiveFinite(pixelPitchMm) || !positiveFinite(distanceM)) return 0.0;
    const double pitchDeg = std::atan((pixelPitchMm / 1000.0) / distanceM) * 180.0 / kPi;
    return pitchDeg > 0 ? 1.0 / pitchDeg : 0.0;
}
double optimalViewingDistanceM(double pixelPitchMm) noexcept {
    if (!positiveFinite(pixelPitchMm)) return 0.0;
    // 60 PPD: one pixel per arcminute -- same geometry as min distance; the
    // "optimal" planning figure uses 40 PPD (comfortable, not retina).
    const double pitchM = pixelPitchMm / 1000.0;
    return pitchM / std::tan((1.0 / 40.0) * kPi / 180.0);
}
std::pair<std::int64_t, std::int64_t> recommendedContentRes(std::int64_t canvasWidth,
                                                            std::int64_t canvasHeight,
                                                            double pixelPitchMm, double distanceM,
                                                            double targetPpd) noexcept {
    if (canvasWidth <= 0 || canvasHeight <= 0) return {0, 0};
    const double ppd = pixelsPerDegree(pixelPitchMm, distanceM);
    if (ppd <= 0 || !positiveFinite(targetPpd) || ppd <= targetPpd)
        return {canvasWidth, canvasHeight};
    const double factor = targetPpd / ppd;
    return {std::max<std::int64_t>(1, static_cast<std::int64_t>(std::llround(canvasWidth * factor))),
            std::max<std::int64_t>(1, static_cast<std::int64_t>(std::llround(canvasHeight * factor)))};
}

const char* toString(PatternKind p) noexcept {
    switch (p) {
        case PatternKind::White: return "white";
        case PatternKind::Black: return "black";
        case PatternKind::Primaries: return "primaries";
        case PatternKind::GraySteps: return "gray steps";
        case PatternKind::Grid: return "grid";
        case PatternKind::Checker: return "checker";
        case PatternKind::PanelId: return "panel id";
        case PatternKind::Gradient: return "gradient";
    }
    return "white";
}
Rgb8 patternColorAt(PatternKind kind, std::int64_t x, std::int64_t y, std::int64_t width,
                    std::int64_t height, std::int64_t panelIndex) noexcept {
    if (width <= 0 || height <= 0 || x < 0 || y < 0 || x >= width || y >= height) return {};
    switch (kind) {
        case PatternKind::White: return {255, 255, 255};
        case PatternKind::Black: return {0, 0, 0};
        case PatternKind::Primaries: {
            const int band = static_cast<int>(x * 4 / width);
            if (band == 0) return {255, 0, 0};
            if (band == 1) return {0, 255, 0};
            if (band == 2) return {0, 0, 255};
            return {255, 255, 255};
        }
        case PatternKind::GraySteps: {
            const std::int64_t step = std::min<std::int64_t>(9, x * 10 / width);
            const auto v = static_cast<std::uint8_t>(step * 255 / 9);
            return {v, v, v};
        }
        case PatternKind::Grid: {
            const bool line = (x % 64 == 0) || (y % 64 == 0) || x == width - 1 || y == height - 1;
            return line ? Rgb8{255, 255, 255} : Rgb8{16, 16, 16};
        }
        case PatternKind::Checker: {
            const bool dark = ((x / 32) + (y / 32)) % 2 == 0;
            return dark ? Rgb8{0, 0, 0} : Rgb8{255, 255, 255};
        }
        case PatternKind::PanelId: {
            // Golden-ratio hue walk encoded in RGB steps; adjacent panels differ.
            const std::int64_t i = panelIndex < 0 ? 0 : panelIndex;
            return {static_cast<std::uint8_t>((i * 97 + 40) % 256),
                    static_cast<std::uint8_t>((i * 57 + 120) % 256),
                    static_cast<std::uint8_t>((i * 173 + 200) % 256)};
        }
        case PatternKind::Gradient: {
            const auto v = static_cast<std::uint8_t>(width > 1 ? x * 255 / (width - 1) : 255);
            return {v, v, v};
        }
    }
    return {};
}
std::vector<PatternStep> commissioningPatternPlan() {
    return {{PatternKind::White, "uniformity and seam check at target brightness", 30},
            {PatternKind::Primaries, "primary chromaticity / dead channel check", 20},
            {PatternKind::GraySteps, "gray tracking and low-end banding", 20},
            {PatternKind::Gradient, "smoothness, bit depth and contouring", 15},
            {PatternKind::Grid, "geometry, rotation and gap compensation", 20},
            {PatternKind::Checker, "pixel-level sharpness and scaling artefacts", 10},
            {PatternKind::PanelId, "identify every panel from one photo", 15},
            {PatternKind::Black, "black level, stuck-on pixels, light leak", 15}};
}

std::string mappingToCsv(const MappingResult& m) {
    std::string out =
        "panel,row,col,present,rotation,flip_h,flip_v,dst_x,dst_y,dst_w,dst_h,"
        "src_x,src_y,src_w,src_h,visible_pct\n";
    for (const auto& p : m.panels)
        out += csvField(p.panelId) + "," + std::to_string(p.row) + "," + std::to_string(p.col) +
               "," + (p.present ? "1" : "0") + "," + std::to_string(rotationDegrees(p.rotation)) +
               "," + (p.flipH ? "1" : "0") + "," + (p.flipV ? "1" : "0") + "," +
               std::to_string(p.dstRect.x) + "," + std::to_string(p.dstRect.y) + "," +
               std::to_string(p.dstRect.w) + "," + std::to_string(p.dstRect.h) + "," +
               num(p.srcRect.x) + "," + num(p.srcRect.y) + "," + num(p.srcRect.w) + "," +
               num(p.srcRect.h) + "," + num(p.visiblePct) + "\n";
    return out;
}
std::string mappingToJson(const MappingResult& m) {
    std::ostringstream ss;
    ss << "{\"canvas\":{\"width\":" << m.geometry.canvasWidth
       << ",\"height\":" << m.geometry.canvasHeight
       << "},\"pixelPitchMm\":" << num(m.geometry.pixelPitchMm)
       << ",\"coveragePct\":" << num(m.geometry.coveragePct) << ",\"fit\":\""
       << toString(m.placement.fit) << "\",\"scaleX\":" << num(m.placement.scaleX)
       << ",\"scaleY\":" << num(m.placement.scaleY)
       << ",\"letterboxPct\":" << num(m.placement.letterboxPct)
       << ",\"croppedPct\":" << num(m.placement.croppedPct) << ",\"panels\":[";
    for (std::size_t i = 0; i < m.panels.size(); ++i) {
        const auto& p = m.panels[i];
        ss << (i ? "," : "") << "{\"id\":\"" << jsonEscape(p.panelId)
           << "\",\"row\":" << p.row << ",\"col\":" << p.col
           << ",\"present\":" << (p.present ? "true" : "false")
           << ",\"rotation\":" << rotationDegrees(p.rotation) << ",\"dst\":[" << p.dstRect.x
           << "," << p.dstRect.y << "," << p.dstRect.w << "," << p.dstRect.h << "],\"src\":["
           << num(p.srcRect.x) << "," << num(p.srcRect.y) << "," << num(p.srcRect.w) << ","
           << num(p.srcRect.h) << "],\"visiblePct\":" << num(p.visiblePct) << "}";
    }
    ss << "]}\n";
    return ss.str();
}
std::string mappingReport(const MappingResult& m) {
    std::ostringstream ss;
    ss << "LUMEN LED content mapping (planning preview, demo mode)\n"
       << "Canvas " << m.geometry.canvasWidth << "x" << m.geometry.canvasHeight << ", pitch "
       << num(m.geometry.pixelPitchMm) << " mm, physical " << num(m.geometry.physicalWidthM)
       << "x" << num(m.geometry.physicalHeightM) << " m, panels "
       << m.geometry.presentPanels << " present / " << m.geometry.missingPanels
       << " missing, coverage " << num(m.geometry.coveragePct) << "%\n"
       << "Fit " << toString(m.placement.fit) << " scale " << num(m.placement.scaleX) << "x"
       << num(m.placement.scaleY) << ", letterbox " << num(m.placement.letterboxPct)
       << "%, cropped " << num(m.placement.croppedPct) << "%, distortion "
       << num(m.placement.distortionPct) << "%\n";
    for (const auto& i : m.issues)
        ss << "  [" << toString(i.severity) << "] " << i.code << ": " << i.message
           << (i.subjectId.empty() ? "" : " (" + i.subjectId + ")") << "\n";
    return ss.str();
}

// ----------------------------------------------------------------- AI hooks
FitSuggestion suggestFitMode(const ContentSpec& content, std::int64_t canvasWidth,
                             std::int64_t canvasHeight) {
    FitSuggestion s;
    if (content.width <= 0 || content.height <= 0 || canvasWidth <= 0 || canvasHeight <= 0) {
        s.confidence = 0;
        s.rationale = "invalid content or canvas size";
        return s;
    }
    if (content.width == canvasWidth && content.height == canvasHeight) {
        s.fit = FitMode::OneToOne;
        s.confidence = 0.99;
        s.rationale = "content is pixel-perfect for this canvas; never scale it";
        return s;
    }
    const double contentAspect = static_cast<double>(content.width) / content.height;
    const double canvasAspect = static_cast<double>(canvasWidth) / canvasHeight;
    const double mismatch = std::abs(contentAspect / canvasAspect - 1.0) * 100.0;
    if (mismatch < 1.0) {
        s.fit = FitMode::Stretch;
        s.confidence = 0.9;
        s.rationale = "aspects match within 1%; stretch distortion is invisible";
    } else if (mismatch < 12.0) {
        s.fit = FitMode::Fill;
        s.confidence = 0.8;
        s.rationale = "small aspect mismatch (" + num(mismatch) +
                      "%); fill crops little and leaves no bars";
    } else {
        s.fit = FitMode::Fit;
        s.confidence = 0.75;
        s.rationale = "large aspect mismatch (" + num(mismatch) +
                      "%); fit preserves the whole frame, bars can host graphics";
    }
    return s;
}
std::vector<std::string> explainMapping(const MappingResult& m) {
    std::vector<std::string> out;
    if (m.placement.letterboxPct > 1.0)
        out.push_back(num(m.placement.letterboxPct) +
                      "% of the canvas is empty (letterbox); fill would crop instead.");
    if (m.placement.croppedPct > 1.0)
        out.push_back(num(m.placement.croppedPct) +
                      "% of the content is cropped; keep titles inside the visible area.");
    if (m.geometry.missingPanels > 0)
        out.push_back(std::to_string(m.geometry.missingPanels) +
                      " missing panel(s) punch holes in the image; check content avoids them.");
    if (m.geometry.gapXPx > 0 || m.geometry.gapYPx > 0)
        out.push_back("Bezel compensation hides " + std::to_string(m.geometry.gapXPx) + "x" +
                      std::to_string(m.geometry.gapYPx) +
                      " canvas pixels per gap so geometry stays true across seams.");
    std::size_t dark = 0;
    for (const auto& p : m.panels)
        if (p.present && p.visiblePct <= 0.0) ++dark;
    if (dark > 0)
        out.push_back(std::to_string(dark) + " present panel(s) receive no content at all.");
    if (out.empty())
        out.push_back("Content covers the wall cleanly with no crop, bars or holes.");
    return out;
}

} // namespace lumen::led3
