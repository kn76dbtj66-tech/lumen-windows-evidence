#pragma once
// Deterministic replay: record operator/AI intents with virtual timestamps
// and a hash chain, then re-apply them later and prove the same state.
//
// Each entry chains fnv1a64(prevChain | seq | ts | type | payload), so any
// tampering, reordering, gap or truncation is detected at the exact entry.
// The recorder may also store the state hash after each entry; ReplayEngine
// compares it during replay and reports the first diverging seq — the
// classic "show behaved differently on the night" debugging tool.
#include "lumen/reliability/common.hpp"
#include <functional>

namespace lumen::reliability {

struct ReplayEntry {
    std::uint64_t seq = 0;
    std::int64_t virtualMs = 0; // show/virtual clock, not wall clock
    std::string type;
    std::string payload;
    std::string chainHash;      // hex64, covers all previous entries
    std::string stateHashAfter; // optional, hex64 of state after applying
};

class EventRecorder {
public:
    ReplayEntry record(std::int64_t virtualMs, const std::string& type,
                       const std::string& payload,
                       const std::string& stateHashAfter = {});
    [[nodiscard]] const std::vector<ReplayEntry>& entries() const { return entries_; }
    [[nodiscard]] std::string finalChainHash() const;
    // One line per entry: LRP1 seq ts typeB64 payloadB64 chain stateHash|-
    [[nodiscard]] std::string serialize() const;
    void clear();

    struct ParseResult {
        bool ok = false;
        std::string error;
        std::vector<ReplayEntry> entries;
        std::uint64_t badSeq = 0; // first entry failing chain/seq checks
    };
    static ParseResult parse(const std::string& text); // verifies the chain

private:
    std::vector<ReplayEntry> entries_;
    std::uint64_t lastChain_ = 0;
};

struct ReplayOutcome {
    bool ok = false;
    std::string error;
    std::size_t applied = 0;
    std::uint64_t divergenceSeq = 0; // 0 = none
    std::string finalStateHash;
    std::int64_t virtualDurationMs = 0;
};

class ReplayEngine {
public:
    // Handler applies one entry to the caller's state and returns the new
    // state hash (hex). Returning "" skips state comparison for that entry.
    using Handler = std::function<std::string(const ReplayEntry&)>;
    // Verifies chain + monotonic virtual time, applies in order, compares
    // recorded state hashes. Stops at first divergence/error.
    static ReplayOutcome run(const std::vector<ReplayEntry>& entries,
                             const Handler& handler);
    static std::string chainFor(std::uint64_t prevChain, std::uint64_t seq,
                                std::int64_t virtualMs, const std::string& type,
                                const std::string& payload);
};

} // namespace lumen::reliability
