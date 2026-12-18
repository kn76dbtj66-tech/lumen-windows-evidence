#pragma once
// LUMEN led3 processor configuration: the whole signal chain as one
// validated, diffable, exportable value -- inputs and format negotiation,
// canvas layers, output ports with bandwidth/headroom, redundancy pairs,
// latency and camera-flicker budgets, grayscale/refresh trade-off, presets.
//
// led2::processor maps tiles onto ports; led3 configures the processor
// itself. All numbers are planning values: no device is contacted and no
// output is enabled (demo mode). Link capacities are nominal line rates;
// required bandwidth includes a configurable protocol overhead.
#include "lumen/led3/common.hpp"

namespace lumen::led3 {

// ------------------------------------------------------------------- inputs
enum class InputKind { Hdmi, DisplayPort, Sdi, Fiber, IpStream, InternalPattern };
[[nodiscard]] const char* toString(InputKind k) noexcept;
enum class Chroma { C444, C422, C420, Mono };
[[nodiscard]] const char* toString(Chroma c) noexcept;
[[nodiscard]] double bitsPerPixel(int bitDepth, Chroma c) noexcept; // 0 if invalid
enum class HdrMode { Sdr, Pq, Hlg };
[[nodiscard]] const char* toString(HdrMode h) noexcept;

struct VideoMode {
    std::int64_t width = 1920, height = 1080;
    double fps = 60.0;
    int bitDepth = 8; // per channel
    Chroma chroma = Chroma::C444;
    HdrMode hdr = HdrMode::Sdr;
    bool operator==(const VideoMode&) const = default;
};
[[nodiscard]] IssueList validateVideoMode(const VideoMode& m, const std::string& subjectId = {});
// Raw payload + overhead, Gbit/s. 0 for invalid modes.
[[nodiscard]] double modeBandwidthGbps(const VideoMode& m, double overheadPct = 8.0) noexcept;

struct InputCaps {
    std::vector<InputKind> kinds;
    std::int64_t maxWidth = 3840, maxHeight = 2160;
    double maxFps = 60.0;
    int maxBitDepth = 10;
    Chroma maxChroma = Chroma::C444; // best (least subsampled) supported
    bool hdrSupported = true;
    double linkGbps = 18.0; // input link budget the mode must fit
};
struct NegotiatedMode {
    bool ok = false;
    VideoMode mode{};
    std::vector<std::string> downgrades; // every change, in the order applied
    IssueList issues;
};
// Deterministic fallback ladder: clamp resolution is NOT done (scaling is a
// layer decision) -- instead fps, then chroma 444->422->420, then bit depth
// 12->10->8, then fps halving, until the mode fits caps + link budget.
// HDR on an SDR-only input falls back to SDR (tone mapping is elsewhere).
[[nodiscard]] NegotiatedMode negotiateMode(const VideoMode& source, InputKind kind,
                                           const InputCaps& caps, double overheadPct = 8.0);

struct ProcessorInput {
    std::string id;
    InputKind kind = InputKind::Hdmi;
    VideoMode mode{};      // as configured (post-negotiation)
    bool enabled = true;
    double genlockPhaseUs = 0; // sync phase offset, microseconds
};

// ------------------------------------------------------------------- layers
enum class LayerScale { Fit, Fill, Stretch, OneToOne };
[[nodiscard]] const char* toString(LayerScale s) noexcept;
struct ProcessorLayer {
    std::string id;
    std::string inputId;
    RectI srcRect{}; // crop inside the input raster
    RectI dstRect{}; // placement on the canvas
    LayerScale scale = LayerScale::Fit;
    int zOrder = 0;
    double opacity = 1.0; // 0..1
    bool enabled = true;
};
// Aspect distortion of a layer in percent (0 = undistorted). For Fit/Fill
// the scaler preserves aspect, so distortion is 0 by construction; Stretch
// and OneToOne report the real src-vs-dst aspect mismatch.
[[nodiscard]] double layerAspectDistortionPct(const ProcessorLayer& l) noexcept;

// -------------------------------------------------------------------- ports
enum class LinkKind { Ethernet1G, Ethernet2p5G, Ethernet5G, Ethernet10G, Fiber10G, Fiber25G };
[[nodiscard]] const char* toString(LinkKind k) noexcept;
[[nodiscard]] double linkCapacityGbps(LinkKind k) noexcept;
[[nodiscard]] double linkMaxCableM(LinkKind k) noexcept; // planning figure

struct PanelLoad {
    std::string id;
    std::int64_t widthPx = 0, heightPx = 0;
    [[nodiscard]] std::int64_t pixels() const {
        return widthPx > 0 && heightPx > 0 ? widthPx * heightPx : 0;
    }
};
struct OutputPort {
    std::string id;
    LinkKind link = LinkKind::Ethernet1G;
    std::int64_t maxPanels = 16;   // chain limit (receiving cards)
    double cableLengthM = 10.0;    // longest run on this port
    std::string redundantOf;       // if set: this port backs up that port id
};
struct PortAssignment {
    std::string portId;
    std::vector<std::string> panelIds; // chain order
};
struct PortLoad {
    std::string portId;
    std::int64_t panels = 0;
    std::int64_t pixels = 0;
    double requiredGbps = 0;
    double capacityGbps = 0;
    double utilization = 0; // required/capacity
    double headroomPct = 0;
    bool isBackup = false;
};

// ------------------------------------------------------------------- config
enum class SyncMode { FreeRun, Genlock, FrameSync };
[[nodiscard]] const char* toString(SyncMode s) noexcept;
enum class TestPattern { Off, White, Primaries, GraySteps, Grid, PanelId, Uniformity };
[[nodiscard]] const char* toString(TestPattern p) noexcept;

struct ProcessorConfig {
    std::string id;
    std::string name;
    std::int64_t canvasWidth = 1920, canvasHeight = 1080;
    double refreshHz = 60.0;         // wall refresh (output frame rate)
    int outputBitDepth = 8;          // bits/channel on the output links
    int grayscaleBits = 14;          // PWM grayscale depth target (internal)
    double driverClockMHz = 20.0;    // LED driver clock (grayscale budget)
    int scanRatio = 16;              // multiplexing 1:scanRatio
    std::vector<ProcessorInput> inputs;
    std::vector<ProcessorLayer> layers;
    std::vector<PanelLoad> panels;
    std::vector<OutputPort> ports;
    std::vector<PortAssignment> assignments;
    // Image settings
    double brightnessPct = 80.0;
    double gamma = 2.2;
    double colorTempK = 6500.0;
    bool lowLatency = false; // trades scaling/HDR quality for latency
    bool hdrEnabled = false;
    SyncMode sync = SyncMode::FrameSync;
    TestPattern testPattern = TestPattern::Off;
    // Budgets / limits
    std::int64_t maxCanvasPixels = 3840LL * 2160LL;
    std::size_t maxLayers = 8;
    double maxPortUtilization = 0.90; // planning ceiling, warn above, error >1
    double overheadPct = 8.0;
};

struct ConfigValidation {
    IssueList issues;
    std::vector<PortLoad> portLoads; // config port order
    std::int64_t canvasPixels = 0;
    std::int64_t assignedPanels = 0;
    std::vector<std::string> unassignedPanelIds;
    std::vector<std::string> singlePointOfFailurePorts; // loaded, no backup
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
    [[nodiscard]] const PortLoad* loadFor(const std::string& portId) const;
};
// Full validation: geometry, references, duplicates, layer overlaps at equal
// z, port bandwidth/chain/cable limits, backup capacity >= primary load,
// grayscale-vs-refresh budget, low-latency/HDR conflicts, sync warnings.
[[nodiscard]] ConfigValidation validateProcessorConfig(const ProcessorConfig& cfg);
[[nodiscard]] std::vector<PortLoad> computePortLoads(const ProcessorConfig& cfg);

// Max panels of `panel` that fit one port by bandwidth AND chain limit.
[[nodiscard]] std::int64_t maxPanelsPerPort(const ProcessorConfig& cfg, const OutputPort& port,
                                            const PanelLoad& panel) noexcept;
// Highest grayscale depth the PWM budget allows at this refresh/scan:
// floor(log2(driverClock / (refresh * scanRatio))).
[[nodiscard]] int maxGrayscaleBits(double driverClockMHz, double refreshHz,
                                   int scanRatio) noexcept;

// ------------------------------------------------------------------ latency
struct LatencyBudget {
    double inputMs = 0;      // one input frame period (worst case)
    double processingMs = 0; // scaling/HDR/low-latency model, see cpp
    double outputMs = 0;     // one refresh period
    double totalMs = 0;
    double totalFrames = 0;  // at refreshHz
};
[[nodiscard]] LatencyBudget estimateLatency(const ProcessorConfig& cfg);

// ------------------------------------------------------------- camera flicker
enum class FlickerRisk { Low, Medium, High };
[[nodiscard]] const char* toString(FlickerRisk r) noexcept;
struct FlickerAssessment {
    FlickerRisk risk = FlickerRisk::Low;
    double refreshPerCameraFrame = 0; // refreshHz / cameraFps
    double suggestedRefreshHz = 0;    // nearest clean multiple of camera fps
    std::string note;
};
// LED walls flicker on camera when the refresh is not a clean multiple of
// the camera frame rate (or the shutter is very short vs the PWM cycle).
[[nodiscard]] FlickerAssessment cameraFlickerRisk(double refreshHz, double cameraFps,
                                                  double shutterAngleDeg = 180.0);

// ------------------------------------------------------- presets / identity
// Canonical text form (stable field order) -- the basis for diff + checksum.
[[nodiscard]] std::string serializeConfig(const ProcessorConfig& cfg);
[[nodiscard]] std::uint64_t configChecksum(const ProcessorConfig& cfg); // FNV-1a 64
// Human-readable list of changed fields between two configs (preset recall
// preview / undo explanation). Empty = identical.
[[nodiscard]] std::vector<std::string> diffConfigs(const ProcessorConfig& a,
                                                   const ProcessorConfig& b);

struct PresetSlot {
    std::string name;
    ProcessorConfig config;
    std::uint64_t checksum = 0; // captured at store time
};
class PresetBank {
  public:
    // Store (or overwrite) a named preset; returns its checksum.
    std::uint64_t store(std::string name, ProcessorConfig cfg);
    [[nodiscard]] const PresetSlot* find(const std::string& name) const;
    [[nodiscard]] bool recall(const std::string& name, ProcessorConfig& out) const;
    bool erase(const std::string& name);
    [[nodiscard]] std::vector<std::string> names() const; // insertion order
    [[nodiscard]] std::size_t size() const { return slots_.size(); }
    // True if the stored config still matches its store-time checksum.
    [[nodiscard]] bool verify(const std::string& name) const;

  private:
    std::vector<PresetSlot> slots_;
};

// ------------------------------------------------------------------- export
[[nodiscard]] std::string processorConfigToJson(const ProcessorConfig& cfg,
                                                const ConfigValidation& v);
[[nodiscard]] std::string portLoadsToCsv(const ConfigValidation& v);
[[nodiscard]] std::string processorConfigReport(const ProcessorConfig& cfg,
                                                const ConfigValidation& v);

// ----------------------------------------------------------------- AI hooks
[[nodiscard]] std::vector<std::string> explainProcessorConfig(const ProcessorConfig& cfg,
                                                              const ConfigValidation& v);
// Suggest a refresh rate that is a clean multiple of the camera fps and at
// least `minRefreshHz`, capped by `maxRefreshHz` (0 = no clean multiple).
[[nodiscard]] double suggestRefreshForCamera(double cameraFps, double minRefreshHz,
                                             double maxRefreshHz) noexcept;

} // namespace lumen::led3
