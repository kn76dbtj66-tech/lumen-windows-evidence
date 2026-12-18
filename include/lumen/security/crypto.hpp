// LUMEN security — cryptographic primitives (own implementations, no deps).
// SHA-256 per FIPS 180-4, HMAC per RFC 2104, PBKDF2 per RFC 8018.
// Honesty note: hand-rolled crypto is for local show-file integrity and
// password storage at foundation stage; it is NOT a substitute for a vetted
// library (OpenSSL/libsodium) before any network-facing release. The API is
// shaped so the backend can be swapped without touching callers.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::security {

using Bytes = std::vector<std::uint8_t>;
Bytes toBytes(const std::string& s);
std::string toString(const Bytes& b);

Bytes sha256(const std::uint8_t* data, std::size_t size);
inline Bytes sha256(const std::string& s) {
    return sha256(reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}
inline Bytes sha256(const Bytes& b) { return sha256(b.data(), b.size()); }

Bytes hmacSha256(const Bytes& key, const std::uint8_t* data, std::size_t size);
inline Bytes hmacSha256(const Bytes& key, const std::string& s) {
    return hmacSha256(key, reinterpret_cast<const std::uint8_t*>(s.data()), s.size());
}

// PBKDF2-HMAC-SHA256. iterations must be >= 1; dkLen 1..64 sensible.
Bytes pbkdf2Sha256(const std::string& password, const Bytes& salt,
                   std::uint32_t iterations, std::size_t dkLen = 32);

std::string hexEncode(const Bytes& b);
bool hexDecode(const std::string& hex, Bytes& out);
std::string base64Encode(const Bytes& b);
bool base64Decode(const std::string& s, Bytes& out); // strict alphabet/padding

// Constant-time equality (length mismatch still scans the longer input).
bool constantTimeEqual(const Bytes& a, const Bytes& b);
bool constantTimeEqual(const std::string& a, const std::string& b);

// CSPRNG bytes via std::random_device (OS entropy on Linux/Windows/macOS).
Bytes secureRandom(std::size_t n);
std::string secureRandomHex(std::size_t nBytes);

// Best-effort wipe that the compiler may not elide.
void secureWipe(std::string& s);
void secureWipe(Bytes& b);

} // namespace lumen::security
