#include "lumen/led2/processor.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::led2 {

const char* toString(PortStrategy s) {
    return s == PortStrategy::BalanceLoad ? "balance-load" : "fill-sequential";
}

std::int64_t ProcessorSpec::bandwidthPixelCap() const {
    if (!positiveFinite(bandwidthPerPortGbps) || !finiteIn(linkEfficiency, 0.01, 1.0) ||
        bitDepth <= 0 || channelsPerPixel <= 0 || !positiveFinite(refreshHz))
        return 0;
    const double bitsPerPixelFrame = double(bitDepth) * channelsPerPixel;
    const double px = bandwidthPerPortGbps * 1e9 * linkEfficiency /
                      (bitsPerPixelFrame * refreshHz);
    return px > 0 ? std::int64_t(px) : 0;
}
std::int64_t ProcessorSpec::effectivePixelsPerPort() const {
    const std::int64_t bw = bandwidthPixelCap();
    if (maxPixelsPerPort <= 0) return bw;
    if (bw <= 0) return 0; // broken link budget: no capacity, reported in problems()
    return std::min(maxPixelsPerPort, bw);
}
std::int64_t ProcessorSpec::effectiveTotalPixels() const {
    const std::int64_t perPort = effectivePixelsPerPort() * usablePorts();
    if (maxTotalPixels <= 0) return perPort;
    return std::min(maxTotalPixels, perPort);
}
IssueList ProcessorSpec::problems() const {
    IssueList issues;
    if (id.empty())
        addIssue(issues, Severity::Error, "bad_processor_id", "processor id empty", id);
    if (portCount <= 0)
        addIssue(issues, Severity::Error, "bad_port_count", "portCount must be positive", id);
    if (redundantPorts < 0 || redundantPorts >= portCount)
        addIssue(issues, Severity::Error, "bad_redundant_ports",
                 "redundantPorts must leave at least one usable port", id);
    if (maxPixelsPerPort <= 0)
        addIssue(issues, Severity::Error, "bad_port_cap",
                 "maxPixelsPerPort must be positive", id);
    if (bandwidthPixelCap() <= 0)
        addIssue(issues, Severity::Error, "bad_link_budget",
                 "bandwidth/depth/refresh yield no pixel capacity", id);
    else if (bandwidthPixelCap() < maxPixelsPerPort)
        addIssue(issues, Severity::Warning, "bandwidth_is_binding",
                 "link bandwidth caps ports below the datasheet pixel cap", id);
    if (maxChainPanels < 0 || maxPortWidthPx < 0 || maxPortHeightPx < 0 ||
        maxTotalPixels < 0)
        addIssue(issues, Severity::Error, "bad_limits", "limits must be >= 0", id);
    return issues;
}
ProcessorSpec ProcessorSpec::gigabit4Port(std::string id) {
    ProcessorSpec s;
    s.id = std::move(id);
    s.name = "Generic 4x1G processor";
    s.portCount = 4;
    s.maxPixelsPerPort = 650000;
    s.bandwidthPerPortGbps = 1.0;
    return s;
}
ProcessorSpec ProcessorSpec::tenGigabit4Port(std::string id) {
    ProcessorSpec s;
    s.id = std::move(id);
    s.name = "Generic 4x10G processor";
    s.portCount = 4;
    s.maxPixelsPerPort = 2300000;
    s.bandwidthPerPortGbps = 10.0;
    return s;
}

double requiredBandwidthGbps(std::int64_t pixels, int bitDepth,
                             int channelsPerPixel, double refreshHz,
                             double linkEfficiency) {
    if (pixels < 0 || bitDepth <= 0 || channelsPerPixel <= 0 ||
        !positiveFinite(refreshHz) || !finiteIn(linkEfficiency, 0.01, 1.0))
        return 0;
    return double(pixels) * bitDepth * channelsPerPixel * refreshHz / 1e9 /
           linkEfficiency;
}
double maxRefreshHz(std::int64_t pixels, double bandwidthGbps, int bitDepth,
                    int channelsPerPixel, double linkEfficiency) {
    if (pixels <= 0 || !positiveFinite(bandwidthGbps) || bitDepth <= 0 ||
        channelsPerPixel <= 0 || !finiteIn(linkEfficiency, 0.01, 1.0))
        return 0;
    return bandwidthGbps * 1e9 * linkEfficiency /
           (double(pixels) * bitDepth * channelsPerPixel);
}
int processorsNeeded(std::int64_t totalPixels, const ProcessorSpec& spec,
                     double targetLoadFraction) {
    const std::int64_t cap = spec.effectiveTotalPixels();
    if (totalPixels < 0 || cap <= 0 || !finiteIn(targetLoadFraction, 0.01, 1.0))
        return -1;
    if (totalPixels == 0) return 0;
    return int(std::ceil(double(totalPixels) / (double(cap) * targetLoadFraction)));
}

const TilePlacement* ProcessorPlan::placement(const std::string& tileId) const {
    for (const auto& p : placements)
        if (p.tileId == tileId) return &p;
    return nullptr;
}

ProcessorPlan planProcessorMapping(const std::vector<TileSpec>& tiles,
                                   const std::vector<ProcessorSpec>& processors,
                                   PortStrategy strategy) {
    ProcessorPlan plan;
    struct Expanded {
        TilePlacement placement;
        std::int64_t pixels = 0;
        std::size_t order = 0;
    };
    std::vector<Expanded> expanded;
    std::size_t order = 0;
    for (const auto& tile : tiles) {
        if (tile.id.empty() || tile.widthPx <= 0 || tile.heightPx <= 0 || tile.count <= 0) {
            addIssue(plan.issues, Severity::Error, "bad_tile",
                     "tile id/size/count invalid", tile.id);
            continue;
        }
        for (int i = 0; i < tile.count; ++i) {
            Expanded e;
            e.order = order++;
            e.pixels = tile.pixelsEach();
            e.placement.tileId = tile.count == 1
                ? tile.id : tile.id + "#" + std::to_string(i + 1);
            e.placement.widthPx = tile.widthPx;
            e.placement.heightPx = tile.heightPx;
            int col = tile.col, row = tile.row;
            if (tile.gridCols > 0) {
                col += i % tile.gridCols;
                row += i / tile.gridCols;
            }
            e.placement.canvasX = col * tile.widthPx;
            e.placement.canvasY = row * tile.heightPx;
            plan.canvasWidthPx = std::max(plan.canvasWidthPx,
                                          e.placement.canvasX + tile.widthPx);
            plan.canvasHeightPx = std::max(plan.canvasHeightPx,
                                           e.placement.canvasY + tile.heightPx);
            plan.totalPixels += e.pixels;
            expanded.push_back(e);
        }
    }

    struct PortState {
        const ProcessorSpec* spec = nullptr;
        int port = 1;
        std::int64_t pixels = 0;
        std::vector<std::size_t> tiles; // indices into expanded
        int minX = 0, minY = 0, maxX = 0, maxY = 0;
        bool empty = true;
    };
    std::vector<PortState> ports;
    std::int64_t largestPortCap = 0;
    for (const auto& proc : processors) {
        for (auto& issue : proc.problems()) plan.issues.push_back(issue);
        largestPortCap = std::max(largestPortCap, proc.effectivePixelsPerPort());
        for (int p = 1; p <= proc.usablePorts(); ++p) {
            PortState state;
            state.spec = &proc;
            state.port = p;
            ports.push_back(state);
        }
    }
    if (processors.empty() && !expanded.empty())
        addIssue(plan.issues, Severity::Error, "no_processors",
                 "tiles given but no processors");

    auto fits = [&](const PortState& port, const Expanded& e) {
        const auto& spec = *port.spec;
        if (port.pixels + e.pixels > spec.effectivePixelsPerPort()) return false;
        if (spec.maxChainPanels > 0 &&
            int(port.tiles.size()) + 1 > spec.maxChainPanels)
            return false;
        if (spec.maxTotalPixels > 0) {
            std::int64_t procTotal = e.pixels;
            for (const auto& other : ports)
                if (other.spec == port.spec) procTotal += other.pixels;
            if (procTotal > spec.maxTotalPixels) return false;
        }
        const int minX = port.empty ? e.placement.canvasX
                                    : std::min(port.minX, e.placement.canvasX);
        const int minY = port.empty ? e.placement.canvasY
                                    : std::min(port.minY, e.placement.canvasY);
        const int maxX = port.empty ? e.placement.canvasX + e.placement.widthPx
                                    : std::max(port.maxX, e.placement.canvasX + e.placement.widthPx);
        const int maxY = port.empty ? e.placement.canvasY + e.placement.heightPx
                                    : std::max(port.maxY, e.placement.canvasY + e.placement.heightPx);
        if (spec.maxPortWidthPx > 0 && maxX - minX > spec.maxPortWidthPx) return false;
        if (spec.maxPortHeightPx > 0 && maxY - minY > spec.maxPortHeightPx) return false;
        return true;
    };
    auto assign = [&](PortState& port, std::size_t idx) {
        const auto& e = expanded[idx];
        if (port.empty) {
            port.minX = e.placement.canvasX;
            port.minY = e.placement.canvasY;
            port.maxX = e.placement.canvasX + e.placement.widthPx;
            port.maxY = e.placement.canvasY + e.placement.heightPx;
            port.empty = false;
        } else {
            port.minX = std::min(port.minX, e.placement.canvasX);
            port.minY = std::min(port.minY, e.placement.canvasY);
            port.maxX = std::max(port.maxX, e.placement.canvasX + e.placement.widthPx);
            port.maxY = std::max(port.maxY, e.placement.canvasY + e.placement.heightPx);
        }
        port.pixels += e.pixels;
        port.tiles.push_back(idx);
        expanded[idx].placement.processorId = port.spec->id;
        expanded[idx].placement.port = port.port;
    };

    std::vector<std::size_t> sequence(expanded.size());
    for (std::size_t i = 0; i < sequence.size(); ++i) sequence[i] = i;
    if (strategy == PortStrategy::BalanceLoad)
        std::stable_sort(sequence.begin(), sequence.end(), [&](std::size_t a, std::size_t b) {
            return expanded[a].pixels > expanded[b].pixels;
        });

    for (std::size_t idx : sequence) {
        PortState* chosen = nullptr;
        for (auto& port : ports) {
            if (!fits(port, expanded[idx])) continue;
            if (strategy == PortStrategy::FillSequential) { chosen = &port; break; }
            if (!chosen || port.pixels < chosen->pixels) chosen = &port;
        }
        if (chosen) {
            assign(*chosen, idx);
        } else {
            plan.unassigned.push_back(expanded[idx].placement.tileId);
            addIssue(plan.issues, Severity::Error,
                     expanded[idx].pixels > largestPortCap ? "tile_too_big_for_port"
                                                           : "no_port_capacity",
                     expanded[idx].pixels > largestPortCap
                         ? "single tile exceeds every port's pixel cap"
                         : "no port has room for this tile",
                     expanded[idx].placement.tileId);
        }
    }

    // Chain order inside each port: geographic (row, then column), so the
    // cable daisy-chain follows the wall instead of assignment order.
    double loadSum = 0;
    int loadedPorts = 0;
    for (auto& port : ports) {
        std::stable_sort(port.tiles.begin(), port.tiles.end(),
                         [&](std::size_t a, std::size_t b) {
                             const auto& pa = expanded[a].placement;
                             const auto& pb = expanded[b].placement;
                             if (pa.canvasY != pb.canvasY) return pa.canvasY < pb.canvasY;
                             if (pa.canvasX != pb.canvasX) return pa.canvasX < pb.canvasX;
                             return expanded[a].order < expanded[b].order;
                         });
        PortAssignment out;
        out.processorId = port.spec->id;
        out.port = port.port;
        out.pixels = port.pixels;
        const std::int64_t cap = port.spec->effectivePixelsPerPort();
        out.loadFraction = cap > 0 ? double(port.pixels) / double(cap) : 0;
        out.requiredGbps = requiredBandwidthGbps(
            port.pixels, port.spec->bitDepth, port.spec->channelsPerPixel,
            port.spec->refreshHz, port.spec->linkEfficiency);
        out.bboxWidthPx = port.empty ? 0 : port.maxX - port.minX;
        out.bboxHeightPx = port.empty ? 0 : port.maxY - port.minY;
        for (std::size_t i = 0; i < port.tiles.size(); ++i) {
            expanded[port.tiles[i]].placement.chainIndex = int(i);
            out.tileIds.push_back(expanded[port.tiles[i]].placement.tileId);
        }
        if (!port.tiles.empty()) {
            ++loadedPorts;
            loadSum += out.loadFraction;
            plan.maxPortLoadFraction = std::max(plan.maxPortLoadFraction, out.loadFraction);
            if (out.loadFraction > 0.9)
                addIssue(plan.issues, Severity::Warning, "port_near_limit",
                         "port above 90% of effective pixel cap",
                         port.spec->id + " port " + std::to_string(port.port));
        }
        plan.ports.push_back(out);
    }
    plan.meanPortLoadFraction = loadedPorts > 0 ? loadSum / loadedPorts : 0;
    // Redundant ports are listed (reserved) but carry no primary tiles.
    for (const auto& proc : processors)
        for (int p = proc.usablePorts() + 1; p <= proc.portCount; ++p) {
            PortAssignment out;
            out.processorId = proc.id;
            out.port = p;
            out.redundant = true;
            plan.ports.push_back(out);
        }
    for (const auto& e : expanded) plan.placements.push_back(e.placement);
    return plan;
}

ScaleAdvice scaleAdvice(int canvasW, int canvasH, int sourceW, int sourceH) {
    ScaleAdvice advice;
    if (canvasW <= 0 || canvasH <= 0 || sourceW <= 0 || sourceH <= 0) return advice;
    advice.canvasAspect = double(canvasW) / canvasH;
    advice.sourceAspect = double(sourceW) / sourceH;
    advice.scale = std::min(double(sourceW) / canvasW, double(sourceH) / canvasH);
    advice.fitsNative = canvasW <= sourceW && canvasH <= sourceH;
    advice.aspectMismatch =
        std::abs(advice.canvasAspect - advice.sourceAspect) / advice.sourceAspect > 0.01;
    advice.scaledWidthPx = int(std::lround(canvasW * advice.scale));
    advice.scaledHeightPx = int(std::lround(canvasH * advice.scale));
    return advice;
}

std::vector<ProcessorSuggestion> suggestProcessorSetup(
    const std::vector<TileSpec>& tiles, const ProcessorSpec& spec,
    bool redundancyWanted) {
    std::vector<ProcessorSuggestion> out;
    std::int64_t total = 0, largest = 0;
    for (const auto& t : tiles) {
        if (t.pixelsEach() <= 0 || t.count <= 0) continue;
        total += t.pixelsEach() * t.count;
        largest = std::max(largest, t.pixelsEach());
    }
    if (total <= 0 || spec.effectivePixelsPerPort() <= 0) return out;
    ProcessorSpec withBackup = spec;
    if (redundancyWanted && withBackup.portCount > 1) withBackup.redundantPorts = 1;
    const int count = processorsNeeded(total, withBackup, 0.9);
    if (count < 0) return out;
    ProcessorSuggestion main;
    main.processors = count;
    main.redundantPortsEach = withBackup.redundantPorts;
    main.strategy = largest * 4 >= spec.effectivePixelsPerPort()
        ? PortStrategy::BalanceLoad : PortStrategy::FillSequential;
    main.title = std::to_string(count) + " x " + spec.name;
    main.rationale = "total " + std::to_string(total) + " px at <=90% port load" +
        (redundancyWanted ? ", one backup port reserved per processor" : "") +
        "; strategy " + toString(main.strategy);
    main.confidence = largest > spec.effectivePixelsPerPort() ? 0.2 : 0.85;
    out.push_back(main);
    if (count > 1) {
        ProcessorSuggestion spare = main;
        spare.processors = count + 1;
        spare.title = std::to_string(count + 1) + " x " + spec.name + " (hot spare)";
        spare.rationale = "one extra processor keeps the wall up if a unit fails";
        spare.confidence = 0.6;
        out.push_back(spare);
    }
    return out;
}

std::string explainPlan(const ProcessorPlan& plan) {
    std::ostringstream out;
    int usable = 0, redundant = 0;
    for (const auto& p : plan.ports) (p.redundant ? redundant : usable)++;
    out << plan.placements.size() << " tile(s), " << plan.totalPixels << " px on "
        << usable << " usable port(s)";
    if (redundant) out << " + " << redundant << " redundant";
    out << "; canvas " << plan.canvasWidthPx << "x" << plan.canvasHeightPx
        << "; max port load " << int(plan.maxPortLoadFraction * 100 + 0.5)
        << "%, mean " << int(plan.meanPortLoadFraction * 100 + 0.5) << "%";
    if (!plan.unassigned.empty())
        out << "; " << plan.unassigned.size() << " tile(s) UNASSIGNED";
    out << ".";
    return out.str();
}

std::string processorReport(const ProcessorPlan& plan) {
    std::ostringstream out;
    out << "Processor map: " << explainPlan(plan) << "\n";
    for (const auto& p : plan.ports) {
        out << "- " << p.processorId << " port " << p.port
            << (p.redundant ? " (redundant)" : "") << ": " << p.tileIds.size()
            << " tile(s), " << p.pixels << " px (" << int(p.loadFraction * 100 + 0.5)
            << "%), " << p.requiredGbps << " Gbps, bbox " << p.bboxWidthPx << "x"
            << p.bboxHeightPx << "\n";
    }
    for (const auto& issue : plan.issues)
        out << "  [" << toString(issue.severity) << "] " << issue.code << ": "
            << issue.message << (issue.subjectId.empty() ? "" : " (" + issue.subjectId + ")")
            << "\n";
    return out.str();
}
std::string processorCsv(const ProcessorPlan& plan) {
    std::ostringstream out;
    out << "tile,processor,port,chain_index,canvas_x,canvas_y,width_px,height_px\n";
    for (const auto& p : plan.placements)
        out << csvField(p.tileId) << ',' << csvField(p.processorId) << ',' << p.port
            << ',' << p.chainIndex << ',' << p.canvasX << ',' << p.canvasY << ','
            << p.widthPx << ',' << p.heightPx << "\n";
    return out.str();
}
std::string processorJson(const ProcessorPlan& plan) {
    std::ostringstream out;
    out << "{\"schema\":\"lumen.led2.processormap/1\",\"totalPixels\":" << plan.totalPixels
        << ",\"canvas\":[" << plan.canvasWidthPx << ',' << plan.canvasHeightPx
        << "],\"ports\":[";
    bool first = true;
    for (const auto& p : plan.ports) {
        if (!first) out << ',';
        first = false;
        out << "{\"processor\":\"" << jsonEscape(p.processorId) << "\",\"port\":" << p.port
            << ",\"redundant\":" << (p.redundant ? "true" : "false")
            << ",\"pixels\":" << p.pixels << ",\"tiles\":[";
        bool firstTile = true;
        for (const auto& id : p.tileIds) {
            if (!firstTile) out << ',';
            firstTile = false;
            out << '"' << jsonEscape(id) << '"';
        }
        out << "]}";
    }
    out << "]}";
    return out.str();
}

} // namespace lumen::led2
