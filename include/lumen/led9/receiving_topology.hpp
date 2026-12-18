#pragma once
// Receiving-card / hub / module topology (demo-mode planning arithmetic).
// Models the inside of the wall: cabinets -> modules -> hub ports ->
// receiving cards -> daisy chains on sender ports, plus what goes dark
// when a card or a whole chain fails, with or without a redundant loop.
// No card is configured and no signal is sent; limits are caller-supplied.
#include "lumen/led9/common.hpp"

namespace lumen::led9 {

struct CabinetUnit {
    std::string id;
    int col = 0;              // grid position (0-based)
    int row = 0;
    int widthPx = 0;
    int heightPx = 0;
    int modulesX = 1;         // module grid inside the cabinet
    int modulesY = 1;
    double widthM = 0.5;
    double heightM = 0.5;
};

struct ReceivingCardSpec {
    long long maxPixels = 655360;  // planning default, caller overrides
    int maxWidthPx = 1024;
    int maxHeightPx = 1024;
    int hubPorts = 16;
    int modulesPerHubPort = 2;
};

struct CardLoad {
    std::string cabinetId;
    int cardsPerCabinet = 1;
    long long cabinetPixels = 0;
    long long pixelsPerCard = 0;   // worst (widest) strip when split
    int stripWidthPx = 0;
    int modulesPerCard = 0;        // worst card
    int hubPortsNeeded = 0;        // worst card
    double pixelUtilisation = 0.0; // pixelsPerCard / maxPixels
    double hubUtilisation = 0.0;
    bool fits = false;
    IssueList issues;
};
// Split a cabinet into `cardsPerCabinet` vertical strips, one card each.
// The worst strip decides fit: pixel cap, width/height caps, hub ports.
CardLoad evaluateCardLoad(const CabinetUnit& cabinet,
                          const ReceivingCardSpec& spec,
                          int cardsPerCabinet = 1);
// Smallest cards-per-cabinet (1..64) that fits, or nullopt.
std::optional<int> minCardsPerCabinet(const CabinetUnit& cabinet,
                                      const ReceivingCardSpec& spec);

enum class ModuleOrder { RowMajor, Serpentine, ColumnMajor };
struct ModuleRef {
    std::string cabinetId;
    int moduleCol = 0, moduleRow = 0;
    int sequence = 0;       // wiring order index inside the cabinet
    int hubPort = 0;        // sequence / modulesPerHubPort
    int slotOnPort = 0;     // sequence % modulesPerHubPort
    int pixelX0 = 0, pixelY0 = 0, pixelX1 = 0, pixelY1 = 0;  // [x0,x1)
};
struct ModuleMap {
    std::vector<ModuleRef> modules;  // in wiring sequence order
    IssueList issues;
};
ModuleMap mapModules(const CabinetUnit& cabinet,
                     const ReceivingCardSpec& spec, ModuleOrder order);
// Which module owns cabinet-local pixel (x,y)? nullopt outside the cabinet.
std::optional<ModuleRef> moduleAtPixel(const CabinetUnit& cabinet,
                                       const ReceivingCardSpec& spec,
                                       ModuleOrder order, int x, int y);

struct GridAnalysis {
    int cols = 0, rows = 0;
    std::size_t cabinets = 0;
    std::size_t expectedCells = 0;
    std::size_t missingCells = 0;
    std::size_t duplicateCells = 0;
    double coverageFraction = 0.0;
    long long totalPixels = 0;
    double wallWidthM = 0.0, wallHeightM = 0.0;  // from max col/row extents
    IssueList issues;
};
// cols/rows <= 0 means "derive from the cabinets present".
GridAnalysis analyseGrid(const std::vector<CabinetUnit>& cabinets,
                         int cols = 0, int rows = 0);

struct ChainSpec {
    long long senderPortMaxPixels = 650000;
    int maxCardsPerChain = 32;
    bool redundantLoop = false;      // chain tail loops back to sender
    double cableSlackFraction = 0.15;
    double senderToFirstM = 5.0;     // home-run estimate per chain
};
struct Chain {
    int index = 0;
    std::vector<std::string> cabinetIds;  // daisy order
    long long totalPixels = 0;
    double utilisation = 0.0;             // vs sender port cap
    double cableM = 0.0;                  // incl. slack (+ loop return)
};
struct ChainPlan {
    std::vector<Chain> chains;
    std::vector<std::string> unplacedIds;  // never half-placed
    std::size_t placedCabinets = 0;
    long long placedPixels = 0;
    long long totalPixels = 0;
    int senderPortsNeeded = 0;
    int minChainsByPixels = 0;   // ceil(total / port cap), lower bound
    double meanUtilisation = 0.0;
    double totalCableM = 0.0;
    IssueList issues;
};
// Deterministic serpentine (boustrophedon) raster order, greedy fill of
// each chain up to the sender-pixel cap / card-count cap. One receiving
// card per cabinet in chain planning (use evaluateCardLoad for splits).
// A cabinet that alone exceeds the port cap, or has invalid/duplicate
// identity, is reported in unplacedIds instead of being half-placed.
ChainPlan planChains(const std::vector<CabinetUnit>& cabinets,
                     const ReceivingCardSpec& cardSpec,
                     const ChainSpec& chainSpec);

struct FailureImpact {
    bool valid = false;
    std::vector<std::string> darkCabinetIds;
    long long darkPixels = 0;
    double darkFraction = 0.0;   // of placed pixels
    double darkAreaM2 = 0.0;
};
// Card at `position` in chain `chainIndex` dies. Without a redundant loop
// everything downstream of it in the daisy chain goes dark too; with the
// loop the sender feeds the tail backwards and only the dead card is dark.
FailureImpact failureImpact(const ChainPlan& plan,
                            const std::vector<CabinetUnit>& cabinets,
                            int chainIndex, int position, bool redundantLoop);
// Worst single-card failure over the whole plan (largest dark fraction).
FailureImpact worstSingleCardFailure(const ChainPlan& plan,
                                     const std::vector<CabinetUnit>& cabinets,
                                     bool redundantLoop);
// Whole sender port / chain loss.
FailureImpact chainFailureImpact(const ChainPlan& plan,
                                 const std::vector<CabinetUnit>& cabinets,
                                 int chainIndex);

std::string chainPlanCsv(const ChainPlan& plan);
std::string chainPlanJson(const ChainPlan& plan);
std::string chainPlanReport(const ChainPlan& plan);
std::string explainTopologyAI(const ChainPlan& plan, bool redundantLoop);

}  // namespace lumen::led9
