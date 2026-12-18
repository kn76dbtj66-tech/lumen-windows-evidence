#pragma once
// LUMEN virtual networking protocols: Art-Net ArtDMX, sACN (E1.31), RDM,
// MIDI mapping and OSC — packet/message encode, decode and validation ONLY.
//
// SAFETY (AGENTS.md / SAFETY.md): demo mode. There are no sockets, no send
// paths and no hardware access in this module. "Transmission" is an
// in-memory loopback bus; tryTransmit() always refuses. Unblocking real
// output requires Antonio's explicit decision + safety review.
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace lumen::show {

using Bytes = std::vector<std::uint8_t>;

// ---- safety guard + in-memory loopback --------------------------------------
struct TransmitGuard {
    static constexpr bool kTransmitEnabled = false;
    // Always refuses: no network/hardware output exists in demo mode.
    static bool tryTransmit(const std::string& /*protocol*/, const Bytes& /*packet*/) {
        return false;
    }
};

class VirtualLoopbackBus {
public:
    using Handler = std::function<void(const std::string& protocol, const Bytes& packet)>;
    void subscribe(Handler h) { handlers_.push_back(std::move(h)); }
    // Deliver a packet to in-memory subscribers only. Never leaves the process.
    void publish(const std::string& protocol, const Bytes& packet) {
        ++published_;
        for (auto& h : handlers_) h(protocol, packet);
    }
    [[nodiscard]] std::uint64_t publishedCount() const { return published_; }
private:
    std::vector<Handler> handlers_;
    std::uint64_t published_ = 0;
};

// ---- Art-Net ArtDMX ----------------------------------------------------------
struct ArtDmxPacket {
    std::uint8_t sequence = 0;    // 0 = sequencing disabled
    std::uint8_t physical = 0;
    std::uint16_t portAddress = 0;  // 15-bit: Net(7) SubNet(4) Universe(4)
    Bytes data;                     // 2..512, even length
    [[nodiscard]] int net() const { return (portAddress >> 8) & 0x7F; }
    [[nodiscard]] int subnet() const { return (portAddress >> 4) & 0xF; }
    [[nodiscard]] int universe() const { return portAddress & 0xF; }
    static std::uint16_t makePortAddress(int net, int subnet, int universe) {
        return std::uint16_t(((net & 0x7F) << 8) | ((subnet & 0xF) << 4) | (universe & 0xF));
    }
};
[[nodiscard]] std::optional<Bytes> artDmxEncode(const ArtDmxPacket& p, std::string* error = nullptr);
[[nodiscard]] std::optional<ArtDmxPacket> artDmxDecode(std::span<const std::uint8_t> bytes,
                                                       std::string* error = nullptr);

// ---- sACN / E1.31 -------------------------------------------------------------
struct SacnPacket {
    std::array<std::uint8_t, 16> cid{};
    std::string sourceName;         // <= 63 chars
    std::uint8_t priority = 100;    // 0..200
    std::uint16_t syncAddress = 0;
    std::uint8_t sequence = 0;
    std::uint8_t options = 0;       // preview/terminated/force-sync bits
    std::uint16_t universe = 1;     // 1..63999
    std::uint8_t startCode = 0;
    Bytes data;                     // 1..512 slots
};
[[nodiscard]] std::optional<Bytes> sacnEncode(const SacnPacket& p, std::string* error = nullptr);
[[nodiscard]] std::optional<SacnPacket> sacnDecode(std::span<const std::uint8_t> bytes,
                                                   std::string* error = nullptr);
// Multicast group for a universe, computed only (never joined/sent to).
[[nodiscard]] std::string sacnMulticastAddress(std::uint16_t universe);

// ---- RDM (virtual packet codec) ----------------------------------------------
struct RdmUid {
    std::uint16_t manufacturer = 0;
    std::uint32_t device = 0;
    [[nodiscard]] bool isBroadcast() const { return manufacturer == 0xFFFF && device == 0xFFFFFFFFu; }
    [[nodiscard]] std::string toString() const;
    bool operator==(const RdmUid&) const = default;
};
enum class RdmCommandClass : std::uint8_t {
    DiscoveryCommand = 0x10, DiscoveryResponse = 0x11,
    GetCommand = 0x20, GetResponse = 0x21,
    SetCommand = 0x30, SetResponse = 0x31,
};
struct RdmPacket {
    RdmUid destination, source;
    std::uint8_t transaction = 0;
    std::uint8_t responseType = 0;   // port id in commands
    std::uint8_t messageCount = 0;
    std::uint16_t subDevice = 0;
    RdmCommandClass commandClass = RdmCommandClass::GetCommand;
    std::uint16_t pid = 0;           // parameter ID, e.g. 0x00F0 = DMX start address
    Bytes parameterData;             // <= 231 bytes
};
[[nodiscard]] std::optional<Bytes> rdmEncode(const RdmPacket& p, std::string* error = nullptr);
[[nodiscard]] std::optional<RdmPacket> rdmDecode(std::span<const std::uint8_t> bytes,
                                                 std::string* error = nullptr);
[[nodiscard]] std::uint16_t rdmChecksum(std::span<const std::uint8_t> bytes);

// ---- MIDI ---------------------------------------------------------------------
enum class MidiKind { NoteOff, NoteOn, PolyAftertouch, ControlChange,
                      ProgramChange, ChannelAftertouch, PitchBend };
struct MidiMessage {
    MidiKind kind = MidiKind::NoteOn;
    int channel = 1;      // 1..16
    int data1 = 0;        // note / CC number / program (0..127)
    int data2 = 0;        // velocity / value (0..127; pitch bend 0..16383)
    bool operator==(const MidiMessage&) const = default;
};
[[nodiscard]] std::optional<Bytes> midiEncode(const MidiMessage& m);
// Streaming parser with running-status support; feed bytes as they arrive.
class MidiParser {
public:
    std::vector<MidiMessage> feed(std::span<const std::uint8_t> bytes);
    void reset() { runningStatus_ = 0; pending_.clear(); }
private:
    std::uint8_t runningStatus_ = 0;
    Bytes pending_;
};

struct MidiMapping {
    int channel = 0;               // 0 = any
    MidiKind kind = MidiKind::ControlChange;
    int number = 0;                // note/CC number
    std::string target;            // e.g. "fader:1", "go", "grandmaster"
    double outMin = 0.0, outMax = 1.0;
    bool invert = false;
    bool toggle = false;           // note-on toggles instead of momentary
};
struct MappedValue {
    std::string target;
    double normalized = 0.0;       // 0..1 after invert
    double value = 0.0;            // scaled to outMin..outMax
    bool active = false;           // note held / toggle state
};
class MidiMapper {
public:
    bool addMapping(MidiMapping m);
    bool removeMapping(const std::string& target);
    [[nodiscard]] std::size_t mappingCount() const { return mappings_.size(); }
    std::vector<MappedValue> process(const MidiMessage& msg);
    // Learn mode: next note/CC message becomes a mapping for target.
    void startLearn(std::string target) { learnTarget_ = std::move(target); }
    [[nodiscard]] bool learning() const { return !learnTarget_.empty(); }
    void cancelLearn() { learnTarget_.clear(); }
private:
    std::vector<MidiMapping> mappings_;
    std::map<std::string, bool> toggleState_;
    std::string learnTarget_;
};

// ---- OSC ----------------------------------------------------------------------
using OscArg = std::variant<std::int32_t, float, std::string, Bytes, bool>;
struct OscMessage {
    std::string address;           // must start with '/'
    std::vector<OscArg> args;
    bool operator==(const OscMessage&) const = default;
};
[[nodiscard]] std::optional<Bytes> oscBuild(const OscMessage& m, std::string* error = nullptr);
[[nodiscard]] std::optional<OscMessage> oscParse(std::span<const std::uint8_t> bytes,
                                                 std::string* error = nullptr);
// Bundle: "#bundle" + 64-bit timetag + size-prefixed messages (no nesting).
[[nodiscard]] std::optional<Bytes> oscBuildBundle(std::uint64_t timetag,
                                                  const std::vector<OscMessage>& msgs);
[[nodiscard]] std::optional<std::vector<OscMessage>> oscParseBundle(
    std::span<const std::uint8_t> bytes, std::uint64_t* timetagOut = nullptr,
    std::string* error = nullptr);
// OSC address pattern: '*' (any run), '?' (one char), '[abc]' / '[a-z]'.
[[nodiscard]] bool oscPatternMatches(const std::string& pattern, const std::string& address);

}  // namespace lumen::show
