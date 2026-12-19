#pragma once
// Wire parsers for Art-Net (ArtDmx / ArtPollReply) and sACN E1.31
// (data / universe-discovery / synchronization). LISTEN-ONLY: this header
// declares parsers for received datagrams and nothing that can transmit.
// Parsers are total functions over untrusted bytes: bounds-checked, no
// exceptions, structured error codes, never read past the span.
#include "lumen/net2/discovery.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace lumen::net2 {

enum class ParseError {
    None,
    TooShort,
    BadMagic,          // Art-Net ID / ACN packet identifier mismatch
    BadVersion,        // Art-Net ProtVer < 14, bad preamble/postamble
    UnsupportedOpCode, // recognised protocol, opcode/vector we do not handle
    BadLength,         // declared length invalid (odd ArtDmx, >512, ...)
    LengthMismatch,    // declared length disagrees with datagram size
    InvalidField,      // field value out of spec range
    UnknownProtocol,   // neither Art-Net nor sACN magic
};
const char* parseErrorName(ParseError e);

struct ArtDmxPacket {
    std::uint8_t sequence = 0; // 0 = sequencing disabled by sender
    std::uint8_t physical = 0;
    ArtNetPortAddress portAddress{};
    std::vector<std::uint8_t> slots; // 2..512, even count per spec
    bool trailingBytes = false;      // datagram longer than declared length
};

struct ArtPollReplyPacket {
    ArtPollReply node; // mapped into the discovery model
    std::uint16_t firmwareVersion = 0;
    std::uint8_t status1 = 0, status2 = 0, status3 = 0;
    std::uint8_t style = 0;
    std::array<std::uint8_t, 4> goodInput{}, goodOutput{};
    std::string nodeReport;
    bool namesSanitized = false; // non-printable bytes replaced / fallback used
};

struct SacnDataPacket {
    Cid cid{};
    std::string sourceName;
    std::uint8_t priority = kSacnDefaultPriority; // 0..200
    std::uint16_t syncUniverse = 0;               // 0 = no sync
    std::uint8_t sequence = 0;
    bool previewData = false;
    bool streamTerminated = false;
    bool forceSync = false;
    std::uint16_t universe = 0;  // 1..63999
    std::uint8_t startCode = 0;  // 0 = DMX512; others (RDM etc.) not applied
    std::vector<std::uint8_t> slots; // 0..512 (count-1 of DMP property values)
    bool namesSanitized = false;
};

struct SacnDiscoveryPacket {
    Cid cid{};
    std::string sourceName;
    std::uint8_t page = 0;
    std::uint8_t lastPage = 0;
    std::vector<std::uint16_t> universes; // as listed (validated 1..63999)
};

struct SacnSyncPacket {
    Cid cid{};
    std::uint8_t sequence = 0;
    std::uint16_t syncUniverse = 0; // 1..63999
};

using ParsedPacket = std::variant<ArtDmxPacket, ArtPollReplyPacket,
                                  SacnDataPacket, SacnDiscoveryPacket,
                                  SacnSyncPacket>;

struct ParseOutcome {
    bool ok = false;
    ParseError error = ParseError::None;
    std::string detail;
    Protocol protocol = Protocol::ArtNet; // meaningful when magic matched
    bool magicMatched = false;
    ParsedPacket packet; // valid only when ok
    explicit operator bool() const { return ok; }
};

// Dispatch on magic: "Art-Net\0" -> Art-Net, ACN identifier -> sACN.
ParseOutcome parseDatagram(std::span<const std::uint8_t> data);
ParseOutcome parseArtNet(std::span<const std::uint8_t> data);
ParseOutcome parseSacn(std::span<const std::uint8_t> data);

} // namespace lumen::net2
