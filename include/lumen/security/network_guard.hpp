// LUMEN security — network exposure guard.
// Default posture: loopback only, no telemetry, demo mode blocks DMX-over-IP
// transmit (Art-Net 6454/udp, sACN 5568/udp) outright. Any non-loopback
// listener requires authentication + TLS and an explicit operator opt-in.
// Also classifies addresses and screens outbound URLs (SSRF: cloud metadata
// and private ranges blocked unless explicitly allowed).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::security {

enum class AddrClass { Loopback, PrivateLan, LinkLocal, Public, Any, Invalid, Metadata };
AddrClass classifyAddress(const std::string& ip);  // IPv4 + basic IPv6 (::1, fe80:, fc/fd, ::)
const char* addrClassName(AddrClass c);

struct ListenerConfig {
    std::string name;        // "remote-control", "osc-in", ...
    std::string bindAddress = "127.0.0.1";
    std::uint16_t port = 0;
    bool udp = false;
    bool authRequired = true;
    bool tls = false;
    bool transmit = false;   // sends DMX-over-IP / control out
};

struct ExposurePolicy {
    bool demoMode = true;
    bool allowLan = false;          // operator opt-in for LAN listeners
    bool allowPublic = false;       // never default; explicit + auth + TLS
    bool requireAuthOffLoopback = true;
    bool requireTlsOffLoopback = true;
};

struct Finding { std::string listener, severity, message; }; // severity: block|warn|ok
struct ExposureReport {
    std::vector<Finding> findings;
    bool blocked() const;
    std::size_t count(const std::string& severity) const;
};

ExposureReport auditListeners(const std::vector<ListenerConfig>& listeners,
                              const ExposurePolicy& policy);
bool isDmxOverIpPort(std::uint16_t port, bool udp);

// Outbound URL screen. Returns "" if allowed, else reason.
struct UrlPolicy { bool allowPrivate = false; bool allowHttp = false; };
std::string checkOutboundUrl(const std::string& url, const UrlPolicy& policy = {});

} // namespace lumen::security
