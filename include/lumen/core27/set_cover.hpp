#pragma once
// LUMEN core27 — exact weighted minimum set cover.
// Substrate under "cheapest set of fixtures/looks that covers
// every stage zone at least once" (overlap allowed and priced,
// unlike core23 exact cover, which demands a partition; core22
// budget optimisation picks value under a budget, it does not
// guarantee coverage). Exact branch-and-bound: branch on the
// uncovered element with the fewest covering sets, prune with a
// dual-fitting lower bound. Pure logic, no Qt, no I/O, **no physical
// output** (demo only).
//
// Honesty rules:
//  * Ties: minimum cost, then fewest sets, then the
//    lexicographically smallest sorted id list — so a zero-cost
//    set is never padded into a cover to win the lex order.
//  * `lowerBound` is a dual-fitting bound (element weights no
//    available set can undercut: sum of weights in any set is
//    at most its cost), a floor, not the optimum; `gap` states
//    the distance. When gap is 0 the bound certifies optimality.
//  * Forced sets are a what-if: always chosen, cost included,
//    listed. Blocked sets are excluded, listed. An element no
//    available set covers makes the result infeasible and is
//    named — never silently dropped from the universe.
//  * Past the search-node cap solve() throws rather than
//    returning a heuristic cover dressed as exact.
//  * Empty sets, duplicate/unknown elements in a set, removing
//    a still-referenced element, forced+blocked conflicts and
//    cap overflows throw atomically.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core27 {

struct SetCoverStats {
    std::uint64_t elementsAdded = 0, elementsRemoved = 0;
    std::uint64_t setsAdded = 0, setsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct CoverSet {
    std::string id;
    std::int64_t cost = 1;                  // 0..cap
    std::vector<std::string> elements;      // sorted, non-empty
    bool blocked = false;
    bool forced = false;
    bool operator==(const CoverSet&) const = default;
};

struct SetCoverResult {
    bool feasible = false;
    std::vector<std::string> chosen;        // sorted set ids
    std::int64_t totalCost = 0;             // includes forced sets
    std::int64_t forcedCost = 0;
    std::int64_t lowerBound = 0;            // dual-fitting floor
    std::int64_t gap = 0;                   // totalCost - lowerBound
    std::size_t elementCount = 0;
    std::size_t coveredCount = 0;
    // Per element (sorted by id): how many chosen sets cover it.
    std::vector<std::pair<std::string, std::size_t>> coverage;
    // Sets that are the only available coverer of some element:
    // they belong to every feasible cover.
    std::vector<std::string> essentialSets;
    std::vector<std::string> blockedSets;   // sorted
    std::vector<std::string> forcedSets;    // sorted
    // Lex smallest element no available set covers; empty iff
    // feasible.
    std::string uncoverableElement;
    std::uint64_t searchNodes = 0;
    bool operator==(const SetCoverResult&) const = default;
};

class SetCover {
public:
    static constexpr std::size_t kMaxElements = 64;
    static constexpr std::size_t kMaxSets = 256;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxCost = 1000000000LL;
    static constexpr std::uint64_t kMaxSearchNodes = 4000000ULL;

    void addElement(const std::string& id);
    // Throws while any set still references the element.
    void removeElement(const std::string& id);
    void addSet(const std::string& id, std::int64_t cost,
                std::vector<std::string> elements);
    void removeSet(const std::string& id);
    void setCost(const std::string& id, std::int64_t cost);
    void setBlocked(const std::string& id, bool blocked);
    void setForced(const std::string& id, bool forced);
    [[nodiscard]] bool hasElement(const std::string& id) const;
    [[nodiscard]] bool hasSet(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> elements() const {
        return elements_;
    }
    [[nodiscard]] std::vector<CoverSet> sets() const { return sets_; }

    // Exact minimum-cost cover (forced in, blocked out).
    [[nodiscard]] SetCoverResult solve() const;
    // Is `chosen` a set of distinct available (non-blocked) sets
    // covering every element, forced sets included, whose costs
    // sum to `claimedCost`? No optimality claim.
    [[nodiscard]] bool verifyCover(
        const std::vector<std::string>& chosen,
        std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(const SetCoverResult& r) const;

    void clear();
    [[nodiscard]] SetCoverStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static SetCover fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireCost(std::int64_t c) const;
    CoverSet& findSet(const std::string& id);
    const CoverSet& findSet(const std::string& id) const;
    std::vector<std::string> elements_;  // sorted
    std::vector<CoverSet> sets_;         // sorted by id
    mutable SetCoverStats stats_;
};

}  // namespace lumen::core27
