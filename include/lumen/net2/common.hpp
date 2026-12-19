#pragma once
// LUMEN net2 — Art-Net / sACN discovery, universe-conflict and backup-console
// sync *models*. Self-contained C++20 (std only, no Qt).
// VIRTUAL ONLY (SAFETY.md / AGENTS.md demo guard): this module contains no
// socket code, opens no ports and transmits nothing. It models what a future
// (explicitly enabled, safety-reviewed) network layer would observe, so the
// logic is deterministic under test. All clocks are injectable: every API
// that needs time takes an explicit timestamp in milliseconds.
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace lumen::net2 {

struct Result {
    bool ok = false;
    std::string error;
    static Result success() { return {true, {}}; }
    static Result fail(std::string e) { return {false, std::move(e)}; }
    explicit operator bool() const { return ok; }
};

// FNV-1a 64 (own implementation, no deps) — snapshot digests / chunk checks.
std::uint64_t fnv1a64(std::string_view data);
std::string hex64(std::uint64_t v);

struct Ipv4 {
    std::array<std::uint8_t, 4> octets{0, 0, 0, 0};
    static bool parse(std::string_view text, Ipv4& out); // strict dotted quad
    std::string toString() const;
    bool isUnspecified() const;  // 0.0.0.0
    bool isBroadcast() const;    // 255.255.255.255
    bool isMulticast() const;    // 224.0.0.0/4
    bool isPrivate() const;      // RFC1918 + link-local 169.254/16
    bool isLoopback() const;     // 127/8
    friend bool operator==(const Ipv4&, const Ipv4&) = default;
    friend bool operator<(const Ipv4& a, const Ipv4& b) {
        return a.octets < b.octets;
    }
};

struct MacAddress {
    std::array<std::uint8_t, 6> bytes{0, 0, 0, 0, 0, 0};
    // Accepts "aa:bb:cc:dd:ee:ff" and "aa-bb-cc-dd-ee-ff" (any case).
    static bool parse(std::string_view text, MacAddress& out);
    std::string toString() const; // lowercase, colon separated
    bool isZero() const;
    bool isBroadcast() const;
    bool isMulticast() const;          // low bit of first octet
    bool isLocallyAdministered() const;
    friend bool operator==(const MacAddress&, const MacAddress&) = default;
    friend bool operator<(const MacAddress& a, const MacAddress& b) {
        return a.bytes < b.bytes;
    }
};

// sACN Component Identifier (UUID). Nil CID is invalid for a real source.
struct Cid {
    std::array<std::uint8_t, 16> bytes{};
    static bool parse(std::string_view text, Cid& out); // canonical UUID text
    std::string toString() const;
    bool isNil() const;
    friend bool operator==(const Cid&, const Cid&) = default;
    friend bool operator<(const Cid& a, const Cid& b) {
        return a.bytes < b.bytes;
    }
};

std::string trim(std::string_view s);
// Node/source names: printable ASCII, no leading/trailing space after trim.
bool validDisplayName(std::string_view s, std::size_t maxLen);

} // namespace lumen::net2
