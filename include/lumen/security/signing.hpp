// LUMEN security — show/fixture/plugin file signing (detached manifest).
// Symmetric HMAC-SHA256 with a per-venue/per-user signing key: proves the
// file was produced by a holder of the key and is unmodified. It is NOT
// public-key PKI — anyone with the key can sign. Key ids allow rotation:
// verify accepts any key in the ring, signing uses the active key.
#pragma once
#include "lumen/security/crypto.hpp"
#include <cstdint>
#include <map>
#include <string>

namespace lumen::security {

struct SigningKey {
    std::string id;   // e.g. "venue-2026"
    Bytes secret;     // >= 16 bytes enforced
    std::string fingerprint() const; // first 16 hex of sha256(secret)
};

struct KeyRing {
    std::map<std::string, SigningKey> keys;
    std::string activeId;
    bool add(SigningKey key, bool makeActive = false);
    bool rotateTo(const std::string& id);       // switch active signer
    bool retire(const std::string& id);         // remove (not if active)
    const SigningKey* active() const;
    const SigningKey* find(const std::string& id) const;
    // Persist as text lines "key <id> <hex>"; caller stores it protected.
    std::string serialize() const;
    bool deserialize(const std::string& text);
};

struct SignatureManifest {
    int version = 1;
    std::string signer;      // human/venue name
    std::string keyId;
    std::int64_t signedAtMs = 0;
    std::string fileName;    // basename only
    std::uint64_t fileSize = 0;
    std::string fileSha256;  // hex
    std::string signature;   // hex HMAC over canonical form (sans signature)
    std::string canonical() const;
    std::string serialize() const;              // .lsig text
    static bool parse(const std::string& text, SignatureManifest& out);
};

enum class VerifyStatus { Ok, Malformed, UnknownKey, SizeMismatch, HashMismatch, BadSignature };
struct VerifyResult { VerifyStatus status; std::string detail; bool ok() const { return status == VerifyStatus::Ok; } };

bool signBytes(const KeyRing& ring, const std::string& signer, const std::string& fileName,
               const Bytes& content, std::int64_t nowMs, SignatureManifest& out);
VerifyResult verifyBytes(const KeyRing& ring, const SignatureManifest& m, const Bytes& content);

// File helpers: sign writes "<path>.lsig"; verify reads it back.
bool signFile(const KeyRing& ring, const std::string& signer, const std::string& path,
              std::int64_t nowMs, std::string& err);
VerifyResult verifyFile(const KeyRing& ring, const std::string& path);

} // namespace lumen::security
