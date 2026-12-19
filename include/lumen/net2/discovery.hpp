#pragma once
// Discovery model: what ArtPollReply (Art-Net) and E1.31 universe-discovery /
// source announcements (sACN) *would* tell us, fed in as plain structs by a
// future transport or by tests. Nothing here sends a poll or joins a group.
#include "lumen/net2/common.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::net2 {

enum class Protocol { ArtNet, Sacn };
const char* protocolName(Protocol p);

inline constexpr std::uint16_t kArtNetUdpPort = 6454;
inline constexpr std::uint16_t kSacnUdpPort = 5568;
inline constexpr std::uint16_t kSacnMaxUniverse = 63999; // E1.31: 1..63999
inline constexpr std::uint8_t kSacnMaxPriority = 200;    // E1.31: 0..200
inline constexpr std::uint8_t kSacnDefaultPriority = 100;

// Art-Net 15-bit Port-Address: Net (7 bits) : Sub-Net (4) : Universe (4).
struct ArtNetPortAddress {
    std::uint8_t net = 0;      // 0..127
    std::uint8_t subnet = 0;   // 0..15
    std::uint8_t universe = 0; // 0..15
    bool valid() const { return net <= 127 && subnet <= 15 && universe <= 15; }
    std::uint16_t to15Bit() const {
        return static_cast<std::uint16_t>((net << 8) | (subnet << 4) | universe);
    }
    static std::optional<ArtNetPortAddress> from15Bit(std::uint16_t v);
    std::string toString() const; // "net:subnet:universe"
    friend bool operator==(const ArtNetPortAddress&,
                           const ArtNetPortAddress&) = default;
    friend bool operator<(const ArtNetPortAddress& a,
                          const ArtNetPortAddress& b) {
        return a.to15Bit() < b.to15Bit();
    }
};

// One physical port of an Art-Net node (ArtPollReply PortTypes/SwIn/SwOut).
// subnetUniverse is the low byte: (subnet << 4) | universe.
struct ArtNetPort {
    bool input = false;  // can receive DMX from the rig (ArtDmx in)
    bool output = false; // can output DMX to the rig
    std::uint8_t subnetUniverse = 0;
    bool rdmCapable = false;
};

// Model of an ArtPollReply. Field limits follow the Art-Net spec's fixed
// string sizes (ShortName 18 incl. NUL -> 17 visible, LongName 64 -> 63).
struct ArtPollReply {
    Ipv4 ip{};
    std::uint16_t udpPort = kArtNetUdpPort;
    MacAddress mac{};
    std::string shortName;
    std::string longName;
    std::string nodeReport;
    std::uint16_t oemCode = 0;
    std::uint16_t estaCode = 0;
    std::uint8_t netSwitch = 0; // top 7 bits of every port's Port-Address
    std::uint8_t subSwitch = 0; // bits 7..4 when a port leaves subnet unset*
    std::vector<ArtNetPort> ports; // 1..4
    std::uint8_t bindIndex = 1;    // 1.. for multi-homed / bound nodes
    Ipv4 bindIp{};
    bool dhcpCapable = false;
    bool dhcpEnabled = false;
    bool supportsRdm = false;
    bool webConfigCapable = false;

    Result validate() const;
    // Effective Port-Address of port i: netSwitch + the port's low byte.
    // (*The model stores the resolved low byte per port; subSwitch is kept
    // only as reported metadata.)
    std::optional<ArtNetPortAddress> portAddress(std::size_t i) const;
    std::vector<ArtNetPortAddress> outputUniverses() const; // sorted, unique
    std::vector<ArtNetPortAddress> inputUniverses() const;
};

// Model of an sACN source as learned from E1.31 universe discovery (and the
// source name / priority carried by its data packets). `universes` is the
// discovery list: sorted, unique, each 1..63999.
struct SacnSource {
    Cid cid{};
    std::string name; // <= 63 visible chars (64-byte field incl. NUL)
    Ipv4 ip{};
    std::uint16_t udpPort = kSacnUdpPort;
    std::vector<std::uint16_t> universes;
    std::uint8_t priority = kSacnDefaultPriority; // 0..200
    std::uint16_t syncUniverse = 0;               // 0 = none, else 1..63999
    bool previewData = false; // sources flagging preview must not drive rig

    Result validate() const;
};

// E1.31 multicast group for a universe: 239.255.<hi>.<lo>. Pure arithmetic;
// joining the group is a future transport's job, never done here.
std::optional<Ipv4> sacnMulticastAddress(std::uint16_t universe);

struct DiscoveredNode {
    std::string key; // stable identity: "artnet:<mac|ip>" / "sacn:<cid>"
    Protocol protocol = Protocol::ArtNet;
    std::optional<ArtPollReply> artnet;
    std::optional<SacnSource> sacn;
    std::int64_t firstSeenMs = 0;
    std::int64_t lastSeenMs = 0;
    std::uint64_t seenCount = 0;
    std::string displayName() const;
    Ipv4 ip() const;
    bool stale(std::int64_t nowMs, std::int64_t ttlMs) const {
        return nowMs - lastSeenMs > ttlMs;
    }
};

enum class DiscoveryEventKind {
    Appeared,
    Refreshed,
    IpChanged,
    NameChanged,
    UniversesChanged,
    Expired,
    DuplicateIp,  // two distinct nodes claim one IP
    DuplicateMac, // two distinct Art-Net nodes claim one MAC
};
struct DiscoveryEvent {
    DiscoveryEventKind kind;
    std::string key;
    std::string detail;
    std::int64_t atMs = 0;
};
const char* discoveryEventName(DiscoveryEventKind k);

// Registry of discovered nodes with TTL expiry. Deterministic: nodes() is
// sorted by key; events are emitted in ingest order.
class DiscoveryRegistry {
public:
    explicit DiscoveryRegistry(std::int64_t ttlMs = 10000) : ttlMs_(ttlMs) {}
    std::int64_t ttlMs() const { return ttlMs_; }

    // Validate + insert/refresh. Events (if `events` non-null) describe what
    // changed, including duplicate IP/MAC sightings against other nodes.
    Result ingestArtNet(const ArtPollReply& reply, std::int64_t nowMs,
                        std::vector<DiscoveryEvent>* events = nullptr);
    Result ingestSacn(const SacnSource& source, std::int64_t nowMs,
                      std::vector<DiscoveryEvent>* events = nullptr);

    // Drop nodes not seen within the TTL; returns their Expired events.
    std::vector<DiscoveryEvent> expire(std::int64_t nowMs);

    std::vector<DiscoveredNode> nodes() const; // sorted by key
    const DiscoveredNode* find(const std::string& key) const;
    std::size_t size() const { return nodes_.size(); }
    void clear() { nodes_.clear(); }

    // Identity keys, exposed so callers/tests can predict them.
    static std::string artNetKey(const ArtPollReply& r);
    static std::string sacnKey(const SacnSource& s);

private:
    Result ingest(DiscoveredNode node, std::int64_t nowMs,
                  std::vector<DiscoveryEvent>* events);
    std::int64_t ttlMs_;
    std::vector<DiscoveredNode> nodes_; // kept sorted by key
};

} // namespace lumen::net2
