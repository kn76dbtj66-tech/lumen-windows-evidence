#pragma once
// LUMEN hal3 -- USB-serial framing model + mock serial port.
//
// Models the host-side serial link that FTDI/CDC DMX widgets sit on:
// line configuration (baud/data/parity/stop/flow), byte timing, write
// chunking against USB endpoint packet sizes, the DMX512 frame timeline
// (break / MAB / start code / slots / idle), and a bounded in-memory
// MockSerialPort with partial writes, loopback and error injection for
// driver tests.
//
// SAFETY: no real serial port is opened, no termios/Win32 call exists in
// this module. MockSerialPort is a byte buffer with counters.
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "lumen/hal/protocols.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal3 {

enum class Parity { None, Even, Odd, Mark, Space };
enum class FlowControl { None, RtsCts, XonXoff, DtrDsr };
[[nodiscard]] const char* parityName(Parity p);
[[nodiscard]] const char* flowControlName(FlowControl f);

struct SerialConfig {
    int baud = 250000;
    int dataBits = 8;                  // 5..8
    Parity parity = Parity::None;
    int stopBits = 2;                  // 1 or 2 (DMX512 uses 2)
    FlowControl flow = FlowControl::None;
    bool operator==(const SerialConfig&) const = default;
    // start bit + data + optional parity + stop bits
    [[nodiscard]] int bitsPerByte() const {
        return 1 + dataBits + (parity == Parity::None ? 0 : 1) + stopBits;
    }
    [[nodiscard]] double byteTimeUs() const {
        return baud > 0 ? bitsPerByte() * 1'000'000.0 / baud : 0.0;
    }
    [[nodiscard]] double bytesPerSecond() const {
        return baud > 0 ? double(baud) / bitsPerByte() : 0.0;
    }
    [[nodiscard]] double transferTimeUs(std::size_t bytes) const {
        return byteTimeUs() * double(bytes);
    }
};

// Presets. dmxSerialConfig is the DMX512 wire format (250k 8N2) used by
// Enttec Open / generic serial widgets. enttecProHostConfig is the host
// side of a Pro widget: the widget regenerates DMX timing itself and
// ignores host baud, so this is a conventional 8N1 VCP setting -- the
// framing that matters there is the 0x7E..0xE7 message (enttec_pro.hpp).
[[nodiscard]] SerialConfig dmxSerialConfig();
[[nodiscard]] SerialConfig enttecProHostConfig();
[[nodiscard]] SerialConfig consoleSerialConfig();  // 115200 8N1, diagnostics

// Validation. With forDmx=true, anything but 250000 8N2 no-flow is an
// error (a parity/flow mismatch corrupts slots silently on real rigs).
[[nodiscard]] std::vector<hal2::Issue> validateSerialConfig(const SerialConfig& c,
                                                            bool forDmx = false);

// --- write chunking --------------------------------------------------------
// A 513-byte DMX frame crosses USB in endpoint-sized packets; the plan
// says how a driver should slice a write and when each slice can start
// (serial drain time + optional inter-chunk gap, e.g. FTDI latency).
struct WriteChunk {
    std::size_t offset = 0;
    std::size_t size = 0;
    double earliestStartUs = 0.0;
    double drainUs = 0.0;              // time for this chunk to leave the UART
};
[[nodiscard]] std::vector<WriteChunk> planWriteChunks(std::size_t totalBytes,
                                                      const SerialConfig& cfg,
                                                      int packetBytes,
                                                      double interChunkGapUs = 0.0);
[[nodiscard]] double plannedWriteTimeUs(const std::vector<WriteChunk>& chunks);

// --- DMX frame timeline ----------------------------------------------------
enum class FramePhase { Break, MarkAfterBreak, StartCode, Slots, Idle };
[[nodiscard]] const char* framePhaseName(FramePhase p);
struct FrameEvent {
    FramePhase phase = FramePhase::Break;
    double offsetUs = 0.0;             // from frame start
    double durationUs = 0.0;
    int byteCount = 0;                 // StartCode/Slots phases only
};
struct DmxFrameTimeline {
    std::vector<FrameEvent> events;    // Break, MAB, StartCode, Slots, Idle?
    double totalUs = 0.0;              // including idle padding to refreshHz
    double wireUs = 0.0;               // break..last slot, no idle
    [[nodiscard]] double maxRefreshHz() const {
        return wireUs > 0 ? 1'000'000.0 / wireUs : 0.0;
    }
};
// slots = DMX data slots after the start code (1..512). refreshHz > 0
// pads an Idle phase so totalUs matches the period (never negative: a
// refresh faster than the wire allows yields no idle and a validation
// warning from validateFrameTimeline).
[[nodiscard]] DmxFrameTimeline planDmxFrameTimeline(int slots,
                                                    const hal::DmxSerialTiming& timing,
                                                    double refreshHz = 0.0);
// E1.11 transmitter minimums: break >= 92 us, MAB >= 12 us, slot timing
// from 250 kbit/s 8N2; refresh must not exceed the wire maximum.
[[nodiscard]] std::vector<hal2::Issue> validateFrameTimeline(int slots,
                                                             const hal::DmxSerialTiming& timing,
                                                             double refreshHz = 0.0);

// --- mock serial port ------------------------------------------------------
enum class SerialErrorKind { Framing, Parity, Overrun, BreakCondition };
[[nodiscard]] const char* serialErrorKindName(SerialErrorKind k);

struct MockSerialStats {
    std::uint64_t bytesWritten = 0;    // accepted by write()
    std::uint64_t bytesRead = 0;       // returned by read()
    std::uint64_t bytesDroppedTx = 0;  // write() refused (full / closed / fail)
    std::uint64_t bytesDroppedRx = 0;  // injectRx overflow (overrun)
    std::uint64_t framingErrors = 0;
    std::uint64_t parityErrors = 0;
    std::uint64_t overrunErrors = 0;
    std::uint64_t breakConditions = 0; // injected + sendBreak() calls
    std::uint64_t partialWrites = 0;   // write() accepted fewer than offered
};

// Bounded in-memory serial port. write() models a TX buffer that the
// "widget" drains only via drainTx() (or loopback into RX); read() takes
// from RX filled by injectRx()/loopback. Deterministic, no threads, no
// clock: tests drive every transition explicitly.
class MockSerialPort {
public:
    explicit MockSerialPort(std::size_t txCapacity = 4096, std::size_t rxCapacity = 4096)
        : txCapacity_(txCapacity), rxCapacity_(rxCapacity) {}

    void open() { open_ = true; }
    void close();                      // drops buffers, like unplug
    [[nodiscard]] bool isOpen() const { return open_; }
    void setLoopback(bool on) { loopback_ = on; }
    [[nodiscard]] bool loopback() const { return loopback_; }
    // Fail the next n write() calls entirely (returns 0, counts dropped).
    void failNextWrites(int n) { failNext_ = n; }

    // Returns bytes accepted (may be partial when TX buffer is nearly
    // full; 0 when closed/failing). In loopback mode accepted bytes also
    // land in RX (subject to RX capacity/overrun accounting).
    std::size_t write(std::span<const std::uint8_t> data);
    // The widget consumed up to maxBytes from TX; returns them so tests
    // can assert exactly what would have reached the widget.
    hal::Bytes drainTx(std::size_t maxBytes = SIZE_MAX);
    [[nodiscard]] std::size_t txPending() const { return tx_.size(); }
    [[nodiscard]] std::size_t txFree() const { return txCapacity_ - tx_.size(); }

    // Bytes arriving from the widget. Overflow drops the tail and counts
    // one overrun per call that lost data.
    std::size_t injectRx(std::span<const std::uint8_t> data);
    hal::Bytes read(std::size_t maxBytes = SIZE_MAX);
    [[nodiscard]] std::size_t rxAvailable() const { return rx_.size(); }
    void flushRx();
    void flushTx();

    // Record a break condition of breakUs (Enttec Open frame start).
    // Returns false when closed. Breaks are logged, never timed.
    bool sendBreak(int breakUs);
    [[nodiscard]] const std::vector<int>& breakLogUs() const { return breakLog_; }
    void injectError(SerialErrorKind kind);
    [[nodiscard]] const MockSerialStats& stats() const { return stats_; }
    void resetStats() { stats_ = {}; }

private:
    std::size_t txCapacity_;
    std::size_t rxCapacity_;
    bool open_ = false;
    bool loopback_ = false;
    int failNext_ = 0;
    hal::Bytes tx_;
    hal::Bytes rx_;
    std::vector<int> breakLog_;
    MockSerialStats stats_;
};

}  // namespace lumen::hal3
