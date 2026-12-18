#pragma once
// LUMEN Surface Protocol (LMSP): the versioned wire protocol between the
// LUMEN host application and a future physical LUMEN console, over USB HID
// reports or Ethernet (UDP datagrams / TCP stream). Full spec:
// docs/SURFACE_PROTOCOL.md.
//
// SAFETY (AGENTS.md / SAFETY.md): encode/decode/validate + in-memory
// transports only. No sockets, no HID devices, no hardware access in this
// slice; a real transport is future work behind Antonio's explicit decision.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "lumen/surface/surface.hpp"

namespace lumen::surface::protocol {

// ---------------------------------------------------------------------------
// Versioning: same major = compatible, negotiated minor = min of both.
// A major bump is a breaking wire change and must be refused, never guessed.
// ---------------------------------------------------------------------------
struct Version {
    std::uint8_t major = 1;
    std::uint8_t minor = 2;
    bool operator==(const Version&) const = default;
    [[nodiscard]] std::string toString() const;
};
inline constexpr Version kProtocolVersion{1, 2};
[[nodiscard]] std::optional<Version> negotiate(Version a, Version b);

enum class MessageType : std::uint8_t {
    Hello = 1,             // either side opens: identity + capabilities
    HelloAck = 2,          // negotiated version accepted
    DescriptorRequest = 3, // host asks for the control list
    Descriptor = 4,        // surface answers with SurfaceDescriptor
    ControlEvent = 5,      // surface -> host
    Feedback = 6,          // host -> surface
    Ping = 7,
    Pong = 8,
    Ack = 9,               // payload: acked sequence (u16 LE)
    Nack = 10,             // payload: sequence (u16 LE) + error code (u8)
    Heartbeat = 11,
    Error = 12,            // payload: error code (u8) + UTF-8 text
    Goodbye = 13,
};
[[nodiscard]] const char* messageTypeName(MessageType t);

enum class ErrorCode : std::uint8_t {
    None = 0,
    VersionMismatch = 1,
    UnknownMessage = 2,
    MalformedPayload = 3,
    UnknownControl = 4,
    PayloadTooLarge = 5,
    NotReady = 6,       // message before handshake completed
    Internal = 7,
};
[[nodiscard]] const char* errorCodeName(ErrorCode c);

// Frame layout (all integers little-endian except where noted):
//   0..3  magic "LMSP"
//   4     version major        5  version minor
//   6     message type         7  flags (bit0 = ack requested)
//   8..9  sequence u16         10..11 payload length u16
//   12..  payload              then CRC-16/CCITT-FALSE u16 over all preceding
inline constexpr std::size_t kHeaderSize = 12;
inline constexpr std::size_t kCrcSize = 2;
inline constexpr std::size_t kMaxPayload = 4096;
inline constexpr std::uint8_t kFlagAckRequested = 0x01;

struct Frame {
    Version version = kProtocolVersion;
    MessageType type = MessageType::Heartbeat;
    std::uint8_t flags = 0;
    std::uint16_t sequence = 0;
    Bytes payload;
    bool operator==(const Frame&) const = default;
};

[[nodiscard]] std::uint16_t crc16Ccitt(std::span<const std::uint8_t> data);
[[nodiscard]] std::optional<Bytes> encodeFrame(const Frame& f, std::string* error = nullptr);
// Decodes exactly one frame; trailing bytes are an error (use StreamParser
// for streams). Bad magic / CRC / length / version major all fail closed.
[[nodiscard]] std::optional<Frame> decodeFrame(std::span<const std::uint8_t> bytes,
                                               std::string* error = nullptr);

// Incremental stream decoder (TCP / HID reassembled bytes / loopback):
// buffers partial frames, resynchronises on the magic after corruption and
// counts what it dropped instead of failing the whole stream.
class StreamParser {
public:
    struct Stats {
        std::uint64_t frames = 0;
        std::uint64_t crcErrors = 0;
        std::uint64_t bytesDropped = 0;
        std::uint64_t oversizeFrames = 0;
    };
    std::vector<Frame> feed(std::span<const std::uint8_t> bytes);
    [[nodiscard]] const Stats& stats() const { return stats_; }
    [[nodiscard]] std::size_t buffered() const { return buffer_.size(); }
    void reset() { buffer_.clear(); stats_ = Stats{}; }
private:
    Bytes buffer_;
    Stats stats_;
};

// ---------------------------------------------------------------------------
// Payload codecs
// ---------------------------------------------------------------------------
enum class Role : std::uint8_t { Host = 0, Surface = 1 };

struct HelloPayload {
    Role role = Role::Surface;
    Version version = kProtocolVersion;
    std::uint16_t maxPayload = static_cast<std::uint16_t>(kMaxPayload);
    std::string model;
    std::string serial;
    std::string firmware;
    SurfaceCapabilities capabilities;
    bool operator==(const HelloPayload&) const = default;
};
[[nodiscard]] Bytes encodeHello(const HelloPayload& h);
[[nodiscard]] std::optional<HelloPayload> decodeHello(std::span<const std::uint8_t> p,
                                                      std::string* error = nullptr);

[[nodiscard]] Bytes encodeEvent(const ControlEvent& e);
[[nodiscard]] std::optional<ControlEvent> decodeEvent(std::span<const std::uint8_t> p,
                                                      std::string* error = nullptr);
[[nodiscard]] Bytes encodeFeedback(const FeedbackCommand& f);
[[nodiscard]] std::optional<FeedbackCommand> decodeFeedback(std::span<const std::uint8_t> p,
                                                            std::string* error = nullptr);
[[nodiscard]] Bytes encodeDescriptor(const SurfaceDescriptor& d);
[[nodiscard]] std::optional<SurfaceDescriptor> decodeDescriptor(
    std::span<const std::uint8_t> p, std::string* error = nullptr);
[[nodiscard]] Bytes encodePing(std::uint64_t timestampUs);
[[nodiscard]] std::optional<std::uint64_t> decodePing(std::span<const std::uint8_t> p);
[[nodiscard]] Bytes encodeAck(std::uint16_t sequence);
[[nodiscard]] Bytes encodeError(ErrorCode code, const std::string& text);

// Convenience frame builders (sequence assigned by the session layer).
[[nodiscard]] Frame helloFrame(const HelloPayload& h);
[[nodiscard]] Frame eventFrame(const ControlEvent& e);
[[nodiscard]] Frame feedbackFrame(const FeedbackCommand& f);

// ---------------------------------------------------------------------------
// USB HID framing: fixed 64-byte reports. Byte 0 = report id, byte 1 =
// fragment index, byte 2 = fragment count, byte 3 = payload bytes in this
// report, bytes 4..63 = fragment of one encoded LMSP frame.
// ---------------------------------------------------------------------------
inline constexpr std::size_t kHidReportSize = 64;
inline constexpr std::uint8_t kHidReportIdIn = 0x01;   // surface -> host
inline constexpr std::uint8_t kHidReportIdOut = 0x02;  // host -> surface
inline constexpr std::size_t kHidFragmentCapacity = kHidReportSize - 4;

[[nodiscard]] std::vector<Bytes> hidFragment(std::span<const std::uint8_t> frameBytes,
                                             std::uint8_t reportId);
class HidReassembler {
public:
    // Returns the complete frame bytes once the last fragment arrives.
    // Out-of-order / duplicate / foreign-report-id fragments are rejected
    // (counted, assembly reset) rather than spliced into a corrupt frame.
    [[nodiscard]] std::optional<Bytes> feed(std::span<const std::uint8_t> report);
    [[nodiscard]] std::uint64_t rejected() const { return rejected_; }
    void reset() { partial_.clear(); expected_ = 0; }
private:
    Bytes partial_;
    std::uint8_t expected_ = 0;  // next fragment index (0 = idle)
    std::uint8_t total_ = 0;
    std::uint64_t rejected_ = 0;
};

// ---------------------------------------------------------------------------
// Ethernet framing: one LMSP frame per UDP datagram; TCP carries the raw
// frame stream (StreamParser resynchronises). Discovery is a small beacon
// a surface broadcasts so the host can find it — encode/decode only here.
// ---------------------------------------------------------------------------
inline constexpr std::uint16_t kEthernetPort = 49620;      // LMSP session
inline constexpr std::uint16_t kDiscoveryPort = 49621;     // discovery beacon
inline constexpr std::size_t kMaxUdpDatagram = 1472;       // 1500 MTU - IP/UDP

[[nodiscard]] bool fitsUdpDatagram(std::size_t frameBytes);

struct DiscoveryBeacon {
    std::string model;
    std::string serial;
    Version version = kProtocolVersion;
    std::uint16_t sessionPort = kEthernetPort;
    bool operator==(const DiscoveryBeacon&) const = default;
};
[[nodiscard]] Bytes encodeDiscovery(const DiscoveryBeacon& b);
[[nodiscard]] std::optional<DiscoveryBeacon> decodeDiscovery(
    std::span<const std::uint8_t> p, std::string* error = nullptr);

// ---------------------------------------------------------------------------
// Transport abstraction + session state machine
// ---------------------------------------------------------------------------
class ISurfaceTransport {
public:
    virtual ~ISurfaceTransport() = default;
    virtual bool send(std::span<const std::uint8_t> bytes) = 0;
    [[nodiscard]] virtual bool isRealHardware() const { return false; }
};

// In-memory recording transport for tests and the simulator.
class MemoryTransport : public ISurfaceTransport {
public:
    bool send(std::span<const std::uint8_t> bytes) override;
    [[nodiscard]] const std::vector<Bytes>& sent() const { return sent_; }
    [[nodiscard]] std::size_t bytesSent() const;
    void clear() { sent_.clear(); }
private:
    std::vector<Bytes> sent_;
};

enum class SessionState { Disconnected, Handshaking, Ready, Closed };
[[nodiscard]] const char* sessionStateName(SessionState s);

// One endpoint of an LMSP session (host or surface side). Pure state
// machine over decoded frames with a caller-supplied clock: handshake +
// version negotiation, sequence allocation, ack/nack, heartbeat liveness.
// It never touches a socket or device; the caller moves the bytes.
class SurfaceSession {
public:
    SurfaceSession(Role role, HelloPayload localHello);
    [[nodiscard]] SessionState state() const { return state_; }
    [[nodiscard]] Role role() const { return role_; }
    [[nodiscard]] std::optional<Version> negotiatedVersion() const { return negotiated_; }
    [[nodiscard]] const std::optional<HelloPayload>& peerHello() const { return peer_; }
    [[nodiscard]] std::uint16_t nextSequence() { return sequence_++; }

    // Begin (or restart) the handshake; returns the Hello frame to send.
    Frame startHandshake(std::uint64_t nowMs);
    // Process one inbound frame; returns frames to send back (may be empty).
    std::vector<Frame> onFrame(const Frame& f, std::uint64_t nowMs);
    Frame goodbye();
    void close() { state_ = SessionState::Closed; }

    // Liveness: heartbeat every kHeartbeatMs, peer dead after kTimeoutMs.
    static constexpr std::uint64_t kHeartbeatMs = 1000;
    static constexpr std::uint64_t kTimeoutMs = 3500;
    [[nodiscard]] bool heartbeatDue(std::uint64_t nowMs) const;
    [[nodiscard]] bool peerAlive(std::uint64_t nowMs) const;
    Frame heartbeat(std::uint64_t nowMs);

    [[nodiscard]] std::uint64_t framesReceived() const { return received_; }
    [[nodiscard]] std::uint64_t protocolErrors() const { return errors_; }
private:
    Role role_;
    HelloPayload local_;
    SessionState state_ = SessionState::Disconnected;
    std::optional<Version> negotiated_;
    std::optional<HelloPayload> peer_;
    std::uint16_t sequence_ = 1;
    std::uint64_t lastSeenMs_ = 0;
    std::uint64_t lastHeartbeatMs_ = 0;
    std::uint64_t received_ = 0;
    std::uint64_t errors_ = 0;
};

}  // namespace lumen::surface::protocol
