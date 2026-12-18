#include "lumen/audio3/live_input.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

#include "internal.hpp"

namespace lumen::audio3 {
using namespace detail;

const char* toString(SourceKind k) {
    switch (k) {
        case SourceKind::Mock: return "mock";
        case SourceKind::Null: return "null";
        case SourceKind::Memory: return "memory";
        case SourceKind::Alsa: return "alsa";
        case SourceKind::Wasapi: return "wasapi";
        case SourceKind::CoreAudio: return "coreaudio";
        case SourceKind::Unsupported: return "unsupported";
    }
    return "unknown";
}
const char* toString(SourceHealth h) {
    switch (h) {
        case SourceHealth::Stopped: return "stopped";
        case SourceHealth::Running: return "running";
        case SourceHealth::Degraded: return "degraded";
        case SourceHealth::Lost: return "lost";
        case SourceHealth::FailedOver: return "failed-over";
    }
    return "unknown";
}

NegotiatedFormat negotiateFormat(const DeviceDescriptor& device, const FormatRequest& req) {
    NegotiatedFormat nf;
    int rate = req.preferredSampleRate;
    if (!device.sampleRates.empty()) {
        int best = device.sampleRates[0];
        double bestDist = 1e18;
        for (int r : device.sampleRates) {
            const double d = std::abs(std::log2(double(r) / req.preferredSampleRate));
            // Tie-break toward the higher rate (downsampling beats upsampling).
            if (d < bestDist - 1e-9 || (std::abs(d - bestDist) < 1e-9 && r > best)) {
                best = r; bestDist = d;
            }
        }
        rate = best;
    }
    const int channels = std::clamp(req.preferredChannels, 1, std::max(1, device.maxChannels));
    int block = 64;
    while (block < req.preferredBlockFrames && block < req.maxBlockFrames) block <<= 1;
    block = std::min(block, req.maxBlockFrames);
    nf.format = {rate, channels, block};
    nf.exact = rate == req.preferredSampleRate && channels == req.preferredChannels &&
               block == req.preferredBlockFrames;
    nf.needsResample = rate != req.preferredSampleRate;
    nf.reason = nf.exact ? "exact format available"
                         : "negotiated " + std::to_string(rate) + " Hz, " +
                               std::to_string(channels) + " ch, block " + std::to_string(block) +
                               (nf.needsResample ? " (resample required)" : "");
    return nf;
}

// ---- Unsupported / Null ------------------------------------------------------
namespace {
class UnsupportedSource final : public ILiveSource {
public:
    UnsupportedSource(SourceKind k, std::string reason) : kind_(k), error_(std::move(reason)) {}
    SourceKind kind() const override { return SourceKind::Unsupported; }
    std::vector<DeviceDescriptor> devices() override { return {}; }
    bool open(const std::string&, const AudioFormat&) override { return false; }
    bool start(SourceCallback) override { return false; }
    void stop() override {}
    void close() override {}
    SourceStats stats() const override { return {}; }
    AudioFormat format() const override { return {}; }
    std::string lastError() const override { return error_; }
private:
    SourceKind kind_;
    std::string error_;
};
class NullSource final : public ILiveSource {
public:
    SourceKind kind() const override { return SourceKind::Null; }
    std::vector<DeviceDescriptor> devices() override {
        return {{"null-0", "Silence (null source)", SourceKind::Null, 2,
                 {44100, 48000, 96000}, true, true}};
    }
    bool open(const std::string&, const AudioFormat& fmt) override {
        fmt_ = fmt; open_ = fmt.valid(); pos_ = 0;
        error_ = open_ ? "" : "invalid format";
        return open_;
    }
    void setCallback(SourceCallback cb) override { cb_ = std::move(cb); }
    bool start(SourceCallback cb) override {
        if (!open_) { error_ = "not open"; return false; }
        cb_ = std::move(cb);
        running_ = true;
        thread_ = std::thread([this] {
            std::vector<float> buf(std::size_t(fmt_.blockFrames * fmt_.channels), 0.0f);
            while (running_) {
                if (cb_) cb_(buf, pos_, double(pos_) / fmt_.sampleRate);
                pos_ += std::uint64_t(fmt_.blockFrames);
                ++callbacks_;
                std::this_thread::sleep_for(std::chrono::duration<double>(fmt_.blockDurationSec()));
            }
        });
        return true;
    }
    void stop() override {
        running_ = false;
        if (thread_.joinable()) thread_.join();
    }
    void close() override { stop(); open_ = false; }
    SourceStats stats() const override {
        SourceStats s;
        s.running = running_;
        s.framesCaptured = pos_;
        s.callbackCount = callbacks_;
        return s;
    }
    AudioFormat format() const override { return fmt_; }
    std::string lastError() const override { return error_; }
    std::size_t pump(std::size_t frames) override {
        if (!open_ || !cb_) { error_ = "not open or no callback"; return 0; }
        std::vector<float> buf(frames * std::size_t(fmt_.channels), 0.0f);
        cb_(buf, pos_, double(pos_) / fmt_.sampleRate);
        pos_ += frames;
        ++callbacks_;
        return frames;
    }
    ~NullSource() override { stop(); }
private:
    AudioFormat fmt_{};
    SourceCallback cb_;
    std::string error_;
    bool open_ = false;
    std::atomic<bool> running_{false};
    std::uint64_t pos_ = 0, callbacks_ = 0;
    std::thread thread_;
};
}  // namespace

std::unique_ptr<ILiveSource> createLiveSource(SourceKind kind) {
    switch (kind) {
        case SourceKind::Mock: return std::make_unique<MockSource>();
        case SourceKind::Null: return std::make_unique<NullSource>();
        case SourceKind::Memory:
            return std::make_unique<MemorySource>(std::vector<float>{}, 1, 48000);
        case SourceKind::Alsa:
            return std::make_unique<UnsupportedSource>(
                kind, "ALSA capture lives in lumen::audio2 (dlopen backend); "
                      "adapt it behind ILiveSource at integration time");
        case SourceKind::Wasapi:
            return std::make_unique<UnsupportedSource>(
                kind, "WASAPI backend not implemented yet (design in audio2 README); "
                      "needs Windows SDK + _WIN32 guard");
        case SourceKind::CoreAudio:
            return std::make_unique<UnsupportedSource>(
                kind, "CoreAudio backend not implemented yet (design in audio2 README); "
                      "needs AudioToolbox + __APPLE__ guard");
        case SourceKind::Unsupported:
            return std::make_unique<UnsupportedSource>(kind, "unsupported source kind");
    }
    return std::make_unique<UnsupportedSource>(kind, "unknown source kind");
}

// ---- Mock source -----------------------------------------------------------------
std::vector<DeviceDescriptor> MockSource::devices() {
    return {{"mock-0", "Mock input (synthetic)", SourceKind::Mock, 8,
             {22050, 44100, 48000, 96000}, true, true},
            {"mock-1", "Mock input 2 (synthetic)", SourceKind::Mock, 2,
             {44100, 48000}, false, true}};
}
bool MockSource::open(const std::string& deviceId, const AudioFormat& fmt) {
    if (!fmt.valid()) { error_ = "invalid format"; return false; }
    bool known = deviceId.empty();
    for (auto& d : devices()) if (d.id == deviceId) known = true;
    if (!known) { error_ = "unknown mock device: " + deviceId; return false; }
    fmt_ = fmt;
    open_ = true;
    lost_ = false;
    pos_ = callbacks_ = xruns_ = dropped_ = 0;
    rng_ = cfg_.seed;
    nextDropSec_ = cfg_.dropEverySec;
    error_.clear();
    return true;
}
std::size_t MockSource::generate(std::size_t frames, std::vector<float>& out) {
    out.assign(frames * std::size_t(fmt_.channels), 0.0f);
    const double sr = fmt_.sampleRate;
    const double beatSec = cfg_.bpm > 0 ? 60.0 / cfg_.bpm : 0.5;
    for (std::size_t i = 0; i < frames; ++i) {
        const std::uint64_t idx = pos_ + i;
        const double t = double(idx) / sr;
        double v = 0;
        switch (cfg_.signal) {
            case MockSignal::Silence: v = 0; break;
            case MockSignal::Sine:
                v = cfg_.amplitude * std::sin(2 * kPi * cfg_.frequencyHz * t);
                break;
            case MockSignal::Noise: {
                rng_ = rng_ * 1664525u + 1013904223u;
                v = cfg_.amplitude * (double(rng_ >> 8) / 8388608.0 - 1.0);
                break;
            }
            case MockSignal::ClickTrack: {
                const double beatPos = t / beatSec;
                const double inBeat = beatPos - std::floor(beatPos);
                const int beatIdx = int(std::floor(beatPos));
                const bool down = cfg_.beatsPerBar > 0 && beatIdx % cfg_.beatsPerBar == 0;
                const double dtBeat = inBeat * beatSec;
                if (dtBeat < 0.12)  // kick: pitch-dropping low sine burst
                    v += (down ? 1.0 : 0.65) * cfg_.amplitude *
                         std::sin(2 * kPi * (down ? 55.0 : 70.0) * dtBeat) *
                         std::exp(-dtBeat * 28.0);
                const double dtHalf = std::abs(inBeat - 0.5) * beatSec;
                if (dtHalf < 0.03) {  // hat on the offbeat
                    rng_ = rng_ * 1664525u + 1013904223u;
                    v += 0.25 * cfg_.amplitude * (double(rng_ >> 8) / 8388608.0 - 1.0) *
                         std::exp(-dtHalf * 160.0);
                }
                break;
            }
            case MockSignal::ChordProgression: {
                static const double roots[4] = {110.0, 87.31, 130.81, 98.0};  // A F C G
                const int bar = int(t / (beatSec * 4)) % 4;
                const double f = roots[bar];
                const double env = 0.7 + 0.3 * std::sin(2 * kPi * t / (beatSec * 4));
                v = cfg_.amplitude * env * 0.4 *
                    (std::sin(2 * kPi * f * t) + std::sin(2 * kPi * f * 1.5 * t) +
                     std::sin(2 * kPi * f * 2.0 * t));
                break;
            }
            case MockSignal::EnergyRamp: {
                const double u = std::fmod(t, 16.0) / 16.0;
                v = cfg_.amplitude * u * std::sin(2 * kPi * 220.0 * t);
                break;
            }
        }
        for (int ch = 0; ch < fmt_.channels; ++ch)
            out[i * std::size_t(fmt_.channels) + std::size_t(ch)] = float(v);
    }
    return frames;
}
std::size_t MockSource::pump(std::size_t frames) {
    if (!open_ || !cb_) { error_ = "not open or no callback"; return 0; }
    if (lost_) { error_ = "device lost (simulated)"; return 0; }
    const double nowSec = double(pos_) / fmt_.sampleRate;
    if (cfg_.failAfterSec > 0 && nowSec >= cfg_.failAfterSec) {
        lost_ = true;
        error_ = "device lost (simulated)";
        return 0;
    }
    if (cfg_.dropEverySec > 0 && nowSec >= nextDropSec_) {
        // Xrun: skip one block, count it, deliver silence for it.
        nextDropSec_ += cfg_.dropEverySec;
        ++xruns_;
        dropped_ += std::uint64_t(fmt_.blockFrames);
        std::vector<float> silence(std::size_t(fmt_.blockFrames * fmt_.channels), 0.0f);
        cb_(silence, pos_, nowSec);
        pos_ += std::uint64_t(fmt_.blockFrames);
        ++callbacks_;
        peak_ = rms_ = 0;
        return std::size_t(fmt_.blockFrames);
    }
    std::vector<float> buf;
    generate(frames, buf);
    double pk = 0, sq = 0;
    for (float s : buf) { pk = std::max(pk, double(std::abs(s))); sq += double(s) * s; }
    peak_ = pk;
    rms_ = buf.empty() ? 0 : std::sqrt(sq / double(buf.size()));
    cb_(buf, pos_, nowSec);
    pos_ += frames;
    ++callbacks_;
    return frames;
}
bool MockSource::start(SourceCallback cb) {
    if (!open_) { error_ = "not open"; return false; }
    cb_ = std::move(cb);
    running_ = true;
    thread_ = std::thread([this] {
        while (running_) {
            if (pump(std::size_t(fmt_.blockFrames)) == 0) break;
            std::this_thread::sleep_for(std::chrono::duration<double>(fmt_.blockDurationSec()));
        }
        running_ = false;
    });
    return true;
}
void MockSource::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}
void MockSource::close() { stop(); open_ = false; }
SourceStats MockSource::stats() const {
    SourceStats s;
    s.running = running_;
    s.lost = lost_;
    s.framesCaptured = pos_;
    s.callbackCount = callbacks_;
    s.xruns = xruns_;
    s.droppedFrames = dropped_;
    s.peak = peak_;
    s.rms = rms_;
    return s;
}
MockSource::~MockSource() { stop(); }

// ---- Memory source ------------------------------------------------------------------
MemorySource::MemorySource(std::vector<float> interleaved, int channels, int sampleRate, bool loop)
    : data_(std::move(interleaved)), dataChannels_(std::max(1, channels)),
      dataRate_(sampleRate), loop_(loop) {}
std::vector<DeviceDescriptor> MemorySource::devices() {
    return {{"memory-0", "In-memory buffer", SourceKind::Memory, dataChannels_,
             {dataRate_}, true, true}};
}
bool MemorySource::open(const std::string&, const AudioFormat& fmt) {
    if (!fmt.valid()) { error_ = "invalid format"; return false; }
    if (fmt.sampleRate != dataRate_) {
        error_ = "memory source rate " + std::to_string(dataRate_) +
                 " != requested " + std::to_string(fmt.sampleRate) + " (resample upstream)";
        return false;
    }
    fmt_ = fmt;
    open_ = true;
    pos_ = delivered_ = callbacks_ = 0;
    error_.clear();
    return true;
}
bool MemorySource::seekFrame(std::uint64_t frame) {
    const std::uint64_t total = dataChannels_ > 0 ? data_.size() / std::size_t(dataChannels_) : 0;
    if (frame >= total && total > 0) return false;
    pos_ = frame;
    return true;
}
std::size_t MemorySource::pump(std::size_t frames) {
    if (!open_ || !cb_) { error_ = "not open or no callback"; return 0; }
    const std::uint64_t total = data_.size() / std::size_t(dataChannels_);
    if (total == 0) { error_ = "empty buffer"; return 0; }
    std::vector<float> out(frames * std::size_t(fmt_.channels), 0.0f);
    std::size_t produced = 0;
    for (std::size_t i = 0; i < frames; ++i) {
        if (pos_ >= total) {
            if (!loop_) break;
            pos_ = 0;
        }
        for (int ch = 0; ch < fmt_.channels; ++ch) {
            const int srcCh = std::min(ch, dataChannels_ - 1);
            out[i * std::size_t(fmt_.channels) + std::size_t(ch)] =
                data_[std::size_t(pos_) * std::size_t(dataChannels_) + std::size_t(srcCh)];
        }
        ++pos_;
        ++produced;
    }
    if (produced == 0) { error_ = "end of buffer"; return 0; }
    out.resize(produced * std::size_t(fmt_.channels));
    double pk = 0, sq = 0;
    for (float s : out) { pk = std::max(pk, double(std::abs(s))); sq += double(s) * s; }
    peak_ = pk;
    rms_ = std::sqrt(sq / double(out.size()));
    cb_(out, delivered_, double(delivered_) / fmt_.sampleRate);
    delivered_ += produced;
    ++callbacks_;
    return produced;
}
bool MemorySource::start(SourceCallback cb) {
    if (!open_) { error_ = "not open"; return false; }
    cb_ = std::move(cb);
    running_ = true;
    thread_ = std::thread([this] {
        while (running_) {
            if (pump(std::size_t(fmt_.blockFrames)) == 0) break;
            std::this_thread::sleep_for(std::chrono::duration<double>(fmt_.blockDurationSec()));
        }
        running_ = false;
    });
    return true;
}
void MemorySource::stop() {
    running_ = false;
    if (thread_.joinable()) thread_.join();
}
void MemorySource::close() { stop(); open_ = false; }
SourceStats MemorySource::stats() const {
    SourceStats s;
    s.running = running_;
    s.framesCaptured = delivered_;
    s.callbackCount = callbacks_;
    s.peak = peak_;
    s.rms = rms_;
    return s;
}
MemorySource::~MemorySource() { stop(); }

// ---- Channel map ----------------------------------------------------------------------
ChannelMap ChannelMap::downmixMono(int inChannels) {
    ChannelMap m;
    m.inChannels = inChannels;
    m.outChannels = 1;
    m.gain = {std::vector<float>(std::size_t(inChannels), 1.0f / float(inChannels))};
    return m;
}
ChannelMap ChannelMap::select(int inChannels, int channel) {
    ChannelMap m;
    m.inChannels = inChannels;
    m.outChannels = 1;
    m.gain = {std::vector<float>(std::size_t(inChannels), 0.0f)};
    if (channel >= 0 && channel < inChannels) m.gain[0][std::size_t(channel)] = 1.0f;
    return m;
}
ChannelMap ChannelMap::stereo(int inChannels) {
    ChannelMap m;
    m.inChannels = inChannels;
    m.outChannels = 2;
    m.gain.assign(2, std::vector<float>(std::size_t(inChannels), 0.0f));
    m.gain[0][0] = 1.0f;
    m.gain[1][std::size_t(std::min(1, inChannels - 1))] = 1.0f;
    return m;
}
ChannelMap ChannelMap::swapStereo() {
    ChannelMap m;
    m.inChannels = 2;
    m.outChannels = 2;
    m.gain = {{0.0f, 1.0f}, {1.0f, 0.0f}};
    return m;
}
void ChannelMap::apply(std::span<const float> in, std::vector<float>& out) const {
    const std::size_t frames = inChannels > 0 ? in.size() / std::size_t(inChannels) : 0;
    out.assign(frames * std::size_t(outChannels), 0.0f);
    for (std::size_t i = 0; i < frames; ++i)
        for (int o = 0; o < outChannels; ++o) {
            double s = 0;
            for (int c = 0; c < inChannels; ++c)
                s += double(gain[std::size_t(o)][std::size_t(c)]) *
                     in[i * std::size_t(inChannels) + std::size_t(c)];
            out[i * std::size_t(outChannels) + std::size_t(o)] = float(s);
        }
}

// ---- Ring --------------------------------------------------------------------------------
FrameRing::FrameRing(std::size_t capacityFramesPow2, int channels)
    : channels_(std::max(1, channels)) {
    std::size_t cap = 1024;
    while (cap < capacityFramesPow2) cap <<= 1;
    buf_.assign(cap * std::size_t(channels_), 0.0f);
}
std::size_t FrameRing::push(std::span<const float> in) {
    const std::size_t frames = in.size() / std::size_t(channels_);
    const std::size_t capSamples = buf_.size();
    std::size_t head = head_.load(std::memory_order_relaxed);
    const std::size_t tail = tail_.load(std::memory_order_acquire);
    const std::size_t used = head - tail;
    const std::size_t freeFrames = (capSamples - used) / std::size_t(channels_);
    const std::size_t accept = std::min(frames, freeFrames);
    for (std::size_t i = 0; i < accept * std::size_t(channels_); ++i)
        buf_[(head + i) % capSamples] = in[i];
    head_.store(head + accept * std::size_t(channels_), std::memory_order_release);
    if (accept < frames) dropped_.fetch_add(frames - accept);
    return accept;
}
std::size_t FrameRing::pop(std::span<float> out) {
    const std::size_t frames = out.size() / std::size_t(channels_);
    const std::size_t capSamples = buf_.size();
    std::size_t tail = tail_.load(std::memory_order_relaxed);
    const std::size_t head = head_.load(std::memory_order_acquire);
    const std::size_t avail = (head - tail) / std::size_t(channels_);
    const std::size_t take = std::min(frames, avail);
    for (std::size_t i = 0; i < take * std::size_t(channels_); ++i)
        out[i] = buf_[(tail + i) % capSamples];
    tail_.store(tail + take * std::size_t(channels_), std::memory_order_release);
    return take;
}
std::size_t FrameRing::availableFrames() const {
    return (head_.load() - tail_.load()) / std::size_t(channels_);
}
void FrameRing::clear() {
    tail_.store(head_.load());
    dropped_.store(0);
}

// ---- Clock sync ----------------------------------------------------------------------------
void ClockSync::addObservation(std::uint64_t frame, double wallSec, int sampleRate) {
    rate_ = sampleRate;
    const double x = double(frame) / sampleRate;  // stream seconds
    n_ += 1; sx_ += x; sy_ += wallSec; sxx_ += x * x; sxy_ += x * wallSec;
    lastWall_ = wallSec;
}
double ClockSync::driftPpm() const {
    if (n_ < 2) return 0.0;
    const double denom = n_ * sxx_ - sx_ * sx_;
    if (std::abs(denom) < 1e-12) return 0.0;
    const double slope = (n_ * sxy_ - sx_ * sy_) / denom;  // wall sec per stream sec
    return (slope - 1.0) * 1e6;
}
double ClockSync::wallTimeForFrame(std::uint64_t frame) const {
    if (n_ < 1) return 0.0;
    const double x = double(frame) / rate_;
    if (n_ < 2) return lastWall_ + (x - sx_);
    const double denom = n_ * sxx_ - sx_ * sx_;
    const double slope = std::abs(denom) > 1e-12 ? (n_ * sxy_ - sx_ * sy_) / denom : 1.0;
    const double intercept = (sy_ - slope * sx_) / n_;
    return intercept + slope * x;
}
double ClockSync::frameTimeSec(std::uint64_t frame) const {
    return rate_ > 0 ? double(frame) / rate_ : 0.0;
}
void ClockSync::reset() { n_ = sx_ = sy_ = sxx_ = sxy_ = 0; lastWall_ = 0; }

// ---- Input chain -----------------------------------------------------------------------------
void InputChain::resetState() {
    dcX_.assign(std::size_t(cfg_.map.outChannels), 0.0);
    dcY_.assign(std::size_t(cfg_.map.outChannels), 0.0);
    resetMeters();
}
void InputChain::resetMeters() {
    peak_ = rms_ = 0;
    peakHoldDb_ = -120;
    clipped_ = 0;
    gateOpen_ = true;
}
void InputChain::process(std::span<const float> in, std::vector<float>& out) {
    cfg_.map.apply(in, scratch_);
    const double gain = std::pow(10.0, cfg_.gainDb / 20.0);
    const double gateLin = std::pow(10.0, cfg_.gateThresholdDb / 20.0);
    const int ch = cfg_.map.outChannels;
    const std::size_t frames = ch > 0 ? scratch_.size() / std::size_t(ch) : 0;
    // Gate decision on block RMS (pre-gate, post-gain).
    double sq = 0;
    for (float s : scratch_) sq += double(s) * gain * double(s) * gain;
    const double blockRms = scratch_.empty() ? 0 : std::sqrt(sq / double(scratch_.size()));
    gateOpen_ = blockRms >= gateLin;
    out.assign(scratch_.size(), 0.0f);
    double pk = 0, outSq = 0;
    for (std::size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < ch; ++c) {
            const std::size_t idx = i * std::size_t(ch) + std::size_t(c);
            double v = scratch_[idx] * gain;
            if (std::abs(v) > 1.0) ++clipped_;
            if (cfg_.dcBlock) {
                const double y = v - dcX_[std::size_t(c)] + 0.995 * dcY_[std::size_t(c)];
                dcX_[std::size_t(c)] = v;
                dcY_[std::size_t(c)] = y;
                v = y;
            }
            if (!gateOpen_) v = 0.0;
            const double ceil = cfg_.limiterCeiling;
            if (std::abs(v) > 0.8 * ceil)  // soft knee
                v = std::copysign(ceil * std::tanh(std::abs(v) / ceil), v);
            out[idx] = float(v);
            pk = std::max(pk, std::abs(v));
            outSq += v * v;
        }
    }
    peak_ = pk;
    rms_ = out.empty() ? 0 : std::sqrt(outSq / double(out.size()));
    if (pk > 0) peakHoldDb_ = std::max(peakHoldDb_, 20.0 * std::log10(pk));
}
double InputChain::peakDbfs() const { return peak_ > 1e-9 ? 20.0 * std::log10(peak_) : -120.0; }
double InputChain::rmsDbfs() const { return rms_ > 1e-9 ? 20.0 * std::log10(rms_) : -120.0; }

// ---- Source manager ----------------------------------------------------------------------------
bool SourceManager::attach(std::unique_ptr<ILiveSource> primary,
                           std::unique_ptr<ILiveSource> fallback,
                           const std::string& deviceId, const AudioFormat& fmt) {
    primary_ = std::move(primary);
    fallback_ = std::move(fallback);
    fmt_ = fmt;
    health_ = SourceHealth::Stopped;
    failovers_ = 0;
    log_.clear();
    if (!primary_) { log_.push_back("attach failed: no primary source"); return false; }
    if (!primary_->open(deviceId, fmt)) {
        log_.push_back("primary open failed: " + primary_->lastError());
        if (fallback_ && fallback_->open("", fmt)) {
            active_ = fallback_.get();
            health_ = SourceHealth::FailedOver;
            ++failovers_;
            log_.push_back("failed over to fallback at attach");
            return true;
        }
        health_ = SourceHealth::Lost;
        return false;
    }
    active_ = primary_.get();
    log_.push_back("primary attached: " + std::string(toString(primary_->kind())));
    return true;
}
bool SourceManager::start(SourceCallback cb) {
    cb_ = std::move(cb);
    if (!active_) return false;
    if (!active_->start(cb_)) {
        log_.push_back("start failed: " + active_->lastError());
        return failover("start failure") && active_->start(cb_);
    }
    health_ = active_ == primary_.get() ? SourceHealth::Running : SourceHealth::FailedOver;
    return true;
}
bool SourceManager::failover(const std::string& why) {
    if (!fallback_ || active_ == fallback_.get()) {
        health_ = SourceHealth::Lost;
        log_.push_back("no fallback available after: " + why);
        return false;
    }
    if (!fallback_->open("", fmt_)) {
        health_ = SourceHealth::Lost;
        log_.push_back("fallback open failed: " + fallback_->lastError());
        return false;
    }
    active_ = fallback_.get();
    health_ = SourceHealth::FailedOver;
    ++failovers_;
    log_.push_back("failed over to fallback: " + why);
    return true;
}
void SourceManager::setCallback(SourceCallback cb) {
    cb_ = std::move(cb);
    if (active_) active_->setCallback(cb_);
    if (health_ == SourceHealth::Stopped && active_)
        health_ = active_ == primary_.get() ? SourceHealth::Running : SourceHealth::FailedOver;
}
std::size_t SourceManager::pump(std::size_t frames) {
    if (!active_ || !cb_) return 0;
    active_->setCallback(cb_);
    std::size_t got = active_->pump(frames);
    if (got == 0 && (active_->stats().lost || !active_->lastError().empty())) {
        if (failover(active_->lastError())) {
            active_->setCallback(cb_);
            got = active_->pump(frames);
        }
    } else if (active_->stats().xruns > 0 && health_ == SourceHealth::Running) {
        health_ = SourceHealth::Degraded;
    }
    return got;
}
void SourceManager::stop() {
    if (primary_) primary_->stop();
    if (fallback_) fallback_->stop();
    health_ = SourceHealth::Stopped;
}

// ---- Live beat session ----------------------------------------------------------------------------
bool LiveBeatSession::attach(std::unique_ptr<ILiveSource> primary,
                             std::unique_ptr<ILiveSource> fallback,
                             const std::string& deviceId, const AudioFormat& fmt) {
    fmt_ = fmt;
    InputChainConfig cc;
    cc.map = ChannelMap::downmixMono(fmt.channels);
    chain_.setConfig(cc);
    StreamingOptions so;
    so.sampleRate = fmt.sampleRate;
    tracker_ = std::make_unique<StreamingBeatTracker>(so);
    beatsSinceDownbeat_ = 0;
    barResetPending_ = true;
    energyEma_ = 0;
    pendingEvents_.clear();
    return manager_.attach(std::move(primary), std::move(fallback), deviceId, fmt);
}
bool LiveBeatSession::start() {
    running_ = manager_.start([this](std::span<const float> s, std::uint64_t f, double ts) {
        onBlock(s, f, ts);
    });
    return running_;
}
std::size_t LiveBeatSession::pump(std::size_t frames) {
    if (!running_) {
        manager_.setCallback([this](std::span<const float> s, std::uint64_t f, double ts) {
            onBlock(s, f, ts);
        });
        running_ = true;
    }
    return manager_.pump(frames);
}
void LiveBeatSession::stop() {
    manager_.stop();
    running_ = false;
}
void LiveBeatSession::onBlock(std::span<const float> interleaved, std::uint64_t, double) {
    std::vector<float> mono;
    chain_.process(interleaved, mono);
    if (tracker_) tracker_->pushSamples(mono);
    double sq = 0;
    for (float s : mono) sq += double(s) * s;
    const double rms = mono.empty() ? 0 : std::sqrt(sq / double(mono.size()));
    const double db = rms > 1e-9 ? 20.0 * std::log10(rms) : -80.0;
    const double norm = clamp01((db + 50.0) / 44.0);  // -50 dBFS -> 0, -6 -> 1
    energyEma_ = energyEma_ * 0.85 + norm * 0.15;
    if (tracker_) {
        for (auto& ev : tracker_->pollBeatEvents()) {
            if (barResetPending_) { beatsSinceDownbeat_ = 0; barResetPending_ = false; }
            else beatsSinceDownbeat_ = (beatsSinceDownbeat_ + 1) % std::max(1, beatsPerBar_);
            pendingEvents_.push_back(ev);
        }
    }
}
LiveBeatSnapshot LiveBeatSession::snapshot() const {
    LiveBeatSnapshot s;
    s.running = running_;
    s.health = manager_.health();
    s.failovers = manager_.failoverCount();
    s.energyNorm = energyEma_;
    s.rmsDbfs = chain_.rmsDbfs();
    s.peakDbfs = chain_.peakDbfs();
    if (tracker_) {
        s.bpm = tracker_->bpm();
        s.bpmConfidence = tracker_->confidence();
        s.elapsedSec = tracker_->elapsedSec();
        s.beatPhase = tracker_->phaseAt(s.elapsedSec);
        s.nextBeatInSec = tracker_->nextBeatInSec(s.elapsedSec);
        s.beatCount = tracker_->beatCount();
        s.beatInBar = s.beatCount > 0 ? beatsSinceDownbeat_ : -1;
    }
    return s;
}
std::vector<BeatEvent> LiveBeatSession::pollBeatEvents() {
    auto out = std::move(pendingEvents_);
    pendingEvents_.clear();
    return out;
}
void LiveBeatSession::tap(double timeSec) {
    const double bpm = tapTempo_.tap(timeSec);
    if (bpm > 0 && tracker_) tracker_->setKnownBpm(bpm);
    barResetPending_ = true;
}
void LiveBeatSession::resetBarPhase() { barResetPending_ = true; }

}  // namespace lumen::audio3
