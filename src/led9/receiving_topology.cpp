#include "lumen/led9/receiving_topology.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::led9 {
namespace {

bool cabinetValid(const CabinetUnit& c, IssueList& issues) {
    bool ok = true;
    if (c.id.empty()) {
        addIssue(issues, Severity::Error, "topology.cabinet_id",
                 "cabinet id is empty");
        ok = false;
    }
    if (c.widthPx <= 0 || c.heightPx <= 0) {
        addIssue(issues, Severity::Error, "topology.cabinet_pixels",
                 "cabinet pixel size must be positive", c.id);
        ok = false;
    }
    if (c.modulesX <= 0 || c.modulesY <= 0) {
        addIssue(issues, Severity::Error, "topology.cabinet_modules",
                 "cabinet module grid must be positive", c.id);
        ok = false;
    }
    if (!positiveFinite(c.widthM) || !positiveFinite(c.heightM)) {
        addIssue(issues, Severity::Error, "topology.cabinet_size",
                 "cabinet physical size must be positive", c.id);
        ok = false;
    }
    return ok;
}
bool specValid(const ReceivingCardSpec& s, IssueList& issues) {
    bool ok = s.maxPixels > 0 && s.maxWidthPx > 0 && s.maxHeightPx > 0 &&
              s.hubPorts > 0 && s.modulesPerHubPort > 0;
    if (!ok)
        addIssue(issues, Severity::Error, "topology.card_spec",
                 "receiving-card limits must all be positive");
    return ok;
}
long long ceilDiv(long long a, long long b) { return (a + b - 1) / b; }

}  // namespace

CardLoad evaluateCardLoad(const CabinetUnit& cabinet,
                          const ReceivingCardSpec& spec,
                          int cardsPerCabinet) {
    CardLoad out;
    out.cabinetId = cabinet.id;
    out.cardsPerCabinet = cardsPerCabinet;
    const bool cabOk = cabinetValid(cabinet, out.issues);
    const bool spOk = specValid(spec, out.issues);
    if (cardsPerCabinet <= 0) {
        addIssue(out.issues, Severity::Error, "topology.cards_per_cabinet",
                 "cards per cabinet must be positive", cabinet.id);
        return out;
    }
    if (!cabOk || !spOk) return out;
    out.cabinetPixels = static_cast<long long>(cabinet.widthPx) *
                        cabinet.heightPx;
    out.stripWidthPx = static_cast<int>(
        ceilDiv(cabinet.widthPx, cardsPerCabinet));
    out.pixelsPerCard = static_cast<long long>(out.stripWidthPx) *
                        cabinet.heightPx;
    const long long modules =
        static_cast<long long>(cabinet.modulesX) * cabinet.modulesY;
    out.modulesPerCard = static_cast<int>(ceilDiv(modules, cardsPerCabinet));
    out.hubPortsNeeded = static_cast<int>(
        ceilDiv(out.modulesPerCard, spec.modulesPerHubPort));
    out.pixelUtilisation =
        static_cast<double>(out.pixelsPerCard) / spec.maxPixels;
    out.hubUtilisation =
        static_cast<double>(out.hubPortsNeeded) / spec.hubPorts;
    out.fits = true;
    if (out.pixelsPerCard > spec.maxPixels) {
        out.fits = false;
        addIssue(out.issues, Severity::Error, "topology.card_pixels",
                 "pixels per card exceed the card cap", cabinet.id);
    }
    if (out.stripWidthPx > spec.maxWidthPx ||
        cabinet.heightPx > spec.maxHeightPx) {
        out.fits = false;
        addIssue(out.issues, Severity::Error, "topology.card_extent",
                 "strip width/height exceed the card extent cap", cabinet.id);
    }
    if (out.hubPortsNeeded > spec.hubPorts) {
        out.fits = false;
        addIssue(out.issues, Severity::Error, "topology.hub_ports",
                 "modules need more hub ports than the card has", cabinet.id);
    }
    if (out.fits && out.pixelUtilisation > 0.95)
        addIssue(out.issues, Severity::Warning, "topology.card_hot",
                 "card pixel load above 95% leaves no headroom", cabinet.id);
    return out;
}

std::optional<int> minCardsPerCabinet(const CabinetUnit& cabinet,
                                      const ReceivingCardSpec& spec) {
    for (int n = 1; n <= 64; ++n)
        if (evaluateCardLoad(cabinet, spec, n).fits) return n;
    return std::nullopt;
}

ModuleMap mapModules(const CabinetUnit& cabinet,
                     const ReceivingCardSpec& spec, ModuleOrder order) {
    ModuleMap out;
    if (!cabinetValid(cabinet, out.issues) || !specValid(spec, out.issues))
        return out;
    // Visit order of (col,row) cells.
    std::vector<std::pair<int, int>> cells;
    if (order == ModuleOrder::ColumnMajor) {
        for (int x = 0; x < cabinet.modulesX; ++x)
            for (int y = 0; y < cabinet.modulesY; ++y) cells.emplace_back(x, y);
    } else {
        for (int y = 0; y < cabinet.modulesY; ++y) {
            const bool reverse =
                order == ModuleOrder::Serpentine && (y % 2 == 1);
            for (int i = 0; i < cabinet.modulesX; ++i) {
                const int x = reverse ? cabinet.modulesX - 1 - i : i;
                cells.emplace_back(x, y);
            }
        }
    }
    int seq = 0;
    for (auto [x, y] : cells) {
        ModuleRef m;
        m.cabinetId = cabinet.id;
        m.moduleCol = x; m.moduleRow = y; m.sequence = seq;
        m.hubPort = seq / spec.modulesPerHubPort;
        m.slotOnPort = seq % spec.modulesPerHubPort;
        // Pixel bounds split as evenly as possible (remainder to last).
        m.pixelX0 = x * cabinet.widthPx / cabinet.modulesX;
        m.pixelX1 = (x + 1) * cabinet.widthPx / cabinet.modulesX;
        m.pixelY0 = y * cabinet.heightPx / cabinet.modulesY;
        m.pixelY1 = (y + 1) * cabinet.heightPx / cabinet.modulesY;
        out.modules.push_back(m);
        ++seq;
    }
    if (!out.modules.empty() &&
        out.modules.back().hubPort >= spec.hubPorts)
        addIssue(out.issues, Severity::Error, "topology.hub_ports",
                 "module map needs more hub ports than the card has",
                 cabinet.id);
    return out;
}

std::optional<ModuleRef> moduleAtPixel(const CabinetUnit& cabinet,
                                       const ReceivingCardSpec& spec,
                                       ModuleOrder order, int x, int y) {
    if (x < 0 || y < 0 || x >= cabinet.widthPx || y >= cabinet.heightPx)
        return std::nullopt;
    const ModuleMap map = mapModules(cabinet, spec, order);
    for (const auto& m : map.modules)
        if (x >= m.pixelX0 && x < m.pixelX1 && y >= m.pixelY0 &&
            y < m.pixelY1)
            return m;
    return std::nullopt;
}

GridAnalysis analyseGrid(const std::vector<CabinetUnit>& cabinets, int cols,
                         int rows) {
    GridAnalysis out;
    std::set<std::string> ids;
    std::map<std::pair<int, int>, int> cells;
    int maxCol = -1, maxRow = -1;
    for (const auto& c : cabinets) {
        if (!cabinetValid(c, out.issues)) continue;
        if (!ids.insert(c.id).second) {
            addIssue(out.issues, Severity::Error, "topology.duplicate_id",
                     "duplicate cabinet id", c.id);
            continue;
        }
        if (c.col < 0 || c.row < 0) {
            addIssue(out.issues, Severity::Error, "topology.grid_position",
                     "grid position must be non-negative", c.id);
            continue;
        }
        ++out.cabinets;
        out.totalPixels += static_cast<long long>(c.widthPx) * c.heightPx;
        if (++cells[{c.col, c.row}] > 1) {
            ++out.duplicateCells;
            addIssue(out.issues, Severity::Error, "topology.duplicate_cell",
                     "two cabinets claim the same grid cell", c.id);
        }
        maxCol = std::max(maxCol, c.col);
        maxRow = std::max(maxRow, c.row);
        out.wallWidthM = std::max(out.wallWidthM, (c.col + 1) * c.widthM);
        out.wallHeightM = std::max(out.wallHeightM, (c.row + 1) * c.heightM);
    }
    out.cols = cols > 0 ? cols : maxCol + 1;
    out.rows = rows > 0 ? rows : maxRow + 1;
    if (out.cols > 0 && out.rows > 0) {
        out.expectedCells = static_cast<std::size_t>(out.cols) * out.rows;
        const std::size_t occupied = cells.size();
        out.missingCells =
            out.expectedCells > occupied ? out.expectedCells - occupied : 0;
        out.coverageFraction = static_cast<double>(occupied) /
                               static_cast<double>(out.expectedCells);
        if (out.missingCells > 0)
            addIssue(out.issues, Severity::Warning, "topology.grid_gap",
                     "grid has missing cabinet cells");
    }
    return out;
}

ChainPlan planChains(const std::vector<CabinetUnit>& cabinets,
                     const ReceivingCardSpec& cardSpec,
                     const ChainSpec& chainSpec) {
    ChainPlan out;
    if (chainSpec.senderPortMaxPixels <= 0 || chainSpec.maxCardsPerChain <= 0 ||
        !nonNegativeFinite(chainSpec.cableSlackFraction) ||
        !nonNegativeFinite(chainSpec.senderToFirstM)) {
        addIssue(out.issues, Severity::Error, "topology.chain_spec",
                 "chain limits must be positive / non-negative");
        for (const auto& c : cabinets) out.unplacedIds.push_back(c.id);
        return out;
    }
    // Validate + dedupe, keep input order for reporting.
    std::vector<const CabinetUnit*> usable;
    std::set<std::string> seen;
    for (const auto& c : cabinets) {
        IssueList local;
        const bool ok = cabinetValid(c, local);
        for (auto& i : local) out.issues.push_back(i);
        if (!ok) { out.unplacedIds.push_back(c.id); continue; }
        if (!seen.insert(c.id).second) {
            addIssue(out.issues, Severity::Error, "topology.duplicate_id",
                     "duplicate cabinet id", c.id);
            out.unplacedIds.push_back(c.id);
            continue;
        }
        out.totalPixels += static_cast<long long>(c.widthPx) * c.heightPx;
        const CardLoad load = evaluateCardLoad(c, cardSpec, 1);
        if (!load.fits) {
            addIssue(out.issues, Severity::Error, "topology.card_unfit",
                     "cabinet does not fit one receiving card; split it "
                     "or use a larger card", c.id);
            out.unplacedIds.push_back(c.id);
            continue;
        }
        if (load.cabinetPixels > chainSpec.senderPortMaxPixels) {
            addIssue(out.issues, Severity::Error, "topology.port_cap",
                     "single cabinet exceeds the sender-port pixel cap",
                     c.id);
            out.unplacedIds.push_back(c.id);
            continue;
        }
        usable.push_back(&c);
    }
    // Serpentine raster order: row asc, col asc on even rows, desc on odd.
    std::stable_sort(usable.begin(), usable.end(),
                     [](const CabinetUnit* a, const CabinetUnit* b) {
                         if (a->row != b->row) return a->row < b->row;
                         return (a->row % 2 == 0) ? a->col < b->col
                                                  : a->col > b->col;
                     });
    auto centre = [](const CabinetUnit& c) {
        return std::pair<double, double>{(c.col + 0.5) * c.widthM,
                                         (c.row + 0.5) * c.heightM};
    };
    Chain* cur = nullptr;
    const CabinetUnit* prev = nullptr;
    for (const CabinetUnit* c : usable) {
        const long long px =
            static_cast<long long>(c->widthPx) * c->heightPx;
        const bool needNew =
            cur == nullptr ||
            cur->totalPixels + px > chainSpec.senderPortMaxPixels ||
            static_cast<int>(cur->cabinetIds.size()) >=
                chainSpec.maxCardsPerChain;
        if (needNew) {
            Chain ch;
            ch.index = static_cast<int>(out.chains.size());
            ch.cableM = chainSpec.senderToFirstM;
            out.chains.push_back(ch);
            cur = &out.chains.back();
            prev = nullptr;
        }
        if (prev) {
            auto [x1, y1] = centre(*prev);
            auto [x2, y2] = centre(*c);
            cur->cableM += std::abs(x2 - x1) + std::abs(y2 - y1);
        }
        cur->cabinetIds.push_back(c->id);
        cur->totalPixels += px;
        prev = c;
        ++out.placedCabinets;
        out.placedPixels += px;
    }
    // Finalise utilisation + cable (slack, redundant-loop return leg).
    std::map<std::string, const CabinetUnit*> byId;
    for (const auto& c : cabinets) byId.emplace(c.id, &c);
    double utilSum = 0.0;
    for (auto& ch : out.chains) {
        ch.utilisation = static_cast<double>(ch.totalPixels) /
                         static_cast<double>(chainSpec.senderPortMaxPixels);
        utilSum += ch.utilisation;
        if (chainSpec.redundantLoop && !ch.cabinetIds.empty()) {
            const CabinetUnit* last = byId[ch.cabinetIds.back()];
            auto [x, y] = centre(*last);
            ch.cableM += std::abs(x) + std::abs(y);  // back to sender corner
        }
        ch.cableM *= (1.0 + chainSpec.cableSlackFraction);
        out.totalCableM += ch.cableM;
        if (ch.utilisation < 0.5)
            addIssue(out.issues, Severity::Info, "topology.chain_sparse",
                     "chain under 50% sender-port utilisation",
                     "chain-" + std::to_string(ch.index));
    }
    out.senderPortsNeeded = static_cast<int>(out.chains.size());
    out.minChainsByPixels = out.totalPixels > 0
        ? static_cast<int>(ceilDiv(out.totalPixels,
                                   chainSpec.senderPortMaxPixels))
        : 0;
    out.meanUtilisation =
        out.chains.empty() ? 0.0 : utilSum / out.chains.size();
    return out;
}

namespace {
FailureImpact impactFor(const ChainPlan& plan,
                        const std::vector<CabinetUnit>& cabinets,
                        const std::vector<std::string>& darkIds) {
    FailureImpact out;
    out.valid = true;
    out.darkCabinetIds = darkIds;
    std::map<std::string, const CabinetUnit*> byId;
    for (const auto& c : cabinets) byId.emplace(c.id, &c);
    for (const auto& id : darkIds) {
        auto it = byId.find(id);
        if (it == byId.end()) continue;
        out.darkPixels += static_cast<long long>(it->second->widthPx) *
                          it->second->heightPx;
        out.darkAreaM2 += it->second->widthM * it->second->heightM;
    }
    out.darkFraction = plan.placedPixels > 0
        ? static_cast<double>(out.darkPixels) / plan.placedPixels : 0.0;
    return out;
}
}  // namespace

FailureImpact failureImpact(const ChainPlan& plan,
                            const std::vector<CabinetUnit>& cabinets,
                            int chainIndex, int position, bool redundantLoop) {
    if (chainIndex < 0 ||
        chainIndex >= static_cast<int>(plan.chains.size()))
        return {};
    const Chain& ch = plan.chains[chainIndex];
    if (position < 0 || position >= static_cast<int>(ch.cabinetIds.size()))
        return {};
    std::vector<std::string> dark;
    if (redundantLoop) {
        dark.push_back(ch.cabinetIds[position]);
    } else {
        for (std::size_t i = static_cast<std::size_t>(position);
             i < ch.cabinetIds.size(); ++i)
            dark.push_back(ch.cabinetIds[i]);
    }
    return impactFor(plan, cabinets, dark);
}

FailureImpact worstSingleCardFailure(
    const ChainPlan& plan, const std::vector<CabinetUnit>& cabinets,
    bool redundantLoop) {
    FailureImpact worst;
    for (std::size_t ci = 0; ci < plan.chains.size(); ++ci)
        for (std::size_t p = 0; p < plan.chains[ci].cabinetIds.size(); ++p) {
            FailureImpact f = failureImpact(plan, cabinets,
                                            static_cast<int>(ci),
                                            static_cast<int>(p), redundantLoop);
            if (!worst.valid || f.darkFraction > worst.darkFraction)
                worst = f;
        }
    return worst;
}

FailureImpact chainFailureImpact(const ChainPlan& plan,
                                 const std::vector<CabinetUnit>& cabinets,
                                 int chainIndex) {
    if (chainIndex < 0 ||
        chainIndex >= static_cast<int>(plan.chains.size()))
        return {};
    return impactFor(plan, cabinets, plan.chains[chainIndex].cabinetIds);
}

std::string chainPlanCsv(const ChainPlan& plan) {
    std::string out = "chain,cabinets,pixels,utilisation,cable_m,ids\n";
    for (const auto& ch : plan.chains) {
        std::string ids;
        for (std::size_t i = 0; i < ch.cabinetIds.size(); ++i) {
            if (i) ids += ' ';
            ids += ch.cabinetIds[i];
        }
        out += std::to_string(ch.index) + "," +
               std::to_string(ch.cabinetIds.size()) + "," +
               std::to_string(ch.totalPixels) + "," + num(ch.utilisation) +
               "," + num(ch.cableM) + "," + csvField(ids) + "\n";
    }
    return out;
}

std::string chainPlanJson(const ChainPlan& plan) {
    std::string out = "{\"chains\":[";
    for (std::size_t i = 0; i < plan.chains.size(); ++i) {
        const Chain& ch = plan.chains[i];
        if (i) out += ",";
        out += "{\"index\":" + std::to_string(ch.index) + ",\"cabinets\":[";
        for (std::size_t j = 0; j < ch.cabinetIds.size(); ++j) {
            if (j) out += ",";
            out += "\"" + jsonEscape(ch.cabinetIds[j]) + "\"";
        }
        out += "],\"pixels\":" + std::to_string(ch.totalPixels) +
               ",\"utilisation\":" + num(ch.utilisation) +
               ",\"cable_m\":" + num(ch.cableM) + "}";
    }
    out += "],\"sender_ports\":" + std::to_string(plan.senderPortsNeeded) +
           ",\"placed_pixels\":" + std::to_string(plan.placedPixels) +
           ",\"unplaced\":" + std::to_string(plan.unplacedIds.size()) + "}";
    return out;
}

std::string chainPlanReport(const ChainPlan& plan) {
    std::string out = "Receiving-card chain plan (demo, planning only)\n";
    out += "sender ports: " + std::to_string(plan.senderPortsNeeded) +
           " (pixel lower bound " + std::to_string(plan.minChainsByPixels) +
           "), placed " + std::to_string(plan.placedCabinets) +
           " cabinets, mean utilisation " + num(plan.meanUtilisation) +
           ", cable " + num(plan.totalCableM) + " m\n";
    for (const auto& ch : plan.chains)
        out += "chain " + std::to_string(ch.index) + ": " +
               std::to_string(ch.cabinetIds.size()) + " cabinets, " +
               std::to_string(ch.totalPixels) + " px, util " +
               num(ch.utilisation) + "\n";
    if (!plan.unplacedIds.empty())
        out += "unplaced: " + std::to_string(plan.unplacedIds.size()) +
               " cabinet(s) -- see issues\n";
    return out;
}

std::string explainTopologyAI(const ChainPlan& plan, bool redundantLoop) {
    std::string out = "AI explain (read-only): " +
        std::to_string(plan.senderPortsNeeded) + " sender port(s), mean "
        "utilisation " + num(plan.meanUtilisation) + ". ";
    if (plan.senderPortsNeeded > plan.minChainsByPixels)
        out += "Chain count is above the pixel lower bound (" +
               std::to_string(plan.minChainsByPixels) +
               "); card-count or raster-order limits are binding. ";
    out += redundantLoop
        ? "Redundant loops bound a single card failure to that cabinet."
        : "Without redundant loops, an early card failure darkens the rest "
          "of its chain; consider loop-back cabling for show-critical walls.";
    if (!plan.unplacedIds.empty())
        out += " " + std::to_string(plan.unplacedIds.size()) +
               " cabinet(s) are unplaced and need attention first.";
    return out;
}

}  // namespace lumen::led9
