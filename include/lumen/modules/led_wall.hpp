#pragma once
// LedWall: panel matrices (500x500 / 500x1000 / custom), curved-wall simulation
// geometry, pixel mapping (linear/serpentine), UV mapping, per-wall canvas,
// source routing. Virtual only — no video output hardware.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::modules {

struct PanelSpec {
    double widthM = 0.5, heightM = 0.5;
    int pixelsX = 128, pixelsY = 128;
    double pitchMm = 3.9;
    static PanelSpec p500x500(int px = 128);
    static PanelSpec p500x1000(int px = 128);
    static PanelSpec custom(double wM, double hM, int px, int py, double pitchMm);
    [[nodiscard]] bool valid() const;
};

enum class PixelMapping { Linear, SerpentineRows, SerpentineColumns };
enum class WallCurve { Flat, CurvedConcave, CurvedConvex };

struct PixelCoord { int panelCol = 0, panelRow = 0; int localX = 0, localY = 0; int globalX = 0, globalY = 0; };

class LedWall {
public:
    LedWall(std::string id, std::string name, PanelSpec panel, int cols, int rows);
    [[nodiscard]] const std::string& id() const { return id_; }
    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] int cols() const { return cols_; }
    [[nodiscard]] int rows() const { return rows_; }
    [[nodiscard]] int panelCount() const { return cols_ * rows_; }
    [[nodiscard]] int widthPx() const { return cols_ * panel_.pixelsX; }
    [[nodiscard]] int heightPx() const { return rows_ * panel_.pixelsY; }
    [[nodiscard]] double widthM() const { return cols_ * panel_.widthM; }
    [[nodiscard]] double heightM() const { return rows_ * panel_.heightM; }
    [[nodiscard]] const PanelSpec& panel() const { return panel_; }
    bool resize(int cols, int rows);

    void setCurve(WallCurve c, double radiusM);
    [[nodiscard]] WallCurve curve() const { return curve_; }
    // 3D position of a panel centre on the (possibly curved) wall, wall-local.
    [[nodiscard]] Vec3 panelCenter(int col, int row) const;
    [[nodiscard]] double panelYawDeg(int col) const;

    void setMapping(PixelMapping m) { mapping_ = m; }
    [[nodiscard]] PixelMapping mapping() const { return mapping_; }
    // Sequential index (data chain order) -> pixel coordinate, and inverse.
    [[nodiscard]] std::optional<PixelCoord> pixelAtChainIndex(std::int64_t index) const;
    [[nodiscard]] std::int64_t chainIndexOf(int globalX, int globalY) const; // -1 invalid
    [[nodiscard]] std::int64_t totalPixels() const { return (std::int64_t)widthPx() * heightPx(); }

    // UV: canvas normalized (0,0 top-left) <-> global pixel
    [[nodiscard]] std::pair<double, double> uvOfPixel(int globalX, int globalY) const;
    [[nodiscard]] std::optional<std::pair<int, int>> pixelAtUv(double u, double v) const;

    // Canvas: RGBA8 buffer sized widthPx*heightPx (virtual framebuffer).
    [[nodiscard]] std::vector<std::uint8_t>& canvas() { return canvas_; }
    [[nodiscard]] const std::vector<std::uint8_t>& canvas() const { return canvas_; }
    void clearCanvas(std::uint8_t r = 0, std::uint8_t g = 0, std::uint8_t b = 0, std::uint8_t a = 255);
    bool setCanvasPixel(int x, int y, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255);
    [[nodiscard]] std::uint32_t canvasPixel(int x, int y) const; // RGBA packed, 0 if OOB
    // Sample canvas in chain order (what a processor would receive; virtual).
    [[nodiscard]] std::vector<std::uint32_t> chainOrderPixels() const;

    // Source routing (ids resolved by VideoEngine)
    void setSourceId(std::string id) { sourceId_ = std::move(id); }
    [[nodiscard]] const std::string& sourceId() const { return sourceId_; }
    // Sub-rectangle of source mapped onto this wall (normalized).
    struct SourceRect { double u0 = 0, v0 = 0, u1 = 1, v1 = 1; };
    void setSourceRect(SourceRect r) { rect_ = r; }
    [[nodiscard]] SourceRect sourceRect() const { return rect_; }

    [[nodiscard]] std::string toJson() const;
    static std::optional<LedWall> fromJson(const std::string& text, std::string* error = nullptr);
private:
    void allocCanvas();
    std::string id_, name_, sourceId_;
    PanelSpec panel_;
    int cols_, rows_;
    WallCurve curve_ = WallCurve::Flat;
    double curveRadiusM_ = 10.0;
    PixelMapping mapping_ = PixelMapping::Linear;
    SourceRect rect_{};
    std::vector<std::uint8_t> canvas_;
};

} // namespace lumen::modules
