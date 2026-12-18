#include "lumen/modules/led_wall.hpp"
#include "lumen/core/json.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::modules {
namespace json = lumen::core::json;

PanelSpec PanelSpec::p500x500(int px) { return {0.5, 0.5, px, px, 500.0 / std::max(1, px)}; }
PanelSpec PanelSpec::p500x1000(int px) { return {0.5, 1.0, px, px * 2, 500.0 / std::max(1, px)}; }
PanelSpec PanelSpec::custom(double wM, double hM, int px, int py, double pitchMm) {
    return {wM, hM, px, py, pitchMm};
}
bool PanelSpec::valid() const {
    return widthM > 0 && heightM > 0 && pixelsX > 0 && pixelsY > 0 && pitchMm > 0;
}

LedWall::LedWall(std::string id, std::string name, PanelSpec panel, int cols, int rows)
    : id_(std::move(id)), name_(std::move(name)), panel_(panel),
      cols_(std::max(1, cols)), rows_(std::max(1, rows)) {
    allocCanvas();
}
void LedWall::allocCanvas() {
    canvas_.assign(static_cast<std::size_t>(widthPx()) * heightPx() * 4, 0);
    clearCanvas();
}
bool LedWall::resize(int cols, int rows) {
    if (cols < 1 || rows < 1 || cols > 200 || rows > 200) return false;
    cols_ = cols; rows_ = rows;
    allocCanvas();
    return true;
}
void LedWall::setCurve(WallCurve c, double radiusM) {
    curve_ = c;
    curveRadiusM_ = std::max(0.5, radiusM);
}

double LedWall::panelYawDeg(int col) const {
    if (curve_ == WallCurve::Flat || col < 0 || col >= cols_) return 0;
    double arcPerPanel = panel_.widthM / curveRadiusM_; // radians
    double centreOffset = (col - (cols_ - 1) / 2.0) * arcPerPanel;
    double yaw = rad2deg(centreOffset);
    return curve_ == WallCurve::CurvedConcave ? yaw : -yaw;
}

Vec3 LedWall::panelCenter(int col, int row) const {
    double y = (row - (rows_ - 1) / 2.0) * panel_.heightM;
    if (curve_ == WallCurve::Flat) {
        double x = (col - (cols_ - 1) / 2.0) * panel_.widthM;
        return {x, y, 0};
    }
    double theta = (col - (cols_ - 1) / 2.0) * (panel_.widthM / curveRadiusM_);
    double x = std::sin(theta) * curveRadiusM_;
    double z = (1.0 - std::cos(theta)) * curveRadiusM_;
    if (curve_ == WallCurve::CurvedConvex) z = -z;
    // Concave (wrapping toward audience at edges): edges come forward (+z).
    return {x, y, z};
}

std::optional<PixelCoord> LedWall::pixelAtChainIndex(std::int64_t index) const {
    if (index < 0 || index >= totalPixels()) return std::nullopt;
    int gx, gy;
    switch (mapping_) {
        case PixelMapping::Linear:
            gx = static_cast<int>(index % widthPx());
            gy = static_cast<int>(index / widthPx());
            break;
        case PixelMapping::SerpentineRows: {
            gy = static_cast<int>(index / widthPx());
            int inRow = static_cast<int>(index % widthPx());
            gx = (gy % 2 == 0) ? inRow : (widthPx() - 1 - inRow);
            break;
        }
        case PixelMapping::SerpentineColumns: {
            gx = static_cast<int>(index / heightPx());
            int inCol = static_cast<int>(index % heightPx());
            gy = (gx % 2 == 0) ? inCol : (heightPx() - 1 - inCol);
            break;
        }
        default: return std::nullopt;
    }
    PixelCoord c;
    c.globalX = gx; c.globalY = gy;
    c.panelCol = gx / panel_.pixelsX; c.panelRow = gy / panel_.pixelsY;
    c.localX = gx % panel_.pixelsX; c.localY = gy % panel_.pixelsY;
    return c;
}

std::int64_t LedWall::chainIndexOf(int globalX, int globalY) const {
    if (globalX < 0 || globalY < 0 || globalX >= widthPx() || globalY >= heightPx()) return -1;
    switch (mapping_) {
        case PixelMapping::Linear:
            return static_cast<std::int64_t>(globalY) * widthPx() + globalX;
        case PixelMapping::SerpentineRows: {
            int inRow = (globalY % 2 == 0) ? globalX : (widthPx() - 1 - globalX);
            return static_cast<std::int64_t>(globalY) * widthPx() + inRow;
        }
        case PixelMapping::SerpentineColumns: {
            int inCol = (globalX % 2 == 0) ? globalY : (heightPx() - 1 - globalY);
            return static_cast<std::int64_t>(globalX) * heightPx() + inCol;
        }
    }
    return -1;
}

std::pair<double, double> LedWall::uvOfPixel(int globalX, int globalY) const {
    return {(globalX + 0.5) / widthPx(), (globalY + 0.5) / heightPx()};
}
std::optional<std::pair<int, int>> LedWall::pixelAtUv(double u, double v) const {
    if (u < 0 || u >= 1 || v < 0 || v >= 1) return std::nullopt;
    return std::pair{static_cast<int>(u * widthPx()), static_cast<int>(v * heightPx())};
}

void LedWall::clearCanvas(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    for (std::size_t i = 0; i + 3 < canvas_.size(); i += 4) {
        canvas_[i] = r; canvas_[i + 1] = g; canvas_[i + 2] = b; canvas_[i + 3] = a;
    }
}
bool LedWall::setCanvasPixel(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    if (x < 0 || y < 0 || x >= widthPx() || y >= heightPx()) return false;
    std::size_t i = (static_cast<std::size_t>(y) * widthPx() + x) * 4;
    canvas_[i] = r; canvas_[i + 1] = g; canvas_[i + 2] = b; canvas_[i + 3] = a;
    return true;
}
std::uint32_t LedWall::canvasPixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= widthPx() || y >= heightPx()) return 0;
    std::size_t i = (static_cast<std::size_t>(y) * widthPx() + x) * 4;
    return (static_cast<std::uint32_t>(canvas_[i]) << 24) |
           (static_cast<std::uint32_t>(canvas_[i + 1]) << 16) |
           (static_cast<std::uint32_t>(canvas_[i + 2]) << 8) |
           static_cast<std::uint32_t>(canvas_[i + 3]);
}
std::vector<std::uint32_t> LedWall::chainOrderPixels() const {
    std::vector<std::uint32_t> out;
    out.reserve(static_cast<std::size_t>(totalPixels()));
    for (std::int64_t i = 0; i < totalPixels(); ++i) {
        auto c = pixelAtChainIndex(i);
        out.push_back(c ? canvasPixel(c->globalX, c->globalY) : 0);
    }
    return out;
}

std::string LedWall::toJson() const {
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-led-wall");
    root.set("id", id_); root.set("name", name_);
    root.set("cols", cols_); root.set("rows", rows_);
    json::Value panel(json::Value::Object{});
    panel.set("widthM", panel_.widthM); panel.set("heightM", panel_.heightM);
    panel.set("pixelsX", panel_.pixelsX); panel.set("pixelsY", panel_.pixelsY);
    panel.set("pitchMm", panel_.pitchMm);
    root.set("panel", std::move(panel));
    root.set("curve", curve_ == WallCurve::Flat ? "flat"
                      : curve_ == WallCurve::CurvedConcave ? "concave" : "convex");
    root.set("curveRadiusM", curveRadiusM_);
    root.set("mapping", mapping_ == PixelMapping::Linear ? "linear"
                        : mapping_ == PixelMapping::SerpentineRows ? "serpentine-rows"
                                                                    : "serpentine-columns");
    root.set("sourceId", sourceId_);
    json::Value rect(json::Value::Object{});
    rect.set("u0", rect_.u0); rect.set("v0", rect_.v0);
    rect.set("u1", rect_.u1); rect.set("v1", rect_.v1);
    root.set("sourceRect", std::move(rect));
    return root.dump(true);
}

std::optional<LedWall> LedWall::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok) { if (error) *error = parsed.error; return std::nullopt; }
    const auto& r = parsed.value;
    const auto* panelJ = r.find("panel");
    if (!panelJ) { if (error) *error = "missing panel"; return std::nullopt; }
    PanelSpec panel;
    panel.widthM = panelJ->find("widthM") ? panelJ->find("widthM")->asNumber(0.5) : 0.5;
    panel.heightM = panelJ->find("heightM") ? panelJ->find("heightM")->asNumber(0.5) : 0.5;
    panel.pixelsX = panelJ->find("pixelsX") ? panelJ->find("pixelsX")->asInt(128) : 128;
    panel.pixelsY = panelJ->find("pixelsY") ? panelJ->find("pixelsY")->asInt(128) : 128;
    panel.pitchMm = panelJ->find("pitchMm") ? panelJ->find("pitchMm")->asNumber(3.9) : 3.9;
    if (!panel.valid()) { if (error) *error = "invalid panel spec"; return std::nullopt; }
    LedWall wall(r.find("id") ? r.find("id")->asString() : "",
                 r.find("name") ? r.find("name")->asString() : "", panel,
                 r.find("cols") ? r.find("cols")->asInt(1) : 1,
                 r.find("rows") ? r.find("rows")->asInt(1) : 1);
    std::string curve = r.find("curve") ? r.find("curve")->asString() : "flat";
    wall.setCurve(curve == "concave" ? WallCurve::CurvedConcave
                  : curve == "convex" ? WallCurve::CurvedConvex : WallCurve::Flat,
                  r.find("curveRadiusM") ? r.find("curveRadiusM")->asNumber(10) : 10);
    std::string mapping = r.find("mapping") ? r.find("mapping")->asString() : "linear";
    wall.setMapping(mapping == "serpentine-rows" ? PixelMapping::SerpentineRows
                    : mapping == "serpentine-columns" ? PixelMapping::SerpentineColumns
                                                       : PixelMapping::Linear);
    wall.setSourceId(r.find("sourceId") ? r.find("sourceId")->asString() : "");
    if (const auto* rect = r.find("sourceRect")) {
        SourceRect sr;
        sr.u0 = rect->find("u0") ? rect->find("u0")->asNumber() : 0;
        sr.v0 = rect->find("v0") ? rect->find("v0")->asNumber() : 0;
        sr.u1 = rect->find("u1") ? rect->find("u1")->asNumber(1) : 1;
        sr.v1 = rect->find("v1") ? rect->find("v1")->asNumber(1) : 1;
        wall.setSourceRect(sr);
    }
    return wall;
}

} // namespace lumen::modules
