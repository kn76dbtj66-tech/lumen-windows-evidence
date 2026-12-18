// LUMEN HAL protocol codecs. Pure encode/decode, no I/O. See protocols.hpp.
#include "lumen/hal/protocols.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace lumen::hal {
namespace {
bool fail(std::string* e, const char* msg) { if (e) *e = msg; return false; }
void put16be(Bytes& b, std::size_t off, std::uint16_t v) {
    b[off] = std::uint8_t(v >> 8); b[off + 1] = std::uint8_t(v);
}
void put16le(Bytes& b, std::size_t off, std::uint16_t v) {
    b[off] = std::uint8_t(v); b[off + 1] = std::uint8_t(v >> 8);
}
void put32be(Bytes& b, std::size_t off, std::uint32_t v) {
    b[off] = std::uint8_t(v >> 24); b[off + 1] = std::uint8_t(v >> 16);
    b[off + 2] = std::uint8_t(v >> 8); b[off + 3] = std::uint8_t(v);
}
std::uint16_t get16be(std::span<const std::uint8_t> b, std::size_t o) {
    return std::uint16_t((b[o] << 8) | b[o + 1]);
}
std::uint16_t get16le(std::span<const std::uint8_t> b, std::size_t o) {
    return std::uint16_t(b[o] | (b[o + 1] << 8));
}
std::uint32_t get32be(std::span<const std::uint8_t> b, std::size_t o) {
    return (std::uint32_t(b[o]) << 24) | (std::uint32_t(b[o + 1]) << 16) |
           (std::uint32_t(b[o + 2]) << 8) | b[o + 3];
}
void putFixedString(Bytes& b, std::size_t off, std::size_t field, const std::string& s) {
    const std::size_t n = std::min(s.size(), field - 1);
    std::memcpy(b.data() + off, s.data(), n);
    b[off + n] = 0;
}
std::string getFixedString(std::span<const std::uint8_t> b, std::size_t off, std::size_t field) {
    std::size_t n = 0;
    while (n < field && b[off + n] != 0) ++n;
    return {reinterpret_cast<const char*>(b.data() + off), n};
}
constexpr char kArtNetId[8] = {'A', 'r', 't', '-', 'N', 'e', 't', 0};
bool hasArtNetId(std::span<const std::uint8_t> b) {
    return b.size() >= 10 && std::memcmp(b.data(), kArtNetId, 8) == 0;
}
Bytes artNetHeader(std::uint16_t opcode, std::size_t total) {
    Bytes b(total, 0);
    std::memcpy(b.data(), kArtNetId, 8);
    put16le(b, 8, opcode);
    return b;
}
}  // namespace

// --- DMX serial timing -------------------------------------------------------
double DmxSerialTiming::frameDurationUs(int slots) const {
    return breakUs + mabUs + slots * (slotUs() + markBetweenSlotsUs);
}
double DmxSerialTiming::refreshHz(int slots) const {
    const double us = frameDurationUs(slots);
    return us > 0 ? 1'000'000.0 / us : 0.0;
}
bool DmxSerialTiming::validate(std::string* error) const {
    if (baud != 250000) return fail(error, "DMX512 baud must be 250000");
    if (dataBits != 8 || stopBits != 2) return fail(error, "DMX512 framing must be 8N2");
    if (breakUs < 92) return fail(error, "DMX break below 92 us minimum");
    if (mabUs < 12) return fail(error, "DMX mark-after-break below 12 us minimum");
    if (markBetweenSlotsUs < 0) return fail(error, "negative mark between slots");
    return true;
}

// --- Enttec Open -------------------------------------------------------------
Bytes enttecOpenFrame(const DmxFrame& frame, std::uint8_t startCode) {
    Bytes b;
    b.reserve(kDmxChannels + 1);
    b.push_back(startCode);
    b.insert(b.end(), frame.begin(), frame.end());
    return b;
}

// --- Enttec Pro --------------------------------------------------------------
std::optional<Bytes> enttecProBuild(EnttecProLabel label, std::span<const std::uint8_t> data,
                                    std::string* error) {
    if (data.size() > 0xFFFF) { fail(error, "Enttec Pro payload too large"); return std::nullopt; }
    Bytes b;
    b.reserve(data.size() + 5);
    b.push_back(0x7E);
    b.push_back(std::uint8_t(label));
    b.push_back(std::uint8_t(data.size() & 0xFF));
    b.push_back(std::uint8_t(data.size() >> 8));
    b.insert(b.end(), data.begin(), data.end());
    b.push_back(0xE7);
    return b;
}
std::optional<EnttecProMessage> enttecProParse(std::span<const std::uint8_t> bytes,
                                               std::string* error) {
    if (bytes.size() < 5) { fail(error, "Enttec Pro message too short"); return std::nullopt; }
    if (bytes.front() != 0x7E) { fail(error, "Enttec Pro start delimiter != 0x7E"); return std::nullopt; }
    if (bytes.back() != 0xE7) { fail(error, "Enttec Pro end delimiter != 0xE7"); return std::nullopt; }
    const std::size_t len = bytes[2] | (std::size_t(bytes[3]) << 8);
    if (len != bytes.size() - 5) { fail(error, "Enttec Pro length mismatch"); return std::nullopt; }
    EnttecProMessage m;
    m.label = EnttecProLabel(bytes[1]);
    m.data.assign(bytes.begin() + 4, bytes.begin() + 4 + len);
    return m;
}
Bytes enttecProSendDmx(const DmxFrame& frame, std::uint8_t startCode) {
    return *enttecProBuild(EnttecProLabel::SendDmxPacket, enttecOpenFrame(frame, startCode));
}
Bytes enttecProGetParameters() {
    const std::array<std::uint8_t, 2> req{0, 0};  // user config size requested
    return *enttecProBuild(EnttecProLabel::GetWidgetParameters, req);
}
Bytes enttecProGetSerialNumber() {
    return *enttecProBuild(EnttecProLabel::GetWidgetSerialNumber, {});
}
std::optional<Bytes> enttecProSetParameters(const EnttecProParameters& p,
                                            std::uint16_t userConfigSize, std::string* error) {
    if (p.breakUs() < 92.0) { fail(error, "Enttec Pro break below DMX minimum"); return std::nullopt; }
    const std::array<std::uint8_t, 5> data{std::uint8_t(userConfigSize & 0xFF),
                                           std::uint8_t(userConfigSize >> 8),
                                           p.breakTime, p.mabTime, p.refreshRate};
    return enttecProBuild(EnttecProLabel::SetWidgetParameters, data);
}
std::optional<EnttecProParameters> enttecProParseParameters(std::span<const std::uint8_t> data) {
    if (data.size() < 5) return std::nullopt;
    EnttecProParameters p;
    p.firmwareVersion = std::uint16_t(data[0] | (data[1] << 8));
    p.breakTime = data[2]; p.mabTime = data[3]; p.refreshRate = data[4];
    return p;
}
std::optional<std::uint32_t> enttecProParseSerialNumber(std::span<const std::uint8_t> data) {
    if (data.size() < 4) return std::nullopt;
    return std::uint32_t(data[0]) | (std::uint32_t(data[1]) << 8) |
           (std::uint32_t(data[2]) << 16) | (std::uint32_t(data[3]) << 24);
}
Bytes enttecProSendRdm(std::span<const std::uint8_t> rdmPacket) {
    return *enttecProBuild(EnttecProLabel::SendRdmPacket, rdmPacket);
}
Bytes enttecProSendRdmDiscovery(std::span<const std::uint8_t> rdmPacket) {
    return *enttecProBuild(EnttecProLabel::SendRdmDiscovery, rdmPacket);
}

// --- uDMX --------------------------------------------------------------------
std::optional<UsbControlTransfer> udmxSetSingleChannel(int channel0, std::uint8_t value,
                                                       std::string* error) {
    if (channel0 < 0 || channel0 >= kDmxChannels) {
        fail(error, "uDMX channel out of range"); return std::nullopt;
    }
    UsbControlTransfer t;
    t.request = 1; t.value = value; t.index = std::uint16_t(channel0);
    return t;
}
std::optional<UsbControlTransfer> udmxSetChannelRange(int firstChannel0,
                                                      std::span<const std::uint8_t> values,
                                                      std::string* error) {
    if (firstChannel0 < 0 || values.empty() ||
        firstChannel0 + int(values.size()) > kDmxChannels) {
        fail(error, "uDMX channel range out of bounds"); return std::nullopt;
    }
    UsbControlTransfer t;
    t.request = 2;
    t.value = std::uint16_t(values.size());
    t.index = std::uint16_t(firstChannel0);
    t.data.assign(values.begin(), values.end());
    return t;
}

// --- Art-Net -----------------------------------------------------------------
std::optional<std::uint16_t> artNetOpCode(std::span<const std::uint8_t> bytes) {
    if (!hasArtNetId(bytes)) return std::nullopt;
    return get16le(bytes, 8);
}
std::optional<Bytes> artDmxEncode(const ArtDmx& p, std::string* error) {
    if (p.data.empty() || p.data.size() > kDmxChannels) {
        fail(error, "ArtDMX data length must be 1..512"); return std::nullopt;
    }
    if (p.portAddress > 0x7FFF) { fail(error, "Art-Net Port-Address is 15 bit"); return std::nullopt; }
    Bytes data = p.data;
    if (data.size() % 2 != 0) data.push_back(0);  // ArtDMX length is even, min 2
    if (data.size() < 2) data.push_back(0);
    Bytes b = artNetHeader(kArtDmxOpCode, 18 + data.size());
    put16be(b, 10, 14);                       // ProtVer
    b[12] = p.sequence;
    b[13] = p.physical;
    b[14] = std::uint8_t(p.portAddress & 0xFF);        // SubUni
    b[15] = std::uint8_t((p.portAddress >> 8) & 0x7F);  // Net
    put16be(b, 16, std::uint16_t(data.size()));
    std::memcpy(b.data() + 18, data.data(), data.size());
    return b;
}
std::optional<ArtDmx> artDmxDecode(std::span<const std::uint8_t> bytes, std::string* error) {
    if (!hasArtNetId(bytes)) { fail(error, "not an Art-Net packet"); return std::nullopt; }
    if (get16le(bytes, 8) != kArtDmxOpCode) { fail(error, "not ArtDMX"); return std::nullopt; }
    if (bytes.size() < 18) { fail(error, "ArtDMX too short"); return std::nullopt; }
    if (get16be(bytes, 10) < 14) { fail(error, "Art-Net ProtVer < 14"); return std::nullopt; }
    const std::size_t len = get16be(bytes, 16);
    if (len < 2 || len > kDmxChannels || len % 2 != 0) {
        fail(error, "ArtDMX length must be even, 2..512"); return std::nullopt;
    }
    if (bytes.size() < 18 + len) { fail(error, "ArtDMX truncated"); return std::nullopt; }
    ArtDmx p;
    p.sequence = bytes[12];
    p.physical = bytes[13];
    p.portAddress = std::uint16_t(bytes[14] | ((bytes[15] & 0x7F) << 8));
    p.data.assign(bytes.begin() + 18, bytes.begin() + 18 + len);
    return p;
}
Bytes artPollEncode(const ArtPoll& p) {
    Bytes b = artNetHeader(kArtPollOpCode, 14);
    put16be(b, 10, 14);
    b[12] = p.talkToMe;
    b[13] = p.priority;
    return b;
}
std::optional<ArtPoll> artPollDecode(std::span<const std::uint8_t> bytes, std::string* error) {
    if (!hasArtNetId(bytes) || get16le(bytes, 8) != kArtPollOpCode) {
        fail(error, "not ArtPoll"); return std::nullopt;
    }
    if (bytes.size() < 14) { fail(error, "ArtPoll too short"); return std::nullopt; }
    return ArtPoll{bytes[12], bytes[13]};
}
Bytes artSyncEncode() {
    Bytes b = artNetHeader(kArtSyncOpCode, 14);
    put16be(b, 10, 14);
    return b;
}
Bytes artPollReplyEncode(const ArtPollReply& r) {
    Bytes b = artNetHeader(kArtPollReplyOpCode, kArtPollReplySize);
    std::memcpy(b.data() + 10, r.ip.data(), 4);
    put16le(b, 14, r.port);
    put16be(b, 16, r.versionInfo);
    b[18] = r.netSwitch; b[19] = r.subSwitch;
    put16be(b, 20, r.oem);
    b[22] = r.ubeaVersion; b[23] = r.status1;
    put16le(b, 24, r.estaMan);
    putFixedString(b, 26, 18, r.shortName);
    putFixedString(b, 44, 64, r.longName);
    putFixedString(b, 108, 64, r.nodeReport);
    put16be(b, 172, std::min<std::uint16_t>(r.numPorts, 4));
    std::memcpy(b.data() + 174, r.portTypes.data(), 4);
    std::memcpy(b.data() + 178, r.goodInput.data(), 4);
    std::memcpy(b.data() + 182, r.goodOutput.data(), 4);
    std::memcpy(b.data() + 186, r.swIn.data(), 4);
    std::memcpy(b.data() + 190, r.swOut.data(), 4);
    b[200] = r.style;
    std::memcpy(b.data() + 201, r.mac.data(), 6);
    std::memcpy(b.data() + 207, r.bindIp.data(), 4);
    b[211] = r.bindIndex; b[212] = r.status2;
    return b;
}
std::optional<ArtPollReply> artPollReplyDecode(std::span<const std::uint8_t> bytes,
                                               std::string* error) {
    if (!hasArtNetId(bytes) || get16le(bytes, 8) != kArtPollReplyOpCode) {
        fail(error, "not ArtPollReply"); return std::nullopt;
    }
    if (bytes.size() < kArtPollReplySize) { fail(error, "ArtPollReply too short"); return std::nullopt; }
    ArtPollReply r;
    std::memcpy(r.ip.data(), bytes.data() + 10, 4);
    r.port = get16le(bytes, 14);
    r.versionInfo = get16be(bytes, 16);
    r.netSwitch = bytes[18]; r.subSwitch = bytes[19];
    r.oem = get16be(bytes, 20);
    r.ubeaVersion = bytes[22]; r.status1 = bytes[23];
    r.estaMan = get16le(bytes, 24);
    r.shortName = getFixedString(bytes, 26, 18);
    r.longName = getFixedString(bytes, 44, 64);
    r.nodeReport = getFixedString(bytes, 108, 64);
    r.numPorts = get16be(bytes, 172);
    std::memcpy(r.portTypes.data(), bytes.data() + 174, 4);
    std::memcpy(r.goodInput.data(), bytes.data() + 178, 4);
    std::memcpy(r.goodOutput.data(), bytes.data() + 182, 4);
    std::memcpy(r.swIn.data(), bytes.data() + 186, 4);
    std::memcpy(r.swOut.data(), bytes.data() + 190, 4);
    r.style = bytes[200];
    std::memcpy(r.mac.data(), bytes.data() + 201, 6);
    std::memcpy(r.bindIp.data(), bytes.data() + 207, 4);
    r.bindIndex = bytes[211]; r.status2 = bytes[212];
    return r;
}

// --- sACN --------------------------------------------------------------------
namespace {
constexpr char kAcnPid[12] = {'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0, 0, 0};
Bytes sacnRoot(std::size_t total, std::uint32_t rootVector,
               const std::array<std::uint8_t, 16>& cid) {
    Bytes b(total, 0);
    put16be(b, 0, 0x0010);            // preamble size
    put16be(b, 2, 0x0000);            // postamble size
    std::memcpy(b.data() + 4, kAcnPid, 12);
    put16be(b, 16, std::uint16_t(0x7000 | (total - 16)));  // flags + PDU length
    put32be(b, 18, rootVector);
    std::memcpy(b.data() + 22, cid.data(), 16);
    return b;
}
bool sacnCheckRoot(std::span<const std::uint8_t> b, std::uint32_t rootVector,
                   std::string* error) {
    if (b.size() < 38) return fail(error, "sACN packet too short");
    if (get16be(b, 0) != 0x0010 || get16be(b, 2) != 0) return fail(error, "sACN preamble invalid");
    if (std::memcmp(b.data() + 4, kAcnPid, 12) != 0) return fail(error, "sACN ACN PID invalid");
    if ((get16be(b, 16) >> 12) != 0x7) return fail(error, "sACN root flags invalid");
    if (get32be(b, 18) != rootVector) return fail(error, "sACN root vector mismatch");
    return true;
}
void putFlagsLength(Bytes& b, std::size_t off, std::size_t total) {
    put16be(b, off, std::uint16_t(0x7000 | (total - off)));
}
bool checkFlagsLength(std::span<const std::uint8_t> b, std::size_t off, std::string* error) {
    if (b.size() < off + 2) return fail(error, "sACN layer truncated");
    const std::uint16_t fl = get16be(b, off);
    if ((fl >> 12) != 0x7) return fail(error, "sACN layer flags invalid");
    if (off + (fl & 0x0FFF) > b.size()) return fail(error, "sACN layer length beyond packet");
    return true;
}
}  // namespace

std::string sacnMulticastAddress(std::uint16_t universe) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "239.255.%u.%u", universe >> 8, universe & 0xFF);
    return buf;
}
std::optional<Bytes> sacnEncode(const SacnData& p, std::string* error) {
    if (p.priority > 200) { fail(error, "sACN priority must be 0..200"); return std::nullopt; }
    if (p.universe < 1 || p.universe > 63999) { fail(error, "sACN universe 1..63999"); return std::nullopt; }
    if (p.data.empty() || p.data.size() > kDmxChannels) {
        fail(error, "sACN data 1..512 slots"); return std::nullopt;
    }
    if (p.sourceName.size() > 63) { fail(error, "sACN source name > 63 chars"); return std::nullopt; }
    const std::size_t total = 126 + p.data.size();
    Bytes b = sacnRoot(total, 0x00000004, p.cid);          // VECTOR_ROOT_E131_DATA
    putFlagsLength(b, 38, total);
    put32be(b, 40, 0x00000002);                            // VECTOR_E131_DATA_PACKET
    putFixedString(b, 44, 64, p.sourceName);
    b[108] = p.priority;
    put16be(b, 109, p.syncAddress);
    b[111] = p.sequence;
    b[112] = p.options;
    put16be(b, 113, p.universe);
    putFlagsLength(b, 115, total);                         // DMP layer
    b[117] = 0x02;                                         // VECTOR_DMP_SET_PROPERTY
    b[118] = 0xA1;                                         // address/data type
    put16be(b, 119, 0);                                    // first property address
    put16be(b, 121, 1);                                    // address increment
    put16be(b, 123, std::uint16_t(p.data.size() + 1));     // property value count
    b[125] = p.startCode;
    std::memcpy(b.data() + 126, p.data.data(), p.data.size());
    return b;
}
std::optional<SacnData> sacnDecode(std::span<const std::uint8_t> bytes, std::string* error) {
    if (!sacnCheckRoot(bytes, 0x00000004, error)) return std::nullopt;
    if (!checkFlagsLength(bytes, 38, error) || !checkFlagsLength(bytes, 115, error))
        return std::nullopt;
    if (bytes.size() < 126) { fail(error, "sACN data packet too short"); return std::nullopt; }
    if (get32be(bytes, 40) != 0x00000002) { fail(error, "sACN framing vector mismatch"); return std::nullopt; }
    if (bytes[117] != 0x02 || bytes[118] != 0xA1) { fail(error, "sACN DMP header invalid"); return std::nullopt; }
    const std::size_t count = get16be(bytes, 123);
    if (count < 1 || count > kDmxChannels + 1 || bytes.size() < 125 + count) {
        fail(error, "sACN property value count invalid"); return std::nullopt;
    }
    SacnData p;
    std::memcpy(p.cid.data(), bytes.data() + 22, 16);
    p.sourceName = getFixedString(bytes, 44, 64);
    p.priority = bytes[108];
    if (p.priority > 200) { fail(error, "sACN priority > 200"); return std::nullopt; }
    p.syncAddress = get16be(bytes, 109);
    p.sequence = bytes[111];
    p.options = bytes[112];
    p.universe = get16be(bytes, 113);
    if (p.universe < 1 || p.universe > 63999) {  // KI3: mirror encoder
        fail(error, "sACN universe 1..63999"); return std::nullopt;
    }
    p.startCode = bytes[125];
    p.data.assign(bytes.begin() + 126, bytes.begin() + 125 + count);
    return p;
}
std::optional<Bytes> sacnSyncEncode(const SacnSync& p, std::string* error) {
    if (p.syncAddress < 1 || p.syncAddress > 63999) {
        fail(error, "sACN sync address 1..63999"); return std::nullopt;
    }
    Bytes b = sacnRoot(49, 0x00000008, p.cid);   // VECTOR_ROOT_E131_EXTENDED
    putFlagsLength(b, 38, 49);
    put32be(b, 40, 0x00000001);                  // VECTOR_E131_EXTENDED_SYNCHRONIZATION
    b[44] = p.sequence;
    put16be(b, 45, p.syncAddress);
    put16be(b, 47, 0);                           // reserved
    return b;
}
std::optional<SacnSync> sacnSyncDecode(std::span<const std::uint8_t> bytes, std::string* error) {
    if (!sacnCheckRoot(bytes, 0x00000008, error)) return std::nullopt;
    if (bytes.size() < 49 || get32be(bytes, 40) != 0x00000001) {
        fail(error, "not an sACN sync packet"); return std::nullopt;
    }
    SacnSync p;
    std::memcpy(p.cid.data(), bytes.data() + 22, 16);
    p.sequence = bytes[44];
    p.syncAddress = get16be(bytes, 45);
    if (p.syncAddress < 1 || p.syncAddress > 63999) {  // KI3
        fail(error, "sACN sync address 1..63999"); return std::nullopt;
    }
    return p;
}
std::optional<Bytes> sacnDiscoveryEncode(const SacnDiscovery& p, std::string* error) {
    if (p.sourceName.size() > 63) { fail(error, "sACN source name > 63 chars"); return std::nullopt; }
    std::vector<std::uint16_t> universes = p.universes;
    std::sort(universes.begin(), universes.end());
    for (auto u : universes)
        if (u < 1 || u > 63999) { fail(error, "sACN discovery universe out of range"); return std::nullopt; }
    // Framing layer 38..111 (flags/vector/name/reserved), then the
    // universe-discovery layer at 112: flags/vector/page/last-page/list.
    Bytes out = sacnRoot(112 + 8 + universes.size() * 2, 0x00000008, p.cid);
    putFlagsLength(out, 38, out.size());
    put32be(out, 40, 0x00000002);
    putFixedString(out, 44, 64, p.sourceName);
    putFlagsLength(out, 112, out.size());
    put32be(out, 114, 0x00000001);               // VECTOR_UNIVERSE_DISCOVERY_UNIVERSE_LIST
    out[118] = p.page;
    out[119] = p.lastPage;
    for (std::size_t i = 0; i < universes.size(); ++i)
        put16be(out, 120 + i * 2, universes[i]);
    return out;
}
std::optional<SacnDiscovery> sacnDiscoveryDecode(std::span<const std::uint8_t> bytes,
                                                 std::string* error) {
    if (!sacnCheckRoot(bytes, 0x00000008, error)) return std::nullopt;
    if (bytes.size() < 120 || get32be(bytes, 40) != 0x00000002 ||
        get32be(bytes, 114) != 0x00000001) {
        fail(error, "not an sACN universe-discovery packet"); return std::nullopt;
    }
    SacnDiscovery p;
    std::memcpy(p.cid.data(), bytes.data() + 22, 16);
    p.sourceName = getFixedString(bytes, 44, 64);
    p.page = bytes[118];
    p.lastPage = bytes[119];
    if ((bytes.size() - 120) % 2 != 0) {  // KI3: no silent trailing byte
        fail(error, "sACN discovery list truncated"); return std::nullopt;
    }
    for (std::size_t off = 120; off + 1 < bytes.size(); off += 2) {
        const std::uint16_t u = get16be(bytes, off);
        if (u < 1 || u > 63999) {  // KI3: mirror encoder
            fail(error, "sACN discovery universe out of range");
            return std::nullopt;
        }
        p.universes.push_back(u);
    }
    return p;
}

bool SacnReceiver::accept(const SacnData& p, std::int64_t nowMs) {
    if (p.universe != universe_ || p.priority > 200) return false;
    tick(nowMs);
    auto it = sources_.find(p.cid);
    if (p.options & kSacnOptionStreamTerminated) {
        if (it != sources_.end()) sources_.erase(it);
        return true;
    }
    if (it != sources_.end() && it->second.haveSequence) {
        const auto diff = std::int8_t(std::uint8_t(p.sequence - it->second.sequence));
        if (diff <= 0) return false;  // duplicate / out-of-order (wrap-safe)
    }
    Source& s = sources_[p.cid];
    s.priority = p.priority;
    s.sequence = p.sequence;
    s.haveSequence = true;
    s.lastSeenMs = nowMs;
    s.data = p.data;
    return true;
}
void SacnReceiver::tick(std::int64_t nowMs) {
    for (auto it = sources_.begin(); it != sources_.end();) {
        if (nowMs - it->second.lastSeenMs > timeoutMs_) it = sources_.erase(it);
        else ++it;
    }
}
std::optional<Bytes> SacnReceiver::output() const {
    const Source* best = nullptr;
    for (const auto& [cid, s] : sources_)
        if (!best || s.priority > best->priority) best = &s;
    if (!best) return std::nullopt;
    return best->data;
}
std::optional<std::uint8_t> SacnReceiver::activePriority() const {
    std::optional<std::uint8_t> best;
    for (const auto& [cid, s] : sources_)
        if (!best || s.priority > *best) best = s.priority;
    return best;
}

// --- RDM ---------------------------------------------------------------------
std::string RdmUid::toString() const {
    char buf[16];
    std::snprintf(buf, sizeof buf, "%04X:%08X", manufacturer, device);
    return buf;
}
std::uint16_t rdmChecksum(std::span<const std::uint8_t> bytes) {
    std::uint32_t sum = 0;
    for (auto b : bytes) sum += b;
    return std::uint16_t(sum & 0xFFFF);
}
namespace {
void putUid(Bytes& b, std::size_t off, RdmUid uid) {
    put16be(b, off, uid.manufacturer);
    put32be(b, off + 2, uid.device);
}
RdmUid getUid(std::span<const std::uint8_t> b, std::size_t off) {
    return {get16be(b, off), get32be(b, off + 2)};
}
}  // namespace
std::optional<Bytes> rdmEncode(const RdmPacket& p, std::string* error) {
    if (p.parameterData.size() > 231) { fail(error, "RDM parameter data > 231 bytes"); return std::nullopt; }
    const std::size_t msgLen = 24 + p.parameterData.size();  // bytes before checksum
    Bytes b(msgLen + 2, 0);
    b[0] = 0xCC;                       // RDM start code
    b[1] = 0x01;                       // sub-start code
    b[2] = std::uint8_t(msgLen);
    putUid(b, 3, p.destination);
    putUid(b, 9, p.source);
    b[15] = p.transaction;
    b[16] = p.portIdOrResponseType;
    b[17] = p.messageCount;
    put16be(b, 18, p.subDevice);
    b[20] = std::uint8_t(p.commandClass);
    put16be(b, 21, p.pid);
    b[23] = std::uint8_t(p.parameterData.size());
    // KC10: empty parameterData (normal GET) may have data() == nullptr;
    // memcpy(dst, nullptr, 0) is UB, so skip the copy when empty.
    if (!p.parameterData.empty())
        std::memcpy(b.data() + 24, p.parameterData.data(), p.parameterData.size());
    put16be(b, msgLen, rdmChecksum(std::span<const std::uint8_t>(b.data(), msgLen)));
    return b;
}
std::optional<RdmPacket> rdmDecode(std::span<const std::uint8_t> bytes, std::string* error) {
    if (bytes.size() < 26) { fail(error, "RDM packet too short"); return std::nullopt; }
    if (bytes[0] != 0xCC || bytes[1] != 0x01) { fail(error, "RDM start codes invalid"); return std::nullopt; }
    const std::size_t msgLen = bytes[2];
    if (msgLen < 24 || bytes.size() < msgLen + 2) { fail(error, "RDM message length invalid"); return std::nullopt; }
    const std::size_t pdl = bytes[23];
    if (msgLen != 24 + pdl) { fail(error, "RDM parameter data length mismatch"); return std::nullopt; }
    if (rdmChecksum(bytes.subspan(0, msgLen)) != get16be(bytes, msgLen)) {
        fail(error, "RDM checksum mismatch"); return std::nullopt;
    }
    RdmPacket p;
    p.destination = getUid(bytes, 3);
    p.source = getUid(bytes, 9);
    p.transaction = bytes[15];
    p.portIdOrResponseType = bytes[16];
    p.messageCount = bytes[17];
    p.subDevice = get16be(bytes, 18);
    p.commandClass = RdmCommandClass(bytes[20]);
    p.pid = get16be(bytes, 21);
    p.parameterData.assign(bytes.begin() + 24, bytes.begin() + 24 + pdl);
    return p;
}
RdmPacket rdmGet(RdmUid dest, RdmUid src, std::uint8_t transaction,
                 std::uint16_t pid, Bytes parameterData) {
    RdmPacket p;
    p.destination = dest; p.source = src; p.transaction = transaction;
    p.commandClass = RdmCommandClass::GetCommand; p.pid = pid;
    p.parameterData = std::move(parameterData);
    return p;
}
RdmPacket rdmSet(RdmUid dest, RdmUid src, std::uint8_t transaction,
                 std::uint16_t pid, Bytes parameterData) {
    RdmPacket p = rdmGet(dest, src, transaction, pid, std::move(parameterData));
    p.commandClass = RdmCommandClass::SetCommand;
    return p;
}
RdmPacket rdmDiscUniqueBranch(RdmUid src, std::uint8_t transaction, RdmUid lower, RdmUid upper) {
    RdmPacket p;
    p.destination = kRdmBroadcastUid; p.source = src; p.transaction = transaction;
    p.commandClass = RdmCommandClass::DiscoveryCommand;
    p.pid = kRdmPidDiscUniqueBranch;
    p.parameterData.resize(12);
    putUid(p.parameterData, 0, lower);
    putUid(p.parameterData, 6, upper);
    return p;
}
RdmPacket rdmDiscMute(RdmUid dest, RdmUid src, std::uint8_t transaction, bool mute) {
    RdmPacket p;
    p.destination = dest; p.source = src; p.transaction = transaction;
    p.commandClass = RdmCommandClass::DiscoveryCommand;
    p.pid = mute ? kRdmPidDiscMute : kRdmPidDiscUnMute;
    return p;
}
Bytes rdmDiscoveryResponseEncode(RdmUid uid) {
    Bytes uidBytes(6);
    putUid(uidBytes, 0, uid);
    const std::uint16_t sum = rdmChecksum(uidBytes);
    Bytes b;
    for (int i = 0; i < 7; ++i) b.push_back(0xFE);   // preamble
    b.push_back(0xAA);                                // delimiter
    auto encodeByte = [&b](std::uint8_t v) {
        b.push_back(std::uint8_t(v | 0xAA));
        b.push_back(std::uint8_t(v | 0x55));
    };
    for (auto v : uidBytes) encodeByte(v);
    encodeByte(std::uint8_t(sum >> 8));
    encodeByte(std::uint8_t(sum));
    return b;
}
std::optional<RdmUid> rdmDiscoveryResponseDecode(std::span<const std::uint8_t> bytes,
                                                 std::string* error) {
    std::size_t i = 0;
    while (i < bytes.size() && bytes[i] == 0xFE) ++i;
    if (i >= bytes.size() || bytes[i] != 0xAA) {
        fail(error, "RDM discovery response delimiter missing"); return std::nullopt;
    }
    ++i;
    if (bytes.size() - i < 16) { fail(error, "RDM discovery response truncated"); return std::nullopt; }
    std::array<std::uint8_t, 8> raw{};
    for (int k = 0; k < 8; ++k) {
        const std::uint8_t hi = bytes[i + k * 2], lo = bytes[i + k * 2 + 1];
        raw[k] = std::uint8_t((hi & 0x55) | (lo & 0xAA));
        // Each encoded byte must carry its mask bits.
        if ((hi & 0xAA) != 0xAA || (lo & 0x55) != 0x55) {
            fail(error, "RDM discovery response encoding invalid"); return std::nullopt;
        }
    }
    const std::uint16_t expected = std::uint16_t((raw[6] << 8) | raw[7]);
    if (rdmChecksum(std::span<const std::uint8_t>(raw.data(), 6)) != expected) {
        fail(error, "RDM discovery response checksum mismatch"); return std::nullopt;
    }
    return getUid(raw, 0);
}

SimulatedRdmBus::BranchReply SimulatedRdmBus::branch(RdmUid lower, RdmUid upper) const {
    BranchReply reply;
    int count = 0;
    for (const auto& uid : devices_) {
        if (muted_.count(uid)) continue;
        if (uid.to48() >= lower.to48() && uid.to48() <= upper.to48()) {
            ++count;
            reply.uid = uid;
            if (count > 1) { reply.result = BranchResult::Collision; return reply; }
        }
    }
    reply.result = count == 1 ? BranchResult::Single : BranchResult::None;
    return reply;
}

void RdmDiscovery::start() {
    started_ = true;
    error_ = false;
    steps_ = 0;
    found_.clear();
    foundSet_.clear();
    stack_.clear();
    stack_.emplace_back(0, kRdmBroadcastUid.to48());
}
bool RdmDiscovery::step() {
    if (!started_ || stack_.empty()) return false;
    if (steps_ >= maxSteps_) { error_ = true; stack_.clear(); return false; }
    const auto [lo, hi] = stack_.back();
    stack_.pop_back();
    ++steps_;
    const auto reply = branch_(RdmUid::from48(lo), RdmUid::from48(hi));
    using BR = SimulatedRdmBus::BranchResult;
    if (reply.result == BR::None) return !stack_.empty();
    if (reply.result == BR::Single) {
        if (foundSet_.insert(reply.uid.to48()).second) {
            found_.push_back(reply.uid);
            if (mute_) mute_(reply.uid);
            stack_.emplace_back(lo, hi);  // re-search range for further devices
        }
        // A repeat sighting means mute failed: do not loop forever.
        return !stack_.empty();
    }
    if (lo == hi) { error_ = true; return !stack_.empty(); }  // impossible collision
    const std::uint64_t mid = lo + (hi - lo) / 2;
    stack_.emplace_back(mid + 1, hi);
    stack_.emplace_back(lo, mid);
    return true;
}

}  // namespace lumen::hal
