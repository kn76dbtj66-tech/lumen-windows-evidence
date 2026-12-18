// LUMEN hal3 -- serial framing model + mock serial port. No real I/O.
#include "lumen/hal3/serial_framing.hpp"

#include <algorithm>

namespace lumen::hal3 {
namespace {
using hal2::Issue;
using hal2::Severity;
Issue err(const char* code, std::string msg) { return {Severity::Error, code, std::move(msg), ""}; }
Issue warn(const char* code, std::string msg) { return {Severity::Warning, code, std::move(msg), ""}; }
}  // namespace

const char* parityName(Parity p) {
    switch (p) {
        case Parity::None: return "none";
        case Parity::Even: return "even";
        case Parity::Odd: return "odd";
        case Parity::Mark: return "mark";
        case Parity::Space: return "space";
    }
    return "none";
}

const char* flowControlName(FlowControl f) {
    switch (f) {
        case FlowControl::None: return "none";
        case FlowControl::RtsCts: return "rts-cts";
        case FlowControl::XonXoff: return "xon-xoff";
        case FlowControl::DtrDsr: return "dtr-dsr";
    }
    return "none";
}

SerialConfig dmxSerialConfig() { return {250000, 8, Parity::None, 2, FlowControl::None}; }
SerialConfig enttecProHostConfig() { return {115200, 8, Parity::None, 1, FlowControl::None}; }
SerialConfig consoleSerialConfig() { return {115200, 8, Parity::None, 1, FlowControl::None}; }

std::vector<hal2::Issue> validateSerialConfig(const SerialConfig& c, bool forDmx) {
    std::vector<Issue> issues;
    if (c.baud <= 0) issues.push_back(err("serial-baud", "baud rate must be positive"));
    if (c.dataBits < 5 || c.dataBits > 8)
        issues.push_back(err("serial-data-bits", "data bits must be 5..8"));
    if (c.stopBits != 1 && c.stopBits != 2)
        issues.push_back(err("serial-stop-bits", "stop bits must be 1 or 2"));
    if (forDmx) {
        if (c.baud != 250000)
            issues.push_back(err("serial-dmx-baud", "DMX512 wire baud is 250000"));
        if (c.dataBits != 8 || c.parity != Parity::None || c.stopBits != 2)
            issues.push_back(err("serial-dmx-format", "DMX512 wire format is 8N2"));
        if (c.flow != FlowControl::None)
            issues.push_back(err("serial-dmx-flow",
                                 "flow control must be off: XON/XOFF bytes are DMX data"));
    } else if (c.flow == FlowControl::XonXoff) {
        issues.push_back(warn("serial-xonxoff",
                              "software flow control eats 0x11/0x13 bytes; unsafe for binary data"));
    }
    return issues;
}

std::vector<WriteChunk> planWriteChunks(std::size_t totalBytes, const SerialConfig& cfg,
                                        int packetBytes, double interChunkGapUs) {
    std::vector<WriteChunk> chunks;
    if (totalBytes == 0 || packetBytes <= 0) return chunks;
    double startUs = 0.0;
    for (std::size_t offset = 0; offset < totalBytes;) {
        const std::size_t size = std::min<std::size_t>(std::size_t(packetBytes),
                                                       totalBytes - offset);
        WriteChunk chunk;
        chunk.offset = offset;
        chunk.size = size;
        chunk.earliestStartUs = startUs;
        chunk.drainUs = cfg.transferTimeUs(size);
        chunks.push_back(chunk);
        offset += size;
        startUs += chunk.drainUs + (offset < totalBytes ? interChunkGapUs : 0.0);
    }
    return chunks;
}

double plannedWriteTimeUs(const std::vector<WriteChunk>& chunks) {
    if (chunks.empty()) return 0.0;
    const WriteChunk& last = chunks.back();
    return last.earliestStartUs + last.drainUs;
}

const char* framePhaseName(FramePhase p) {
    switch (p) {
        case FramePhase::Break: return "break";
        case FramePhase::MarkAfterBreak: return "mark-after-break";
        case FramePhase::StartCode: return "start-code";
        case FramePhase::Slots: return "slots";
        case FramePhase::Idle: return "idle";
    }
    return "break";
}

DmxFrameTimeline planDmxFrameTimeline(int slots, const hal::DmxSerialTiming& timing,
                                      double refreshHz) {
    DmxFrameTimeline tl;
    const int clamped = std::clamp(slots, 0, hal::kDmxChannels);
    double offset = 0.0;
    auto add = [&](FramePhase phase, double durationUs, int byteCount) {
        tl.events.push_back({phase, offset, durationUs, byteCount});
        offset += durationUs;
    };
    add(FramePhase::Break, timing.breakUs, 0);
    add(FramePhase::MarkAfterBreak, timing.mabUs, 0);
    add(FramePhase::StartCode, timing.slotUs(), 1);
    add(FramePhase::Slots, timing.slotUs() * clamped, clamped);
    tl.wireUs = offset;
    if (refreshHz > 0) {
        const double periodUs = 1'000'000.0 / refreshHz;
        if (periodUs > offset) add(FramePhase::Idle, periodUs - offset, 0);
    }
    tl.totalUs = offset;
    return tl;
}

std::vector<hal2::Issue> validateFrameTimeline(int slots, const hal::DmxSerialTiming& timing,
                                               double refreshHz) {
    std::vector<Issue> issues;
    if (slots < 1 || slots > hal::kDmxChannels)
        issues.push_back(err("frame-slots", "DMX slots per frame must be 1..512"));
    if (timing.breakUs < 92)
        issues.push_back(err("frame-break", "break below E1.11 transmitter minimum 92 us"));
    if (timing.mabUs < 12)
        issues.push_back(err("frame-mab", "mark-after-break below E1.11 minimum 12 us"));
    if (timing.baud != 250000 || timing.dataBits != 8 || timing.stopBits != 2)
        issues.push_back(err("frame-format", "DMX512 timing model must be 250k 8N2"));
    if (refreshHz > 0) {
        const double maxHz = planDmxFrameTimeline(slots, timing).maxRefreshHz();
        if (refreshHz > maxHz)
            issues.push_back(warn("frame-refresh",
                                  "requested refresh exceeds wire maximum for slot count"));
        if (refreshHz < 1.0)
            issues.push_back(warn("frame-refresh",
                                  "refresh below 1 Hz risks receiver data-loss timeouts"));
    }
    return issues;
}

const char* serialErrorKindName(SerialErrorKind k) {
    switch (k) {
        case SerialErrorKind::Framing: return "framing";
        case SerialErrorKind::Parity: return "parity";
        case SerialErrorKind::Overrun: return "overrun";
        case SerialErrorKind::BreakCondition: return "break-condition";
    }
    return "framing";
}

// --- MockSerialPort ---------------------------------------------------------

void MockSerialPort::close() {
    open_ = false;
    tx_.clear();
    rx_.clear();
}

std::size_t MockSerialPort::write(std::span<const std::uint8_t> data) {
    if (!open_ || failNext_ > 0) {
        if (failNext_ > 0) --failNext_;
        stats_.bytesDroppedTx += data.size();
        return 0;
    }
    const std::size_t accepted = std::min(data.size(), txFree());
    tx_.insert(tx_.end(), data.begin(), data.begin() + std::ptrdiff_t(accepted));
    stats_.bytesWritten += accepted;
    if (accepted < data.size()) {
        ++stats_.partialWrites;
        stats_.bytesDroppedTx += data.size() - accepted;
    }
    if (loopback_ && accepted > 0)
        injectRx(std::span<const std::uint8_t>(data.data(), accepted));
    return accepted;
}

hal::Bytes MockSerialPort::drainTx(std::size_t maxBytes) {
    const std::size_t n = std::min(maxBytes, tx_.size());
    hal::Bytes out(tx_.begin(), tx_.begin() + std::ptrdiff_t(n));
    tx_.erase(tx_.begin(), tx_.begin() + std::ptrdiff_t(n));
    return out;
}

std::size_t MockSerialPort::injectRx(std::span<const std::uint8_t> data) {
    if (!open_) {
        stats_.bytesDroppedRx += data.size();
        return 0;
    }
    const std::size_t room = rxCapacity_ - rx_.size();
    const std::size_t accepted = std::min(data.size(), room);
    rx_.insert(rx_.end(), data.begin(), data.begin() + std::ptrdiff_t(accepted));
    if (accepted < data.size()) {
        stats_.bytesDroppedRx += data.size() - accepted;
        ++stats_.overrunErrors;
    }
    return accepted;
}

hal::Bytes MockSerialPort::read(std::size_t maxBytes) {
    const std::size_t n = std::min(maxBytes, rx_.size());
    hal::Bytes out(rx_.begin(), rx_.begin() + std::ptrdiff_t(n));
    rx_.erase(rx_.begin(), rx_.begin() + std::ptrdiff_t(n));
    stats_.bytesRead += n;
    return out;
}

void MockSerialPort::flushRx() { rx_.clear(); }
void MockSerialPort::flushTx() { tx_.clear(); }

bool MockSerialPort::sendBreak(int breakUs) {
    if (!open_ || breakUs <= 0) return false;
    breakLog_.push_back(breakUs);
    ++stats_.breakConditions;
    return true;
}

void MockSerialPort::injectError(SerialErrorKind kind) {
    switch (kind) {
        case SerialErrorKind::Framing: ++stats_.framingErrors; break;
        case SerialErrorKind::Parity: ++stats_.parityErrors; break;
        case SerialErrorKind::Overrun: ++stats_.overrunErrors; break;
        case SerialErrorKind::BreakCondition: ++stats_.breakConditions; break;
    }
}

}  // namespace lumen::hal3
