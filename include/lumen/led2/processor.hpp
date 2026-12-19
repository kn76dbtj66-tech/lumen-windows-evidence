#pragma once
// Video-processor mapping: assign LED tiles (panels) to processor output
// ports respecting per-port pixel / chain / bandwidth limits, with load
// balancing, optional redundant (backup) ports, canvas offsets and input
// scaling advice. Planning only -- no signal is sent anywhere.
#include "lumen/led2/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::led2 {

struct ProcessorSpec {
    std::string id = "proc-1";
    std::string name = "Processor";
    int portCount = 4;
    std::int64_t maxPixelsPerPort = 650000; // explicit cap (datasheet)
    std::int64_t maxTotalPixels = 0;         // 0 = portCount * per-port cap
    int maxChainPanels = 0;                  // 0 = unlimited panels per port
    int maxPortWidthPx = 0;                  // 0 = unlimited (per chain bbox)
    int maxPortHeightPx = 0;
    double bandwidthPerPortGbps = 1.0;       // link budget per port
    double linkEfficiency = 0.8;             // usable fraction after overhead
    int bitDepth = 8;                        // bits per channel
    int channelsPerPixel = 3;                // RGB
    double refreshHz = 60.0;
    int redundantPorts = 0;                  // ports reserved as backups
    bool operator==(const ProcessorSpec&) const = default;

    [[nodiscard]] int usablePorts() const {
        const int u = portCount - redundantPorts;
        return u > 0 ? u : 0;
    }
    // Pixels the link can carry at the configured depth/refresh:
    // bandwidth * efficiency / (bitsPerPixel * refresh).
    [[nodiscard]] std::int64_t bandwidthPixelCap() const;
    // Binding per-port cap: min(explicit cap, bandwidth cap).
    [[nodiscard]] std::int64_t effectivePixelsPerPort() const;
    [[nodiscard]] std::int64_t effectiveTotalPixels() const;
    [[nodiscard]] IssueList problems() const;
    // Generic planning presets (assumptions stated, not vendor datasheets).
    static ProcessorSpec gigabit4Port(std::string id = "proc-1");
    static ProcessorSpec tenGigabit4Port(std::string id = "proc-1");
};

// One tile kind; `count` identical tiles, optionally on a wall grid so the
// canvas offset of each tile can be derived (col/row of the first tile,
// filled row-major across `gridCols` columns when gridCols > 0).
struct TileSpec {
    std::string id;
    std::string name;
    int widthPx = 128;
    int heightPx = 128;
    int count = 1;
    int gridCols = 0;   // >0: tiles laid out row-major from (col,row)
    int col = 0, row = 0;
    bool operator==(const TileSpec&) const = default;
    [[nodiscard]] std::int64_t pixelsEach() const {
        return widthPx > 0 && heightPx > 0 ? std::int64_t(widthPx) * heightPx : 0;
    }
};

enum class PortStrategy {
    FillSequential, // fill port 1, then 2... (shortest cable runs, chains intact)
    BalanceLoad,    // LPT: heaviest tile to least-loaded port (even refresh)
};
const char* toString(PortStrategy s);

struct PortAssignment {
    std::string processorId;
    int port = 1;                    // 1-based
    bool redundant = false;          // backup port (mirrors nothing by itself)
    std::vector<std::string> tileIds; // expanded "tile#3", chain order
    std::int64_t pixels = 0;
    double loadFraction = 0;         // pixels / effective per-port cap
    double requiredGbps = 0;         // at spec depth/refresh, overhead incl.
    int bboxWidthPx = 0, bboxHeightPx = 0; // canvas bbox of assigned tiles
};

struct TilePlacement {
    std::string tileId;       // expanded id
    std::string processorId;
    int port = 0;             // 0 = unassigned
    int chainIndex = -1;      // order inside the port chain
    int canvasX = 0, canvasY = 0; // px offset in the wall canvas
    int widthPx = 0, heightPx = 0;
};

struct ProcessorPlan {
    std::vector<PortAssignment> ports;      // usable ports, then redundant
    std::vector<TilePlacement> placements;  // every tile, input order
    std::vector<std::string> unassigned;
    IssueList issues;
    std::int64_t totalPixels = 0;
    int canvasWidthPx = 0, canvasHeightPx = 0;
    double maxPortLoadFraction = 0;
    double meanPortLoadFraction = 0; // over usable ports that carry tiles
    [[nodiscard]] bool ok() const { return !hasErrors(issues) && unassigned.empty(); }
    [[nodiscard]] const TilePlacement* placement(const std::string& tileId) const;
};

// Assign every tile to a port of some processor. Tiles are atomic (never
// split across ports). Processors are used in input order; BalanceLoad
// balances within the whole pool of usable ports.
ProcessorPlan planProcessorMapping(const std::vector<TileSpec>& tiles,
                                   const std::vector<ProcessorSpec>& processors,
                                   PortStrategy strategy = PortStrategy::FillSequential);

// Bandwidth arithmetic (also used inside the planner).
double requiredBandwidthGbps(std::int64_t pixels, int bitDepth,
                             int channelsPerPixel, double refreshHz,
                             double linkEfficiency = 0.8);
// Highest refresh a link sustains for `pixels`; 0 on bad input.
double maxRefreshHz(std::int64_t pixels, double bandwidthGbps, int bitDepth,
                    int channelsPerPixel, double linkEfficiency = 0.8);

// How many processors of this spec for `totalPixels` at a target max load?
// -1 on bad input. Tile atomicity can push the real count higher; the
// planner's unassigned list is the authority.
int processorsNeeded(std::int64_t totalPixels, const ProcessorSpec& spec,
                     double targetLoadFraction = 0.9);

// Input scaling advice: fit a canvas into a source raster.
struct ScaleAdvice {
    double scale = 1.0;        // min(src/canvas) per axis, <= 1 means downscale
    bool fitsNative = false;   // canvas <= source on both axes
    double canvasAspect = 0, sourceAspect = 0;
    bool aspectMismatch = false; // >1% aspect difference -> bars/crop decision
    int scaledWidthPx = 0, scaledHeightPx = 0; // canvas * scale, rounded
};
ScaleAdvice scaleAdvice(int canvasW, int canvasH, int sourceW, int sourceH);

// AI-native hooks (read/suggest/explain): ranked, previewable suggestions
// only -- applying one is the operator's explicit, undoable action elsewhere.
struct ProcessorSuggestion {
    std::string title;
    std::string rationale;
    double confidence = 0; // 0..1
    PortStrategy strategy = PortStrategy::FillSequential;
    int processors = 1;
    int redundantPortsEach = 0;
};
std::vector<ProcessorSuggestion> suggestProcessorSetup(
    const std::vector<TileSpec>& tiles, const ProcessorSpec& spec,
    bool redundancyWanted = false);
std::string explainPlan(const ProcessorPlan& plan);

std::string processorReport(const ProcessorPlan& plan);
std::string processorCsv(const ProcessorPlan& plan);
std::string processorJson(const ProcessorPlan& plan);

} // namespace lumen::led2
