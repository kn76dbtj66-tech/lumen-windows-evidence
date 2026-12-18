// LUMEN Surface Protocol codec. See protocol.hpp + docs/SURFACE_PROTOCOL.md.
// Encode/decode/validate only — no sockets, no HID devices, no hardware.
#include "lumen/surface/protocol.hpp"

#include <algorithm>
#include <cstring>

namespace lumen::surface::protocol {
namespace {

bool fail(std::string* error, const char* msg) {
    if (error) *error = msg;
    return false;
}

// Little-endian writers/readers with bounds checking (fail closed).
void put8(Bytes& b, std::uint8_t v) { b.push_back(v); }
void put16(Bytes& b, std::uint16_t v) {
    b.push_back(std::uint8_t(v & 0xFF));
    b.push_back(std::uint8_t(v >> 8));
}
void put32(Bytes& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(std::uint8_t((v >> (8 * i)) & 0xFF));
}
void put64(Bytes& b, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(std::uint8_t((v >> (8 * i)) & 0xFF));
}
void putStr(Bytes& b, const std::string& s) {  // u8 length-prefixed, truncated
    const std::size_t n = std::min<std::size_t>(s.size(), 255);
    put8(b, std::uint8_t(n));
    b.insert(b.end(), s.begin(), s.begin() + std::ptrdiff_t(n));
}
void putValue01(Bytes& b, double v) {  // fixed point 0..65535
    put16(b, std::uint16_t(clamp01(v) * 65535.0 + 0.5));
}

struct Reader {
    std::span<const std::uint8_t> p;
    std::size_t off = 0;
    bool ok = true;
    std::uint8_t u8() {
        if (off + 1 > p.size()) { ok = false; return 0; }
        return p[off++];
    }
    std::uint16_t u16() {
        if (off + 2 > p.size()) { ok = false; return 0; }
        const std::uint16_t v = std::uint16_t(p[off] | (p[off + 1] << 8));
        off += 2;
        return v;
    }
    std::int32_t i32() {
        if (off + 4 > p.size()) { ok = false; return 0; }
        std::uint32_t v = 0;
        for (int i = 0; i < 4; ++i) v |= std::uint32_t(p[off + i]) << (8 * i);
        off += 4;
        return std::int32_t(v);
    }
    std::uint64_t u64() {
        if (off + 8 > p.size()) { ok = false; return 0; }
        std::uint64_t v = 0;
        for (int i = 0; i < 8; ++i) v |= std::uint64_t(p[off + i]) << (8 * i);
        off += 8;
        return v;
    }
    std::string str() {
        const std::size_t n = u8();
        if (!ok || off + n > p.size()) { ok = false; return {}; }
        std::string s(reinterpret_cast<const char*>(p.data() + off), n);
        off += n;
        return s;
    }
    double value01() { return u16() / 65535.0; }
    bool done() const { return ok && off == p.size(); }
};

std::uint8_t capabilityFlags(const SurfaceCapabilities& c) {
    std::uint8_t f = 0;
    if (c.usbHid) f |= 0x01;
    if (c.ethernet) f |= 0x02;
    if (c.motorFaders) f |= 0x04;
    if (c.displays) f |= 0x08;
    if (c.ledRings) f |= 0x10;
    if (c.touchSense) f |= 0x20;
    if (c.backlightRgb) f |= 0x40;
    return f;
}
SurfaceCapabilities capabilitiesFromFlags(std::uint8_t f, int maxBanks) {
    SurfaceCapabilities c;
    c.usbHid = f & 0x01;
    c.ethernet = f & 0x02;
    c.motorFaders = f & 0x04;
    c.displays = f & 0x08;
    c.ledRings = f & 0x10;
    c.touchSense = f & 0x20;
    c.backlightRgb = f & 0x40;
    c.maxBanks = maxBanks;
    return c;
}

constexpr char kMagic[4] = {'L', 'M', 'S', 'P'};

}  // namespace

std::string Version::toString() const {
    return std::to_string(major) + "." + std::to_string(minor);
}
std::optional<Version> negotiate(Version a, Version b) {
    if (a.major != b.major || a.major == 0) return std::nullopt;
    return Version{a.major, std::min(a.minor, b.minor)};
}

const char* messageTypeName(MessageType t) {
    switch (t) {
        case MessageType::Hello: return "hello";
        case MessageType::HelloAck: return "hello-ack";
        case MessageType::DescriptorRequest: return "descriptor-request";
        case MessageType::Descriptor: return "descriptor";
        case MessageType::ControlEvent: return "control-event";
        case MessageType::Feedback: return "feedback";
        case MessageType::Ping: return "ping";
        case MessageType::Pong: return "pong";
        case MessageType::Ack: return "ack";
        case MessageType::Nack: return "nack";
        case MessageType::Heartbeat: return "heartbeat";
        case MessageType::Error: return "error";
        case MessageType::Goodbye: return "goodbye";
    }
    return "unknown";
}
const char* errorCodeName(ErrorCode c) {
    switch (c) {
        case ErrorCode::None: return "none";
        case ErrorCode::VersionMismatch: return "version-mismatch";
        case ErrorCode::UnknownMessage: return "unknown-message";
        case ErrorCode::MalformedPayload: return "malformed-payload";
        case ErrorCode::UnknownControl: return "unknown-control";
        case ErrorCode::PayloadTooLarge: return "payload-too-large";
        case ErrorCode::NotReady: return "not-ready";
        case ErrorCode::Internal: return "internal";
    }
    return "unknown";
}

std::uint16_t crc16Ccitt(std::span<const std::uint8_t> data) {
    std::uint16_t crc = 0xFFFF;
    for (std::uint8_t byte : data) {
        crc ^= std::uint16_t(byte) << 8;
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x8000) ? std::uint16_t((crc << 1) ^ 0x1021)
                                 : std::uint16_t(crc << 1);
    }
    return crc;
}

std::optional<Bytes> encodeFrame(const Frame& f, std::string* error) {
    if (f.payload.size() > kMaxPayload) {
        fail(error, "payload exceeds LMSP maximum");
        return std::nullopt;
    }
    Bytes b;
    b.reserve(kHeaderSize + f.payload.size() + kCrcSize);
    b.insert(b.end(), kMagic, kMagic + 4);
    put8(b, f.version.major);
    put8(b, f.version.minor);
    put8(b, std::uint8_t(f.type));
    put8(b, f.flags);
    put16(b, f.sequence);
    put16(b, std::uint16_t(f.payload.size()));
    b.insert(b.end(), f.payload.begin(), f.payload.end());
    put16(b, crc16Ccitt(b));
    return b;
}

std::optional<Frame> decodeFrame(std::span<const std::uint8_t> bytes, std::string* error) {
    if (bytes.size() < kHeaderSize + kCrcSize) {
        fail(error, "frame too short");
        return std::nullopt;
    }
    if (std::memcmp(bytes.data(), kMagic, 4) != 0) {
        fail(error, "bad magic");
        return std::nullopt;
    }
    Frame f;
    f.version = Version{bytes[4], bytes[5]};
    if (f.version.major != kProtocolVersion.major) {
        fail(error, "unsupported protocol major version");
        return std::nullopt;
    }
    const auto type = bytes[6];
    if (type < 1 || type > 13) {
        fail(error, "unknown message type");
        return std::nullopt;
    }
    f.type = MessageType(type);
    f.flags = bytes[7];
    f.sequence = std::uint16_t(bytes[8] | (bytes[9] << 8));
    const std::size_t len = std::size_t(bytes[10] | (bytes[11] << 8));
    if (len > kMaxPayload) {
        fail(error, "payload too large");
        return std::nullopt;
    }
    if (bytes.size() != kHeaderSize + len + kCrcSize) {
        fail(error, "length mismatch");
        return std::nullopt;
    }
    const std::uint16_t want = std::uint16_t(
        bytes[kHeaderSize + len] | (bytes[kHeaderSize + len + 1] << 8));
    if (crc16Ccitt(bytes.first(kHeaderSize + len)) != want) {
        fail(error, "crc mismatch");
        return std::nullopt;
    }
    f.payload.assign(bytes.begin() + std::ptrdiff_t(kHeaderSize),
                     bytes.begin() + std::ptrdiff_t(kHeaderSize + len));
    return f;
}

std::vector<Frame> StreamParser::feed(std::span<const std::uint8_t> bytes) {
    buffer_.insert(buffer_.end(), bytes.begin(), bytes.end());
    std::vector<Frame> out;
    for (;;) {
        // Resynchronise on the magic.
        std::size_t pos = 0;
        bool found = false;
        if (buffer_.size() >= 4) {
            for (std::size_t i = 0; i + 4 <= buffer_.size(); ++i) {
                if (std::memcmp(buffer_.data() + i, kMagic, 4) == 0) {
                    pos = i;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            // Keep a possible partial magic tail, drop the rest.
            const std::size_t keep = std::min<std::size_t>(buffer_.size(), 3);
            stats_.bytesDropped += buffer_.size() - keep;
            buffer_.erase(buffer_.begin(),
                          buffer_.begin() + std::ptrdiff_t(buffer_.size() - keep));
            break;
        }
        if (pos > 0) {
            stats_.bytesDropped += pos;
            buffer_.erase(buffer_.begin(), buffer_.begin() + std::ptrdiff_t(pos));
        }
        if (buffer_.size() < kHeaderSize) break;  // wait for the header
        const std::size_t len = std::size_t(buffer_[10] | (buffer_[11] << 8));
        if (len > kMaxPayload) {
            ++stats_.oversizeFrames;
            stats_.bytesDropped += 4;  // skip this magic, resync after it
            buffer_.erase(buffer_.begin(), buffer_.begin() + 4);
            continue;
        }
        const std::size_t total = kHeaderSize + len + kCrcSize;
        if (buffer_.size() < total) break;  // wait for the rest
        std::string err;
        auto frame = decodeFrame(
            std::span<const std::uint8_t>(buffer_.data(), total), &err);
        if (frame) {
            ++stats_.frames;
            out.push_back(std::move(*frame));
        } else {
            if (err == "crc mismatch") ++stats_.crcErrors;
            stats_.bytesDropped += total;
        }
        buffer_.erase(buffer_.begin(), buffer_.begin() + std::ptrdiff_t(total));
    }
    return out;
}

// ---- payload codecs ---------------------------------------------------------
Bytes encodeHello(const HelloPayload& h) {
    Bytes b;
    put8(b, std::uint8_t(h.role));
    put8(b, h.version.major);
    put8(b, h.version.minor);
    put16(b, h.maxPayload);
    put8(b, capabilityFlags(h.capabilities));
    put8(b, std::uint8_t(std::clamp(h.capabilities.maxBanks, 1, 255)));
    putStr(b, h.model);
    putStr(b, h.serial);
    putStr(b, h.firmware);
    return b;
}
std::optional<HelloPayload> decodeHello(std::span<const std::uint8_t> p, std::string* error) {
    Reader r{p};
    HelloPayload h;
    const auto role = r.u8();
    if (role > 1) { fail(error, "bad role"); return std::nullopt; }
    h.role = Role(role);
    h.version = Version{r.u8(), r.u8()};
    h.maxPayload = r.u16();
    const std::uint8_t flags = r.u8();
    const int banks = r.u8();
    h.capabilities = capabilitiesFromFlags(flags, banks);
    h.model = r.str();
    h.serial = r.str();
    h.firmware = r.str();
    if (!r.done()) { fail(error, "malformed hello"); return std::nullopt; }
    return h;
}

Bytes encodeEvent(const ControlEvent& e) {
    Bytes b;
    put16(b, e.controlId);
    put8(b, std::uint8_t(e.kind));
    put32(b, std::uint32_t(e.delta));
    putValue01(b, e.value01);
    put8(b, e.pressed ? 1 : 0);
    put64(b, e.timestampUs);
    return b;
}
std::optional<ControlEvent> decodeEvent(std::span<const std::uint8_t> p, std::string* error) {
    Reader r{p};
    ControlEvent e;
    e.controlId = r.u16();
    const auto kind = r.u8();
    if (kind < 1 || kind > 8) { fail(error, "bad event kind"); return std::nullopt; }
    e.kind = EventKind(kind);
    e.delta = r.i32();
    e.value01 = r.value01();
    e.pressed = r.u8() != 0;
    e.timestampUs = r.u64();
    if (!r.done()) { fail(error, "malformed event"); return std::nullopt; }
    return e;
}

Bytes encodeFeedback(const FeedbackCommand& f) {
    Bytes b;
    put16(b, f.controlId);
    put8(b, std::uint8_t(f.kind));
    putValue01(b, f.value01);
    put8(b, f.on ? 1 : 0);
    put8(b, f.red); put8(b, f.green); put8(b, f.blue);
    put8(b, std::uint8_t(std::clamp(f.line, 0, 255)));
    putStr(b, f.text);
    return b;
}
std::optional<FeedbackCommand> decodeFeedback(std::span<const std::uint8_t> p,
                                              std::string* error) {
    Reader r{p};
    FeedbackCommand f;
    f.controlId = r.u16();
    const auto kind = r.u8();
    if (kind < 1 || kind > 6) { fail(error, "bad feedback kind"); return std::nullopt; }
    f.kind = FeedbackKind(kind);
    f.value01 = r.value01();
    f.on = r.u8() != 0;
    f.red = r.u8(); f.green = r.u8(); f.blue = r.u8();
    f.line = r.u8();
    f.text = r.str();
    if (!r.done()) { fail(error, "malformed feedback"); return std::nullopt; }
    return f;
}

Bytes encodeDescriptor(const SurfaceDescriptor& d) {
    Bytes b;
    putStr(b, d.vendor);
    putStr(b, d.model);
    putStr(b, d.serial);
    putStr(b, d.firmware);
    put16(b, d.vid);
    put16(b, d.pid);
    put8(b, capabilityFlags(d.capabilities));
    put8(b, std::uint8_t(std::clamp(d.capabilities.maxBanks, 1, 255)));
    put16(b, std::uint16_t(d.controls.size()));
    for (const auto& c : d.controls) {
        put16(b, c.id);
        put8(b, std::uint8_t(c.kind));
        putStr(b, c.name);
        put8(b, std::uint8_t(std::clamp(c.index, 0, 255)));
        put8(b, std::uint8_t(std::clamp(c.bank + 1, 0, 255)));  // -1 -> 0
        std::uint8_t flags = 0;
        if (c.hasPush) flags |= 0x01;
        if (c.hasTouch) flags |= 0x02;
        if (c.hasLed) flags |= 0x04;
        if (c.hasRing) flags |= 0x08;
        if (c.motorized) flags |= 0x10;
        put8(b, flags);
        put8(b, std::uint8_t(c.buttonBehavior));
        put8(b, std::uint8_t(std::clamp(c.resolutionBits, 0, 255)));
        put8(b, std::uint8_t(std::clamp(c.detentsPerRev, 0, 255)));
        put8(b, std::uint8_t(std::clamp(c.displayCols, 0, 255)));
        put8(b, std::uint8_t(std::clamp(c.displayRows, 0, 255)));
    }
    return b;
}
std::optional<SurfaceDescriptor> decodeDescriptor(std::span<const std::uint8_t> p,
                                                  std::string* error) {
    Reader r{p};
    SurfaceDescriptor d;
    d.vendor = r.str();
    d.model = r.str();
    d.serial = r.str();
    d.firmware = r.str();
    d.vid = r.u16();
    d.pid = r.u16();
    const std::uint8_t capFlags = r.u8();
    const int banks = r.u8();
    d.capabilities = capabilitiesFromFlags(capFlags, banks);
    const std::size_t count = r.u16();
    if (!r.ok || count > 1024) { fail(error, "malformed descriptor"); return std::nullopt; }
    for (std::size_t i = 0; i < count; ++i) {
        ControlDescriptor c;
        c.id = r.u16();
        const auto kind = r.u8();
        if (kind < 1 || kind > 8) { fail(error, "bad control kind"); return std::nullopt; }
        c.kind = ControlKind(kind);
        c.name = r.str();
        c.index = r.u8();
        c.bank = int(r.u8()) - 1;
        const std::uint8_t flags = r.u8();
        c.hasPush = flags & 0x01;
        c.hasTouch = flags & 0x02;
        c.hasLed = flags & 0x04;
        c.hasRing = flags & 0x08;
        c.motorized = flags & 0x10;
        const auto behavior = r.u8();
        if (behavior > 2) { fail(error, "bad button behavior"); return std::nullopt; }
        c.buttonBehavior = ButtonBehavior(behavior);
        c.resolutionBits = r.u8();
        c.detentsPerRev = r.u8();
        c.displayCols = r.u8();
        c.displayRows = r.u8();
        if (!r.ok) { fail(error, "truncated descriptor"); return std::nullopt; }
        d.controls.push_back(std::move(c));
    }
    if (!r.done()) { fail(error, "malformed descriptor"); return std::nullopt; }
    std::string why;
    if (!d.validate(&why)) { fail(error, why.c_str()); return std::nullopt; }
    return d;
}

Bytes encodePing(std::uint64_t timestampUs) {
    Bytes b;
    put64(b, timestampUs);
    return b;
}
std::optional<std::uint64_t> decodePing(std::span<const std::uint8_t> p) {
    Reader r{p};
    const std::uint64_t v = r.u64();
    if (!r.done()) return std::nullopt;
    return v;
}
Bytes encodeAck(std::uint16_t sequence) {
    Bytes b;
    put16(b, sequence);
    return b;
}
Bytes encodeError(ErrorCode code, const std::string& text) {
    Bytes b;
    put8(b, std::uint8_t(code));
    putStr(b, text);
    return b;
}

Frame helloFrame(const HelloPayload& h) {
    Frame f;
    f.type = MessageType::Hello;
    f.version = h.version;
    f.payload = encodeHello(h);
    return f;
}
Frame eventFrame(const ControlEvent& e) {
    Frame f;
    f.type = MessageType::ControlEvent;
    f.payload = encodeEvent(e);
    return f;
}
Frame feedbackFrame(const FeedbackCommand& fb) {
    Frame f;
    f.type = MessageType::Feedback;
    f.payload = encodeFeedback(fb);
    return f;
}

// ---- HID framing -------------------------------------------------------------
std::vector<Bytes> hidFragment(std::span<const std::uint8_t> frameBytes,
                               std::uint8_t reportId) {
    std::vector<Bytes> out;
    if (frameBytes.empty()) return out;
    const std::size_t count =
        (frameBytes.size() + kHidFragmentCapacity - 1) / kHidFragmentCapacity;
    if (count > 255) return out;  // cannot address fragments: refuse
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t off = i * kHidFragmentCapacity;
        const std::size_t n = std::min(kHidFragmentCapacity, frameBytes.size() - off);
        Bytes report(kHidReportSize, 0);
        report[0] = reportId;
        report[1] = std::uint8_t(i);
        report[2] = std::uint8_t(count);
        report[3] = std::uint8_t(n);
        std::memcpy(report.data() + 4, frameBytes.data() + off, n);
        out.push_back(std::move(report));
    }
    return out;
}

std::optional<Bytes> HidReassembler::feed(std::span<const std::uint8_t> report) {
    auto reject = [&]() -> std::optional<Bytes> {
        ++rejected_;
        partial_.clear();
        expected_ = 0;
        total_ = 0;
        return std::nullopt;
    };
    if (report.size() != kHidReportSize) return reject();
    const std::uint8_t index = report[1];
    const std::uint8_t count = report[2];
    const std::size_t n = report[3];
    if (count == 0 || index >= count || n == 0 || n > kHidFragmentCapacity)
        return reject();
    if (index == 0) {  // start of a new frame (abandons any partial)
        partial_.clear();
        total_ = count;
        expected_ = 0;
    }
    if (count != total_ || index != expected_) return reject();
    partial_.insert(partial_.end(), report.begin() + 4,
                    report.begin() + 4 + std::ptrdiff_t(n));
    ++expected_;
    if (index + 1 == count) {
        Bytes done = std::move(partial_);
        partial_.clear();
        expected_ = 0;
        total_ = 0;
        return done;
    }
    return std::nullopt;
}

// ---- Ethernet ----------------------------------------------------------------
bool fitsUdpDatagram(std::size_t frameBytes) { return frameBytes <= kMaxUdpDatagram; }

Bytes encodeDiscovery(const DiscoveryBeacon& b) {
    Bytes out;
    const char magic[9] = {'L', 'M', 'S', 'P', '-', 'D', 'I', 'S', 'C'};
    out.insert(out.end(), magic, magic + 9);
    put8(out, b.version.major);
    put8(out, b.version.minor);
    put16(out, b.sessionPort);
    putStr(out, b.model);
    putStr(out, b.serial);
    return out;
}
std::optional<DiscoveryBeacon> decodeDiscovery(std::span<const std::uint8_t> p,
                                               std::string* error) {
    if (p.size() < 9 || std::memcmp(p.data(), "LMSP-DISC", 9) != 0) {
        fail(error, "bad discovery magic");
        return std::nullopt;
    }
    Reader r{p.subspan(9)};
    DiscoveryBeacon b;
    b.version = Version{r.u8(), r.u8()};
    b.sessionPort = r.u16();
    b.model = r.str();
    b.serial = r.str();
    if (!r.done()) { fail(error, "malformed discovery beacon"); return std::nullopt; }
    return b;
}

// ---- transport + session ------------------------------------------------------
bool MemoryTransport::send(std::span<const std::uint8_t> bytes) {
    sent_.emplace_back(bytes.begin(), bytes.end());
    return true;
}
std::size_t MemoryTransport::bytesSent() const {
    std::size_t n = 0;
    for (const auto& s : sent_) n += s.size();
    return n;
}

const char* sessionStateName(SessionState s) {
    switch (s) {
        case SessionState::Disconnected: return "disconnected";
        case SessionState::Handshaking: return "handshaking";
        case SessionState::Ready: return "ready";
        case SessionState::Closed: return "closed";
    }
    return "unknown";
}

SurfaceSession::SurfaceSession(Role role, HelloPayload localHello)
    : role_(role), local_(std::move(localHello)) {
    local_.role = role;
}

Frame SurfaceSession::startHandshake(std::uint64_t nowMs) {
    state_ = SessionState::Handshaking;
    negotiated_.reset();
    peer_.reset();
    lastSeenMs_ = nowMs;
    lastHeartbeatMs_ = nowMs;
    Frame f = helloFrame(local_);
    f.sequence = nextSequence();
    return f;
}

std::vector<Frame> SurfaceSession::onFrame(const Frame& f, std::uint64_t nowMs) {
    ++received_;
    lastSeenMs_ = nowMs;
    std::vector<Frame> replies;
    auto reply = [&](MessageType type, Bytes payload) {
        Frame r;
        r.type = type;
        r.version = negotiated_.value_or(kProtocolVersion);
        r.sequence = nextSequence();
        r.payload = std::move(payload);
        replies.push_back(std::move(r));
    };
    switch (f.type) {
        case MessageType::Hello: {
            auto hello = decodeHello(f.payload);
            if (!hello) {
                ++errors_;
                reply(MessageType::Error,
                      encodeError(ErrorCode::MalformedPayload, "bad hello"));
                break;
            }
            auto negotiated = negotiate(local_.version, hello->version);
            if (!negotiated) {
                ++errors_;
                state_ = SessionState::Disconnected;
                reply(MessageType::Error,
                      encodeError(ErrorCode::VersionMismatch,
                                  "peer " + hello->version.toString() + " vs local " +
                                      local_.version.toString()));
                break;
            }
            peer_ = *hello;
            negotiated_ = negotiated;
            state_ = SessionState::Ready;
            HelloPayload ack = local_;
            ack.version = *negotiated;
            reply(MessageType::HelloAck, encodeHello(ack));
            break;
        }
        case MessageType::HelloAck: {
            auto hello = decodeHello(f.payload);
            if (!hello || !negotiate(local_.version, hello->version)) {
                ++errors_;
                state_ = SessionState::Disconnected;
                break;
            }
            peer_ = *hello;
            negotiated_ = hello->version;
            state_ = SessionState::Ready;
            break;
        }
        case MessageType::Ping:
            reply(MessageType::Pong, f.payload);
            break;
        case MessageType::Goodbye:
            state_ = SessionState::Closed;
            break;
        case MessageType::Error:
            ++errors_;
            break;
        default:
            if (state_ != SessionState::Ready) {
                ++errors_;
                reply(MessageType::Nack,
                      Bytes{std::uint8_t(f.sequence & 0xFF),
                            std::uint8_t(f.sequence >> 8),
                            std::uint8_t(ErrorCode::NotReady)});
            }
            break;
    }
    if ((f.flags & kFlagAckRequested) && f.type != MessageType::Ack &&
        f.type != MessageType::Nack)
        reply(MessageType::Ack, encodeAck(f.sequence));
    return replies;
}

Frame SurfaceSession::goodbye() {
    state_ = SessionState::Closed;
    Frame f;
    f.type = MessageType::Goodbye;
    f.version = negotiated_.value_or(kProtocolVersion);
    f.sequence = nextSequence();
    return f;
}
bool SurfaceSession::heartbeatDue(std::uint64_t nowMs) const {
    return state_ == SessionState::Ready && nowMs - lastHeartbeatMs_ >= kHeartbeatMs;
}
bool SurfaceSession::peerAlive(std::uint64_t nowMs) const {
    return state_ == SessionState::Ready && nowMs - lastSeenMs_ <= kTimeoutMs;
}
Frame SurfaceSession::heartbeat(std::uint64_t nowMs) {
    lastHeartbeatMs_ = nowMs;
    Frame f;
    f.type = MessageType::Heartbeat;
    f.version = negotiated_.value_or(kProtocolVersion);
    f.sequence = nextSequence();
    return f;
}

}  // namespace lumen::surface::protocol
