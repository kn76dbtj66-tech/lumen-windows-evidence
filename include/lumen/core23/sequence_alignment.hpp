#pragma once
// LUMEN core23 — affine-gap sequence alignment (Gotoh).
// Substrate under "line two cue/fixture token sequences up and
// say exactly what matches, substitutes, inserts or drops, at
// what score" — e.g. comparing a planned cue list against the
// recorded one, or finding where a subsequence of one show
// appears inside another (local alignment). core7 text_diff
// diffs lines and core10 fuzzy_match scores strings; neither
// does scored token alignment with affine gap costs (opening a
// gap costs more than extending it, so one dropped block is
// cheaper than the same tokens dropped one by one). Exact DP,
// global and local. Pure logic, no Qt, no I/O, **no physical
// output** (demo mode only).
//
// Honesty rules:
//  * Scores are exact optima for the stated scoring scheme,
//    with the tie-break stated: diagonal (match/substitute)
//    preferred over a gap, a gap in B (consume A) over a gap in
//    A, gap extension over re-opening; local alignment takes
//    the earliest best end cell (smallest A index, then B).
//    A different optimal alignment may exist — the score is
//    the claim, the returned alignment is one witness.
//  * Gap of length L costs gapOpen + (L-1)*gapExtend. Scoring
//    is validated (match > 0, mismatch < match, gapOpen <=
//    gapExtend <= 0) so degenerate schemes that prefer gaps
//    over matches are refused, not silently optimised.
//  * Local alignment may legitimately be empty (score 0, empty
//    ranges) when nothing aligns positively — reported as
//    such, never padded with a negative-scoring match.
//  * verifyAlignment() re-derives the score/counts from the
//    columns and checks the ungapped rows reproduce the input
//    (sub)sequences; it does not claim optimality.
//    verifyResult() re-aligns and compares every field.
//    Unknown/duplicate ids, empty/overlong tokens and cap
//    overflows throw atomically.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core23 {

struct AlignmentStats {
    std::uint64_t sequencesAdded = 0, sequencesRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct AlignmentScoring {
    std::int64_t match = 2;
    std::int64_t mismatch = -1;
    std::int64_t gapOpen = -3;    // first residue of a gap run
    std::int64_t gapExtend = -1;  // each further residue
};

enum class AlignOp { Match, Substitute, Delete, Insert };
// Delete = token in A aligned to a gap in B; Insert = gap in A.

struct AlignmentResult {
    bool local = false;
    std::int64_t score = 0;
    // Aligned columns; "" is the gap sentinel (empty tokens are
    // refused at insert, so this is unambiguous).
    std::vector<std::string> alignedA;
    std::vector<std::string> alignedB;
    std::vector<AlignOp> ops;  // one per column
    // Half-open token ranges consumed in each input sequence.
    // Global: [0,size) both. Local: the aligned subsequences.
    std::size_t beginA = 0, endA = 0, beginB = 0, endB = 0;
    std::uint64_t matches = 0, substitutions = 0;
    std::uint64_t gapRuns = 0;      // runs in either row
    std::uint64_t gapResidues = 0;  // total gap columns
    // matches*1000 / columns, integer floor; 0 when no columns.
    std::int64_t identityPermille = 0;
    AlignmentScoring scoring;  // scheme the score was computed under
};

class SequenceAlignment {
public:
    static constexpr std::size_t kMaxSequences = 256;
    static constexpr std::size_t kMaxTokens = 512;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::size_t kMaxTokenLen = 128;
    static constexpr std::int64_t kMaxScoreMagnitude = 1000000;

    SequenceAlignment() = default;
    explicit SequenceAlignment(AlignmentScoring scoring) { setScoring(scoring); }

    void setScoring(AlignmentScoring scoring);
    [[nodiscard]] AlignmentScoring scoring() const { return scoring_; }
    void addSequence(const std::string& id, std::vector<std::string> tokens);
    void removeSequence(const std::string& id);
    [[nodiscard]] bool hasSequence(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> sequence(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> sequenceIds() const;  // sorted
    [[nodiscard]] std::size_t sequenceCount() const { return sequences_.size(); }

    [[nodiscard]] AlignmentResult alignGlobal(const std::string& idA,
                                              const std::string& idB) const;
    [[nodiscard]] AlignmentResult alignLocal(const std::string& idA,
                                             const std::string& idB) const;
    // Same, on ad-hoc token vectors (validated like addSequence).
    [[nodiscard]] AlignmentResult alignGlobalTokens(
        const std::vector<std::string>& a,
        const std::vector<std::string>& b) const;
    [[nodiscard]] AlignmentResult alignLocalTokens(
        const std::vector<std::string>& a,
        const std::vector<std::string>& b) const;
    // Column/score/count consistency of a claimed alignment of
    // a/b under this object's scoring. Not an optimality claim.
    [[nodiscard]] bool verifyAlignment(const std::vector<std::string>& a,
                                       const std::vector<std::string>& b,
                                       const AlignmentResult& r) const;
    // Re-align a/b (global or local per r.local) and compare all.
    [[nodiscard]] bool verifyResult(const std::vector<std::string>& a,
                                    const std::vector<std::string>& b,
                                    const AlignmentResult& r) const;

    void clear();  // sequences only; scoring kept
    [[nodiscard]] AlignmentStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static SequenceAlignment fromJson(const core::json::Value& v);

private:
    struct Entry {
        std::string id;
        std::vector<std::string> tokens;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireTokens(const std::vector<std::string>& tokens) const;
    const Entry& find(const std::string& id) const;
    AlignmentResult align(const std::vector<std::string>& a,
                          const std::vector<std::string>& b, bool local) const;
    std::vector<Entry> sequences_;  // sorted by id
    AlignmentScoring scoring_;
    mutable AlignmentStats stats_;
};

}  // namespace lumen::core23
