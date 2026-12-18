#pragma once
// LUMEN core26 — exact Kemeny rank aggregation.
// Substrate under "merge several operators'/Director models'
// ranked shortlists into the one consensus order that disagrees
// least with all of them" (cue priority, fixture-group preference,
// suggested look order). core21 stable matching pairs two sides
// that both ranked; nothing earlier aggregates many rankings into
// one provably least-disagreeing order, where Borda/majority
// heuristics can elect an order every pairwise majority opposes
// (Condorcet cycles). Exact DP over candidate subsets.
// Pure logic, no Qt, no I/O, **no physical output** (demo only).
//
// Honesty rules:
//  * score = weighted pairwise disagreements between the consensus
//    and the active ballots is the provable minimum over all
//    orders respecting pins; ties go to the lexicographically
//    smallest order (by candidate id sequence), stated openly.
//  * Ballots may be partial: a pair a ballot does not rank both
//    of contributes no preference either way — it is NOT treated
//    as a tie or as ranked-last. explain() says so.
//  * lowerBound relaxes transitivity (each pair independently
//    takes its minority side); it is a certificate floor, usually
//    below the optimum when majorities cycle. gap = score - it.
//  * Blocked candidates/ballots are what-if exclusions, listed in
//    the result. A candidate may be pinned to an exact consensus
//    position; a pin past the active count is feasible=false
//    naming the candidate, never silently moved. Pinning a
//    blocked candidate (or blocking a pinned one) throws.
//  * Unknown/duplicate ids, a candidate twice in one ballot,
//    empty ballots, out-of-bound weights/positions and cap
//    overflows throw atomically; a throwing call changes nothing
//    except stats().rejected. Removing a candidate still named
//    by a ballot throws (remove the ballots first).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core26 {

struct KemenyStats {
    std::uint64_t candidatesAdded = 0, candidatesRemoved = 0;
    std::uint64_t ballotsAdded = 0, ballotsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct KemenyCandidate {
    std::string id;
    bool blocked = false;               // what-if exclusion
    int pinnedPosition = -1;            // -1 = unpinned, else 0-based
};

struct KemenyBallot {
    std::string id;
    std::int64_t weight = 1;            // 1..kMaxBallotWeight
    bool blocked = false;               // what-if exclusion
    std::vector<std::string> ranking;   // best first, may be partial
};

struct KemenyResult {
    bool feasible = true;  // false iff a pin sits past the active end
    std::string infeasibleReason;              // empty when feasible
    std::vector<std::string> order;            // consensus, best first
    std::vector<std::string> blockedCandidates;  // sorted
    std::vector<std::string> blockedBallots;     // sorted
    std::int64_t score = 0;          // weighted disagreements, optimum
    std::int64_t agreement = 0;      // totalPairWeight - score
    std::int64_t totalPairWeight = 0;  // sum over ranked pairs
    std::int64_t lowerBound = 0;     // transitivity-relaxed floor
    std::int64_t gap = 0;            // score - lowerBound
    // Candidate beating every other active candidate head-to-head
    // strictly, if one exists. Reported, never assumed: with a
    // Condorcet cycle this is empty while a consensus still exists.
    std::optional<std::string> condorcetWinner;
    bool operator==(const KemenyResult&) const = default;
};

class KemenyRank {
public:
    static constexpr std::size_t kMaxCandidates = 64;
    static constexpr std::size_t kMaxActiveForSolve = 20;  // 2^n DP
    static constexpr std::size_t kMaxBallots = 512;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxBallotWeight = 1000000;

    void addCandidate(const std::string& id, bool blocked = false);
    void removeCandidate(const std::string& id);
    void setCandidateBlocked(const std::string& id, bool on);
    // Pin to an exact 0-based consensus position, or nullopt to
    // unpin. One candidate per position; duplicates throw.
    void setPinnedPosition(const std::string& id,
                           std::optional<int> position);
    [[nodiscard]] bool hasCandidate(const std::string& id) const;
    [[nodiscard]] std::vector<KemenyCandidate> candidates() const;
    [[nodiscard]] std::size_t candidateCount() const {
        return candidates_.size();
    }

    void addBallot(const std::string& id,
                   std::vector<std::string> ranking,
                   std::int64_t weight = 1, bool blocked = false);
    void removeBallot(const std::string& id);
    void setBallotBlocked(const std::string& id, bool on);
    void setBallotWeight(const std::string& id, std::int64_t weight);
    [[nodiscard]] bool hasBallot(const std::string& id) const;
    [[nodiscard]] std::vector<KemenyBallot> ballots() const;  // by id
    [[nodiscard]] std::size_t ballotCount() const { return ballots_.size(); }

    // Weighted active-ballot preference for a strictly before b.
    // Blocked candidates/ballots contribute nothing. a == b throws.
    [[nodiscard]] std::int64_t pairWeight(const std::string& a,
                                          const std::string& b) const;
    // Exact least-disagreement consensus. More than
    // kMaxActiveForSolve active candidates throws rather than
    // approximating.
    [[nodiscard]] KemenyResult solve() const;
    // Disagreement score of a claimed order. Throws unless it is
    // exactly the active candidates respecting every pin.
    [[nodiscard]] std::int64_t scoreOf(
        const std::vector<std::string>& order) const;
    // Is `order` exactly the active set respecting pins? Does not
    // claim optimality.
    [[nodiscard]] bool verifyOrder(
        const std::vector<std::string>& order) const;
    [[nodiscard]] bool verifyResult(const KemenyResult& r) const;

    void clear();
    [[nodiscard]] KemenyStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static KemenyRank fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id, const char* what) const;
    KemenyCandidate& findCandidate(const std::string& id);
    const KemenyCandidate& findCandidate(const std::string& id) const;
    KemenyBallot& findBallot(const std::string& id);
    const KemenyBallot& findBallot(const std::string& id) const;
    std::vector<KemenyCandidate> candidates_;  // sorted by id
    std::vector<KemenyBallot> ballots_;        // sorted by id
    mutable KemenyStats stats_;
};

}  // namespace lumen::core26
