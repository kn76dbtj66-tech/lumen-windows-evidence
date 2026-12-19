#include "lumen/net2/packet.hpp"

#include <algorithm>
#include <cstring>

namespace lumen::net2 {
namespace {

std::uint16_t be16(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint16_t>((d[o] << 8) | d[o + 1]);
}
std::uint16_t le16(std::span<const std::uint8_t> d, std::size_t o) {
    return static_cast<std::uint16_t>(d[o] | (d[o + 1] << 8));
}
std::uint32_t be32(std::span<const std::uint8_t> d, std::size_t o) {
    return (std::uint32_t(d[o]) << 24) | (std::uint32_t(d[o + 1]) << 16) |
           (std::uint32_t(d[o + 2]) << 8) | std::uint32_t(d[o + 3]);
}

ParseOutcome fail(ParseError e, std::string detail, Protocol p, bool magic) {
    ParseOutcome o;
    o.ok = false;
    o.error = e;
    o.detail = std::move(detail);
    o.protocol = p;
    o.magicMatched = magic;
    return o;
}
template <typename T>
ParseOutcome succeed(T packet, Protocol p) {
    ParseOutcome o;
    o.ok = true;
    o.protocol = p;
    o.magicMatched = true;
    o.packet = std::move(packet);
    return o;
}

// Fixed-size NUL-padded name field -> trimmed printable string. Non-printable
// bytes become '?' and set `sanitized`; real nodes are sloppy here, so this
// is repaired rather than rejected (the values are display-only).
std::string fixedName(std::span<const std::uint8_t> d, std::size_t off,
                      std::size_t len, bool& sanitized) {
    std::string s;
    for (std::size_t i = 0; i < len; ++i) {
        const std::uint8_t c = d[off + i];
        if (c == 0) break;
        if (c < 0x20 || c > 0x7E) {
            s += '?';
            sanitized = true;
        } else {
            s += static_cast<char>(c);
        }
    }
    s = trim(s);
    return s;
}

constexpr char kArtNetId[8] = {'A', 'r', 't', '-', 'N', 'e', 't', '\0'};
constexpr std::uint16_t kOpPoll = 0x2000;
constexpr std::uint16_t kOpPollReply = 0x2100;
constexpr std::uint16_t kOpDmx = 0x5000;

ParseOutcome parseArtDmx(std::span<const std::uint8_t> d) {
    if (d.size() < 18)
        return fail(ParseError::TooShort, "ArtDmx shorter than 18-byte header",
                    Protocol::ArtNet, true);
    ArtDmxPacket p;
    p.sequence = d[12];
    p.physical = d[13];
    if (d[15] & 0x80)
        return fail(ParseError::InvalidField,
                    "ArtDmx Net byte has reserved top bit set",
                    Protocol::ArtNet, true);
    p.portAddress = ArtNetPortAddress{static_cast<std::uint8_t>(d[15] & 0x7F),
                                      static_cast<std::uint8_t>(d[14] >> 4),
                                      static_cast<std::uint8_t>(d[14] & 0x0F)};
    const std::uint16_t len = be16(d, 16);
    if (len < 2 || len > 512 || (len & 1))
        return fail(ParseError::BadLength,
                    "ArtDmx Length must be even, 2..512, got " +
                        std::to_string(len),
                    Protocol::ArtNet, true);
    if (d.size() < 18u + len)
        return fail(ParseError::LengthMismatch,
                    "ArtDmx datagram truncated vs declared Length",
                    Protocol::ArtNet, true);
    p.trailingBytes = d.size() > 18u + len;
    p.slots.assign(d.begin() + 18, d.begin() + 18 + len);
    return succeed(std::move(p), Protocol::ArtNet);
}

ParseOutcome parseArtPollReply(std::span<const std::uint8_t> d) {
    // ArtPollReply is a fixed 239-byte structure (Art-Net 4 spec).
    if (d.size() < 239)
        return fail(ParseError::TooShort,
                    "ArtPollReply shorter than 239 bytes", Protocol::ArtNet,
                    true);
    ArtPollReplyPacket p;
    ArtPollReply& n = p.node;
    n.ip = Ipv4{{d[10], d[11], d[12], d[13]}};
    n.udpPort = le16(d, 14);
    p.firmwareVersion = be16(d, 16);
    n.netSwitch = d[18] & 0x7F;
    if (d[18] & 0x80)
        return fail(ParseError::InvalidField, "NetSwitch top bit set",
                    Protocol::ArtNet, true);
    n.subSwitch = d[19] & 0x0F;
    n.oemCode = be16(d, 20);
    p.status1 = d[23];
    n.estaCode = le16(d, 24);
    bool sanitized = false;
    n.shortName = fixedName(d, 26, 18, sanitized);
    n.longName = fixedName(d, 44, 64, sanitized);
    p.nodeReport = fixedName(d, 108, 64, sanitized);
    n.nodeReport = p.nodeReport;
    const std::uint16_t numPorts = be16(d, 172);
    if (numPorts > 4)
        return fail(ParseError::InvalidField,
                    "ArtPollReply NumPorts > 4: " + std::to_string(numPorts),
                    Protocol::ArtNet, true);
    for (std::uint16_t i = 0; i < numPorts; ++i) {
        const std::uint8_t type = d[174 + i];
        ArtNetPort port;
        port.output = (type & 0x80) != 0; // can output DMX from Art-Net
        port.input = (type & 0x40) != 0;  // can input DMX to Art-Net
        port.rdmCapable = (d[182 + i] & 0x02) != 0; // GoodOutput bit1: RDM
        // Resolved low byte: output ports use SwOut, input-only use SwIn.
        port.subnetUniverse = port.output ? d[190 + i] : d[186 + i];
        n.ports.push_back(port);
        p.goodInput[i] = d[178 + i];
        p.goodOutput[i] = d[182 + i];
    }
    p.style = d[200];
    std::copy_n(d.begin() + 201, 6, n.mac.bytes.begin());
    n.bindIp = Ipv4{{d[207], d[208], d[209], d[210]}};
    n.bindIndex = d[211];
    p.status2 = d[212];
    p.status3 = d[217];
    n.supportsRdm = (p.status1 & 0x04) != 0;   // Status1 bit2: RDM capable
    n.dhcpCapable = (p.status2 & 0x08) != 0;   // Status2 bit3
    n.dhcpEnabled = (p.status2 & 0x04) != 0;   // Status2 bit2: IP via DHCP
    n.webConfigCapable = (p.status2 & 0x02) != 0; // Status2 bit1
    if (n.shortName.empty()) { // discovery model requires a name
        n.shortName = "Art-Net " + n.ip.toString();
        if (n.shortName.size() > 17) n.shortName.resize(17);
        sanitized = true;
    }
    if (n.bindIndex == 0) n.bindIndex = 1; // sloppy nodes; model starts at 1
    p.namesSanitized = sanitized;
    return succeed(std::move(p), Protocol::ArtNet);
}

// ---- sACN E1.31 ----
constexpr char kAcnPid[12] = {'A', 'S', 'C', '-', 'E', '1',
                              '.', '1', '7', '\0', '\0', '\0'};
// Root vectors
constexpr std::uint32_t kRootData = 0x00000004;
constexpr std::uint32_t kRootExtended = 0x00000008;
// Framing vectors
constexpr std::uint32_t kFrameData = 0x00000002;
constexpr std::uint32_t kFrameSync = 0x00000001;      // extended
constexpr std::uint32_t kFrameDiscovery = 0x00000002; // extended

// E1.31 flags+length: high nibble must be 0x7, low 12 bits = bytes from
// this field to end of PDU. Returns false on mismatch.
bool checkFlagsLength(std::span<const std::uint8_t> d, std::size_t off,
                      std::size_t expectedRemaining) {
    if (off + 2 > d.size()) return false;
    const std::uint16_t fl = be16(d, off);
    if ((fl >> 12) != 0x7) return false;
    return (fl & 0x0FFF) == expectedRemaining;
}

ParseOutcome parseSacnData(std::span<const std::uint8_t> d) {
    if (d.size() < 126)
        return fail(ParseError::TooShort, "sACN data packet < 126 bytes",
                    Protocol::Sacn, true);
    if (!checkFlagsLength(d, 38, d.size() - 38) ||
        !checkFlagsLength(d, 115, d.size() - 115))
        return fail(ParseError::LengthMismatch,
                    "sACN framing/DMP flags+length mismatch", Protocol::Sacn,
                    true);
    SacnDataPacket p;
    std::copy_n(d.begin() + 22, 16, p.cid.bytes.begin());
    if (p.cid.isNil())
        return fail(ParseError::InvalidField, "sACN nil CID", Protocol::Sacn,
                    true);
    bool sanitized = false;
    p.sourceName = fixedName(d, 44, 64, sanitized);
    if (p.sourceName.empty()) {
        p.sourceName = "sACN source";
        sanitized = true;
    }
    p.namesSanitized = sanitized;
    p.priority = d[108];
    if (p.priority > kSacnMaxPriority)
        return fail(ParseError::InvalidField,
                    "sACN priority > 200: " + std::to_string(p.priority),
                    Protocol::Sacn, true);
    p.syncUniverse = be16(d, 109);
    if (p.syncUniverse > kSacnMaxUniverse)
        return fail(ParseError::InvalidField, "sACN sync universe > 63999",
                    Protocol::Sacn, true);
    p.sequence = d[111];
    const std::uint8_t options = d[112];
    p.previewData = (options & 0x80) != 0;
    p.streamTerminated = (options & 0x40) != 0;
    p.forceSync = (options & 0x20) != 0;
    p.universe = be16(d, 113);
    if (p.universe == 0 || p.universe > kSacnMaxUniverse)
        return fail(ParseError::InvalidField,
                    "sACN universe out of 1..63999: " +
                        std::to_string(p.universe),
                    Protocol::Sacn, true);
    // DMP layer
    if (d[117] != 0x02)
        return fail(ParseError::UnsupportedOpCode, "DMP vector != 0x02",
                    Protocol::Sacn, true);
    if (d[118] != 0xA1)
        return fail(ParseError::InvalidField,
                    "DMP address/data type != 0xA1", Protocol::Sacn, true);
    if (be16(d, 119) != 0 || be16(d, 121) != 1)
        return fail(ParseError::InvalidField,
                    "DMP first-property-address/increment must be 0/1",
                    Protocol::Sacn, true);
    const std::uint16_t count = be16(d, 123); // includes start code
    if (count < 1 || count > 513)
        return fail(ParseError::BadLength,
                    "DMP property value count out of 1..513: " +
                        std::to_string(count),
                    Protocol::Sacn, true);
    if (d.size() != 125u + count)
        return fail(ParseError::LengthMismatch,
                    "sACN datagram size disagrees with DMP count",
                    Protocol::Sacn, true);
    p.startCode = d[125];
    p.slots.assign(d.begin() + 126, d.end());
    return succeed(std::move(p), Protocol::Sacn);
}

ParseOutcome parseSacnDiscovery(std::span<const std::uint8_t> d) {
    if (d.size() < 120)
        return fail(ParseError::TooShort, "sACN discovery packet < 120 bytes",
                    Protocol::Sacn, true);
    if (!checkFlagsLength(d, 38, d.size() - 38) ||
        !checkFlagsLength(d, 112, d.size() - 112))
        return fail(ParseError::LengthMismatch,
                    "sACN discovery flags+length mismatch", Protocol::Sacn,
                    true);
    if (be32(d, 114) != 0x00000001)
        return fail(ParseError::UnsupportedOpCode,
                    "universe-discovery layer vector != 1", Protocol::Sacn,
                    true);
    if ((d.size() - 120) % 2 != 0)
        return fail(ParseError::BadLength,
                    "sACN discovery universe list has odd byte count",
                    Protocol::Sacn, true);
    SacnDiscoveryPacket p;
    std::copy_n(d.begin() + 22, 16, p.cid.bytes.begin());
    if (p.cid.isNil())
        return fail(ParseError::InvalidField, "sACN discovery nil CID",
                    Protocol::Sacn, true);
    bool sanitized = false;
    p.sourceName = fixedName(d, 44, 64, sanitized);
    if (p.sourceName.empty()) p.sourceName = "sACN source";
    p.page = d[118];
    p.lastPage = d[119];
    if (p.page > p.lastPage)
        return fail(ParseError::InvalidField,
                    "sACN discovery page > last page", Protocol::Sacn, true);
    for (std::size_t o = 120; o + 2 <= d.size(); o += 2) {
        const std::uint16_t u = be16(d, o);
        if (u == 0 || u > kSacnMaxUniverse)
            return fail(ParseError::InvalidField,
                        "sACN discovery universe out of range: " +
                            std::to_string(u),
                        Protocol::Sacn, true);
        p.universes.push_back(u);
    }
    return succeed(std::move(p), Protocol::Sacn);
}

ParseOutcome parseSacnSync(std::span<const std::uint8_t> d) {
    if (d.size() < 49)
        return fail(ParseError::TooShort, "sACN sync packet < 49 bytes",
                    Protocol::Sacn, true);
    if (!checkFlagsLength(d, 38, d.size() - 38))
        return fail(ParseError::LengthMismatch,
                    "sACN sync flags+length mismatch", Protocol::Sacn, true);
    SacnSyncPacket p;
    std::copy_n(d.begin() + 22, 16, p.cid.bytes.begin());
    p.sequence = d[44];
    p.syncUniverse = be16(d, 45);
    if (p.syncUniverse == 0 || p.syncUniverse > kSacnMaxUniverse)
        return fail(ParseError::InvalidField,
                    "sACN sync universe out of 1..63999", Protocol::Sacn, true);
    return succeed(std::move(p), Protocol::Sacn);
}

} // namespace

const char* parseErrorName(ParseError e) {
    switch (e) {
        case ParseError::None: return "none";
        case ParseError::TooShort: return "too-short";
        case ParseError::BadMagic: return "bad-magic";
        case ParseError::BadVersion: return "bad-version";
        case ParseError::UnsupportedOpCode: return "unsupported-opcode";
        case ParseError::BadLength: return "bad-length";
        case ParseError::LengthMismatch: return "length-mismatch";
        case ParseError::InvalidField: return "invalid-field";
        case ParseError::UnknownProtocol: return "unknown-protocol";
    }
    return "unknown";
}

ParseOutcome parseArtNet(std::span<const std::uint8_t> d) {
    if (d.size() < 12)
        return fail(ParseError::TooShort, "Art-Net packet < 12 bytes",
                    Protocol::ArtNet, false);
    if (std::memcmp(d.data(), kArtNetId, 8) != 0)
        return fail(ParseError::BadMagic, "missing Art-Net ID",
                    Protocol::ArtNet, false);
    const std::uint16_t op = le16(d, 8);
    if (op == kOpPollReply) return parseArtPollReply(d); // no ProtVer field
    const std::uint16_t protVer = be16(d, 10);
    if (protVer < 14)
        return fail(ParseError::BadVersion,
                    "Art-Net ProtVer < 14: " + std::to_string(protVer),
                    Protocol::ArtNet, true);
    if (op == kOpDmx) return parseArtDmx(d);
    // ArtPoll and everything else: recognised, deliberately not answered
    // (listen-only: we never transmit a reply).
    return fail(ParseError::UnsupportedOpCode,
                op == kOpPoll ? "ArtPoll (not answered: listen-only)"
                              : "Art-Net opcode 0x" + hex64(op).substr(12),
                Protocol::ArtNet, true);
}

ParseOutcome parseSacn(std::span<const std::uint8_t> d) {
    if (d.size() < 44)
        return fail(ParseError::TooShort, "sACN packet < 44 bytes",
                    Protocol::Sacn, false);
    if (be16(d, 0) != 0x0010 || be16(d, 2) != 0x0000)
        return fail(ParseError::BadVersion,
                    "sACN preamble/postamble mismatch", Protocol::Sacn, false);
    if (std::memcmp(d.data() + 4, kAcnPid, 12) != 0)
        return fail(ParseError::BadMagic, "missing ACN packet identifier",
                    Protocol::Sacn, false);
    if (!checkFlagsLength(d, 16, d.size() - 16))
        return fail(ParseError::LengthMismatch,
                    "sACN root flags+length mismatch", Protocol::Sacn, true);
    const std::uint32_t rootVector = be32(d, 18);
    const std::uint32_t frameVector = be32(d, 40);
    if (rootVector == kRootData) {
        if (frameVector != kFrameData)
            return fail(ParseError::UnsupportedOpCode,
                        "sACN data framing vector != 2", Protocol::Sacn, true);
        return parseSacnData(d);
    }
    if (rootVector == kRootExtended) {
        if (frameVector == kFrameSync) return parseSacnSync(d);
        if (frameVector == kFrameDiscovery) return parseSacnDiscovery(d);
        return fail(ParseError::UnsupportedOpCode,
                    "sACN extended framing vector unknown", Protocol::Sacn,
                    true);
    }
    return fail(ParseError::UnsupportedOpCode, "sACN root vector unknown",
                Protocol::Sacn, true);
}

ParseOutcome parseDatagram(std::span<const std::uint8_t> d) {
    if (d.size() >= 8 && std::memcmp(d.data(), kArtNetId, 8) == 0)
        return parseArtNet(d);
    if (d.size() >= 16 && std::memcmp(d.data() + 4, kAcnPid, 12) == 0)
        return parseSacn(d);
    return fail(ParseError::UnknownProtocol,
                "neither Art-Net nor sACN magic", Protocol::ArtNet, false);
}

} // namespace lumen::net2
