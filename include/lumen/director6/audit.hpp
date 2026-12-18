#pragma once
// Decision audit log: an append-only, hash-chained record of what the
// Director decided each tick (situation, outcome, chosen variant,
// granted intensity/strobe, reason codes). director4 journaled
// decisions in memory; director6 makes the journal tamper-evident and
// exportable, so after the show the operator can prove what the
// Director did — and notice if the record was edited. FNV-1a chain:
// each record hashes its own fields plus the previous record's hash.
// This is integrity evidence for a local log, NOT cryptography and
// not a security boundary; it contains no secrets and no output path.
#include "lumen/director6/robust.hpp"
#include <map>

namespace lumen::director6 {

struct AuditRecord {
    std::int64_t seq = 0;        // 1-based, consecutive
    std::int64_t atMs = 0;
    std::string kind;            // Situation19 id
    std::string outcome;         // DecisionOutcome id
    std::string variant;         // VariantKind id
    int intensityMilli = 0;      // granted intensity x1000
    int strobeMilliHz = 0;       // granted strobe Hz x1000
    std::vector<std::string> codes;
    std::string prevHash;        // hex16, genesis = 0000000000000000
    std::string hash;            // hex16 FNV-1a over canonical form
};

// Canonical string a record's hash commits to (exposed for tests and
// independent verification tools).
std::string auditCanonical(const AuditRecord& r);
std::string auditHash(const AuditRecord& r);  // hash of canonical form

class AuditLog {
public:
    explicit AuditLog(std::size_t capacity = 4096)
        : capacity_(capacity == 0 ? 1 : capacity) {}
    // Append one decision; returns the stored record. Fields are
    // sanitised (| , and newlines become _) so serialisation is exact.
    // Bounded: oldest records evict into a checkpoint (seq+hash) that
    // verification chains from, so eviction is visible, not silent.
    AuditRecord append(std::int64_t atMs, const std::string& kind,
                       const std::string& outcome,
                       const std::string& variant, double intensity,
                       double strobeHz, std::vector<std::string> codes);
    // Recompute the whole chain from the checkpoint. On failure
    // *firstBadSeq (if given) is the first record that does not check
    // out (edited field, broken link, or non-consecutive seq).
    bool verify(std::int64_t* firstBadSeq = nullptr) const;
    std::string serialize() const;
    // Parse serialize() output. Structural errors fail with a stable
    // code in *err; a well-formed but edited log parses and then fails
    // verify() — that distinction is the point.
    static std::optional<AuditLog> parse(const std::string& text,
                                         std::string* err = nullptr);
    std::size_t size() const { return records_.size(); }
    std::int64_t totalAppended() const {
        return checkpointSeq_ + static_cast<std::int64_t>(records_.size());
    }
    std::int64_t checkpointSeq() const { return checkpointSeq_; }
    const std::deque<AuditRecord>& records() const { return records_; }
    std::map<std::string, int> outcomeCounts() const;
    std::string summary() const;  // deterministic one-block report
    void clear();
private:
    std::size_t capacity_;
    std::deque<AuditRecord> records_;
    std::int64_t checkpointSeq_ = 0;
    std::string checkpointHash_ = "0000000000000000";
};

} // namespace lumen::director6
