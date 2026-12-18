#pragma once
// Canvas sources, test patterns and video-transport abstraction.
// Spout / NDI / Syphon are INTERFACES with a deterministic mock backend only:
// no SDK is linked, no network/shared-memory traffic happens, and every
// descriptor reports mock=true until a real backend is explicitly added.
#include "lumen/ledvideo/frame.hpp"
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lumen::ledvideo {

// ---------------- test patterns ----------------
enum class PatternKind {
    ColorBars, Bars75, Checker, GradientH, GradientV, GrayRamp, Grid,
    Crosshair, FocusChart, PanelId, PixelWalk, MovingBox, RgbSweep,
    Solid, Black, White, MagentaSlate, SafeArea
};
struct PatternOptions {
    int cellPx = 32;          // checker/grid cell
    int linePx = 2;
    Pixel colorA{255, 255, 255, 255};
    Pixel colorB{0, 0, 0, 255};
    int panelCols = 1, panelRows = 1; // PanelId blocks
    double speed = 1.0;               // animation speed multiplier
};
// Deterministic: same (kind,size,time,frame,options) -> same pixels.
Frame makePattern(PatternKind kind, int width, int height, double timeSec = 0,
                  std::uint64_t frameNumber = 0, const PatternOptions& options = {});
std::string toString(PatternKind k);
std::optional<PatternKind> patternFromString(const std::string& s);

// ---------------- canvas (layered composition) ----------------
struct CanvasLayer {
    std::string id, name;
    std::string sourceId;                 // resolved by caller-supplied frames
    std::optional<PatternKind> pattern;   // or a generated pattern
    RectF dstRect{0, 0, 1, 1};            // normalized destination
    RectF srcRect{0, 0, 1, 1};
    FitMode fit = FitMode::Stretch;
    BlendMode blend = BlendMode::Normal;
    double opacity = 1.0;
    bool enabled = true, locked = false;
    ColorAdjust adjust{};
};
class Canvas {
public:
    Canvas(std::string id, std::string name, int width, int height);
    [[nodiscard]] const std::string& id() const { return id_; }
    [[nodiscard]] int width() const { return width_; }
    [[nodiscard]] int height() const { return height_; }
    bool resize(int width, int height);
    [[nodiscard]] const std::vector<CanvasLayer>& layers() const { return layers_; }
    bool addLayer(CanvasLayer layer, std::string* error = nullptr); // on top
    bool removeLayer(const std::string& id);
    bool moveLayer(const std::string& id, int delta); // +1 toward viewer
    bool setLayerEnabled(const std::string& id, bool enabled);
    bool setLayerOpacity(const std::string& id, double opacity);
    // frames: sourceId -> latest frame. Missing sources are skipped and
    // reported in `missing` (never silently shows a stale layer).
    Frame render(const std::map<std::string, Frame>& frames, double timeSec,
                 std::vector<std::string>* missing = nullptr) const;
private:
    std::string id_, name_;
    int width_, height_;
    std::vector<CanvasLayer> layers_; // index 0 = bottom
};

// ---------------- transport abstraction ----------------
enum class TransportKind { Mock, Spout, Ndi, Syphon, File, TestPattern, Canvas };
enum class SourceState { Idle, Connecting, Connected, Degraded, Disconnected,
                         Reconnecting, Error, Stopped };
enum class DropPolicy { DropOldest, DropNewest, LatestOnly };

struct SourceDescriptor {
    std::string id, name;
    TransportKind kind = TransportKind::Mock;
    std::string uri;              // sender name / file path (mock: informational)
    int width = 1920, height = 1080;
    double fps = 60.0;
    bool hasAlpha = false;
    bool mock = true;             // true for every backend in this slice
};

struct SourceEvent {
    std::int64_t atUs = 0;
    std::string kind;   // connected/disconnected/reconnecting/resolution/drop/error
    std::string detail;
};

struct SourceStats {
    std::uint64_t framesReceived = 0, framesDelivered = 0;
    std::uint64_t droppedOverflow = 0, droppedLate = 0, duplicated = 0;
    int reconnects = 0, resolutionChanges = 0, disconnects = 0;
    double measuredFps = 0;
    std::int64_t lastFrameAgeUs = -1;
};

struct ReconnectPolicy {
    std::int64_t initialDelayUs = 250'000;
    std::int64_t maxDelayUs = 8'000'000;
    double multiplier = 2.0;
    int maxAttempts = 0; // 0 = retry forever
    [[nodiscard]] std::int64_t delayForAttempt(int attempt) const; // 1-based
    [[nodiscard]] bool shouldRetry(int attempt) const {
        return maxAttempts == 0 || attempt <= maxAttempts;
    }
};

// Bounded frame queue with explicit drop accounting.
class FrameQueue {
public:
    explicit FrameQueue(std::size_t capacity = 3,
                        DropPolicy policy = DropPolicy::DropOldest)
        : capacity_(capacity ? capacity : 1), policy_(policy) {}
    // Returns number of frames dropped by this push.
    std::size_t push(Frame frame);
    std::optional<Frame> popOldest();
    std::optional<Frame> popLatest(); // discards older queued frames (counted)
    [[nodiscard]] std::size_t size() const { return queue_.size(); }
    [[nodiscard]] std::size_t capacity() const { return capacity_; }
    [[nodiscard]] std::uint64_t dropped() const { return dropped_; }
    void clear() { queue_.clear(); }
private:
    std::size_t capacity_;
    DropPolicy policy_;
    std::deque<Frame> queue_;
    std::uint64_t dropped_ = 0;
};

class IFrameTransport {
public:
    virtual ~IFrameTransport() = default;
    [[nodiscard]] virtual const SourceDescriptor& descriptor() const = 0;
    [[nodiscard]] virtual SourceState state() const = 0;
    [[nodiscard]] virtual SourceStats stats(std::int64_t nowUs) const = 0;
    [[nodiscard]] virtual const std::vector<SourceEvent>& events() const = 0;
    virtual bool open(std::int64_t nowUs) = 0;
    virtual void close(std::int64_t nowUs) = 0;
    // Advance the transport clock; returns newest frame if one is due.
    virtual std::optional<Frame> poll(std::int64_t nowUs) = 0;
    virtual void simulateDisconnect(std::int64_t nowUs, std::string reason) = 0;
    virtual bool changeResolution(int width, int height, std::int64_t nowUs) = 0;
};

// Deterministic mock for Mock/Spout/Ndi/Syphon/File/TestPattern kinds.
// Generates pattern frames on an fps clock, can drop frames, disconnect and
// auto-reconnect with backoff, and change resolution mid-stream.
class MockTransport : public IFrameTransport {
public:
    explicit MockTransport(SourceDescriptor descriptor,
                           PatternKind pattern = PatternKind::ColorBars);
    [[nodiscard]] const SourceDescriptor& descriptor() const override { return desc_; }
    [[nodiscard]] SourceState state() const override { return state_; }
    [[nodiscard]] SourceStats stats(std::int64_t nowUs) const override;
    [[nodiscard]] const std::vector<SourceEvent>& events() const override { return events_; }
    bool open(std::int64_t nowUs) override;
    void close(std::int64_t nowUs) override;
    std::optional<Frame> poll(std::int64_t nowUs) override;
    void simulateDisconnect(std::int64_t nowUs, std::string reason) override;
    bool changeResolution(int width, int height, std::int64_t nowUs) override;

    void setPattern(PatternKind p) { pattern_ = p; }
    void setDropEveryN(int n) { dropEveryN_ = n; }        // 0 = never
    void setReconnectPolicy(ReconnectPolicy p) { policy_ = p; }
    void setAutoReconnect(bool on) { autoReconnect_ = on; }
    void setQueuePolicy(std::size_t capacity, DropPolicy p) { queue_ = FrameQueue(capacity, p); }
    // Fail the next N reconnect attempts (tests backoff/give-up paths).
    void failNextReconnects(int n) { failReconnects_ = n; }
    [[nodiscard]] int reconnectAttempt() const { return attempt_; }
    [[nodiscard]] std::int64_t nextReconnectUs() const { return nextReconnectUs_; }

private:
    void log(std::int64_t nowUs, std::string kind, std::string detail);
    SourceDescriptor desc_;
    PatternKind pattern_;
    SourceState state_ = SourceState::Idle;
    SourceStats stats_{};
    std::vector<SourceEvent> events_;
    FrameQueue queue_{3, DropPolicy::DropOldest};
    ReconnectPolicy policy_{};
    bool autoReconnect_ = true;
    int dropEveryN_ = 0, attempt_ = 0, failReconnects_ = 0;
    std::uint64_t sequence_ = 0;
    std::int64_t nextFrameUs_ = 0, lastFrameUs_ = -1, nextReconnectUs_ = -1;
    std::int64_t openedUs_ = 0;
    std::optional<std::pair<int, int>> pendingResolution_;
};

// ---------------- source registry ----------------
struct SourceHealth {
    int total = 0, connected = 0, degraded = 0, disconnected = 0, error = 0;
    std::vector<std::string> warnings;
};
class SourceRegistry {
public:
    bool add(std::unique_ptr<IFrameTransport> transport, std::string* error = nullptr);
    bool addMock(SourceDescriptor descriptor, PatternKind pattern = PatternKind::ColorBars,
                 std::string* error = nullptr);
    bool remove(const std::string& id);
    [[nodiscard]] IFrameTransport* find(const std::string& id);
    [[nodiscard]] const IFrameTransport* find(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> ids() const;
    [[nodiscard]] std::vector<std::string> search(const std::string& query) const; // id/name/kind, CI
    [[nodiscard]] std::vector<std::string> byKind(TransportKind kind) const;
    int openAll(std::int64_t nowUs);
    void closeAll(std::int64_t nowUs);
    // Poll every source; caches latest frame per id. Returns frames received.
    int pollAll(std::int64_t nowUs);
    [[nodiscard]] const Frame* latestFrame(const std::string& id) const;
    [[nodiscard]] std::int64_t frameAgeUs(const std::string& id, std::int64_t nowUs) const;
    [[nodiscard]] SourceHealth health(std::int64_t nowUs,
                                      std::int64_t staleThresholdUs = 500'000) const;
private:
    std::map<std::string, std::unique_ptr<IFrameTransport>> sources_;
    std::map<std::string, Frame> latest_;
};

std::string toString(TransportKind k);
std::string toString(SourceState s);
std::string toString(DropPolicy p);

} // namespace lumen::ledvideo
