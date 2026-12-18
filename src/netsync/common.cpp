#include "lumen/netsync/common.hpp"

#include <array>

namespace lumen::netsync {

std::uint32_t crc32(const std::string& data) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t crc = 0xFFFFFFFFu;
    for (unsigned char ch : data)
        crc = table[(crc ^ ch) & 0xFFu] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::uint64_t fnv1a64(const std::string& data) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char ch : data) {
        h ^= ch;
        h *= 1099511628211ull;
    }
    return h;
}

static std::string hexN(std::uint64_t v, int digits) {
    static const char* d = "0123456789abcdef";
    std::string s(static_cast<std::size_t>(digits), '0');
    for (int i = digits - 1; i >= 0; --i) {
        s[static_cast<std::size_t>(i)] = d[v & 0xFu];
        v >>= 4;
    }
    return s;
}
std::string hex64(std::uint64_t v) { return hexN(v, 16); }
std::string hex32(std::uint32_t v) { return hexN(v, 8); }

std::string base64Encode(const std::string& data) {
    static const char* a =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const std::size_t rem = data.size() - i;
        std::uint32_t n = static_cast<unsigned char>(data[i]) << 16;
        if (rem > 1) n |= static_cast<unsigned char>(data[i + 1]) << 8;
        if (rem > 2) n |= static_cast<unsigned char>(data[i + 2]);
        out += a[(n >> 18) & 63];
        out += a[(n >> 12) & 63];
        out += rem > 1 ? a[(n >> 6) & 63] : '=';
        out += rem > 2 ? a[n & 63] : '=';
    }
    return out;
}

bool base64Decode(const std::string& text, std::string& out) {
    out.clear();
    if (text.size() % 4 != 0) return false;
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    for (std::size_t i = 0; i < text.size(); i += 4) {
        const bool last = i + 4 == text.size();
        int pad = 0;
        if (text[i + 3] == '=') ++pad;
        if (text[i + 2] == '=') ++pad;
        if (pad > 0 && !last) return false;
        std::uint32_t n = 0;
        for (int k = 0; k < 4 - pad; ++k) {
            const int v = val(text[i + static_cast<std::size_t>(k)]);
            if (v < 0) return false;
            n = (n << 6) | static_cast<std::uint32_t>(v);
        }
        n <<= 6 * pad;
        out += static_cast<char>((n >> 16) & 0xFF);
        if (pad < 2) out += static_cast<char>((n >> 8) & 0xFF);
        if (pad < 1) out += static_cast<char>(n & 0xFF);
    }
    return true;
}

std::string escapeField(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(s.size());
    for (unsigned char ch : s) {
        if (ch == '%' || ch == '=' || ch == '\t' || ch == '\n' || ch == '\r' ||
            ch == ',' || ch == ':' || ch < 0x20 || ch == 0x7F) {
            out += '%';
            out += hex[ch >> 4];
            out += hex[ch & 0xF];
        } else {
            out += static_cast<char>(ch);
        }
    }
    return out;
}

bool unescapeField(const std::string& s, std::string& out) {
    out.clear();
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') {
            out += s[i];
            continue;
        }
        if (i + 2 >= s.size()) return false;
        const int hi = hexVal(s[i + 1]), lo = hexVal(s[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out += static_cast<char>((hi << 4) | lo);
        i += 2;
    }
    return true;
}

std::uint64_t DeterministicRng::next() { // splitmix64
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
std::uint64_t DeterministicRng::nextBelow(std::uint64_t n) {
    return n == 0 ? 0 : next() % n;
}
bool DeterministicRng::chancePermille(int permille) {
    if (permille <= 0) return false;
    if (permille >= 1000) return true;
    return nextBelow(1000) < static_cast<std::uint64_t>(permille);
}

bool validNodeId(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id) {
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                        (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}

} // namespace lumen::netsync
