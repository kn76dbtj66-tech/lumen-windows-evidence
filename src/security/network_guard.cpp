#include "lumen/security/network_guard.hpp"
#include <algorithm>
#include <cctype>

namespace lumen::security {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool parseV4(const std::string& ip, int oct[4]) {
    std::size_t start = 0;
    for (int i = 0; i < 4; ++i) {
        const auto dot = ip.find('.', start);
        const std::string part = ip.substr(start, dot == std::string::npos ? dot : dot - start);
        if (part.empty() || part.size() > 3) return false;
        for (char c : part) if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        oct[i] = std::stoi(part);
        if (oct[i] > 255) return false;
        if (i < 3) { if (dot == std::string::npos) return false; start = dot + 1; }
        else if (dot != std::string::npos) return false;
    }
    return true;
}
} // namespace

AddrClass classifyAddress(const std::string& ipIn) {
    const std::string ip = lower(ipIn);
    if (ip.empty()) return AddrClass::Invalid;
    if (ip == "0.0.0.0" || ip == "::" || ip == "*") return AddrClass::Any;
    if (ip == "::1" || ip == "localhost") return AddrClass::Loopback;
    if (ip.find(':') != std::string::npos) {           // IPv6 (coarse)
        if (ip.rfind("fe8", 0) == 0 || ip.rfind("fe9", 0) == 0 ||
            ip.rfind("fea", 0) == 0 || ip.rfind("feb", 0) == 0) return AddrClass::LinkLocal;
        if (ip.rfind("fc", 0) == 0 || ip.rfind("fd", 0) == 0) return AddrClass::PrivateLan;
        if (ip.rfind("::ffff:", 0) == 0) return classifyAddress(ip.substr(7));
        return AddrClass::Public;
    }
    int o[4];
    if (!parseV4(ip, o)) return AddrClass::Invalid;
    if (o[0] == 127) return AddrClass::Loopback;
    if (o[0] == 169 && o[1] == 254 && o[2] == 169 && o[3] == 254) return AddrClass::Metadata;
    if (o[0] == 169 && o[1] == 254) return AddrClass::LinkLocal;
    if (o[0] == 10 || (o[0] == 172 && o[1] >= 16 && o[1] <= 31) ||
        (o[0] == 192 && o[1] == 168) || (o[0] == 100 && o[1] >= 64 && o[1] <= 127))
        return AddrClass::PrivateLan;
    if (o[0] == 0) return AddrClass::Any;
    return AddrClass::Public;
}
const char* addrClassName(AddrClass c) {
    switch (c) {
    case AddrClass::Loopback: return "loopback";
    case AddrClass::PrivateLan: return "private-lan";
    case AddrClass::LinkLocal: return "link-local";
    case AddrClass::Public: return "public";
    case AddrClass::Any: return "any-interface";
    case AddrClass::Metadata: return "cloud-metadata";
    case AddrClass::Invalid: return "invalid";
    }
    return "invalid";
}

bool isDmxOverIpPort(std::uint16_t port, bool udp) {
    return udp && (port == 6454 || port == 5568); // Art-Net / sACN
}

bool ExposureReport::blocked() const { return count("block") > 0; }
std::size_t ExposureReport::count(const std::string& severity) const {
    return static_cast<std::size_t>(std::count_if(findings.begin(), findings.end(),
        [&](const Finding& f) { return f.severity == severity; }));
}

ExposureReport auditListeners(const std::vector<ListenerConfig>& listeners,
                              const ExposurePolicy& policy) {
    ExposureReport r;
    for (const auto& l : listeners) {
        const AddrClass cls = classifyAddress(l.bindAddress);
        auto add = [&](const char* sev, std::string msg) {
            r.findings.push_back({l.name, sev, std::move(msg)});
        };
        if (cls == AddrClass::Invalid) { add("block", "unparseable bind address: " + l.bindAddress); continue; }
        if (policy.demoMode && l.transmit && isDmxOverIpPort(l.port, l.udp)) {
            add("block", "DMX-over-IP transmit blocked in demo mode (SAFETY.md)");
            continue;
        }
        if (cls == AddrClass::Loopback) { add("ok", "loopback only"); continue; }
        // Off-loopback from here.
        if (cls == AddrClass::Any && !policy.allowLan && !policy.allowPublic)
            add("block", "binds all interfaces but LAN/public exposure not opted in");
        else if ((cls == AddrClass::PrivateLan || cls == AddrClass::LinkLocal) && !policy.allowLan)
            add("block", std::string("LAN listener (") + addrClassName(cls) + ") not opted in");
        else if (cls == AddrClass::Public && !policy.allowPublic)
            add("block", "public-internet listener not opted in");
        else if (cls == AddrClass::Metadata)
            add("block", "metadata address must never be a listener");
        else
            add("warn", std::string("exposed on ") + addrClassName(cls) + " by operator opt-in");
        if (policy.requireAuthOffLoopback && !l.authRequired)
            add("block", "off-loopback listener without authentication");
        if (policy.requireTlsOffLoopback && !l.tls && !l.udp)
            add("block", "off-loopback TCP listener without TLS");
        if (l.port != 0 && l.port < 1024)
            add("warn", "privileged port (<1024) needs elevation");
    }
    return r;
}

std::string checkOutboundUrl(const std::string& url, const UrlPolicy& policy) {
    const auto schemeEnd = url.find("://");
    if (schemeEnd == std::string::npos) return "missing scheme";
    const std::string scheme = lower(url.substr(0, schemeEnd));
    if (scheme != "https" && !(policy.allowHttp && scheme == "http"))
        return "scheme not allowed: " + scheme;
    std::string rest = url.substr(schemeEnd + 3);
    const auto slash = rest.find_first_of("/?#");
    std::string hostport = rest.substr(0, slash);
    const auto at = hostport.rfind('@');
    if (at != std::string::npos) hostport = hostport.substr(at + 1); // userinfo trick
    std::string host = hostport;
    if (!host.empty() && host[0] == '[') {                            // [v6]:port
        const auto close = host.find(']');
        if (close == std::string::npos) return "malformed IPv6 host";
        host = host.substr(1, close - 1);
    } else {
        const auto colon = host.rfind(':');
        if (colon != std::string::npos) host = host.substr(0, colon);
    }
    if (host.empty()) return "empty host";
    const AddrClass cls = classifyAddress(host);
    if (cls == AddrClass::Metadata) return "cloud metadata endpoint blocked";
    if (!policy.allowPrivate &&
        (cls == AddrClass::Loopback || cls == AddrClass::PrivateLan ||
         cls == AddrClass::LinkLocal || cls == AddrClass::Any))
        return std::string("private/loopback destination blocked (") + addrClassName(cls) + ")";
    return "";
}

} // namespace lumen::security
