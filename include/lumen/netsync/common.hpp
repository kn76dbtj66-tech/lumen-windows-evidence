#pragma once
// LUMEN netsync — multi-console session synchronisation *model*.
// Self-contained C++20 (std only, no Qt). VIRTUAL ONLY: this module contains
// no socket code and transmits nothing; messages move over an in-memory
// VirtualBus so session/failover behaviour is deterministic under test.
// All clocks are injectable: every API takes an explicit timestamp (ms).
#include <cstdint>
#include <string>

namespace lumen::netsync {

struct Result {
    bool ok = false;
    std::string error;
    static Result success() { return {true, {}}; }
    static Result fail(std::string e) { return {false, std::move(e)}; }
    explicit operator bool() const { return ok; }
};

// Checksums / hashing (own implementations, no deps).
std::uint32_t crc32(const std::string& data);      // IEEE 802.3
std::uint64_t fnv1a64(const std::string& data);
std::string hex64(std::uint64_t v);
std::string hex32(std::uint32_t v);

// Base64 (standard alphabet, padded). decode returns false on invalid input.
std::string base64Encode(const std::string& data);
bool base64Decode(const std::string& text, std::string& out);

// Percent-escaping for single-line frame/snapshot fields. Escapes '%', '=',
// '\t', '\n', '\r', ',' and ':' so escaped text is safe in every format here.
std::string escapeField(const std::string& s);
bool unescapeField(const std::string& s, std::string& out); // false: bad %XX

// Deterministic splitmix64 RNG: bus loss/duplication and tests must replay
// identically on every platform, so no std::rand / device randomness.
struct DeterministicRng {
    std::uint64_t state = 1;
    std::uint64_t next();
    std::uint64_t nextBelow(std::uint64_t n);   // 0 if n == 0
    bool chancePermille(int permille);          // 0..1000
};

bool validNodeId(const std::string& id); // [A-Za-z0-9._-]{1,64}

} // namespace lumen::netsync
