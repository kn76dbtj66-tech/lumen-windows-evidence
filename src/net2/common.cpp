#include "lumen/net2/common.hpp"

#include <cctype>

namespace lumen::net2 {

std::uint64_t fnv1a64(std::string_view data) {
    std::uint64_t h = 14695981039346656037ull;
    for (char c : data) {
        h ^= static_cast<std::uint8_t>(c);
        h *= 1099511628211ull;
    }
    return h;
}

std::string hex64(std::uint64_t v) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out(16, '0');
    for (int i = 15; i >= 0; --i) {
        out[static_cast<std::size_t>(i)] = kHex[v & 0xF];
        v >>= 4;
    }
    return out;
}

static bool parseUint(std::string_view s, unsigned max, unsigned& out) {
    if (s.empty() || s.size() > 3) return false;
    if (s.size() > 1 && s[0] == '0') return false; // no octal-looking forms
    unsigned v = 0;
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
        v = v * 10 + static_cast<unsigned>(c - '0');
    }
    if (v > max) return false;
    out = v;
    return true;
}

bool Ipv4::parse(std::string_view text, Ipv4& out) {
    Ipv4 tmp;
    std::size_t start = 0;
    for (int part = 0; part < 4; ++part) {
        const std::size_t dot =
            part < 3 ? text.find('.', start) : std::string_view::npos;
        if (part < 3 && dot == std::string_view::npos) return false;
        const std::string_view piece =
            text.substr(start, part < 3 ? dot - start : std::string_view::npos);
        unsigned v = 0;
        if (!parseUint(piece, 255, v)) return false;
        tmp.octets[static_cast<std::size_t>(part)] =
            static_cast<std::uint8_t>(v);
        start = dot + 1;
    }
    out = tmp;
    return true;
}

std::string Ipv4::toString() const {
    return std::to_string(octets[0]) + "." + std::to_string(octets[1]) + "." +
           std::to_string(octets[2]) + "." + std::to_string(octets[3]);
}
bool Ipv4::isUnspecified() const { return octets == std::array<std::uint8_t, 4>{0, 0, 0, 0}; }
bool Ipv4::isBroadcast() const {
    return octets == std::array<std::uint8_t, 4>{255, 255, 255, 255};
}
bool Ipv4::isMulticast() const { return (octets[0] & 0xF0) == 0xE0; }
bool Ipv4::isLoopback() const { return octets[0] == 127; }
bool Ipv4::isPrivate() const {
    return octets[0] == 10 || (octets[0] == 172 && (octets[1] & 0xF0) == 16) ||
           (octets[0] == 192 && octets[1] == 168) ||
           (octets[0] == 169 && octets[1] == 254);
}

static int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool MacAddress::parse(std::string_view text, MacAddress& out) {
    if (text.size() != 17) return false;
    const char sep = text[2];
    if (sep != ':' && sep != '-') return false;
    MacAddress tmp;
    for (int i = 0; i < 6; ++i) {
        const std::size_t at = static_cast<std::size_t>(i * 3);
        if (i > 0 && text[at - 1] != sep) return false;
        const int hi = hexVal(text[at]), lo = hexVal(text[at + 1]);
        if (hi < 0 || lo < 0) return false;
        tmp.bytes[static_cast<std::size_t>(i)] =
            static_cast<std::uint8_t>((hi << 4) | lo);
    }
    out = tmp;
    return true;
}

std::string MacAddress::toString() const {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < 6; ++i) {
        if (i) out += ':';
        out += kHex[bytes[static_cast<std::size_t>(i)] >> 4];
        out += kHex[bytes[static_cast<std::size_t>(i)] & 0xF];
    }
    return out;
}
bool MacAddress::isZero() const {
    return bytes == std::array<std::uint8_t, 6>{};
}
bool MacAddress::isBroadcast() const {
    return bytes == std::array<std::uint8_t, 6>{255, 255, 255, 255, 255, 255};
}
bool MacAddress::isMulticast() const { return (bytes[0] & 1) != 0; }
bool MacAddress::isLocallyAdministered() const { return (bytes[0] & 2) != 0; }

bool Cid::parse(std::string_view text, Cid& out) {
    if (text.size() != 36) return false;
    Cid tmp;
    std::size_t byte = 0;
    for (std::size_t i = 0; i < text.size();) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            if (text[i] != '-') return false;
            ++i;
            continue;
        }
        if (i + 1 >= text.size() || byte >= 16) return false;
        const int hi = hexVal(text[i]), lo = hexVal(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        tmp.bytes[byte++] = static_cast<std::uint8_t>((hi << 4) | lo);
        i += 2;
    }
    if (byte != 16) return false;
    out = tmp;
    return true;
}

std::string Cid::toString() const {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out += '-';
        out += kHex[bytes[static_cast<std::size_t>(i)] >> 4];
        out += kHex[bytes[static_cast<std::size_t>(i)] & 0xF];
    }
    return out;
}
bool Cid::isNil() const { return bytes == std::array<std::uint8_t, 16>{}; }

std::string trim(std::string_view s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return std::string(s.substr(b, e - b));
}

bool validDisplayName(std::string_view s, std::size_t maxLen) {
    if (s.empty() || s.size() > maxLen) return false;
    if (trim(s) != s) return false;
    for (char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20 || u == 0x7F) return false;
    }
    return true;
}

} // namespace lumen::net2
