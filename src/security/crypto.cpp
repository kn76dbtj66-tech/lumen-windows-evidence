#include "lumen/security/crypto.hpp"

#include <algorithm>
#include <cstring>
#include <random>

namespace lumen::security {

Bytes toBytes(const std::string& s) { return Bytes(s.begin(), s.end()); }
std::string toString(const Bytes& b) { return std::string(b.begin(), b.end()); }

// ---- SHA-256 (FIPS 180-4) -------------------------------------------------
namespace {
constexpr std::uint32_t K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
} // namespace

Bytes sha256(const std::uint8_t* data, std::size_t size) {
    std::uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                          0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    Bytes msg;
    if (size) msg.assign(data, data + size);
    const std::uint64_t bitLen = static_cast<std::uint64_t>(size) * 8;
    msg.push_back(0x80);
    while (msg.size() % 64 != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<std::uint8_t>(bitLen >> (i * 8)));
    for (std::size_t off = 0; off < msg.size(); off += 64) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (std::uint32_t(msg[off + 4*i]) << 24) | (std::uint32_t(msg[off + 4*i + 1]) << 16) |
                   (std::uint32_t(msg[off + 4*i + 2]) << 8) | std::uint32_t(msg[off + 4*i + 3]);
        for (int i = 16; i < 64; ++i) {
            const std::uint32_t s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15] >> 3);
            const std::uint32_t s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        std::uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
        for (int i = 0; i < 64; ++i) {
            const std::uint32_t S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
            const std::uint32_t ch = (e & f) ^ (~e & g);
            const std::uint32_t t1 = hh + S1 + ch + K[i] + w[i];
            const std::uint32_t S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
            const std::uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
    }
    Bytes out(32);
    for (int i = 0; i < 8; ++i)
        for (int j = 0; j < 4; ++j) out[4*i+j] = static_cast<std::uint8_t>(h[i] >> (24 - 8*j));
    return out;
}

Bytes hmacSha256(const Bytes& key, const std::uint8_t* data, std::size_t size) {
    Bytes k = key.size() > 64 ? sha256(key) : key;
    k.resize(64, 0);
    Bytes inner(64), outer(64);
    for (int i = 0; i < 64; ++i) { inner[i] = k[i] ^ 0x36; outer[i] = k[i] ^ 0x5c; }
    if (size) inner.insert(inner.end(), data, data + size);
    const Bytes ih = sha256(inner);
    outer.insert(outer.end(), ih.begin(), ih.end());
    return sha256(outer);
}

Bytes pbkdf2Sha256(const std::string& password, const Bytes& salt,
                   std::uint32_t iterations, std::size_t dkLen) {
    if (iterations == 0 || dkLen == 0) return {};
    const Bytes pw = toBytes(password);
    Bytes out;
    for (std::uint32_t block = 1; out.size() < dkLen; ++block) {
        Bytes msg = salt;
        for (int i = 3; i >= 0; --i) msg.push_back(static_cast<std::uint8_t>(block >> (i * 8)));
        Bytes u = hmacSha256(pw, msg.data(), msg.size());
        Bytes t = u;
        for (std::uint32_t i = 1; i < iterations; ++i) {
            u = hmacSha256(pw, u.data(), u.size());
            for (std::size_t j = 0; j < t.size(); ++j) t[j] ^= u[j];
        }
        out.insert(out.end(), t.begin(), t.end());
    }
    out.resize(dkLen);
    return out;
}

std::string hexEncode(const Bytes& b) {
    static const char* d = "0123456789abcdef";
    std::string s; s.reserve(b.size() * 2);
    for (auto c : b) { s += d[c >> 4]; s += d[c & 15]; }
    return s;
}
bool hexDecode(const std::string& hex, Bytes& out) {
    if (hex.size() % 2) return false;
    auto val = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    out.clear();
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int hi = val(hex[i]), lo = val(hex[i+1]);
        if (hi < 0 || lo < 0) { out.clear(); return false; }
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return true;
}

std::string base64Encode(const Bytes& b) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string s;
    for (std::size_t i = 0; i < b.size(); i += 3) {
        const std::size_t rem = b.size() - i;
        const std::uint32_t v = (std::uint32_t(b[i]) << 16) |
            (rem > 1 ? std::uint32_t(b[i+1]) << 8 : 0) | (rem > 2 ? b[i+2] : 0);
        s += t[(v >> 18) & 63]; s += t[(v >> 12) & 63];
        s += rem > 1 ? t[(v >> 6) & 63] : '=';
        s += rem > 2 ? t[v & 63] : '=';
    }
    return s;
}
bool base64Decode(const std::string& s, Bytes& out) {
    out.clear();
    if (s.size() % 4) return false;
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    for (std::size_t i = 0; i < s.size(); i += 4) {
        const bool last = i + 4 == s.size();
        const int pad = last ? (s[i+3] == '=' ? (s[i+2] == '=' ? 2 : 1) : 0) : 0;
        if (!last && (s[i+2] == '=' || s[i+3] == '=')) return false;
        int v[4];
        for (int j = 0; j < 4 - pad; ++j) { v[j] = val(s[i+j]); if (v[j] < 0) return false; }
        for (int j = 4 - pad; j < 4; ++j) v[j] = 0;
        const std::uint32_t n = (std::uint32_t(v[0]) << 18) | (std::uint32_t(v[1]) << 12) |
                                (std::uint32_t(v[2]) << 6) | std::uint32_t(v[3]);
        out.push_back(static_cast<std::uint8_t>(n >> 16));
        if (pad < 2) out.push_back(static_cast<std::uint8_t>(n >> 8));
        if (pad < 1) out.push_back(static_cast<std::uint8_t>(n));
    }
    return true;
}

bool constantTimeEqual(const Bytes& a, const Bytes& b) {
    std::uint8_t diff = a.size() == b.size() ? 0 : 1;
    const std::size_t n = std::max(a.size(), b.size());
    for (std::size_t i = 0; i < n; ++i)
        diff |= static_cast<std::uint8_t>((i < a.size() ? a[i] : 0) ^ (i < b.size() ? b[i] : 0));
    return diff == 0;
}
bool constantTimeEqual(const std::string& a, const std::string& b) {
    return constantTimeEqual(toBytes(a), toBytes(b));
}

Bytes secureRandom(std::size_t n) {
    std::random_device rd;
    Bytes out(n);
    for (std::size_t i = 0; i < n; ++i) out[i] = static_cast<std::uint8_t>(rd() & 0xff);
    return out;
}
std::string secureRandomHex(std::size_t nBytes) { return hexEncode(secureRandom(nBytes)); }

void secureWipe(std::string& s) {
    volatile char* p = s.data();
    for (std::size_t i = 0; i < s.size(); ++i) p[i] = 0;
    s.clear();
}
void secureWipe(Bytes& b) {
    volatile std::uint8_t* p = b.data();
    for (std::size_t i = 0; i < b.size(); ++i) p[i] = 0;
    b.clear();
}

} // namespace lumen::security
