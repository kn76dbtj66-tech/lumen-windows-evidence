#pragma once
// LUMEN core21 — exact stable matching (Gale-Shapley) over named
// agents with possibly incomplete preference lists. The substrate
// under "assign operators to desks / fixtures to positions where
// both sides ranked their choices, and nobody would rather swap":
// core19 matching is unweighted feasibility, core20 min-cost flow
// is cheapest total cost; neither promises STABILITY (no blocking
// pair). Pure logic, no Qt, no I/O, **no physical output** (demo).
//
// Honesty rules:
//  * Preference lists may be incomplete: an unlisted partner is
//    UNACCEPTABLE, never a low-ranked fallback. A pair forms only
//    when both sides listed each other. Agents can stay unmatched;
//    they are reported, never force-paired.
//  * solve(Left) returns the proposer-optimal stable matching for
//    the left side (every left agent does at least as well as in
//    any other stable matching); solve(Right) the mirror image.
//    The two can differ — explain() says so, and neither is
//    dressed up as "the" fair answer.
//  * verifyStable() independently re-checks a claimed matching:
//    known ids, one partner each, mutual acceptability, and zero
//    blocking pairs (blockingPairs() lists them). A matching that
//    pairs mutually unacceptable agents is false, not "stable".
//  * Unknown/duplicate ids, duplicate or unknown preference
//    entries and cap overflows throw atomically (only
//    stats().rejected changes). Removing an agent also strips it
//    from the other side's lists — stated, never silent.
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core21 {

enum class ProposerSide { Left, Right };

struct StableStats {
    std::uint64_t leftAdded = 0, leftRemoved = 0;
    std::uint64_t rightAdded = 0, rightRemoved = 0;
    std::uint64_t preferenceSets = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct StableResult {
    ProposerSide proposerSide = ProposerSide::Left;
    // Matched pairs, sorted by left id then right id.
    std::vector<std::pair<std::string, std::string>> pairs;
    std::vector<std::string> unmatchedLeft;   // sorted
    std::vector<std::string> unmatchedRight;  // sorted
    std::uint64_t proposals = 0;  // proposals made during solve()
};

class StableMatching {
public:
    static constexpr std::size_t kMaxPerSide = 10000;
    static constexpr std::size_t kMaxIdLen = 128;

    // Left and right are separate namespaces: the same id may
    // exist on both sides without colliding.
    void addLeft(const std::string& id);
    void addRight(const std::string& id);
    // Also strips the agent from every opposite preference list.
    void removeLeft(const std::string& id);
    void removeRight(const std::string& id);
    [[nodiscard]] bool hasLeft(const std::string& id) const;
    [[nodiscard]] bool hasRight(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> leftIds() const;   // sorted
    [[nodiscard]] std::vector<std::string> rightIds() const;  // sorted
    [[nodiscard]] std::size_t leftCount() const { return left_.size(); }
    [[nodiscard]] std::size_t rightCount() const { return right_.size(); }

    // Most-preferred first; may be empty (accepts nobody) or
    // partial. Entries must be known opposite ids, no duplicates.
    void setLeftPreferences(const std::string& id,
                            const std::vector<std::string>& prefs);
    void setRightPreferences(const std::string& id,
                             const std::vector<std::string>& prefs);
    [[nodiscard]] std::vector<std::string> leftPreferences(
        const std::string& id) const;
    [[nodiscard]] std::vector<std::string> rightPreferences(
        const std::string& id) const;

    // Gale-Shapley with the named side proposing. Deterministic:
    // free proposers are processed in sorted id order.
    [[nodiscard]] StableResult solve(ProposerSide side) const;
    // All blocking pairs of a claimed matching, sorted. Throws on
    // unknown ids / an agent paired twice (caller bugs); pairs of
    // mutually unacceptable agents are NOT blocking-pair material
    // — they make verifyStable() false instead.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>>
    blockingPairs(
        const std::vector<std::pair<std::string, std::string>>& pairs) const;
    [[nodiscard]] bool verifyStable(
        const std::vector<std::pair<std::string, std::string>>& pairs) const;

    void clear();
    [[nodiscard]] StableStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static StableMatching fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    // id -> preference list (most-preferred first)
    std::map<std::string, std::vector<std::string>> left_, right_;
    mutable StableStats stats_;
};

}  // namespace lumen::core21
