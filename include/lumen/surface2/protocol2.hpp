#pragma once
// LUMEN surface2 -- LMSP protocol depth (extensions over lumen::surface::protocol).
//
// Proposed v1.3 extension layer, model/codec only: capability TLVs, batched
// event/feedback payloads, 12-bit delta fader streams, a reliable-delivery
// window (ack bitmap, retransmit backoff, dedupe/reorder), flow-control
// credits, clock-sync estimation, generic MTU fragmentation and link-health
// diagnostics. No sockets/HID/hardware; bytes move through caller buffers.
// Unknown extension features are negotiated away, never guessed (fail closed).
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "lumen/surface/protocol.hpp"
#include "lumen/surface/surface.hpp"

namespace lumen::surface2 {

using surface::Bytes;

// ---------------------------------------------------------------------------
// Capability extension TLVs (appended after a v1.2 Hello in a future minor)
// ---------------------------------------------------------------------------
enum class ExtensionFeature : std::uint8_t {
    BatchFeedback = 1,
    BatchEvents = 2,
    DeltaFaders = 3,
    ReliableWindow = 4,
    FlowControl = 5,
    ClockSync = 6,
    DisplayBitmap = 7,   // future: graphic strips (negotiated, not implemented)
    FirmwareUpdate = 8,  // future + safety-gated; never enabled by default
};
[[nodiscard]] const char* extensionFeatureName(ExtensionFeature f);

struct ExtensionCaps {
    std::uint32_t features = 0;        // bit (feature-1)
    std::uint16_t maxBatch = 32;
    std::uint8_t windowSize = 16;      // reliable window, frames
    std::uint16_t mtu = 1472;
    bool operator==(const ExtensionCaps&) const = default;
    [[nodiscard]] bool has(ExtensionFeature f) const {
        return (features & (1u << (static_cast<unsigned>(f) - 1u))) != 0;
    }
    void enable(ExtensionFeature f) {
        features |= (1u << (static_cast<unsigned>(f) - 1u));
    }
};
[[nodiscard]] ExtensionCaps defaultExtensionCaps();
// Intersection of both peers; required features missing on either side fail.
[[nodiscard]] std::optional<ExtensionCaps> negotiateExtensions(
    const ExtensionCaps& a, const ExtensionCaps& b, std::uint32_t requiredFeatures = 0,
    std::string* error = nullptr);
// TLV: [type u8][len u16 LE][value]; unknown types are skipped on decode
// (forward compatible), truncated TLVs fail closed.
[[nodiscard]] Bytes encodeExtensionCaps(const ExtensionCaps& caps);
[[nodiscard]] std::optional<ExtensionCaps> decodeExtensionCaps(
    std::span<const std::uint8_t> p, std::string* error = nullptr);

// ---------------------------------------------------------------------------
// Batched payloads: [count u16][len u16 + payload] * count, strict bounds.
// One HID burst / datagram carries a whole bank-change feedback snapshot.
// ---------------------------------------------------------------------------
inline constexpr std::size_t kMaxBatchItems = 128;
[[nodiscard]] std::optional<Bytes> encodeBatchFeedback(
    const std::vector<surface::FeedbackCommand>& cmds);
[[nodiscard]] std::optional<std::vector<surface::FeedbackCommand>> decodeBatchFeedback(
    std::span<const std::uint8_t> p, std::string* error = nullptr);
[[nodiscard]] std::optional<Bytes> encodeBatchEvents(
    const std::vector<surface::ControlEvent>& events);
[[nodiscard]] std::optional<std::vector<surface::ControlEvent>> decodeBatchEvents(
    std::span<const std::uint8_t> p, std::string* error = nullptr);

// ---------------------------------------------------------------------------
// Delta fader stream: 12-bit absolute seed + zigzag-varint deltas.
// A slow fader move costs 1 byte/sample instead of a full event frame.
// ---------------------------------------------------------------------------
[[nodiscard]] std::uint16_t quantize12(double value01);
[[nodiscard]] double dequantize12(std::uint16_t q);
[[nodiscard]] Bytes encodeDeltaStream(const std::vector<double>& values01);
[[nodiscard]] std::optional<std::vector<double>> decodeDeltaStream(
    std::span<const std::uint8_t> p, std::string* error = nullptr);

// ---------------------------------------------------------------------------
// Reliable window (UDP-class transports): sender retransmits unacked frames
// with exponential backoff; receiver dedupes and delivers in order.
// Sequence arithmetic is wrap-aware (u16). Caller supplies the clock.
// ---------------------------------------------------------------------------
class ReliableSender {
public:
    explicit ReliableSender(std::uint8_t windowSize = 16, int baseRtoMs = 60,
                            int maxRetries = 6)
        : window_(windowSize ? windowSize : 1), baseRtoMs_(baseRtoMs),
          maxRetries_(maxRetries) {}
    // Queue a payload; returns its sequence, or nullopt if the window is full.
    std::optional<std::uint16_t> queue(Bytes payload, std::uint64_t nowMs);
    // Payloads due for (re)transmission now; marks them sent.
    std::vector<std::pair<std::uint16_t, Bytes>> due(std::uint64_t nowMs);
    // Cumulative base + 32-bit selective bitmap (bit i = base+1+i received).
    void onAck(std::uint16_t base, std::uint32_t bitmap);
    [[nodiscard]] std::size_t inFlight() const { return pending_.size(); }
    [[nodiscard]] bool failed() const { return failed_; }  // retries exhausted
    struct Stats { std::uint64_t queued = 0, sent = 0, retransmitted = 0, acked = 0; };
    [[nodiscard]] const Stats& stats() const { return stats_; }
private:
    struct Item { Bytes payload; std::uint64_t lastSentMs = 0; int retries = 0; bool sent = false; };
    std::uint8_t window_;
    int baseRtoMs_, maxRetries_;
    std::uint16_t nextSeq_ = 1;
    std::map<std::uint16_t, Item> pending_;
    bool failed_ = false;
    Stats stats_;
};

class ReliableReceiver {
public:
    explicit ReliableReceiver(std::uint16_t firstExpected = 1, std::size_t maxBuffer = 64)
        : expected_(firstExpected), maxBuffer_(maxBuffer) {}
    // Feed one frame; returns payloads now deliverable in order.
    std::vector<Bytes> feed(std::uint16_t sequence, Bytes payload);
    [[nodiscard]] std::pair<std::uint16_t, std::uint32_t> ackState() const;
    [[nodiscard]] std::uint16_t expected() const { return expected_; }
    struct Stats { std::uint64_t received = 0, duplicates = 0, delivered = 0, droppedFar = 0; };
    [[nodiscard]] const Stats& stats() const { return stats_; }
private:
    std::uint16_t expected_;
    std::size_t maxBuffer_;
    std::map<std::uint16_t, Bytes> buffer_;
    Stats stats_;
};

// ---------------------------------------------------------------------------
// Flow control: receiver grants credits; sender must not overrun a slow
// surface (display rendering, motor queue) -- safety feedback bypasses.
// ---------------------------------------------------------------------------
class FlowControl {
public:
    explicit FlowControl(int initialCredits = 32) : credits_(initialCredits) {}
    void grant(int credits) { credits_ += credits; if (credits_ < 0) credits_ = 0; }
    bool tryConsume(int cost = 1, bool safetyBypass = false);
    [[nodiscard]] int credits() const { return credits_; }
    [[nodiscard]] std::uint64_t stalls() const { return stalls_; }
private:
    int credits_;
    std::uint64_t stalls_ = 0;
};

// ---------------------------------------------------------------------------
// Clock sync: offset/RTT from ping-pong samples (min-RTT sample wins,
// jitter = RTT spread). Lets host and surface agree on event timestamps.
// ---------------------------------------------------------------------------
struct ClockSample {
    std::uint64_t hostSendUs = 0, surfaceRecvUs = 0, surfaceSendUs = 0, hostRecvUs = 0;
};
struct ClockEstimate {
    double offsetUs = 0.0;   // surface clock - host clock
    double rttUs = 0.0;
    double jitterUs = 0.0;
    int samples = 0;
    [[nodiscard]] bool usable() const { return samples > 0 && rttUs < 50000.0; }
};
[[nodiscard]] ClockEstimate estimateClock(const std::vector<ClockSample>& samples);

// ---------------------------------------------------------------------------
// Generic MTU fragmentation for extension datagrams (descriptor, bitmaps).
// Header: session u16, index u8, count u8, totalLen u16, crc16 of fragment.
// ---------------------------------------------------------------------------
inline constexpr std::size_t kFragmentHeader = 8;
[[nodiscard]] std::vector<Bytes> fragmentDatagram(std::span<const std::uint8_t> data,
                                                   std::uint16_t session,
                                                   std::size_t mtu = 1472);
class DatagramReassembler {
public:
    explicit DatagramReassembler(std::uint64_t timeoutMs = 2000) : timeoutMs_(timeoutMs) {}
    std::optional<Bytes> feed(std::span<const std::uint8_t> fragment, std::uint64_t nowMs);
    [[nodiscard]] std::uint64_t rejected() const { return rejected_; }
    [[nodiscard]] std::uint64_t expired() const { return expired_; }
    void reset() { partials_.clear(); }
private:
    struct Partial {
        std::uint8_t count = 0;
        std::uint16_t totalLen = 0;
        std::uint64_t firstSeenMs = 0;
        std::map<std::uint8_t, Bytes> pieces;
    };
    std::uint64_t timeoutMs_;
    std::map<std::uint16_t, Partial> partials_;
    std::uint64_t rejected_ = 0, expired_ = 0;
};

// ---------------------------------------------------------------------------
// Link diagnostics / health (AI explain hook + UI surface page)
// ---------------------------------------------------------------------------
struct LinkDiagnostics {
    std::uint64_t framesSent = 0, framesReceived = 0, crcErrors = 0,
                  retransmits = 0, duplicates = 0, bytesDropped = 0,
                  heartbeatMisses = 0;
    double rttMs = 0.0;
    [[nodiscard]] double errorRate() const;
    [[nodiscard]] int healthScore() const;  // 0..100
    [[nodiscard]] std::vector<std::string> explain() const;
};

}  // namespace lumen::surface2
