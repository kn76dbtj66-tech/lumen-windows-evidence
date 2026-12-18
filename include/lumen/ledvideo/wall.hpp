#pragma once
// Panel-by-panel LED wall designer + curved-wall geometry + pixel mapping.
// Virtual model only; chain order describes what a processor *would* receive.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::ledvideo {

struct Vec3 {
    double x = 0, y = 0, z = 0; // metres; x right, y up, z toward audience
    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    bool operator==(const Vec3&) const = default;
};

enum class CurveKind { Flat, Concave, Convex }; // concave wraps toward audience at edges
enum class Severity { Info, Warning, Error };

struct PanelSpec {
    std::string name = "500x500 P3.9";
    double widthM = 0.5, heightM = 0.5;
    int pixelsX = 128, pixelsY = 128;
    double pitchMm = 3.90625;
    double maxPowerW = 180.0, avgPowerW = 90.0, weightKg = 7.5, maxNits = 4500.0;
    bool outdoor = false;
    [[nodiscard]] std::vector<std::string> problems() const;
    [[nodiscard]] bool valid() const { return problems().empty(); }
    [[nodiscard]] double impliedPitchMmX() const {
        return pixelsX > 0 ? widthM * 1000.0 / pixelsX : 0;
    }
    static PanelSpec p500x500(int px = 128);
    static PanelSpec p500x1000(int px = 128);
    static PanelSpec p600x337_16x9(int px = 192);
    static PanelSpec custom(std::string name, double wM, double hM, int px, int py);
    bool operator==(const PanelSpec&) const = default;
};

struct PanelInstance {
    std::string id;
    PanelSpec spec;
    int col = 0, row = 0;             // row 0 = top
    int rotationDeg = 0;              // 0/90/180/270 clockwise as seen by audience
    bool flipH = false, flipV = false;
    bool enabled = true, locked = false;
    std::string processorId = "proc-1";
    int port = 1;
    int chainOrder = 0;               // order inside processor port chain
    double gainR = 1, gainG = 1, gainB = 1; // per-panel calibration
    double offsetXM = 0, offsetYM = 0;      // fine physical offset
    [[nodiscard]] int footprintPxX() const {
        return (rotationDeg == 90 || rotationDeg == 270) ? spec.pixelsY : spec.pixelsX;
    }
    [[nodiscard]] int footprintPxY() const {
        return (rotationDeg == 90 || rotationDeg == 270) ? spec.pixelsX : spec.pixelsY;
    }
    [[nodiscard]] double footprintM_X() const {
        return (rotationDeg == 90 || rotationDeg == 270) ? spec.heightM : spec.widthM;
    }
    [[nodiscard]] double footprintM_Y() const {
        return (rotationDeg == 90 || rotationDeg == 270) ? spec.widthM : spec.heightM;
    }
    bool operator==(const PanelInstance&) const = default;
};

struct WallConfig {
    std::string id = "wall-1", name = "Main wall";
    int cols = 8, rows = 4;
    CurveKind curve = CurveKind::Flat;
    double curveRadiusM = 12.0;
    Vec3 origin{};          // centre of wall, stage metres
    double yawDeg = 0;      // whole-wall yaw
    double brightness = 1.0; // 0..1 master
    bool operator==(const WallConfig&) const = default;
};

struct ValidationIssue {
    Severity severity = Severity::Warning;
    std::string code, message, panelId;
};

struct WallStats {
    int panelCount = 0, enabledPanels = 0, missingCells = 0;
    int widthPx = 0, heightPx = 0;
    std::int64_t totalPixels = 0;
    double widthM = 0, heightM = 0, chordWidthM = 0, arcWidthM = 0, sagittaM = 0;
    double aspect = 0, pixelAspect = 0;
    double maxPowerW = 0, avgPowerW = 0, weightKg = 0;
    int processorPortsUsed = 0, maxPanelsPerPort = 0;
    bool uniformPanels = true;
};

class WallDesigner {
public:
    explicit WallDesigner(WallConfig config = {}) : config_(std::move(config)) {}
    [[nodiscard]] const WallConfig& config() const { return config_; }
    [[nodiscard]] const std::vector<PanelInstance>& panels() const { return panels_; }
    [[nodiscard]] const PanelInstance* find(const std::string& id) const;
    [[nodiscard]] const PanelInstance* panelAt(int col, int row) const;

    // --- authoring (all undoable) ---
    bool createGrid(const PanelSpec& spec, int cols, int rows,
                    const std::string& idPrefix = "P"); // replaces panels
    bool addPanel(PanelInstance panel, std::string* error = nullptr);
    bool removePanel(const std::string& id);           // locked panels refuse
    bool movePanel(const std::string& id, int col, int row, bool swapIfOccupied = true);
    bool swapPanels(const std::string& a, const std::string& b);
    std::optional<std::string> duplicatePanel(const std::string& id, int col, int row);
    bool resizeGrid(int cols, int rows, const PanelSpec* fillSpec = nullptr);
    int fillMissing(const PanelSpec& spec, const std::string& idPrefix = "P");
    void clearPanels();
    bool setCurve(CurveKind curve, double radiusM);
    bool setBrightness(double brightness);
    bool rename(std::string name);

    // --- selection + batch edit ---
    void select(const std::string& id, bool additive = false);
    void selectRect(int col0, int row0, int col1, int row1, bool additive = false);
    void selectAll();
    void clearSelection();
    void invertSelection();
    [[nodiscard]] const std::set<std::string>& selection() const { return selection_; }
    int batchSetEnabled(bool enabled);
    int batchRotate(int deltaDeg);        // 90-degree steps, skips locked
    int batchSetProcessor(const std::string& processorId, int port);
    int batchSetGains(double r, double g, double b);
    int batchRemove();                    // skips locked

    // --- undo/redo (snapshot based, bounded) ---
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    bool undo(); bool redo();
    void setUndoLimit(std::size_t n) { undoLimit_ = n; }

    // --- geometry ---
    [[nodiscard]] double columnWidthM(int col) const;  // max footprint in column
    [[nodiscard]] double rowHeightM(int row) const;
    [[nodiscard]] int columnWidthPx(int col) const;
    [[nodiscard]] int rowHeightPx(int row) const;
    [[nodiscard]] int panelOriginPxX(int col) const;   // prefix sum
    [[nodiscard]] int panelOriginPxY(int row) const;
    [[nodiscard]] Vec3 panelCenter3D(const PanelInstance& p) const;
    // Corners TL,TR,BR,BL as seen by the audience, wall origin/yaw applied.
    [[nodiscard]] std::vector<Vec3> panelCorners3D(const PanelInstance& p) const;
    [[nodiscard]] double panelYawDeg(const PanelInstance& p) const;
    [[nodiscard]] WallStats stats() const;
    [[nodiscard]] std::vector<ValidationIssue> validate() const;
    [[nodiscard]] bool hasErrors() const;

    // --- persistence (JSON, schema "lumen.ledwall/1") ---
    [[nodiscard]] std::string toJson() const;
    static std::optional<WallDesigner> fromJson(const std::string& text,
                                                std::string* error = nullptr);
    // Human wiring report: per processor/port chain order with coordinates.
    [[nodiscard]] std::string wiringReport() const;

private:
    struct Snapshot { WallConfig config; std::vector<PanelInstance> panels; };
    void pushUndo();
    PanelInstance* findMut(const std::string& id);
    std::string uniqueId(const std::string& prefix) const;
    WallConfig config_;
    std::vector<PanelInstance> panels_;
    std::set<std::string> selection_;
    std::vector<Snapshot> undo_, redo_;
    std::size_t undoLimit_ = 100;
};

// ---------------- pixel mapping ----------------
enum class MappingMode {
    LinearRows,        // left->right, top->bottom
    SerpentineRows,    // alternate row direction (boustrophedon)
    LinearColumns,     // top->bottom, left->right
    SerpentineColumns, // alternate column direction
};
enum class MappingScope {
    PanelChain,  // traverse panels (processor chain), pixels inside each panel
    GlobalRaster // traverse the whole canvas raster, panel is derived
};

struct MappedPixel {
    std::int64_t chainIndex = -1;
    std::string panelId;
    int panelIndex = -1; // index into WallDesigner::panels() at build time
    int panelCol = -1, panelRow = -1;
    int localX = -1, localY = -1;   // inside panel footprint
    int globalX = -1, globalY = -1; // inside wall canvas
    double u = 0, v = 0;            // normalized canvas UV (pixel centre)
};

struct MappingDiagnostics {
    std::int64_t totalPixels = 0, mappedPixels = 0, duplicateGlobals = 0;
    int panelsMapped = 0, panelsSkippedDisabled = 0;
    std::vector<std::string> warnings;
};

struct RenderedWall {
    Frame canvas;                    // wall-resolution frame
    std::vector<Pixel> chainOrder;   // processor order, calibration applied
    MappingDiagnostics diagnostics;
};

class PixelMapper {
public:
    PixelMapper() = default;
    // Build (or rebuild) the map for a wall. Disabled panels are excluded
    // from the chain but still occupy canvas space (rendered black).
    MappingDiagnostics build(const WallDesigner& wall, MappingMode mode,
                             MappingScope scope = MappingScope::PanelChain);
    [[nodiscard]] bool built() const { return built_; }
    [[nodiscard]] MappingMode mode() const { return mode_; }
    [[nodiscard]] MappingScope scope() const { return scope_; }
    [[nodiscard]] const std::vector<MappedPixel>& entries() const { return entries_; }
    [[nodiscard]] int widthPx() const { return widthPx_; }
    [[nodiscard]] int heightPx() const { return heightPx_; }

    [[nodiscard]] std::optional<MappedPixel> atChainIndex(std::int64_t index) const;
    [[nodiscard]] std::int64_t chainIndexOfGlobal(int gx, int gy) const; // -1 unmapped
    [[nodiscard]] std::pair<double, double> uvOfGlobal(int gx, int gy) const;
    [[nodiscard]] std::optional<std::pair<int, int>> globalAtUv(double u, double v) const;
    // Panel-local pixel -> global canvas pixel (rotation/flip applied).
    static std::pair<int, int> localToGlobal(const WallDesigner& wall,
                                             const PanelInstance& panel, int lx, int ly);

    // Render a source frame onto the wall canvas and emit chain order.
    [[nodiscard]] RenderedWall render(const WallDesigner& wall, const Frame& source,
                                      RectF srcRect = {}, FitMode fit = FitMode::Stretch,
                                      SampleMode sample = SampleMode::Bilinear,
                                      const ColorAdjust& adjust = {}) const;
private:
    bool built_ = false;
    MappingMode mode_ = MappingMode::SerpentineRows;
    MappingScope scope_ = MappingScope::PanelChain;
    int widthPx_ = 0, heightPx_ = 0;
    std::vector<MappedPixel> entries_;
    std::vector<std::int64_t> byGlobal_; // gy*width+gx -> chain index or -1
};

std::string toString(CurveKind c);
std::string toString(MappingMode m);
std::string toString(Severity s);

} // namespace lumen::ledvideo
