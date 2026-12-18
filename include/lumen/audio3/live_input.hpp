#pragma once
// Live input abstraction (depth layer above audio2's backends): device
// descriptors + format negotiation, channel mapping, sample-accurate
// timestamping with clock-drift estimation, SPSC ring with drop accounting,
// input chain (gain / DC block / gate / soft limiter / metering), source
// health state machine with failover to a fallback source, deterministic
// synthetic sources for tests, and a live beat/energy session for the
// Director. Platform capture (WASAPI/CoreAudio/ALSA) stays behind this
// contract; the factory returns an honest Unsupported source for backends
// not implemented in this slice — no fake devices, no DMX output.
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include "lumen/audio3/beat_grid.hpp"

namespace lumen::audio3 {

// ---- Formats / devices -------------------------------------------------------
enum class SourceKind { Mock, Null, Memory, Alsa, Wasapi, CoreAudio, Unsupported };
const char* toString(SourceKind k);

struct AudioFormat {
    int sampleRate = 48000;
    int channels = 2;
    int blockFrames = 512;
    bool valid() const { return sampleRate > 0 && channels > 0 && blockFrames > 0; }
    double blockDurationSec() const {
        return sampleRate > 0 ? double(blockFrames) / sampleRate : 0.0;
    }
    double latencyMs() const { return blockDurationSec() * 1000.0; }
};
struct DeviceDescriptor {
    std::string id;
    std::string name;
    SourceKind kind = SourceKind::Mock;
    int maxChannels = 2;
    std::vector<int> sampleRates{44100, 48000};
    bool isDefault = false;
    bool isInput = true;
};
struct FormatRequest {
    int preferredSampleRate = 48000;
    int preferredChannels = 2;
    int preferredBlockFrames = 512;
    int maxBlockFrames = 4096;
};
struct NegotiatedFormat {
    AudioFormat format;
    bool exact = false;        // all preferences honoured
    bool needsResample = false;  // device rate != preferred rate
    std::string reason;
};
// Closest supported rate (ties prefer the higher), channels clamped to the
// device, block rounded to a power of two within [64, maxBlockFrames].
NegotiatedFormat negotiateFormat(const DeviceDescriptor& device, const FormatRequest& req);

// ---- Source contract ---------------------------------------------------------
struct SourceStats {
    bool running = false;
    bool lost = false;             // device disappeared / fatal error
    std::uint64_t framesCaptured = 0;
    std::uint64_t callbackCount = 0;
    std::uint64_t xruns = 0;
    std::uint64_t droppedFrames = 0;
    double peak = 0.0, rms = 0.0;  // most recent block
};
// interleaved samples, absolute first frame index, stream timestamp (sec).
using SourceCallback = std::function<void(std::span<const float> interleaved,
                                          std::uint64_t firstFrame, double timestampSec)>;
class ILiveSource {
public:
    virtual ~ILiveSource() = default;
    virtual SourceKind kind() const = 0;
    virtual std::vector<DeviceDescriptor> devices() = 0;
    virtual bool open(const std::string& deviceId, const AudioFormat& fmt) = 0;
    virtual bool start(SourceCallback cb) = 0;   // realtime delivery
    virtual void setCallback(SourceCallback) {}  // pump-only delivery, no thread
    virtual void stop() = 0;
    virtual void close() = 0;
    virtual SourceStats stats() const = 0;
    virtual AudioFormat format() const = 0;
    virtual std::string lastError() const = 0;
    // Synchronous deterministic delivery (mock/memory/null). Real hardware
    // backends return 0. Returns frames delivered.
    virtual std::size_t pump(std::size_t frames) { (void)frames; return 0; }
};
// Mock/Null/Memory are implemented; Alsa/Wasapi/CoreAudio return an
// Unsupported source explaining where the real backend lives (audio2 ALSA;
// WASAPI/CoreAudio design in audio2 README).
std::unique_ptr<ILiveSource> createLiveSource(SourceKind kind);

// ---- Synthetic sources ---------------------------------------------------------
enum class MockSignal { Silence, Sine, ClickTrack, ChordProgression, Noise, EnergyRamp };
struct MockSourceConfig {
    MockSignal signal = MockSignal::ClickTrack;
    double bpm = 120.0;
    int beatsPerBar = 4;          // ClickTrack accent pattern
    double frequencyHz = 440.0;   // Sine
    double amplitude = 0.6;
    std::uint32_t seed = 999;
    double dropEverySec = 0.0;    // >0: periodic xrun (frames skipped+counted)
    double failAfterSec = 0.0;    // >0: simulate device loss after this long
};
class MockSource final : public ILiveSource {
public:
    explicit MockSource(MockSourceConfig cfg = {}) : cfg_(cfg) {}
    void setConfig(MockSourceConfig c) { cfg_ = c; }
    SourceKind kind() const override { return SourceKind::Mock; }
    std::vector<DeviceDescriptor> devices() override;
    bool open(const std::string& deviceId, const AudioFormat& fmt) override;
    bool start(SourceCallback cb) override;
    void setCallback(SourceCallback cb) override { cb_ = std::move(cb); }
    void stop() override;
    void close() override;
    SourceStats stats() const override;
    AudioFormat format() const override { return fmt_; }
    std::string lastError() const override { return error_; }
    std::size_t pump(std::size_t frames) override;
    ~MockSource() override;
private:
    std::size_t generate(std::size_t frames, std::vector<float>& out);
    MockSourceConfig cfg_;
    AudioFormat fmt_{};
    SourceCallback cb_;
    std::string error_;
    bool open_ = false, lost_ = false;
    std::atomic<bool> running_{false};
    std::uint64_t pos_ = 0, callbacks_ = 0, xruns_ = 0, dropped_ = 0;
    double peak_ = 0, rms_ = 0, nextDropSec_ = 0;
    std::uint32_t rng_ = 999;
    std::thread thread_;
};

// In-memory loop/file source (decoded audio handed in by the caller).
class MemorySource final : public ILiveSource {
public:
    MemorySource(std::vector<float> interleaved, int channels, int sampleRate,
                 bool loop = true);
    SourceKind kind() const override { return SourceKind::Memory; }
    std::vector<DeviceDescriptor> devices() override;
    bool open(const std::string& deviceId, const AudioFormat& fmt) override;
    bool start(SourceCallback cb) override;
    void setCallback(SourceCallback cb) override { cb_ = std::move(cb); }
    void stop() override;
    void close() override;
    SourceStats stats() const override;
    AudioFormat format() const override { return fmt_; }
    std::string lastError() const override { return error_; }
    std::size_t pump(std::size_t frames) override;
    bool seekFrame(std::uint64_t frame);
    std::uint64_t positionFrame() const { return pos_; }
    ~MemorySource() override;
private:
    std::vector<float> data_;
    int dataChannels_, dataRate_;
    bool loop_;
    AudioFormat fmt_{};
    SourceCallback cb_;
    std::string error_;
    bool open_ = false;
    std::atomic<bool> running_{false};
    std::uint64_t pos_ = 0, delivered_ = 0, callbacks_ = 0;
    double peak_ = 0, rms_ = 0;
    std::thread thread_;
};

// ---- Channel mapping -----------------------------------------------------------
struct ChannelMap {
    int inChannels = 2, outChannels = 1;
    std::vector<std::vector<float>> gain;  // [out][in]
    static ChannelMap downmixMono(int inChannels);
    static ChannelMap select(int inChannels, int channel);
    static ChannelMap stereo(int inChannels);        // first two / duplicate mono
    static ChannelMap swapStereo();
    void apply(std::span<const float> interleavedIn, std::vector<float>& out) const;
};

// ---- Ring buffer (capture -> analysis) ------------------------------------------
class FrameRing {
public:
    explicit FrameRing(std::size_t capacityFramesPow2 = 1u << 17, int channels = 1);
    std::size_t push(std::span<const float> interleaved);  // frames accepted
    std::size_t pop(std::span<float> out);                 // frames read
    std::size_t availableFrames() const;
    std::uint64_t droppedFrames() const { return dropped_.load(); }
    void clear();
private:
    int channels_;
    std::vector<float> buf_;
    std::atomic<std::size_t> head_{0}, tail_{0};  // sample indices
    std::atomic<std::uint64_t> dropped_{0};
};

// ---- Clock synchronisation / drift ----------------------------------------------
class ClockSync {
public:
    // Observe that stream frame `frame` was captured at wall time `wallSec`.
    void addObservation(std::uint64_t frame, double wallSec, int sampleRate);
    bool locked() const { return n_ >= 2; }
    double driftPpm() const;                 // + = device clock fast
    double wallTimeForFrame(std::uint64_t frame) const;
    double frameTimeSec(std::uint64_t frame) const;  // stream time (frame/rate)
    void reset();
private:
    double n_ = 0, sx_ = 0, sy_ = 0, sxx_ = 0, sxy_ = 0;
    int rate_ = 48000;
    double lastWall_ = 0;
};

// ---- Input chain -----------------------------------------------------------------
struct InputChainConfig {
    ChannelMap map = ChannelMap::downmixMono(2);
    double gainDb = 0.0;
    bool dcBlock = true;
    double gateThresholdDb = -70.0;
    double limiterCeiling = 0.98;   // soft-knee tanh above 0.8*ceiling
};
class InputChain {
public:
    explicit InputChain(InputChainConfig cfg = {}) : cfg_(std::move(cfg)) { resetState(); }
    void setConfig(InputChainConfig cfg) { cfg_ = std::move(cfg); resetState(); }
    int outChannels() const { return cfg_.map.outChannels; }
    void process(std::span<const float> interleavedIn, std::vector<float>& out);
    double peakDbfs() const;
    double rmsDbfs() const;
    double peakHoldDbfs() const { return peakHoldDb_; }
    std::uint64_t clippedSamples() const { return clipped_; }
    bool gateOpen() const { return gateOpen_; }
    void resetMeters();
private:
    void resetState();
    InputChainConfig cfg_;
    std::vector<double> dcX_, dcY_;
    double peak_ = 0, rms_ = 0, peakHoldDb_ = -120;
    std::uint64_t clipped_ = 0;
    bool gateOpen_ = true;
    std::vector<float> scratch_;
};

// ---- Health / failover -------------------------------------------------------------
enum class SourceHealth { Stopped, Running, Degraded, Lost, FailedOver };
const char* toString(SourceHealth h);
// Owns a primary source and an optional fallback (silence/mock). If the
// primary reports loss (or pump stalls with an error), delivery switches to
// the fallback and the event is logged — the show never hard-stops.
class SourceManager {
public:
    bool attach(std::unique_ptr<ILiveSource> primary,
                std::unique_ptr<ILiveSource> fallback,
                const std::string& deviceId, const AudioFormat& fmt);
    bool start(SourceCallback cb);          // realtime
    void setCallback(SourceCallback cb);    // manual/pump delivery, no thread
    std::size_t pump(std::size_t frames);   // manual delivery incl. failover
    void stop();
    SourceHealth health() const { return health_; }
    int failoverCount() const { return failovers_; }
    const std::vector<std::string>& eventLog() const { return log_; }
    ILiveSource* active() { return active_; }
private:
    bool failover(const std::string& why);
    std::unique_ptr<ILiveSource> primary_, fallback_;
    ILiveSource* active_ = nullptr;
    AudioFormat fmt_{};
    SourceCallback cb_;
    SourceHealth health_ = SourceHealth::Stopped;
    int failovers_ = 0;
    std::vector<std::string> log_;
};

// ---- Live beat/energy session -------------------------------------------------------
struct LiveBeatSnapshot {
    bool running = false;
    SourceHealth health = SourceHealth::Stopped;
    double bpm = 0.0, bpmConfidence = 0.0;
    double beatPhase = 0.0;         // [0,1)
    double nextBeatInSec = -1.0;
    int beatInBar = -1;             // counted modulo beatsPerBar from lock
    std::uint64_t beatCount = 0;
    double energyNorm = 0.0;        // rolling level mapped [0,1]
    double rmsDbfs = -120.0, peakDbfs = -120.0;
    double elapsedSec = 0.0;
    int failovers = 0;
};
class LiveBeatSession {
public:
    explicit LiveBeatSession(int beatsPerBar = 4) : beatsPerBar_(beatsPerBar) {}
    bool attach(std::unique_ptr<ILiveSource> primary,
                std::unique_ptr<ILiveSource> fallback,
                const std::string& deviceId, const AudioFormat& fmt);
    bool start();
    std::size_t pump(std::size_t frames);
    void stop();
    LiveBeatSnapshot snapshot() const;
    std::vector<BeatEvent> pollBeatEvents();
    void tap(double timeSec);       // tap-tempo override + phase align
    void resetBarPhase();           // next beat = downbeat (manual correction)
    SourceManager& manager() { return manager_; }
private:
    void onBlock(std::span<const float> interleaved, std::uint64_t first, double ts);
    SourceManager manager_;
    InputChain chain_;
    std::unique_ptr<StreamingBeatTracker> tracker_;
    TapTempo tapTempo_;
    int beatsPerBar_ = 4;
    AudioFormat fmt_{};
    bool running_ = false;
    double energyEma_ = 0.0;
    int beatsSinceDownbeat_ = 0;
    bool barResetPending_ = true;
    std::vector<BeatEvent> pendingEvents_;
};

}  // namespace lumen::audio3
