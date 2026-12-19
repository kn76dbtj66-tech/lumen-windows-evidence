#include "lumen/net2/udp_listener.hpp"

#include <array>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
// Parent CMake must link ws2_32 on Windows for lumen_core.
using SocketHandle = SOCKET;
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketHandle = int;
#endif

namespace lumen::net2 {
namespace {

constexpr std::size_t kMaxDatagram = 2048; // ArtDmx 530, sACN <= 638+disc.

SocketHandle toSocket(std::intptr_t h) {
    return static_cast<SocketHandle>(h);
}
std::string lastError(const char* what) {
#if defined(_WIN32)
    return std::string(what) + " failed, WSA error " +
           std::to_string(WSAGetLastError());
#else
    return std::string(what) + " failed: " + std::strerror(errno);
#endif
}
void closeSocket(SocketHandle s) {
#if defined(_WIN32)
    closesocket(s);
#else
    ::close(s);
#endif
}
sockaddr_in makeAddr(Ipv4 ip, std::uint16_t port) {
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    std::memcpy(&a.sin_addr.s_addr, ip.octets.data(), 4);
    return a;
}

} // namespace

UdpListener::~UdpListener() { close(); }

Result UdpListener::open(const UdpListenConfig& config) {
    close();
    config_ = config;
    stats_ = {};
#if defined(_WIN32)
    static const bool wsaReady = [] {
        WSADATA wsa;
        return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    if (!wsaReady) return Result::fail("WSAStartup failed");
#endif
    SocketHandle s = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#if defined(_WIN32)
    if (s == INVALID_SOCKET) return Result::fail(lastError("socket"));
#else
    if (s < 0) return Result::fail(lastError("socket"));
#endif
    auto fail = [&](const char* what) {
        std::string e = lastError(what);
        closeSocket(s);
        return Result::fail(e);
    };
    if (config.reuseAddress) {
        int one = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR,
                   reinterpret_cast<const char*>(&one), sizeof(one));
#if defined(SO_REUSEPORT) && !defined(_WIN32)
        setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &one, sizeof(one));
#endif
    }
    int rcvBuf = static_cast<int>(config.recvBufferBytes);
    setsockopt(s, SOL_SOCKET, SO_RCVBUF,
               reinterpret_cast<const char*>(&rcvBuf), sizeof(rcvBuf));
    sockaddr_in addr = makeAddr(config.bindAddress, config.port);
    if (::bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0)
        return fail("bind");
    // Non-blocking: poll() drains what is there, never waits.
#if defined(_WIN32)
    u_long nonBlocking = 1;
    if (ioctlsocket(s, FIONBIO, &nonBlocking) != 0) return fail("ioctlsocket");
#else
    int flags = fcntl(s, F_GETFL, 0);
    if (flags < 0 || fcntl(s, F_SETFL, flags | O_NONBLOCK) != 0)
        return fail("fcntl(O_NONBLOCK)");
#endif
    // sACN multicast reception membership (receive-only by construction).
    for (std::uint16_t universe : config.sacnMulticastUniverses) {
        auto group = sacnMulticastAddress(universe);
        if (!group) {
            closeSocket(s);
            return Result::fail("sACN multicast universe out of range: " +
                                std::to_string(universe));
        }
        ip_mreq mreq{};
        std::memcpy(&mreq.imr_multiaddr.s_addr, group->octets.data(), 4);
        std::memcpy(&mreq.imr_interface.s_addr,
                    config.multicastInterface.octets.data(), 4);
        if (setsockopt(s, IPPROTO_IP, IP_ADD_MEMBERSHIP,
                       reinterpret_cast<const char*>(&mreq),
                       sizeof(mreq)) != 0)
            return fail("IP_ADD_MEMBERSHIP");
        joinedGroups_.push_back(*group);
        ++stats_.multicastGroupsJoined;
    }
    sockaddr_in bound{};
#if defined(_WIN32)
    int len = sizeof(bound);
#else
    socklen_t len = sizeof(bound);
#endif
    if (getsockname(s, reinterpret_cast<sockaddr*>(&bound), &len) == 0)
        boundPort_ = ntohs(bound.sin_port);
    else
        boundPort_ = config.port;
    handle_ = static_cast<std::intptr_t>(s);
    return Result::success();
}

void UdpListener::close() {
    if (handle_ >= 0) {
        SocketHandle s = toSocket(handle_);
        for (const Ipv4& group : joinedGroups_) {
            ip_mreq mreq{};
            std::memcpy(&mreq.imr_multiaddr.s_addr, group.octets.data(), 4);
            std::memcpy(&mreq.imr_interface.s_addr,
                        config_.multicastInterface.octets.data(), 4);
            setsockopt(s, IPPROTO_IP, IP_DROP_MEMBERSHIP,
                       reinterpret_cast<const char*>(&mreq), sizeof(mreq));
        }
        closeSocket(s);
        handle_ = -1;
    }
    joinedGroups_.clear();
    boundPort_ = 0;
}

int UdpListener::poll(ReceiveEngine& engine, std::int64_t nowMs,
                      std::size_t maxDatagrams) {
    if (handle_ < 0) return -1;
    SocketHandle s = toSocket(handle_);
    std::array<std::uint8_t, kMaxDatagram> buf;
    int ingested = 0;
    for (std::size_t i = 0; i < maxDatagrams; ++i) {
        sockaddr_in from{};
#if defined(_WIN32)
        int fromLen = sizeof(from);
#else
        socklen_t fromLen = sizeof(from);
#endif
        // NOTE: recvfrom only. There is intentionally no send path here.
        auto n = ::recvfrom(s, reinterpret_cast<char*>(buf.data()),
                            static_cast<int>(buf.size()), 0,
                            reinterpret_cast<sockaddr*>(&from), &fromLen);
        if (n < 0) {
#if defined(_WIN32)
            int e = WSAGetLastError();
            if (e == WSAEWOULDBLOCK) break;
#else
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
#endif
            ++stats_.recvErrors;
            break;
        }
        Ipv4 sender{};
        std::memcpy(sender.octets.data(), &from.sin_addr.s_addr, 4);
        ++stats_.datagramsReceived;
        stats_.bytesReceived += static_cast<std::uint64_t>(n);
        engine.ingest(
            std::span<const std::uint8_t>(buf.data(),
                                          static_cast<std::size_t>(n)),
            sender, ntohs(from.sin_port), nowMs);
        ++ingested;
    }
    return ingested;
}

} // namespace lumen::net2
