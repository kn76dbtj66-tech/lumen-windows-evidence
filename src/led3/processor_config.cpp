// LUMEN led3 processor configuration implementation. Demo/planning only.
#include "lumen/led3/processor_config.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace lumen::led3 {
namespace {
int chromaRank(Chroma c) { // lower = less subsampled (better)
    switch (c) {
        case Chroma::C444: return 0;
        case Chroma::C422: return 1;
        case Chroma::C420: return 2;
        case Chroma::Mono: return 3;
    }
    return 3;
}
Chroma chromaFromRank(int r) {
    switch (r) {
        case 0: return Chroma::C444;
        case 1: return Chroma::C422;
        case 2: return Chroma::C420;
        default: return Chroma::Mono;
    }
}
template <typename T>
void diffField(std::vector<std::string>& out, const char* name, const T& a, const T& b) {
    if (!(a == b)) {
        std::ostringstream ss;
        ss << name << ": " << a << " -> " << b;
        out.push_back(ss.str());
    }
}
void diffFieldD(std::vector<std::string>& out, const char* name, double a, double b) {
    if (a != b) out.push_back(std::string(name) + ": " + num(a) + " -> " + num(b));
}
} // namespace

const char* toString(InputKind k) noexcept {
    switch (k) {
        case InputKind::Hdmi: return "HDMI";
        case InputKind::DisplayPort: return "DisplayPort";
        case InputKind::Sdi: return "SDI";
        case InputKind::Fiber: return "Fiber";
        case InputKind::IpStream: return "IP stream";
        case InputKind::InternalPattern: return "Internal pattern";
    }
    return "HDMI";
}
const char* toString(Chroma c) noexcept {
    switch (c) {
        case Chroma::C444: return "4:4:4";
        case Chroma::C422: return "4:2:2";
        case Chroma::C420: return "4:2:0";
        case Chroma::Mono: return "mono";
    }
    return "4:4:4";
}
double bitsPerPixel(int bitDepth, Chroma c) noexcept {
    if (bitDepth < 1 || bitDepth > 16) return 0.0;
    const double channels = c == Chroma::C444 ? 3.0 : c == Chroma::C422 ? 2.0
                            : c == Chroma::C420 ? 1.5 : 1.0;
    return bitDepth * channels;
}
const char* toString(HdrMode h) noexcept {
    switch (h) {
        case HdrMode::Sdr: return "SDR";
        case HdrMode::Pq: return "PQ";
        case HdrMode::Hlg: return "HLG";
    }
    return "SDR";
}
IssueList validateVideoMode(const VideoMode& m, const std::string& subjectId) {
    IssueList issues;
    if (m.width <= 0 || m.height <= 0)
        addIssue(issues, Severity::Error, "mode.resolution_invalid",
                 "resolution must be positive", subjectId);
    if (!finiteIn(m.fps, 1.0, 480.0))
        addIssue(issues, Severity::Error, "mode.fps_invalid", "fps outside 1..480", subjectId);
    if (m.bitDepth != 8 && m.bitDepth != 10 && m.bitDepth != 12)
        addIssue(issues, Severity::Error, "mode.bit_depth_invalid",
                 "bit depth must be 8, 10 or 12", subjectId);
    if (m.hdr != HdrMode::Sdr && m.bitDepth < 10)
        addIssue(issues, Severity::Warning, "mode.hdr_needs_10bit",
                 "HDR mode with <10 bit depth will band", subjectId);
    return issues;
}
double modeBandwidthGbps(const VideoMode& m, double overheadPct) noexcept {
    const double bpp = bitsPerPixel(m.bitDepth, m.chroma);
    if (m.width <= 0 || m.height <= 0 || !positiveFinite(m.fps) || bpp <= 0 ||
        !finiteIn(overheadPct, 0.0, 100.0))
        return 0.0;
    return static_cast<double>(m.width) * static_cast<double>(m.height) * m.fps * bpp *
           (1.0 + overheadPct / 100.0) / 1e9;
}

NegotiatedMode negotiateMode(const VideoMode& source, InputKind kind, const InputCaps& caps,
                             double overheadPct) {
    NegotiatedMode out;
    out.mode = source;
    out.issues = validateVideoMode(source);
    if (hasErrors(out.issues)) return out;
    if (std::find(caps.kinds.begin(), caps.kinds.end(), kind) == caps.kinds.end()) {
        addIssue(out.issues, Severity::Error, "negotiate.kind_unsupported",
                 std::string("input kind ") + toString(kind) + " not supported");
        return out;
    }
    if (source.width > caps.maxWidth || source.height > caps.maxHeight) {
        addIssue(out.issues, Severity::Error, "negotiate.resolution_too_large",
                 "source resolution exceeds input capability; scale upstream or use "
                 "a layer crop");
        return out;
    }
    VideoMode& m = out.mode;
    if (m.hdr != HdrMode::Sdr && !caps.hdrSupported) {
        out.downgrades.push_back(std::string("HDR ") + toString(m.hdr) + " -> SDR");
        m.hdr = HdrMode::Sdr;
    }
    if (m.fps > caps.maxFps) {
        out.downgrades.push_back("fps " + num(m.fps) + " -> " + num(caps.maxFps));
        m.fps = caps.maxFps;
    }
    if (chromaRank(m.chroma) < chromaRank(caps.maxChroma)) {
        out.downgrades.push_back(std::string("chroma ") + toString(m.chroma) + " -> " +
                                 toString(caps.maxChroma));
        m.chroma = caps.maxChroma;
    }
    if (m.bitDepth > caps.maxBitDepth) {
        out.downgrades.push_back("bit depth " + std::to_string(m.bitDepth) + " -> " +
                                 std::to_string(caps.maxBitDepth));
        m.bitDepth = caps.maxBitDepth;
    }
    // Fit the link budget: chroma first (least visible on LED), then bit
    // depth, then fps halving (most visible) -- documented ladder.
    while (modeBandwidthGbps(m, overheadPct) > caps.linkGbps) {
        if (chromaRank(m.chroma) < chromaRank(Chroma::C420)) {
            const Chroma next = chromaFromRank(chromaRank(m.chroma) + 1);
            out.downgrades.push_back(std::string("chroma ") + toString(m.chroma) + " -> " +
                                     toString(next) + " (link budget)");
            m.chroma = next;
        } else if (m.bitDepth > 8) {
            const int next = m.bitDepth == 12 ? 10 : 8;
            out.downgrades.push_back("bit depth " + std::to_string(m.bitDepth) + " -> " +
                                     std::to_string(next) + " (link budget)");
            m.bitDepth = next;
            if (m.hdr != HdrMode::Sdr && m.bitDepth < 10) {
                out.downgrades.push_back("HDR -> SDR (bit depth)");
                m.hdr = HdrMode::Sdr;
            }
        } else if (m.fps > 24.0) {
            const double next = m.fps / 2.0;
            out.downgrades.push_back("fps " + num(m.fps) + " -> " + num(next) +
                                     " (link budget)");
            m.fps = next;
        } else {
            addIssue(out.issues, Severity::Error, "negotiate.link_budget",
                     "mode cannot fit the input link budget even at minimum settings");
            return out;
        }
    }
    out.ok = true;
    return out;
}

const char* toString(LayerScale s) noexcept {
    switch (s) {
        case LayerScale::Fit: return "fit";
        case LayerScale::Fill: return "fill";
        case LayerScale::Stretch: return "stretch";
        case LayerScale::OneToOne: return "1:1";
    }
    return "fit";
}
double layerAspectDistortionPct(const ProcessorLayer& l) noexcept {
    if (l.scale == LayerScale::Fit || l.scale == LayerScale::Fill) return 0.0;
    if (l.srcRect.w <= 0 || l.srcRect.h <= 0 || l.dstRect.w <= 0 || l.dstRect.h <= 0) return 0.0;
    const double srcAspect = static_cast<double>(l.srcRect.w) / static_cast<double>(l.srcRect.h);
    const double dstAspect = static_cast<double>(l.dstRect.w) / static_cast<double>(l.dstRect.h);
    return std::abs(dstAspect / srcAspect - 1.0) * 100.0;
}

const char* toString(LinkKind k) noexcept {
    switch (k) {
        case LinkKind::Ethernet1G: return "1G Ethernet";
        case LinkKind::Ethernet2p5G: return "2.5G Ethernet";
        case LinkKind::Ethernet5G: return "5G Ethernet";
        case LinkKind::Ethernet10G: return "10G Ethernet";
        case LinkKind::Fiber10G: return "10G Fiber";
        case LinkKind::Fiber25G: return "25G Fiber";
    }
    return "1G Ethernet";
}
double linkCapacityGbps(LinkKind k) noexcept {
    switch (k) {
        case LinkKind::Ethernet1G: return 1.0;
        case LinkKind::Ethernet2p5G: return 2.5;
        case LinkKind::Ethernet5G: return 5.0;
        case LinkKind::Ethernet10G: return 10.0;
        case LinkKind::Fiber10G: return 10.0;
        case LinkKind::Fiber25G: return 25.0;
    }
    return 1.0;
}
double linkMaxCableM(LinkKind k) noexcept {
    switch (k) {
        case LinkKind::Ethernet1G:
        case LinkKind::Ethernet2p5G:
        case LinkKind::Ethernet5G:
        case LinkKind::Ethernet10G: return 100.0; // Cat6A planning figure
        case LinkKind::Fiber10G:
        case LinkKind::Fiber25G: return 300.0; // multimode OM3 planning figure
    }
    return 100.0;
}
const char* toString(SyncMode s) noexcept {
    switch (s) {
        case SyncMode::FreeRun: return "free-run";
        case SyncMode::Genlock: return "genlock";
        case SyncMode::FrameSync: return "frame-sync";
    }
    return "frame-sync";
}
const char* toString(TestPattern p) noexcept {
    switch (p) {
        case TestPattern::Off: return "off";
        case TestPattern::White: return "white";
        case TestPattern::Primaries: return "primaries";
        case TestPattern::GraySteps: return "gray steps";
        case TestPattern::Grid: return "grid";
        case TestPattern::PanelId: return "panel id";
        case TestPattern::Uniformity: return "uniformity";
    }
    return "off";
}

std::vector<PortLoad> computePortLoads(const ProcessorConfig& cfg) {
    std::map<std::string, const PanelLoad*> panelById;
    for (const auto& p : cfg.panels) panelById[p.id] = &p;
    std::map<std::string, const PortAssignment*> assignByPort;
    for (const auto& a : cfg.assignments) assignByPort[a.portId] = &a;
    std::vector<PortLoad> out;
    for (const auto& port : cfg.ports) {
        PortLoad load;
        load.portId = port.id;
        load.capacityGbps = linkCapacityGbps(port.link);
        load.isBackup = !port.redundantOf.empty();
        const auto it = assignByPort.find(port.id);
        if (it != assignByPort.end()) {
            for (const auto& pid : it->second->panelIds) {
                const auto pit = panelById.find(pid);
                if (pit == panelById.end()) continue;
                ++load.panels;
                load.pixels += pit->second->pixels();
            }
        }
        // Output payload: refresh rate x RGB at the link bit depth.
        // (Grayscale PWM depth is internal to the drivers, not link bits.)
        const double bpp = 3.0 * clampd(cfg.outputBitDepth, 8, 16);
        if (positiveFinite(cfg.refreshHz) && finiteIn(cfg.overheadPct, 0.0, 100.0))
            load.requiredGbps = static_cast<double>(load.pixels) * cfg.refreshHz * bpp *
                                (1.0 + cfg.overheadPct / 100.0) / 1e9;
        load.utilization = load.capacityGbps > 0 ? load.requiredGbps / load.capacityGbps : 0.0;
        load.headroomPct = (1.0 - load.utilization) * 100.0;
        out.push_back(load);
    }
    return out;
}

const PortLoad* ConfigValidation::loadFor(const std::string& portId) const {
    for (const auto& l : portLoads)
        if (l.portId == portId) return &l;
    return nullptr;
}

ConfigValidation validateProcessorConfig(const ProcessorConfig& cfg) {
    ConfigValidation v;
    auto err = [&](const char* code, const std::string& msg, const std::string& subj = {}) {
        addIssue(v.issues, Severity::Error, code, msg, subj);
    };
    auto warn = [&](const char* code, const std::string& msg, const std::string& subj = {}) {
        addIssue(v.issues, Severity::Warning, code, msg, subj);
    };

    if (cfg.canvasWidth <= 0 || cfg.canvasHeight <= 0)
        err("config.canvas_invalid", "canvas size must be positive");
    v.canvasPixels = cfg.canvasWidth > 0 && cfg.canvasHeight > 0
                         ? cfg.canvasWidth * cfg.canvasHeight : 0;
    if (v.canvasPixels > cfg.maxCanvasPixels)
        err("config.canvas_too_large", "canvas exceeds processor pixel budget");
    if (!finiteIn(cfg.refreshHz, 24.0, 480.0))
        err("config.refresh_invalid", "refresh outside 24..480 Hz");
    if (cfg.outputBitDepth != 8 && cfg.outputBitDepth != 10 && cfg.outputBitDepth != 12)
        err("config.output_bit_depth_invalid", "output bit depth must be 8, 10 or 12");
    if (!finiteIn(cfg.brightnessPct, 0.0, 100.0))
        err("config.brightness_invalid", "brightness outside 0..100%");
    if (!finiteIn(cfg.gamma, 1.0, 3.0))
        err("config.gamma_invalid", "gamma outside 1.0..3.0");
    if (!finiteIn(cfg.colorTempK, 2000.0, 12000.0))
        err("config.color_temp_invalid", "colour temperature outside 2000..12000 K");
    if (cfg.lowLatency && cfg.hdrEnabled)
        warn("config.low_latency_hdr", "low-latency mode typically disables HDR processing");
    if (cfg.sync == SyncMode::FreeRun && cfg.inputs.size() > 1)
        warn("config.free_run_multi_input",
             "free-run with multiple inputs risks tearing between layers");
    const int maxBits = maxGrayscaleBits(cfg.driverClockMHz, cfg.refreshHz, cfg.scanRatio);
    if (maxBits > 0 && cfg.grayscaleBits > maxBits)
        err("config.grayscale_budget",
            "grayscale " + std::to_string(cfg.grayscaleBits) + " bit exceeds PWM budget of " +
                std::to_string(maxBits) + " bit at this refresh/scan; lower refresh or scan");

    // Inputs: unique ids, valid modes.
    std::map<std::string, const ProcessorInput*> inputById;
    for (const auto& in : cfg.inputs) {
        if (in.id.empty() || !inputById.emplace(in.id, &in).second)
            err("input.duplicate_id", "duplicate or empty input id", in.id);
        for (auto& i : validateVideoMode(in.mode, in.id)) v.issues.push_back(std::move(i));
        if (cfg.sync == SyncMode::Genlock && std::abs(in.genlockPhaseUs) > 1000.0)
            warn("input.genlock_phase", "genlock phase offset beyond +/-1 ms", in.id);
    }

    // Layers.
    if (cfg.layers.size() > cfg.maxLayers)
        err("config.too_many_layers", "layer count exceeds processor limit");
    std::set<std::string> layerIds;
    const RectI canvas{0, 0, cfg.canvasWidth, cfg.canvasHeight};
    for (const auto& l : cfg.layers) {
        if (l.id.empty() || !layerIds.insert(l.id).second)
            err("layer.duplicate_id", "duplicate or empty layer id", l.id);
        const auto iit = inputById.find(l.inputId);
        if (iit == inputById.end()) {
            err("layer.unknown_input", "layer references unknown input", l.id);
            continue;
        }
        if (l.enabled && !iit->second->enabled)
            warn("layer.input_disabled", "enabled layer on a disabled input", l.id);
        const RectI inputRect{0, 0, iit->second->mode.width, iit->second->mode.height};
        if (l.srcRect.area() <= 0 || !containsRect(inputRect, l.srcRect))
            err("layer.src_outside_input", "source crop outside input raster", l.id);
        if (l.dstRect.area() <= 0 || !containsRect(canvas, l.dstRect))
            err("layer.dst_outside_canvas", "destination outside canvas", l.id);
        if (!finiteIn(l.opacity, 0.0, 1.0))
            err("layer.opacity_invalid", "opacity outside 0..1", l.id);
        const double distortion = layerAspectDistortionPct(l);
        if (distortion > 2.0)
            warn("layer.aspect_distortion",
                 "aspect distortion " + num(distortion) + "% (stretch/1:1 layer)", l.id);
        if (cfg.lowLatency && l.scale != LayerScale::OneToOne &&
            (l.srcRect.w != l.dstRect.w || l.srcRect.h != l.dstRect.h))
            warn("layer.scaling_low_latency",
                 "scaling layer in low-latency mode may add a frame", l.id);
    }
    for (std::size_t i = 0; i < cfg.layers.size(); ++i)
        for (std::size_t j = i + 1; j < cfg.layers.size(); ++j) {
            const auto& a = cfg.layers[i];
            const auto& b = cfg.layers[j];
            if (a.enabled && b.enabled && a.zOrder == b.zOrder &&
                overlapArea(a.dstRect, b.dstRect) > 0)
                warn("layer.overlap_same_z",
                     "enabled layers overlap at the same z-order (draw order ambiguous)",
                     a.id + "/" + b.id);
        }

    // Panels / ports / assignments.
    std::map<std::string, const PanelLoad*> panelById;
    for (const auto& p : cfg.panels) {
        if (p.id.empty() || !panelById.emplace(p.id, &p).second)
            err("panel.duplicate_id", "duplicate or empty panel id", p.id);
        if (p.pixels() <= 0) err("panel.size_invalid", "panel pixel size must be positive", p.id);
    }
    std::map<std::string, const OutputPort*> portById;
    for (const auto& p : cfg.ports) {
        if (p.id.empty() || !portById.emplace(p.id, &p).second)
            err("port.duplicate_id", "duplicate or empty port id", p.id);
        if (p.maxPanels <= 0) err("port.chain_limit_invalid", "max panels must be positive", p.id);
        if (p.cableLengthM > linkMaxCableM(p.link))
            err("port.cable_too_long",
                "cable " + num(p.cableLengthM) + " m exceeds planning limit " +
                    num(linkMaxCableM(p.link)) + " m for " + toString(p.link), p.id);
        if (!p.redundantOf.empty() && p.redundantOf == p.id)
            err("port.redundant_self", "port cannot back up itself", p.id);
    }
    std::set<std::string> assigned;
    std::set<std::string> assignedPorts;
    for (const auto& a : cfg.assignments) {
        if (!portById.count(a.portId)) {
            err("assignment.unknown_port", "assignment references unknown port", a.portId);
            continue;
        }
        if (!assignedPorts.insert(a.portId).second)
            err("assignment.duplicate_port", "port assigned twice", a.portId);
        for (const auto& pid : a.panelIds) {
            if (!panelById.count(pid))
                err("assignment.unknown_panel", "assignment references unknown panel", pid);
            else if (!assigned.insert(pid).second)
                err("assignment.panel_twice", "panel assigned to two ports", pid);
        }
    }
    v.assignedPanels = static_cast<std::int64_t>(assigned.size());
    for (const auto& p : cfg.panels)
        if (!assigned.count(p.id)) v.unassignedPanelIds.push_back(p.id);
    if (!v.unassignedPanelIds.empty())
        warn("config.unassigned_panels",
             std::to_string(v.unassignedPanelIds.size()) + " panel(s) not assigned to a port");

    v.portLoads = computePortLoads(cfg);
    std::map<std::string, const PortLoad*> loadByPort;
    for (const auto& l : v.portLoads) loadByPort[l.portId] = &l;
    std::set<std::string> backedUp;
    for (const auto& port : cfg.ports) {
        const PortLoad& load = *loadByPort[port.id];
        if (load.panels > port.maxPanels)
            err("port.chain_too_long",
                "chain of " + std::to_string(load.panels) + " exceeds limit " +
                    std::to_string(port.maxPanels), port.id);
        if (load.utilization > 1.0)
            err("port.bandwidth_exceeded",
                "required " + num(load.requiredGbps) + " Gbit/s exceeds " +
                    num(load.capacityGbps) + " Gbit/s link", port.id);
        else if (load.utilization > cfg.maxPortUtilization)
            warn("port.bandwidth_tight",
                 "utilization " + num(load.utilization * 100.0) +
                     "% above planning ceiling; no room for refresh/bit-depth increases",
                 port.id);
        if (!port.redundantOf.empty()) {
            backedUp.insert(port.redundantOf);
            const auto pit = portById.find(port.redundantOf);
            if (pit == portById.end()) {
                err("port.redundant_unknown", "backup references unknown primary port", port.id);
            } else {
                const PortLoad& primary = *loadByPort[port.redundantOf];
                if (load.capacityGbps < primary.requiredGbps)
                    err("port.backup_undersized",
                        "backup capacity below primary load; failover would drop panels",
                        port.id);
                if (load.panels > 0)
                    warn("port.backup_loaded",
                         "backup port also carries panels; failover capacity is shared",
                         port.id);
                if (pit->second->link == port.link && pit->second->cableLengthM == port.cableLengthM)
                    warn("port.backup_same_path",
                         "backup looks like the same physical path as primary (no diversity)",
                         port.id);
            }
        }
    }
    for (const auto& port : cfg.ports) {
        const PortLoad& load = *loadByPort[port.id];
        if (port.redundantOf.empty() && load.panels > 0 && !backedUp.count(port.id))
            v.singlePointOfFailurePorts.push_back(port.id);
    }
    if (cfg.testPattern != TestPattern::Off)
        warn("config.test_pattern_active",
             std::string("test pattern '") + toString(cfg.testPattern) +
                 "' is active; content will not be shown");
    return v;
}

std::int64_t maxPanelsPerPort(const ProcessorConfig& cfg, const OutputPort& port,
                              const PanelLoad& panel) noexcept {
    if (panel.pixels() <= 0 || !positiveFinite(cfg.refreshHz) || port.maxPanels <= 0) return 0;
    const double bpp = 3.0 * clampd(cfg.outputBitDepth, 8, 16);
    const double perPanelGbps = static_cast<double>(panel.pixels()) * cfg.refreshHz * bpp *
                                (1.0 + clampd(cfg.overheadPct, 0.0, 100.0) / 100.0) / 1e9;
    if (perPanelGbps <= 0) return 0;
    const auto byBandwidth = static_cast<std::int64_t>(
        std::floor(linkCapacityGbps(port.link) * cfg.maxPortUtilization / perPanelGbps));
    return std::max<std::int64_t>(0, std::min(byBandwidth, port.maxPanels));
}
int maxGrayscaleBits(double driverClockMHz, double refreshHz, int scanRatio) noexcept {
    if (!positiveFinite(driverClockMHz) || !positiveFinite(refreshHz) || scanRatio <= 0)
        return 0;
    const double steps = driverClockMHz * 1e6 / (refreshHz * scanRatio);
    if (steps < 2.0) return 0;
    return static_cast<int>(std::floor(std::log2(steps)));
}

LatencyBudget estimateLatency(const ProcessorConfig& cfg) {
    LatencyBudget b;
    double slowestInputFps = 0;
    for (const auto& in : cfg.inputs)
        if (in.enabled && positiveFinite(in.mode.fps))
            slowestInputFps = slowestInputFps == 0 ? in.mode.fps
                                                   : std::min(slowestInputFps, in.mode.fps);
    b.inputMs = slowestInputFps > 0 ? 1000.0 / slowestInputFps : 0.0;
    b.outputMs = positiveFinite(cfg.refreshHz) ? 1000.0 / cfg.refreshHz : 0.0;
    // Processing model (planning figures, documented): base pipeline 2 ms;
    // any scaling layer + half an output frame; HDR tone mapping +4 ms;
    // low-latency mode halves processing but see validation warnings.
    double proc = 2.0;
    bool scaling = false;
    for (const auto& l : cfg.layers)
        if (l.enabled && (l.srcRect.w != l.dstRect.w || l.srcRect.h != l.dstRect.h))
            scaling = true;
    if (scaling) proc += 0.5 * b.outputMs;
    if (cfg.hdrEnabled) proc += 4.0;
    if (cfg.sync == SyncMode::FrameSync) proc += 0.5 * b.outputMs; // frame store
    if (cfg.lowLatency) proc *= 0.5;
    b.processingMs = proc;
    b.totalMs = b.inputMs + b.processingMs + b.outputMs;
    b.totalFrames = b.outputMs > 0 ? b.totalMs / b.outputMs : 0.0;
    return b;
}

const char* toString(FlickerRisk r) noexcept {
    switch (r) {
        case FlickerRisk::Low: return "low";
        case FlickerRisk::Medium: return "medium";
        case FlickerRisk::High: return "high";
    }
    return "low";
}
double suggestRefreshForCamera(double cameraFps, double minRefreshHz,
                               double maxRefreshHz) noexcept {
    if (!positiveFinite(cameraFps) || !positiveFinite(minRefreshHz) ||
        maxRefreshHz < minRefreshHz)
        return 0.0;
    const double multiple = std::ceil(minRefreshHz / cameraFps);
    const double candidate = multiple * cameraFps;
    return candidate <= maxRefreshHz ? candidate : 0.0;
}
FlickerAssessment cameraFlickerRisk(double refreshHz, double cameraFps,
                                    double shutterAngleDeg) {
    FlickerAssessment a;
    if (!positiveFinite(refreshHz) || !positiveFinite(cameraFps)) {
        a.risk = FlickerRisk::High;
        a.note = "invalid refresh/camera rate";
        return a;
    }
    a.refreshPerCameraFrame = refreshHz / cameraFps;
    a.suggestedRefreshHz = suggestRefreshForCamera(cameraFps, refreshHz, refreshHz * 1.5 + 60.0);
    const double frac = std::abs(a.refreshPerCameraFrame - std::round(a.refreshPerCameraFrame));
    const double shutterMs = clampd(shutterAngleDeg, 1.0, 360.0) / 360.0 * 1000.0 / cameraFps;
    const double refreshMs = 1000.0 / refreshHz;
    if (frac > 0.02) {
        a.risk = FlickerRisk::High;
        a.note = "refresh is not a clean multiple of camera fps; rolling bands likely";
    } else if (shutterMs < refreshMs) {
        a.risk = FlickerRisk::Medium;
        a.note = "shutter shorter than one refresh period; PWM banding possible";
    } else if (a.refreshPerCameraFrame < 2.0) {
        a.risk = FlickerRisk::Medium;
        a.note = "less than 2 refreshes per camera frame";
    } else {
        a.risk = FlickerRisk::Low;
        a.note = "refresh is a clean multiple of camera fps";
    }
    return a;
}

// ------------------------------------------------------- presets / identity
std::string serializeConfig(const ProcessorConfig& cfg) {
    std::ostringstream ss;
    ss << "lumen-led3-processor v1\n"
       << "id=" << cfg.id << "\nname=" << cfg.name << "\ncanvas=" << cfg.canvasWidth << "x"
       << cfg.canvasHeight << "\nrefresh=" << num(cfg.refreshHz)
       << "\noutputBitDepth=" << cfg.outputBitDepth << "\ngrayscale=" << cfg.grayscaleBits << "\ndriverMHz=" << num(cfg.driverClockMHz)
       << "\nscan=" << cfg.scanRatio << "\nbrightness=" << num(cfg.brightnessPct)
       << "\ngamma=" << num(cfg.gamma) << "\ncolorTempK=" << num(cfg.colorTempK)
       << "\nlowLatency=" << cfg.lowLatency << "\nhdr=" << cfg.hdrEnabled
       << "\nsync=" << toString(cfg.sync) << "\npattern=" << toString(cfg.testPattern)
       << "\nmaxCanvasPixels=" << cfg.maxCanvasPixels << "\nmaxLayers=" << cfg.maxLayers
       << "\nmaxPortUtilization=" << num(cfg.maxPortUtilization)
       << "\noverheadPct=" << num(cfg.overheadPct) << "\n";
    for (const auto& in : cfg.inputs)
        ss << "input " << in.id << " " << toString(in.kind) << " " << in.mode.width << "x"
           << in.mode.height << "@" << num(in.mode.fps) << " " << in.mode.bitDepth << "bit "
           << toString(in.mode.chroma) << " " << toString(in.mode.hdr)
           << " enabled=" << in.enabled << " phaseUs=" << num(in.genlockPhaseUs) << "\n";
    for (const auto& l : cfg.layers)
        ss << "layer " << l.id << " input=" << l.inputId << " src=" << l.srcRect.x << ","
           << l.srcRect.y << "," << l.srcRect.w << "," << l.srcRect.h << " dst=" << l.dstRect.x
           << "," << l.dstRect.y << "," << l.dstRect.w << "," << l.dstRect.h
           << " scale=" << toString(l.scale) << " z=" << l.zOrder
           << " opacity=" << num(l.opacity) << " enabled=" << l.enabled << "\n";
    for (const auto& p : cfg.panels)
        ss << "panel " << p.id << " " << p.widthPx << "x" << p.heightPx << "\n";
    for (const auto& p : cfg.ports)
        ss << "port " << p.id << " " << toString(p.link) << " maxPanels=" << p.maxPanels
           << " cableM=" << num(p.cableLengthM) << " redundantOf=" << p.redundantOf << "\n";
    for (const auto& a : cfg.assignments) {
        ss << "assign " << a.portId << ":";
        for (const auto& pid : a.panelIds) ss << " " << pid;
        ss << "\n";
    }
    return ss.str();
}
std::uint64_t configChecksum(const ProcessorConfig& cfg) {
    const std::string s = serializeConfig(cfg);
    std::uint64_t hash = 1469598103934665603ULL; // FNV-1a 64 offset basis
    for (unsigned char c : s) {
        hash ^= c;
        hash *= 1099511628211ULL;
    }
    return hash;
}
std::vector<std::string> diffConfigs(const ProcessorConfig& a, const ProcessorConfig& b) {
    std::vector<std::string> out;
    diffField(out, "name", a.name, b.name);
    diffField(out, "canvasWidth", a.canvasWidth, b.canvasWidth);
    diffField(out, "canvasHeight", a.canvasHeight, b.canvasHeight);
    diffFieldD(out, "refreshHz", a.refreshHz, b.refreshHz);
    diffField(out, "outputBitDepth", a.outputBitDepth, b.outputBitDepth);
    diffField(out, "grayscaleBits", a.grayscaleBits, b.grayscaleBits);
    diffField(out, "scanRatio", a.scanRatio, b.scanRatio);
    diffFieldD(out, "brightnessPct", a.brightnessPct, b.brightnessPct);
    diffFieldD(out, "gamma", a.gamma, b.gamma);
    diffFieldD(out, "colorTempK", a.colorTempK, b.colorTempK);
    diffField(out, "lowLatency", a.lowLatency, b.lowLatency);
    diffField(out, "hdrEnabled", a.hdrEnabled, b.hdrEnabled);
    if (a.sync != b.sync)
        out.push_back(std::string("sync: ") + toString(a.sync) + " -> " + toString(b.sync));
    if (a.testPattern != b.testPattern)
        out.push_back(std::string("testPattern: ") + toString(a.testPattern) + " -> " +
                      toString(b.testPattern));
    diffField(out, "inputs.count", a.inputs.size(), b.inputs.size());
    diffField(out, "layers.count", a.layers.size(), b.layers.size());
    diffField(out, "panels.count", a.panels.size(), b.panels.size());
    diffField(out, "ports.count", a.ports.size(), b.ports.size());
    diffField(out, "assignments.count", a.assignments.size(), b.assignments.size());
    // Same counts but different content still shows up via checksum.
    if (out.empty() && configChecksum(a) != configChecksum(b))
        out.push_back("content changed (same field counts; see serialized form)");
    return out;
}

std::uint64_t PresetBank::store(std::string name, ProcessorConfig cfg) {
    const std::uint64_t sum = configChecksum(cfg);
    for (auto& slot : slots_)
        if (slot.name == name) {
            slot.config = std::move(cfg);
            slot.checksum = sum;
            return sum;
        }
    slots_.push_back(PresetSlot{std::move(name), std::move(cfg), sum});
    return sum;
}
const PresetSlot* PresetBank::find(const std::string& name) const {
    for (const auto& s : slots_)
        if (s.name == name) return &s;
    return nullptr;
}
bool PresetBank::recall(const std::string& name, ProcessorConfig& out) const {
    const PresetSlot* s = find(name);
    if (!s) return false;
    out = s->config;
    return true;
}
bool PresetBank::erase(const std::string& name) {
    const auto it = std::remove_if(slots_.begin(), slots_.end(),
                                   [&](const PresetSlot& s) { return s.name == name; });
    if (it == slots_.end()) return false;
    slots_.erase(it, slots_.end());
    return true;
}
std::vector<std::string> PresetBank::names() const {
    std::vector<std::string> out;
    for (const auto& s : slots_) out.push_back(s.name);
    return out;
}
bool PresetBank::verify(const std::string& name) const {
    const PresetSlot* s = find(name);
    return s && configChecksum(s->config) == s->checksum;
}

// ------------------------------------------------------------------- export
std::string processorConfigToJson(const ProcessorConfig& cfg, const ConfigValidation& v) {
    std::ostringstream ss;
    ss << "{\"id\":\"" << jsonEscape(cfg.id) << "\",\"name\":\"" << jsonEscape(cfg.name)
       << "\",\"canvas\":{\"width\":" << cfg.canvasWidth << ",\"height\":" << cfg.canvasHeight
       << "},\"refreshHz\":" << num(cfg.refreshHz)
       << ",\"grayscaleBits\":" << cfg.grayscaleBits
       << ",\"brightnessPct\":" << num(cfg.brightnessPct) << ",\"gamma\":" << num(cfg.gamma)
       << ",\"colorTempK\":" << num(cfg.colorTempK)
       << ",\"lowLatency\":" << (cfg.lowLatency ? "true" : "false")
       << ",\"hdrEnabled\":" << (cfg.hdrEnabled ? "true" : "false") << ",\"sync\":\""
       << toString(cfg.sync) << "\",\"checksum\":" << configChecksum(cfg) << ",\"ports\":[";
    for (std::size_t i = 0; i < v.portLoads.size(); ++i) {
        const auto& l = v.portLoads[i];
        ss << (i ? "," : "") << "{\"id\":\"" << jsonEscape(l.portId)
           << "\",\"panels\":" << l.panels << ",\"pixels\":" << l.pixels
           << ",\"requiredGbps\":" << num(l.requiredGbps)
           << ",\"capacityGbps\":" << num(l.capacityGbps)
           << ",\"utilization\":" << num(l.utilization)
           << ",\"backup\":" << (l.isBackup ? "true" : "false") << "}";
    }
    ss << "],\"issues\":[";
    for (std::size_t i = 0; i < v.issues.size(); ++i) {
        const auto& is = v.issues[i];
        ss << (i ? "," : "") << "{\"severity\":\"" << toString(is.severity) << "\",\"code\":\""
           << jsonEscape(is.code) << "\",\"subject\":\"" << jsonEscape(is.subjectId) << "\"}";
    }
    ss << "]}\n";
    return ss.str();
}
std::string portLoadsToCsv(const ConfigValidation& v) {
    std::string out =
        "port,panels,pixels,required_gbps,capacity_gbps,utilization_pct,headroom_pct,backup\n";
    for (const auto& l : v.portLoads)
        out += csvField(l.portId) + "," + std::to_string(l.panels) + "," +
               std::to_string(l.pixels) + "," + num(l.requiredGbps) + "," +
               num(l.capacityGbps) + "," + num(l.utilization * 100.0) + "," +
               num(l.headroomPct) + "," + (l.isBackup ? "1" : "0") + "\n";
    return out;
}
std::string processorConfigReport(const ProcessorConfig& cfg, const ConfigValidation& v) {
    std::ostringstream ss;
    const LatencyBudget lat = estimateLatency(cfg);
    ss << "LUMEN LED processor config (planning preview, demo mode)\n"
       << cfg.name << " canvas " << cfg.canvasWidth << "x" << cfg.canvasHeight << " @ "
       << num(cfg.refreshHz) << " Hz, " << cfg.grayscaleBits << "-bit grayscale, brightness "
       << num(cfg.brightnessPct) << "%, gamma " << num(cfg.gamma) << ", "
       << num(cfg.colorTempK) << " K, sync " << toString(cfg.sync) << "\n"
       << "Inputs " << cfg.inputs.size() << ", layers " << cfg.layers.size() << ", panels "
       << v.assignedPanels << "/" << cfg.panels.size() << " assigned, ports " << cfg.ports.size()
       << " (" << v.singlePointOfFailurePorts.size() << " without backup)\n"
       << "Latency estimate: input " << num(lat.inputMs) << " + processing "
       << num(lat.processingMs) << " + output " << num(lat.outputMs) << " = " << num(lat.totalMs)
       << " ms (" << num(lat.totalFrames) << " frames)\n";
    for (const auto& l : v.portLoads)
        ss << "  port " << l.portId << ": " << l.panels << " panels, " << num(l.requiredGbps)
           << "/" << num(l.capacityGbps) << " Gbit/s (" << num(l.utilization * 100.0) << "%)"
           << (l.isBackup ? " [backup]" : "") << "\n";
    for (const auto& i : v.issues)
        ss << "  [" << toString(i.severity) << "] " << i.code << ": " << i.message
           << (i.subjectId.empty() ? "" : " (" + i.subjectId + ")") << "\n";
    return ss.str();
}

// ----------------------------------------------------------------- AI hooks
std::vector<std::string> explainProcessorConfig(const ProcessorConfig& cfg,
                                                const ConfigValidation& v) {
    std::vector<std::string> out;
    for (const auto& l : v.portLoads) {
        if (l.utilization > 1.0)
            out.push_back("Port " + l.portId + " is over capacity: move panels to another "
                          "port, use a faster link, or lower refresh/grayscale.");
        else if (l.utilization > cfg.maxPortUtilization && !l.isBackup)
            out.push_back("Port " + l.portId + " is tight (" +
                          num(l.utilization * 100.0) +
                          "%); it will not absorb a refresh or bit-depth increase.");
    }
    if (!v.singlePointOfFailurePorts.empty())
        out.push_back(std::to_string(v.singlePointOfFailurePorts.size()) +
                      " loaded port(s) have no backup; a single cable/card failure darkens "
                      "that chain.");
    if (!v.unassignedPanelIds.empty())
        out.push_back(std::to_string(v.unassignedPanelIds.size()) +
                      " panel(s) are unassigned and will stay dark.");
    const LatencyBudget lat = estimateLatency(cfg);
    if (lat.totalFrames > 3.0 && !cfg.lowLatency)
        out.push_back("Latency is ~" + num(lat.totalFrames) +
                      " frames; low-latency mode or 1:1 layers would reduce it.");
    if (out.empty())
        out.push_back("Configuration validates cleanly with headroom on every port.");
    return out;
}

} // namespace lumen::led3
