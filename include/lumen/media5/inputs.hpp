#pragma once
// LUMEN media5 — virtual live-input model: source registry, format
// negotiation, latency budgets, signal-health monitoring, failover and
// genlock math. Planning/simulation only: no capture device, NDI/SDI/HDMI
// hardware or network stream is opened.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media5 {

enum class InputKind { Hdmi, Sdi, Ndi, UsbCapture, Screen, Camera, FileLoopback, TestPattern };
std::string toString(InputKind k);
std::optional<InputKind> inputKindFromString(const std::string& s);

struct VideoFormat {
    int width = 1920, height = 1080;
    double fps = 50;
    bool interlaced = false;
    int bitDepth = 8;              // 8/10/12
    std::string chroma = "4:2:2";  // 4:4:4 / 4:2:2 / 4:2:0 / 4:0:0
    bool hdr = false;
    bool operator==(const VideoFormat&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string name() const;       // e.g. "1920x1080p50"
    [[nodiscard]] double pixelRate() const;       // pixels/sec (fields if i)
    // Uncompressed active-video bitrate; compressionRatio>1 divides it
    // (e.g. ~10 for a visually-lossless IP codec estimate).
    [[nodiscard]] double bandwidthMbps(double compressionRatio = 1.0) const;
};
std::vector<VideoFormat> standardFormats();
std::optional<VideoFormat> parseFormatName(const std::string& s);  // 1920x1080p50 / 1280x720i25

struct SinkCaps {
    int maxWidth = 3840, maxHeight = 2160;
    double maxFps = 60;
    int maxBitDepth = 10;
    bool hdr = true, interlaced = true;
    double maxBandwidthMbps = 0;   // 0 = unlimited
};
// Best mutually supported format: prefers progressive, then pixel rate,
// then fps, then bit depth. nullopt when nothing fits the sink.
std::optional<VideoFormat> negotiateFormat(const std::vector<VideoFormat>& offered,
                                           const SinkCaps& sink);
bool formatFitsSink(const VideoFormat& f, const SinkCaps& sink);

struct InputSource {
    std::string id, name;
    InputKind kind = InputKind::Hdmi;
    VideoFormat format;
    double latencyMs = 0;    // source-side (capture/encode) latency
    int priority = 0;        // lower = preferred for failover
    bool enabled = true;
    [[nodiscard]] std::vector<std::string> validate() const;
};

class InputRegistry {
public:
    bool add(InputSource s);                 // false: dup id / invalid
    bool remove(const std::string& id);
    [[nodiscard]] const InputSource* find(const std::string& id) const;
    [[nodiscard]] std::vector<InputSource> byPriority() const;  // enabled only
    [[nodiscard]] std::size_t size() const { return sources_.size(); }
    [[nodiscard]] std::string serialize() const;
    static std::optional<InputRegistry> parse(const std::string& text);
private:
    std::vector<InputSource> sources_;
};

// ---- latency budget ---------------------------------------------------------
struct LatencyStage { std::string name; double ms = 0; };
struct LatencyReport {
    double totalMs = 0, totalFrames = 0;
    std::string slowestStage; double slowestMs = 0;
    bool withinBudget = true; double budgetMs = 0;
    std::vector<std::string> warnings;
};
// Typical chain: capture -> decode -> process -> scale -> output scanout.
LatencyReport latencyBudget(const std::vector<LatencyStage>& stages, double fps,
                            double budgetMs = 100.0);

// ---- signal health ------------------------------------------------------------
enum class SignalHealth { Ok, Frozen, Black, NoSignal, Unstable };
std::string toString(SignalHealth h);

struct SignalStats {
    std::uint64_t frames = 0, dropped = 0, duplicates = 0;
    double measuredFps = 0, jitterMs = 0, lastLuma01 = 0;
    SignalHealth health = SignalHealth::NoSignal;
};
// Feed caller-observed frame arrivals (monotonic us, sequence, checksum,
// mean luma). Detects freeze (same checksum), black, loss (gap), drops and
// duplicates (sequence), jitter (inter-arrival spread).
class SignalMonitor {
public:
    explicit SignalMonitor(double expectedFps = 50);
    void setThresholds(double freezeSec, double blackLuma01, double lossSec);
    SignalHealth observe(std::int64_t timestampUs, std::uint64_t sequence,
                         std::uint64_t checksum, double meanLuma01);
    // Health at a later instant without a new frame (loss detection).
    [[nodiscard]] SignalHealth healthAt(std::int64_t nowUs) const;
    [[nodiscard]] SignalStats stats() const;
    void reset();
private:
    double fps_, freezeSec_ = 2.0, blackLuma_ = 0.01, lossSec_ = 0.5;
    std::uint64_t frames_ = 0, dropped_ = 0, duplicates_ = 0;
    std::uint64_t lastSeq_ = 0, lastChecksum_ = 0;
    std::int64_t firstUs_ = 0, lastUs_ = 0, sameSinceUs_ = 0;
    double lastLuma_ = 0, jitterMs_ = 0;
    bool have_ = false;
    SignalHealth health_ = SignalHealth::NoSignal;
};

// ---- failover -------------------------------------------------------------------
struct FailoverEvent { std::string fromId, toId, reason; std::int64_t atMs = 0; };
// Picks the highest-priority healthy enabled source. Hold-down prevents
// flapping; auto-return switches back when a better source recovers and
// has been healthy for the hold-down. Frozen/Black count as unhealthy
// only when configured (a frozen logo may be intentional).
class Failover {
public:
    explicit Failover(std::vector<InputSource> sources);
    void setHoldDownMs(std::int64_t ms) { holdMs_ = ms < 0 ? 0 : ms; }
    void setAutoReturn(bool on) { autoReturn_ = on; }
    void setTreatFrozenAsDown(bool on) { frozenDown_ = on; }
    void setTreatBlackAsDown(bool on) { blackDown_ = on; }
    // Returns active source id ("" when none healthy).
    std::string update(const std::map<std::string, SignalHealth>& health,
                       std::int64_t nowMs);
    [[nodiscard]] std::string active() const { return active_; }
    [[nodiscard]] const std::vector<FailoverEvent>& log() const { return log_; }
private:
    std::vector<InputSource> sources_;
    std::string active_;
    std::int64_t holdMs_ = 2000, lastSwitchMs_ = -1000000;
    std::map<std::string, std::int64_t> healthySince_;
    bool autoReturn_ = true, frozenDown_ = true, blackDown_ = false;
    std::vector<FailoverEvent> log_;
    [[nodiscard]] bool usable(const InputSource& s,
                              const std::map<std::string, SignalHealth>& h) const;
};

// ---- genlock / frame sync ---------------------------------------------------------
// Signed phase error wrapped to [-period/2, period/2).
double phaseErrorUs(double referenceUs, double localUs, double periodUs);
struct ResyncPlan {
    double errorUs = 0; bool locked = false;
    double slewPpm = 0; double secondsToLock = 0; int framesToSlip = 0;
    std::string advice;
};
// Plan to pull local clock into lock: slew within maxSlewPpm, or slip
// whole frames when the error is too large to slew in reasonable time.
ResyncPlan planResync(double referenceUs, double localUs, double fps,
                      double maxSlewPpm = 100.0, double lockToleranceUs = 50.0);
// Delay (ms) to add to a faster input so it aligns with the slowest one.
std::map<std::string, double> alignmentDelaysMs(
    const std::map<std::string, double>& latencyMsById);

} // namespace lumen::media5
