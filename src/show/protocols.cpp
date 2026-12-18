// LUMEN virtual protocol codecs. See protocols.hpp.
// SAFETY: encode/decode/validate + in-memory loopback only. No sockets,
// no sendto/connect/bind, no hardware. TransmitGuard always refuses.
#include "lumen/show/protocols.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace lumen::show {
namespace {
bool fail(std::string* error, const char* msg) {
    if (error) *error = msg;
    return false;
}
void put16be(Bytes& b, std::uint16_t v) {
    b.push_back(std::uint8_t(v >> 8));
    b.push_back(std::uint8_t(v));
}
std::uint16_t get16be(std::span<const std::uint8_t> b, std::size_t off) {
    return std::uint16_t((b[off] << 8) | b[off + 1]);
}
}  // namespace

// ---- Art-Net ArtDMX -----------------------------------------------------------
std::optional<Bytes> artDmxEncode(const ArtDmxPacket& p, std::string* error) {
    if (p.data.size() < 2 || p.data.size() > 512 || p.data.size() % 2 != 0) {
        fail(error, "ArtDMX data length must be even, 2..512");
        return std::nullopt;
    }
    if (p.portAddress > 0x7FFF) { fail(error, "port address is 15-bit"); return std::nullopt; }
    Bytes b = {'A', 'r', 't', '-', 'N', 'e', 't', 0,
               0x00, 0x50,              // OpDmx 0x5000, little-endian
               0x00, 14,                // protocol version 14, big-endian
               p.sequence, p.physical,
               std::uint8_t(p.portAddress & 0xFF),
               std::uint8_t((p.portAddress >> 8) & 0x7F)};
    put16be(b, std::uint16_t(p.data.size()));
    b.insert(b.end(), p.data.begin(), p.data.end());
    return b;
}

std::optional<ArtDmxPacket> artDmxDecode(std::span<const std::uint8_t> b, std::string* error) {
    if (b.size() < 18) { fail(error, "packet too short"); return std::nullopt; }
    if (std::memcmp(b.data(), "Art-Net\0", 8) != 0) { fail(error, "bad Art-Net ID"); return std::nullopt; }
    if (b[8] != 0x00 || b[9] != 0x50) { fail(error, "not OpDmx"); return std::nullopt; }
    if (get16be(b, 10) < 14) { fail(error, "protocol version < 14"); return std::nullopt; }
    const std::uint16_t len = get16be(b, 16);
    if (len < 2 || len > 512 || len % 2 != 0) { fail(error, "bad data length"); return std::nullopt; }
    if (b.size() < 18u + len) { fail(error, "truncated data"); return std::nullopt; }
    ArtDmxPacket p;
    p.sequence = b[12];
    p.physical = b[13];
    p.portAddress = std::uint16_t(b[14] | ((b[15] & 0x7F) << 8));
    p.data.assign(b.begin() + 18, b.begin() + 18 + len);
    return p;
}

// ---- sACN / E1.31 ---------------------------------------------------------------
std::optional<Bytes> sacnEncode(const SacnPacket& p, std::string* error) {
    if (p.universe < 1 || p.universe > 63999) { fail(error, "universe 1..63999"); return std::nullopt; }
    if (p.priority > 200) { fail(error, "priority 0..200"); return std::nullopt; }
    if (p.data.empty() || p.data.size() > 512) { fail(error, "data 1..512"); return std::nullopt; }
    if (p.sourceName.size() > 63) { fail(error, "source name > 63 chars"); return std::nullopt; }
    const std::size_t total = 126 + p.data.size();
    Bytes b;
    b.reserve(total);
    put16be(b, 0x0010);                       // preamble
    put16be(b, 0x0000);                       // post-amble
    const char* acn = "ASC-E1.17\0\0\0";
    b.insert(b.end(), acn, acn + 12);
    put16be(b, std::uint16_t(0x7000 | (total - 16)));   // root flags+length
    b.insert(b.end(), {0, 0, 0, 4});                    // root vector
    b.insert(b.end(), p.cid.begin(), p.cid.end());
    put16be(b, std::uint16_t(0x7000 | (total - 38)));   // framing flags+length
    b.insert(b.end(), {0, 0, 0, 2});                    // framing vector
    for (int i = 0; i < 64; ++i)
        b.push_back(i < int(p.sourceName.size()) ? std::uint8_t(p.sourceName[i]) : 0);
    b.push_back(p.priority);
    put16be(b, p.syncAddress);
    b.push_back(p.sequence);
    b.push_back(p.options);
    put16be(b, p.universe);
    put16be(b, std::uint16_t(0x7000 | (total - 115)));  // DMP flags+length
    b.push_back(0x02);                                  // DMP vector
    b.push_back(0xA1);                                  // address/data type
    put16be(b, 0);                                      // first property address
    put16be(b, 1);                                      // address increment
    put16be(b, std::uint16_t(p.data.size() + 1));       // property value count
    b.push_back(p.startCode);
    b.insert(b.end(), p.data.begin(), p.data.end());
    return b;
}

std::optional<SacnPacket> sacnDecode(std::span<const std::uint8_t> b, std::string* error) {
    if (b.size() < 126) { fail(error, "packet too short"); return std::nullopt; }
    if (get16be(b, 0) != 0x0010 || get16be(b, 2) != 0) { fail(error, "bad preamble"); return std::nullopt; }
    if (std::memcmp(b.data() + 4, "ASC-E1.17\0\0\0", 12) != 0) { fail(error, "bad ACN identifier"); return std::nullopt; }
    auto checkFlagsLen = [&](std::size_t off, std::size_t base) {
        const std::uint16_t fl = get16be(b, off);
        return (fl >> 12) == 0x7 && std::size_t(fl & 0x0FFF) == b.size() - base;
    };
    if (!checkFlagsLen(16, 16)) { fail(error, "bad root length"); return std::nullopt; }
    if (b[18] != 0 || b[19] != 0 || b[20] != 0 || b[21] != 4) { fail(error, "bad root vector"); return std::nullopt; }
    if (!checkFlagsLen(38, 38)) { fail(error, "bad framing length"); return std::nullopt; }
    if (b[40] != 0 || b[41] != 0 || b[42] != 0 || b[43] != 2) { fail(error, "bad framing vector"); return std::nullopt; }
    if (!checkFlagsLen(115, 115)) { fail(error, "bad DMP length"); return std::nullopt; }
    if (b[117] != 0x02 || b[118] != 0xA1) { fail(error, "bad DMP vector/type"); return std::nullopt; }
    const std::uint16_t propCount = get16be(b, 123);
    if (propCount < 1 || propCount > 513 || 125u + propCount != b.size()) {
        fail(error, "bad property value count");
        return std::nullopt;
    }
    SacnPacket p;
    std::copy(b.begin() + 22, b.begin() + 38, p.cid.begin());
    const char* name = reinterpret_cast<const char*>(b.data() + 44);
    p.sourceName.assign(name, strnlen(name, 64));
    p.priority = b[108];
    if (p.priority > 200) { fail(error, "priority > 200"); return std::nullopt; }
    p.syncAddress = get16be(b, 109);
    p.sequence = b[111];
    p.options = b[112];
    p.universe = get16be(b, 113);
    if (p.universe < 1 || p.universe > 63999) { fail(error, "bad universe"); return std::nullopt; }
    p.startCode = b[125];
    p.data.assign(b.begin() + 126, b.end());
    return p;
}

std::string sacnMulticastAddress(std::uint16_t universe) {
    return "239.255." + std::to_string(universe >> 8) + "." + std::to_string(universe & 0xFF);
}

// ---- RDM ------------------------------------------------------------------------
std::string RdmUid::toString() const {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04X:%08X", manufacturer, device);
    return buf;
}
std::uint16_t rdmChecksum(std::span<const std::uint8_t> bytes) {
    std::uint32_t sum = 0;
    for (auto x : bytes) sum += x;
    return std::uint16_t(sum & 0xFFFF);
}
namespace {
void putUid(Bytes& b, const RdmUid& u) {
    put16be(b, u.manufacturer);
    b.insert(b.end(), {std::uint8_t(u.device >> 24), std::uint8_t(u.device >> 16),
                       std::uint8_t(u.device >> 8), std::uint8_t(u.device)});
}
RdmUid getUid(std::span<const std::uint8_t> b, std::size_t off) {
    return RdmUid{get16be(b, off),
                  (std::uint32_t(b[off + 2]) << 24) | (std::uint32_t(b[off + 3]) << 16) |
                      (std::uint32_t(b[off + 4]) << 8) | b[off + 5]};
}
bool validCommandClass(std::uint8_t v) {
    return v == 0x10 || v == 0x11 || v == 0x20 || v == 0x21 || v == 0x30 || v == 0x31;
}
}  // namespace

std::optional<Bytes> rdmEncode(const RdmPacket& p, std::string* error) {
    if (p.parameterData.size() > 231) { fail(error, "parameter data > 231"); return std::nullopt; }
    Bytes b = {0xCC, 0x01, std::uint8_t(24 + p.parameterData.size())};
    putUid(b, p.destination);
    putUid(b, p.source);
    b.push_back(p.transaction);
    b.push_back(p.responseType);
    b.push_back(p.messageCount);
    put16be(b, p.subDevice);
    b.push_back(std::uint8_t(p.commandClass));
    put16be(b, p.pid);
    b.push_back(std::uint8_t(p.parameterData.size()));
    b.insert(b.end(), p.parameterData.begin(), p.parameterData.end());
    put16be(b, rdmChecksum(b));
    return b;
}

std::optional<RdmPacket> rdmDecode(std::span<const std::uint8_t> b, std::string* error) {
    if (b.size() < 26) { fail(error, "packet too short"); return std::nullopt; }
    if (b[0] != 0xCC || b[1] != 0x01) { fail(error, "bad RDM start codes"); return std::nullopt; }
    const std::size_t msgLen = b[2];
    if (msgLen < 24 || msgLen + 2 != b.size()) { fail(error, "bad message length"); return std::nullopt; }
    if (!validCommandClass(b[20])) { fail(error, "bad command class"); return std::nullopt; }
    const std::size_t pdl = b[23];
    if (24 + pdl != msgLen) { fail(error, "bad parameter data length"); return std::nullopt; }
    if (get16be(b, msgLen) != rdmChecksum(b.subspan(0, msgLen))) {
        fail(error, "checksum mismatch");
        return std::nullopt;
    }
    RdmPacket p;
    p.destination = getUid(b, 3);
    p.source = getUid(b, 9);
    p.transaction = b[15];
    p.responseType = b[16];
    p.messageCount = b[17];
    p.subDevice = get16be(b, 18);
    p.commandClass = RdmCommandClass(b[20]);
    p.pid = get16be(b, 21);
    p.parameterData.assign(b.begin() + 24, b.begin() + 24 + std::ptrdiff_t(pdl));
    return p;
}

// ---- MIDI -----------------------------------------------------------------------
namespace {
std::uint8_t statusFor(MidiKind k) {
    switch (k) {
        case MidiKind::NoteOff: return 0x80;
        case MidiKind::NoteOn: return 0x90;
        case MidiKind::PolyAftertouch: return 0xA0;
        case MidiKind::ControlChange: return 0xB0;
        case MidiKind::ProgramChange: return 0xC0;
        case MidiKind::ChannelAftertouch: return 0xD0;
        case MidiKind::PitchBend: return 0xE0;
    }
    return 0x90;
}
bool oneDataByte(std::uint8_t status) {
    return (status & 0xF0) == 0xC0 || (status & 0xF0) == 0xD0;
}
std::optional<MidiKind> kindFor(std::uint8_t status) {
    switch (status & 0xF0) {
        case 0x80: return MidiKind::NoteOff;
        case 0x90: return MidiKind::NoteOn;
        case 0xA0: return MidiKind::PolyAftertouch;
        case 0xB0: return MidiKind::ControlChange;
        case 0xC0: return MidiKind::ProgramChange;
        case 0xD0: return MidiKind::ChannelAftertouch;
        case 0xE0: return MidiKind::PitchBend;
        default: return std::nullopt;
    }
}
}  // namespace

std::optional<Bytes> midiEncode(const MidiMessage& m) {
    if (m.channel < 1 || m.channel > 16) return std::nullopt;
    const std::uint8_t status = std::uint8_t(statusFor(m.kind) | (m.channel - 1));
    if (m.kind == MidiKind::PitchBend) {
        if (m.data2 < 0 || m.data2 > 16383) return std::nullopt;
        return Bytes{status, std::uint8_t(m.data2 & 0x7F), std::uint8_t((m.data2 >> 7) & 0x7F)};
    }
    if (m.data1 < 0 || m.data1 > 127) return std::nullopt;
    if (oneDataByte(status)) return Bytes{status, std::uint8_t(m.data1)};
    if (m.data2 < 0 || m.data2 > 127) return std::nullopt;
    return Bytes{status, std::uint8_t(m.data1), std::uint8_t(m.data2)};
}

std::vector<MidiMessage> MidiParser::feed(std::span<const std::uint8_t> bytes) {
    std::vector<MidiMessage> out;
    for (std::uint8_t byte : bytes) {
        if (byte >= 0xF8) continue;                    // realtime: ignore
        if (byte & 0x80) {
            if (byte >= 0xF0) { runningStatus_ = 0; pending_.clear(); continue; }  // system
            runningStatus_ = byte;
            pending_.clear();
            continue;
        }
        if (!runningStatus_) continue;                 // data without status
        pending_.push_back(byte);
        const std::size_t need = oneDataByte(runningStatus_) ? 1 : 2;
        if (pending_.size() < need) continue;
        MidiMessage m;
        m.kind = *kindFor(runningStatus_);
        m.channel = (runningStatus_ & 0x0F) + 1;
        m.data1 = pending_[0];
        if (m.kind == MidiKind::PitchBend) {
            m.data2 = pending_[0] | (pending_[1] << 7);
            m.data1 = 0;
        } else if (need == 2) {
            m.data2 = pending_[1];
            // Note-on with velocity 0 is a note-off by convention.
            if (m.kind == MidiKind::NoteOn && m.data2 == 0) m.kind = MidiKind::NoteOff;
        }
        out.push_back(m);
        pending_.clear();                              // running status retained
    }
    return out;
}

bool MidiMapper::addMapping(MidiMapping m) {
    if (m.target.empty() || m.number < 0 || m.number > 127 ||
        m.channel < 0 || m.channel > 16)
        return false;
    for (auto& x : mappings_)
        if (x.target == m.target && x.kind == m.kind && x.number == m.number &&
            x.channel == m.channel)
            return false;
    mappings_.push_back(std::move(m));
    return true;
}
bool MidiMapper::removeMapping(const std::string& target) {
    auto it = std::remove_if(mappings_.begin(), mappings_.end(),
                             [&](const MidiMapping& m) { return m.target == target; });
    if (it == mappings_.end()) return false;
    mappings_.erase(it, mappings_.end());
    return true;
}
std::vector<MappedValue> MidiMapper::process(const MidiMessage& msg) {
    if (learning() && (msg.kind == MidiKind::NoteOn || msg.kind == MidiKind::ControlChange)) {
        MidiMapping m;
        m.channel = msg.channel;
        m.kind = msg.kind;
        m.number = msg.data1;
        m.target = learnTarget_;
        addMapping(m);
        learnTarget_.clear();
    }
    std::vector<MappedValue> out;
    for (auto& m : mappings_) {
        const bool kindMatch = m.kind == msg.kind ||
            (m.kind == MidiKind::NoteOn && msg.kind == MidiKind::NoteOff);
        if (!kindMatch || m.number != msg.data1) continue;
        if (m.channel != 0 && m.channel != msg.channel) continue;
        MappedValue v;
        v.target = m.target;
        if (msg.kind == MidiKind::NoteOff) {
            if (m.toggle) continue;                    // toggle ignores release
            v.normalized = 0.0;
            v.active = false;
        } else if (m.toggle && msg.kind == MidiKind::NoteOn) {
            bool& state = toggleState_[m.target];
            state = !state;
            v.active = state;
            v.normalized = state ? 1.0 : 0.0;
        } else {
            v.normalized = std::clamp(msg.data2 / 127.0, 0.0, 1.0);
            v.active = msg.data2 > 0;
        }
        if (m.invert) v.normalized = 1.0 - v.normalized;
        v.value = m.outMin + v.normalized * (m.outMax - m.outMin);
        out.push_back(v);
    }
    return out;
}

// ---- OSC ------------------------------------------------------------------------
namespace {
void putOscString(Bytes& b, const std::string& s) {
    b.insert(b.end(), s.begin(), s.end());
    b.push_back(0);
    while (b.size() % 4) b.push_back(0);
}
void put32be(Bytes& b, std::uint32_t v) {
    b.insert(b.end(), {std::uint8_t(v >> 24), std::uint8_t(v >> 16),
                       std::uint8_t(v >> 8), std::uint8_t(v)});
}
std::uint32_t get32be(std::span<const std::uint8_t> b, std::size_t off) {
    return (std::uint32_t(b[off]) << 24) | (std::uint32_t(b[off + 1]) << 16) |
           (std::uint32_t(b[off + 2]) << 8) | b[off + 3];
}
// Read a 4-aligned OSC string at off; advance off past padding.
std::optional<std::string> readOscString(std::span<const std::uint8_t> b, std::size_t& off) {
    std::size_t end = off;
    while (end < b.size() && b[end] != 0) ++end;
    if (end >= b.size()) return std::nullopt;
    std::string s(reinterpret_cast<const char*>(b.data() + off), end - off);
    std::size_t next = off + ((end - off + 4) / 4) * 4;
    if (next > b.size()) return std::nullopt;
    off = next;
    return s;
}
}  // namespace

std::optional<Bytes> oscBuild(const OscMessage& m, std::string* error) {
    if (m.address.empty() || m.address[0] != '/' ||
        m.address.find_first_of(" #*,?[]{}") != std::string::npos) {
        fail(error, "OSC address must start with '/' and contain no pattern chars");
        return std::nullopt;
    }
    Bytes b;
    putOscString(b, m.address);
    std::string tags = ",";
    for (auto& a : m.args) {
        if (std::holds_alternative<std::int32_t>(a)) tags += 'i';
        else if (std::holds_alternative<float>(a)) tags += 'f';
        else if (std::holds_alternative<std::string>(a)) tags += 's';
        else if (std::holds_alternative<Bytes>(a)) tags += 'b';
        else tags += std::get<bool>(a) ? 'T' : 'F';
    }
    putOscString(b, tags);
    for (auto& a : m.args) {
        if (auto* i = std::get_if<std::int32_t>(&a)) put32be(b, std::uint32_t(*i));
        else if (auto* f = std::get_if<float>(&a)) {
            std::uint32_t bits;
            std::memcpy(&bits, f, 4);
            put32be(b, bits);
        } else if (auto* s = std::get_if<std::string>(&a)) putOscString(b, *s);
        else if (auto* blob = std::get_if<Bytes>(&a)) {
            put32be(b, std::uint32_t(blob->size()));
            b.insert(b.end(), blob->begin(), blob->end());
            while (b.size() % 4) b.push_back(0);
        }  // bool T/F carries no payload
    }
    return b;
}

std::optional<OscMessage> oscParse(std::span<const std::uint8_t> b, std::string* error) {
    if (b.empty() || b.size() % 4 != 0) { fail(error, "OSC packet must be 4-byte aligned"); return std::nullopt; }
    std::size_t off = 0;
    auto address = readOscString(b, off);
    if (!address || address->empty() || (*address)[0] != '/') {
        fail(error, "bad OSC address");
        return std::nullopt;
    }
    auto tags = readOscString(b, off);
    if (!tags || tags->empty() || (*tags)[0] != ',') { fail(error, "bad type tags"); return std::nullopt; }
    OscMessage m;
    m.address = *address;
    for (std::size_t i = 1; i < tags->size(); ++i) {
        switch ((*tags)[i]) {
            case 'i':
                if (off + 4 > b.size()) { fail(error, "truncated int"); return std::nullopt; }
                m.args.push_back(std::int32_t(get32be(b, off)));
                off += 4;
                break;
            case 'f': {
                if (off + 4 > b.size()) { fail(error, "truncated float"); return std::nullopt; }
                std::uint32_t bits = get32be(b, off);
                float f;
                std::memcpy(&f, &bits, 4);
                m.args.push_back(f);
                off += 4;
                break;
            }
            case 's': {
                auto s = readOscString(b, off);
                if (!s) { fail(error, "truncated string"); return std::nullopt; }
                m.args.push_back(*s);
                break;
            }
            case 'b': {
                if (off + 4 > b.size()) { fail(error, "truncated blob"); return std::nullopt; }
                const std::uint32_t len = get32be(b, off);
                off += 4;
                if (off + len > b.size()) { fail(error, "truncated blob data"); return std::nullopt; }
                m.args.push_back(Bytes(b.begin() + std::ptrdiff_t(off),
                                       b.begin() + std::ptrdiff_t(off + len)));
                off += (len + 3) / 4 * 4;
                break;
            }
            case 'T': m.args.push_back(true); break;
            case 'F': m.args.push_back(false); break;
            default: fail(error, "unsupported type tag"); return std::nullopt;
        }
    }
    if (off != b.size()) { fail(error, "trailing bytes"); return std::nullopt; }
    return m;
}

std::optional<Bytes> oscBuildBundle(std::uint64_t timetag,
                                    const std::vector<OscMessage>& msgs) {
    Bytes b;
    putOscString(b, "#bundle");
    put32be(b, std::uint32_t(timetag >> 32));
    put32be(b, std::uint32_t(timetag));
    for (auto& m : msgs) {
        auto enc = oscBuild(m);
        if (!enc) return std::nullopt;
        put32be(b, std::uint32_t(enc->size()));
        b.insert(b.end(), enc->begin(), enc->end());
    }
    return b;
}

std::optional<std::vector<OscMessage>> oscParseBundle(std::span<const std::uint8_t> b,
                                                      std::uint64_t* timetagOut,
                                                      std::string* error) {
    if (b.size() < 16 || std::memcmp(b.data(), "#bundle\0", 8) != 0) {
        fail(error, "not an OSC bundle");
        return std::nullopt;
    }
    if (timetagOut)
        *timetagOut = (std::uint64_t(get32be(b, 8)) << 32) | get32be(b, 12);
    std::vector<OscMessage> out;
    std::size_t off = 16;
    while (off < b.size()) {
        if (off + 4 > b.size()) { fail(error, "truncated element size"); return std::nullopt; }
        const std::uint32_t len = get32be(b, off);
        off += 4;
        if (len == 0 || off + len > b.size()) { fail(error, "bad element size"); return std::nullopt; }
        auto msg = oscParse(b.subspan(off, len), error);
        if (!msg) return std::nullopt;
        out.push_back(*msg);
        off += len;
    }
    return out;
}

bool oscPatternMatches(const std::string& pattern, const std::string& address) {
    // Recursive matcher: '*' any run (incl. '/'), '?' one char,
    // '[abc]' / '[a-z]' / '[!a]' character class.
    if (pattern.empty()) return address.empty();
    const char c = pattern[0];
    if (c == '*') {
        for (std::size_t k = 0; k <= address.size(); ++k)
            if (oscPatternMatches(pattern.substr(1), address.substr(k))) return true;
        return false;
    }
    if (address.empty()) return false;
    if (c == '?') return oscPatternMatches(pattern.substr(1), address.substr(1));
    if (c == '[') {
        auto close = pattern.find(']');
        if (close == std::string::npos || close < 2) return false;
        std::string cls = pattern.substr(1, close - 1);
        bool negate = cls.starts_with('!');
        if (negate) cls.erase(0, 1);
        bool in = false;
        for (std::size_t i = 0; i < cls.size(); ++i) {
            if (i + 2 < cls.size() && cls[i + 1] == '-') {
                if (cls[i] <= address[0] && address[0] <= cls[i + 2]) in = true;
                i += 2;
            } else if (cls[i] == address[0]) in = true;
        }
        if (in == negate) return false;
        return oscPatternMatches(pattern.substr(close + 1), address.substr(1));
    }
    return c == address[0] && oscPatternMatches(pattern.substr(1), address.substr(1));
}

}  // namespace lumen::show
