// LUMEN security — tamper-evident audit chain.
// Append-only entries hash-chained (sha256 over prevHash + canonical entry),
// optionally HMAC-keyed so a local editor cannot recompute the chain.
// verify() detects edits, deletions, reordering and (against a saved head
// checkpoint) truncation. Details are escaped; secrets must not be logged —
// callers pass redacted detail strings.
#pragma once
#include "lumen/security/crypto.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::security {
// F1 loader cap: append-only audit chain; 256 MiB is ~1M+ entries, far
// beyond a demo session, while bounding a crafted file.
inline constexpr std::uintmax_t kMaxAuditFileBytes = 256u * 1024 * 1024;

struct AuditEntry {
    std::uint64_t seq = 0;        // 1-based, gapless
    std::int64_t tsMs = 0;
    std::string actor;            // username / "director" / "system"
    std::string action;           // e.g. "cue.go", "auth.login.fail"
    std::string detail;           // redacted, free text
    std::string prevHash;         // hex, genesis = 64 zeros
    std::string hash;             // hex
    std::string canonical() const;          // sans hash
    std::string serialize() const;          // one line
    static bool parse(const std::string& line, AuditEntry& out);
};

struct ChainReport {
    bool ok = false;
    std::size_t entries = 0;
    std::uint64_t firstBadSeq = 0;  // 0 when ok
    std::string problem;            // edit/delete/reorder/truncation description
    std::string headHash;
};

class AuditChain {
public:
    explicit AuditChain(Bytes hmacKey = {}) : key_(std::move(hmacKey)) {}
    const AuditEntry& append(std::int64_t tsMs, std::string actor, std::string action,
                             std::string detail);
    const std::vector<AuditEntry>& entries() const { return entries_; }
    std::string headHash() const;
    std::uint64_t lastSeq() const { return entries_.empty() ? 0 : entries_.back().seq; }
    // expectedHead/expectedSeq: checkpoint from a previous session; a shorter
    // or different-headed chain is reported as truncation/rollback.
    ChainReport verify(const std::string& expectedHead = "",
                       std::uint64_t expectedSeq = 0) const;
    std::vector<AuditEntry> filter(const std::string& actor, const std::string& actionPrefix) const;
    std::string serialize() const;                     // newline-joined entries
    bool deserialize(const std::string& text);         // does not verify; call verify()
    bool appendToFile(const std::string& path, std::int64_t tsMs, const std::string& actor,
                      const std::string& action, const std::string& detail);
    bool loadFile(const std::string& path, std::string* error = nullptr);
private:
    std::string computeHash(const AuditEntry& e) const;
    Bytes key_;
    std::vector<AuditEntry> entries_;
};

} // namespace lumen::security
