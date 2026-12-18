#pragma once
// LUMEN hal3 -- Enttec DMX USB Pro protocol, depth layer.
//
// hal::enttecProBuild/Parse handle one whole message. Real host code
// faces a byte stream: messages split across USB packets, garbage after
// a hot-plug, payloads that legitimately contain 0x7E/0xE7. This module
// adds the label catalog with payload rules, semantic validation, a
// resynchronising streaming parser, typed encode/decode helpers, and a
// MockEnttecProDevice that answers like a widget (parameters, serial,
// DMX capture, receive-on-change, RDM reply queue) entirely in memory.
//
// SAFETY: encode/decode/mock only. Firmware labels (1/2) are catalogued
// as dangerous and the mock refuses them; nothing here can transmit.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "lumen/hal/protocols.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal3 {

inline constexpr std::uint8_t kEnttecProStart = 0x7E;
inline constexpr std::uint8_t kEnttecProEnd = 0xE7;
// Largest legitimate payload: Send DMX = start code + 512 slots. RDM
// packets are <= 257 bytes on the wire. The parser cap sits above both
// so a corrupt length field resyncs instead of buffering forever.
inline constexpr std::size_t kEnttecProMaxPayload = 1024;

enum class LabelDirection { HostToWidget, WidgetToHost, Both };
[[nodiscard]] const char* labelDirectionName(LabelDirection d);

struct EnttecLabelInfo {
    std::uint8_t label = 0;
    std::string name;                  // "Send DMX Packet"
    LabelDirection direction = LabelDirection::Both;
    std::size_t minPayload = 0;
    std::size_t maxPayload = kEnttecProMaxPayload;
    bool dangerous = false;            // firmware reprogram/flash labels
    std::string description;           // single line
};
// Catalog for labels 1..11 per the Enttec DMX USB Pro API. Unknown
// labels return nullopt (parser still delivers them; validation warns).
[[nodiscard]] std::optional<EnttecLabelInfo> enttecLabelInfo(std::uint8_t label);
[[nodiscard]] std::vector<EnttecLabelInfo> enttecLabelCatalog();

// Semantic validation beyond framing: payload length per label, DMX
// slot count, receive-on-change flag value, RDM payload start code,
// parameter ranges. Dangerous labels are an error in demo mode.
[[nodiscard]] std::vector<hal2::Issue> validateEnttecMessage(const hal::EnttecProMessage& m);
[[nodiscard]] std::vector<hal2::Issue> validateEnttecParameters(const hal::EnttecProParameters& p);
// Widget parameters -> DMX serial timing the widget will generate.
[[nodiscard]] hal::DmxSerialTiming enttecParametersToTiming(const hal::EnttecProParameters& p);
[[nodiscard]] std::string enttecFirmwareVersionString(std::uint16_t firmwareVersion);

// Typed helpers (all return framed 0x7E..0xE7 bytes, or nullopt+error).
[[nodiscard]] std::optional<hal::Bytes> enttecEncodeSendDmx(
    std::span<const std::uint8_t> slots, std::uint8_t startCode = 0,
    std::string* error = nullptr);     // 1..512 slots, partial frames allowed
[[nodiscard]] hal::Bytes enttecEncodeReceiveOnChange(bool on);
// Label 5 reply payload: status byte, start code, DMX data.
struct ReceivedDmx {
    bool queueOverflow = false;        // status bit0
    bool receiveOverrun = false;       // status bit1
    std::uint8_t startCode = 0;
    hal::Bytes data;                   // slots after the start code
};
[[nodiscard]] std::optional<ReceivedDmx> enttecDecodeReceivedDmx(
    std::span<const std::uint8_t> payload, std::string* error = nullptr);
[[nodiscard]] hal::Bytes enttecEncodeReceivedDmx(const ReceivedDmx& r);

// --- streaming parser ------------------------------------------------------
enum class ParserErrorKind { GarbageSkipped, OversizeLength, BadTerminator };
[[nodiscard]] const char* parserErrorKindName(ParserErrorKind k);
struct ParserEvent {
    bool isMessage = true;
    hal::EnttecProMessage message;     // when isMessage
    ParserErrorKind error = ParserErrorKind::GarbageSkipped;
    std::size_t errorBytes = 0;        // garbage run length / declared length
};
struct ParserStats {
    std::uint64_t messages = 0;
    std::uint64_t garbageBytes = 0;
    std::uint64_t resyncs = 0;         // garbage runs + bad terminators
    std::uint64_t oversizeLengths = 0;
    std::uint64_t badTerminators = 0;
    std::uint64_t unknownLabels = 0;   // delivered, but not in catalog
};

// Length-driven incremental parser: feed() any chunking (1 byte at a
// time works), get complete messages and resync events back. Payload
// bytes 0x7E/0xE7 never confuse it; a corrupt length > maxPayload or a
// wrong terminator drops one byte and rescans for the next 0x7E.
class EnttecProStreamParser {
public:
    explicit EnttecProStreamParser(std::size_t maxPayload = kEnttecProMaxPayload)
        : maxPayload_(maxPayload) {}
    std::vector<ParserEvent> feed(std::span<const std::uint8_t> bytes);
    void reset();
    [[nodiscard]] std::size_t bufferedBytes() const { return buffer_.size(); }
    [[nodiscard]] const ParserStats& stats() const { return stats_; }

private:
    std::size_t maxPayload_;
    std::size_t pendingGarbage_ = 0;  // coalesced until next start byte
    hal::Bytes buffer_;
    ParserStats stats_;
};

// --- mock widget -----------------------------------------------------------
struct MockEnttecStats {
    std::uint64_t messagesHandled = 0;
    std::uint64_t dmxFramesReceived = 0;
    std::uint64_t rdmPacketsReceived = 0;
    std::uint64_t rdmDiscoveryReceived = 0;
    std::uint64_t parameterQueries = 0;
    std::uint64_t parameterSets = 0;
    std::uint64_t serialQueries = 0;
    std::uint64_t refusedDangerous = 0;  // firmware labels, never executed
    std::uint64_t unknownLabels = 0;
    std::uint64_t invalidMessages = 0;   // failed validateEnttecMessage
};

// In-memory Enttec Pro widget. handle() takes host bytes (any chunking,
// via the stream parser) and returns widget reply bytes: Get Parameters
// and Get Serial Number answer; Send DMX is captured; Set Parameters
// updates state (validated); Send RDM queues the packet and returns a
// queued RDM reply if the test injected one. No DMX leaves the object.
class MockEnttecProDevice {
public:
    MockEnttecProDevice(std::uint32_t serialNumber = 0x00E17EC0u,
                        hal::EnttecProParameters params = {})
        : serialNumber_(serialNumber), params_(params) {}

    hal::Bytes handle(std::span<const std::uint8_t> hostBytes);
    // Test hooks: pretend the widget received DMX / an RDM reply on its
    // DMX port. injectReceivedDmx returns the label-5 bytes a host
    // would read (suppressed to empty when receive-on-change is on and
    // the frame is unchanged, like the real widget).
    hal::Bytes injectReceivedDmx(const ReceivedDmx& r);
    void queueRdmReply(hal::Bytes rdmPacket) { rdmReplies_.push_back(std::move(rdmPacket)); }

    [[nodiscard]] std::uint32_t serialNumber() const { return serialNumber_; }
    [[nodiscard]] const hal::EnttecProParameters& parameters() const { return params_; }
    [[nodiscard]] bool receiveOnChange() const { return receiveOnChange_; }
    [[nodiscard]] std::uint8_t lastStartCode() const { return lastStartCode_; }
    [[nodiscard]] const hal::Bytes& lastDmxSlots() const { return lastSlots_; }
    [[nodiscard]] const std::vector<hal::Bytes>& rdmSent() const { return rdmSent_; }
    [[nodiscard]] const MockEnttecStats& stats() const { return stats_; }

private:
    std::uint32_t serialNumber_;
    hal::EnttecProParameters params_;
    bool receiveOnChange_ = false;
    std::uint8_t lastStartCode_ = 0;
    hal::Bytes lastSlots_;
    std::vector<hal::Bytes> rdmSent_;
    std::vector<hal::Bytes> rdmReplies_;
    std::optional<ReceivedDmx> lastInjected_;
    EnttecProStreamParser parser_;
    MockEnttecStats stats_;
};

}  // namespace lumen::hal3
