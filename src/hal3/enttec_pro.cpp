// LUMEN hal3 -- Enttec Pro label catalog, validation, streaming parser,
// mock widget. Encode/decode/mock only; nothing transmits.
#include "lumen/hal3/enttec_pro.hpp"

#include <algorithm>
#include <cstdio>

namespace lumen::hal3 {
namespace {
using hal2::Issue;
using hal2::Severity;
Issue err(const char* code, std::string msg) { return {Severity::Error, code, std::move(msg), ""}; }
Issue warn(const char* code, std::string msg) { return {Severity::Warning, code, std::move(msg), ""}; }
}  // namespace

const char* labelDirectionName(LabelDirection d) {
    switch (d) {
        case LabelDirection::HostToWidget: return "host-to-widget";
        case LabelDirection::WidgetToHost: return "widget-to-host";
        case LabelDirection::Both: return "both";
    }
    return "both";
}

std::vector<EnttecLabelInfo> enttecLabelCatalog() {
    using D = LabelDirection;
    return {
        {1, "Reprogram Firmware", D::HostToWidget, 0, kEnttecProMaxPayload, true,
         "Starts firmware reprogramming; never sent in demo mode."},
        {2, "Program Flash Page", D::HostToWidget, 0, kEnttecProMaxPayload, true,
         "Writes a firmware flash page; never sent in demo mode."},
        {3, "Get Widget Parameters", D::Both, 2, 5, false,
         "Request: user config size (2 bytes). Reply: firmware, break, MAB, refresh."},
        {4, "Set Widget Parameters", D::HostToWidget, 5, kEnttecProMaxPayload, false,
         "User config size, break time, MAB time, refresh rate (+ user data)."},
        {5, "Received DMX Packet", D::WidgetToHost, 2, 514, false,
         "Status byte, start code, DMX data received on the widget port."},
        {6, "Send DMX Packet", D::HostToWidget, 1, 513, false,
         "Start code + 1..512 DMX slots for the widget to output."},
        {7, "Send RDM Packet", D::Both, 1, 257, false,
         "RDM packet (start code 0xCC) to send; reply carries the RDM response."},
        {8, "Receive DMX On Change", D::HostToWidget, 1, 1, false,
         "1 = widget sends label 9 on change, 0 = label 5 every frame."},
        {9, "Received DMX Change Of State", D::WidgetToHost, 1, kEnttecProMaxPayload, false,
         "Changed-slot report when receive-on-change is enabled."},
        {10, "Get Widget Serial Number", D::Both, 0, 4, false,
         "Request: empty. Reply: 4-byte serial, LSB first."},
        {11, "Send RDM Discovery Packet", D::Both, 1, 257, false,
         "RDM discovery packet; reply carries the discovery response."},
    };
}

std::optional<EnttecLabelInfo> enttecLabelInfo(std::uint8_t label) {
    for (const auto& info : enttecLabelCatalog())
        if (info.label == label) return info;
    return std::nullopt;
}

std::vector<hal2::Issue> validateEnttecParameters(const hal::EnttecProParameters& p) {
    std::vector<Issue> issues;
    if (p.breakUs() < 92.0)
        issues.push_back(err("enttec-break", "break time below DMX minimum 92 us"));
    if (p.mabTime == 0)
        issues.push_back(err("enttec-mab", "MAB time must not be zero"));
    else if (p.mabUs() < 12.0)
        issues.push_back(warn("enttec-mab",
                              "MAB below E1.11 minimum 12 us (widget default is 1 unit)"));
    if (p.refreshRate > 44)
        issues.push_back(warn("enttec-refresh",
                              "refresh above 44 Hz cannot sustain a full 512-slot frame"));
    return issues;
}

hal::DmxSerialTiming enttecParametersToTiming(const hal::EnttecProParameters& p) {
    hal::DmxSerialTiming t;
    t.breakUs = int(p.breakUs() + 0.5);
    t.mabUs = int(p.mabUs() + 0.5);
    return t;
}

std::string enttecFirmwareVersionString(std::uint16_t firmwareVersion) {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%u.%u", unsigned(firmwareVersion >> 8),
                  unsigned(firmwareVersion & 0xFF));
    return buf;
}

std::vector<hal2::Issue> validateEnttecMessage(const hal::EnttecProMessage& m) {
    std::vector<Issue> issues;
    const auto label = std::uint8_t(m.label);
    const auto info = enttecLabelInfo(label);
    if (!info) {
        issues.push_back(warn("enttec-unknown-label",
                              "label " + std::to_string(label) + " not in Pro catalog"));
        return issues;
    }
    if (info->dangerous)
        issues.push_back(err("enttec-dangerous-label",
                             info->name + " is blocked in demo mode"));
    if (m.data.size() < info->minPayload || m.data.size() > info->maxPayload)
        issues.push_back(err("enttec-payload-size",
                             info->name + " payload " + std::to_string(m.data.size()) +
                                 " outside " + std::to_string(info->minPayload) + ".." +
                                 std::to_string(info->maxPayload)));
    switch (m.label) {
        case hal::EnttecProLabel::ReceiveDmxOnChange:
            if (m.data.size() == 1 && m.data[0] > 1)
                issues.push_back(err("enttec-on-change", "receive-on-change flag must be 0 or 1"));
            break;
        case hal::EnttecProLabel::SendRdmPacket:
        case hal::EnttecProLabel::SendRdmDiscovery:
            if (!m.data.empty() && m.data[0] != 0xCC)
                issues.push_back(err("enttec-rdm-start-code",
                                     "RDM payload must start with start code 0xCC"));
            break;
        case hal::EnttecProLabel::SetWidgetParameters:
            if (m.data.size() >= 5) {
                hal::EnttecProParameters p;
                p.breakTime = m.data[2];
                p.mabTime = m.data[3];
                p.refreshRate = m.data[4];
                for (auto& i : validateEnttecParameters(p)) issues.push_back(std::move(i));
            }
            break;
        default:
            break;
    }
    return issues;
}

std::optional<hal::Bytes> enttecEncodeSendDmx(std::span<const std::uint8_t> slots,
                                              std::uint8_t startCode, std::string* error) {
    if (slots.empty() || slots.size() > std::size_t(hal::kDmxChannels)) {
        if (error) *error = "Send DMX needs 1..512 slots";
        return std::nullopt;
    }
    hal::Bytes payload;
    payload.reserve(slots.size() + 1);
    payload.push_back(startCode);
    payload.insert(payload.end(), slots.begin(), slots.end());
    return hal::enttecProBuild(hal::EnttecProLabel::SendDmxPacket, payload, error);
}

hal::Bytes enttecEncodeReceiveOnChange(bool on) {
    const std::array<std::uint8_t, 1> data{std::uint8_t(on ? 1 : 0)};
    return *hal::enttecProBuild(hal::EnttecProLabel::ReceiveDmxOnChange, data);
}

std::optional<ReceivedDmx> enttecDecodeReceivedDmx(std::span<const std::uint8_t> payload,
                                                   std::string* error) {
    if (payload.size() < 2) {
        if (error) *error = "Received DMX payload needs status + start code";
        return std::nullopt;
    }
    if (payload.size() > 514) {
        if (error) *error = "Received DMX payload too large";
        return std::nullopt;
    }
    ReceivedDmx r;
    r.queueOverflow = (payload[0] & 0x01) != 0;
    r.receiveOverrun = (payload[0] & 0x02) != 0;
    r.startCode = payload[1];
    r.data.assign(payload.begin() + 2, payload.end());
    return r;
}

hal::Bytes enttecEncodeReceivedDmx(const ReceivedDmx& r) {
    hal::Bytes payload;
    payload.reserve(r.data.size() + 2);
    payload.push_back(std::uint8_t((r.queueOverflow ? 0x01 : 0) |
                                   (r.receiveOverrun ? 0x02 : 0)));
    payload.push_back(r.startCode);
    payload.insert(payload.end(), r.data.begin(), r.data.end());
    return *hal::enttecProBuild(hal::EnttecProLabel::ReceivedDmxPacket, payload);
}

// --- streaming parser -------------------------------------------------------

const char* parserErrorKindName(ParserErrorKind k) {
    switch (k) {
        case ParserErrorKind::GarbageSkipped: return "garbage-skipped";
        case ParserErrorKind::OversizeLength: return "oversize-length";
        case ParserErrorKind::BadTerminator: return "bad-terminator";
    }
    return "garbage-skipped";
}

void EnttecProStreamParser::reset() {
    buffer_.clear();
    pendingGarbage_ = 0;
    stats_ = {};
}

std::vector<ParserEvent> EnttecProStreamParser::feed(std::span<const std::uint8_t> bytes) {
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
    std::vector<ParserEvent> events;
    while (!buffer_.empty()) {
        // Resync: skip everything before the next start delimiter.
        if (buffer_.front() != kEnttecProStart) {
            const auto it = std::find(buffer_.begin(), buffer_.end(), kEnttecProStart);
            const std::size_t skipped = std::size_t(it - buffer_.begin());
            // Coalesce: one GarbageSkipped event per run, emitted when
            // the next start delimiter shows up (feeds may split runs).
            pendingGarbage_ += skipped;
            stats_.garbageBytes += skipped;
            buffer_.erase(buffer_.begin(), it);
            continue;
        }
        if (pendingGarbage_ > 0) {
            ParserEvent ev;
            ev.isMessage = false;
            ev.error = ParserErrorKind::GarbageSkipped;
            ev.errorBytes = pendingGarbage_;
            events.push_back(ev);
            ++stats_.resyncs;
            pendingGarbage_ = 0;
        }
        if (buffer_.size() < 4) break;  // need label + length
        const std::size_t len = std::size_t(buffer_[2]) | (std::size_t(buffer_[3]) << 8);
        if (len > maxPayload_) {
            ParserEvent ev;
            ev.isMessage = false;
            ev.error = ParserErrorKind::OversizeLength;
            ev.errorBytes = len;
            events.push_back(ev);
            ++stats_.oversizeLengths;
            ++stats_.resyncs;
            buffer_.erase(buffer_.begin());  // drop the false start, rescan
            continue;
        }
        if (buffer_.size() < 4 + len + 1) break;  // wait for payload + terminator
        if (buffer_[4 + len] != kEnttecProEnd) {
            ParserEvent ev;
            ev.isMessage = false;
            ev.error = ParserErrorKind::BadTerminator;
            ev.errorBytes = len;
            events.push_back(ev);
            ++stats_.badTerminators;
            ++stats_.resyncs;
            buffer_.erase(buffer_.begin());
            continue;
        }
        ParserEvent ev;
        ev.isMessage = true;
        ev.message.label = hal::EnttecProLabel(buffer_[1]);
        ev.message.data.assign(buffer_.begin() + 4, buffer_.begin() + 4 + std::ptrdiff_t(len));
        if (!enttecLabelInfo(buffer_[1])) ++stats_.unknownLabels;
        ++stats_.messages;
        events.push_back(std::move(ev));
        buffer_.erase(buffer_.begin(), buffer_.begin() + 4 + std::ptrdiff_t(len) + 1);
    }
    return events;
}

// --- mock widget ------------------------------------------------------------

hal::Bytes MockEnttecProDevice::handle(std::span<const std::uint8_t> hostBytes) {
    hal::Bytes reply;
    for (const ParserEvent& ev : parser_.feed(hostBytes)) {
        if (!ev.isMessage) continue;
        const hal::EnttecProMessage& m = ev.message;
        ++stats_.messagesHandled;
        const auto issues = validateEnttecMessage(m);
        const bool dangerous = enttecLabelInfo(std::uint8_t(m.label)) &&
                               enttecLabelInfo(std::uint8_t(m.label))->dangerous;
        if (dangerous) {
            ++stats_.refusedDangerous;
            continue;  // firmware labels: silently refused, state untouched
        }
        if (!enttecLabelInfo(std::uint8_t(m.label))) ++stats_.unknownLabels;
        if (hal2::hasErrors(issues)) {
            ++stats_.invalidMessages;
            continue;
        }
        switch (m.label) {
            case hal::EnttecProLabel::GetWidgetParameters: {
                ++stats_.parameterQueries;
                const std::array<std::uint8_t, 5> data{
                    std::uint8_t(params_.firmwareVersion & 0xFF),
                    std::uint8_t(params_.firmwareVersion >> 8),
                    params_.breakTime, params_.mabTime, params_.refreshRate};
                const auto framed = hal::enttecProBuild(m.label, data);
                reply.insert(reply.end(), framed->begin(), framed->end());
                break;
            }
            case hal::EnttecProLabel::SetWidgetParameters:
                ++stats_.parameterSets;
                params_.breakTime = m.data[2];
                params_.mabTime = m.data[3];
                params_.refreshRate = m.data[4];
                break;
            case hal::EnttecProLabel::GetWidgetSerialNumber: {
                ++stats_.serialQueries;
                const std::array<std::uint8_t, 4> data{
                    std::uint8_t(serialNumber_ & 0xFF),
                    std::uint8_t((serialNumber_ >> 8) & 0xFF),
                    std::uint8_t((serialNumber_ >> 16) & 0xFF),
                    std::uint8_t((serialNumber_ >> 24) & 0xFF)};
                const auto framed = hal::enttecProBuild(m.label, data);
                reply.insert(reply.end(), framed->begin(), framed->end());
                break;
            }
            case hal::EnttecProLabel::SendDmxPacket:
                ++stats_.dmxFramesReceived;
                lastStartCode_ = m.data[0];
                lastSlots_.assign(m.data.begin() + 1, m.data.end());
                break;
            case hal::EnttecProLabel::ReceiveDmxOnChange:
                receiveOnChange_ = m.data[0] != 0;
                lastInjected_.reset();
                break;
            case hal::EnttecProLabel::SendRdmPacket:
            case hal::EnttecProLabel::SendRdmDiscovery: {
                if (m.label == hal::EnttecProLabel::SendRdmPacket)
                    ++stats_.rdmPacketsReceived;
                else
                    ++stats_.rdmDiscoveryReceived;
                rdmSent_.push_back(m.data);
                if (!rdmReplies_.empty()) {
                    const auto framed = hal::enttecProBuild(m.label, rdmReplies_.front());
                    rdmReplies_.erase(rdmReplies_.begin());
                    reply.insert(reply.end(), framed->begin(), framed->end());
                }
                break;
            }
            default:
                break;  // widget-to-host labels from a host: counted, ignored
        }
    }
    return reply;
}

hal::Bytes MockEnttecProDevice::injectReceivedDmx(const ReceivedDmx& r) {
    if (receiveOnChange_ && lastInjected_ && lastInjected_->startCode == r.startCode &&
        lastInjected_->data == r.data)
        return {};  // unchanged frame suppressed in on-change mode
    lastInjected_ = r;
    return enttecEncodeReceivedDmx(r);
}

}  // namespace lumen::hal3
