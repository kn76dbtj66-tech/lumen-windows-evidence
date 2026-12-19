#pragma once
// Listen-only UDP transport for Art-Net (6454) / sACN E1.31 (5568) receive.
// SAFETY: this class deliberately exposes NO send/transmit API of any kind.
// It binds, optionally joins sACN multicast groups (receive membership
// only), and feeds received datagrams into a ReceiveEngine, whose output
// is an in-memory virtual DMX monitor. Nothing received here can reach a
// physical output. Opening a listener is always an explicit operator
// action; nothing auto-opens.
#include "lumen/net2/receiver.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace lumen::net2 {

struct UdpListenConfig {
    Ipv4 bindAddress{{0, 0, 0, 0}}; // 0.0.0.0 = all interfaces
    std::uint16_t port = kArtNetUdpPort; // 0 = ephemeral (tests)
    bool reuseAddress = true; // Art-Net nodes share 6454 on one host
    // sACN universes whose multicast group (239.255.hi.lo) to join for
    // reception. Empty = unicast/broadcast only.
    std::vector<std::uint16_t> sacnMulticastUniverses;
    Ipv4 multicastInterface{{0, 0, 0, 0}}; // 0.0.0.0 = OS default iface
    std::size_t recvBufferBytes = 1u << 20;
};

struct UdpListenStats {
    std::uint64_t datagramsReceived = 0;
    std::uint64_t bytesReceived = 0;
    std::uint64_t recvErrors = 0;
    std::uint64_t oversizedDropped = 0; // > max datagram we accept
    std::uint32_t multicastGroupsJoined = 0;
};

class UdpListener {
public:
    UdpListener() = default;
    ~UdpListener();
    UdpListener(const UdpListener&) = delete;
    UdpListener& operator=(const UdpListener&) = delete;

    // Bind + set non-blocking + join requested multicast groups.
    // On failure the socket is closed again and error describes why.
    Result open(const UdpListenConfig& config);
    void close();
    bool isOpen() const { return handle_ >= 0; }
    std::uint16_t boundPort() const { return boundPort_; }
    const UdpListenStats& stats() const { return stats_; }
    const UdpListenConfig& config() const { return config_; }

    // Drain up to maxDatagrams pending datagrams into the engine.
    // Returns the number ingested, or -1 when not open / hard error.
    // Never blocks, never transmits.
    int poll(ReceiveEngine& engine, std::int64_t nowMs,
             std::size_t maxDatagrams = 256);

private:
    std::intptr_t handle_ = -1; // POSIX fd / Winsock SOCKET
    std::uint16_t boundPort_ = 0;
    UdpListenConfig config_{};
    UdpListenStats stats_{};
    std::vector<Ipv4> joinedGroups_;
};

} // namespace lumen::net2
