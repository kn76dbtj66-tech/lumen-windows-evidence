#pragma once
// LUMEN core32 — exact bin packing with incompatibilities.
// Substrate under "how few road cases / trucks / power
// distro boxes do these fixtures need, when some pairs may
// never share a case" (core16 universe packing packs DMX
// channels into universes, core22 budget selection picks a
// subset under caps, core28 makespan balances loads across
// a fixed machine count, core31 facility location assigns
// clients to opened sites; none minimises the number of
// capacity bins for indivisible items with forbidden pairs).
// Exact branch-and-bound over restricted-growth assignments;
// pure logic, no Qt, no I/O, **no physical output** (demo).
//
// Honesty rules:
//  * Criteria, in order: fewest bins, then the
//    lexicographically smallest canonical packing (each bin
//    sorted by id, bins sorted lexicographically).
//  * An active item larger than capacity makes the result
//    infeasible with those items as witness — never split,
//    never silently dropped. Blocked items need no bin and
//    are listed. Incompatible pairs never share a bin.
//  * `lowerBound` is max(ceil(totalSize/capacity), number of
//    items larger than capacity/2, size of a greedily grown
//    incompatibility clique) — a floor, not the optimum;
//    `gap` is binCount - lowerBound. gap=0 certifies
//    optimality from the bound alone.
//  * Past the active-item cap solve() throws rather than
//    returning a first-fit packing dressed as exact.
//  * Negative/over-bound sizes or capacity, duplicate/unknown
//    ids, self/duplicate incompatibilities and cap overflows
//    throw atomically (stats().rejected only). Removing an
//    item strips its incompatibilities.
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core32 {

struct BinPackingStats {
    std::uint64_t itemsAdded = 0, itemsRemoved = 0;
    std::uint64_t pairsAdded = 0, pairsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};
struct BinPackingItem {
    std::string id;
    std::int64_t size = 0;  // >= 0
    bool blocked = false;   // needs no bin
    bool operator==(const BinPackingItem&) const = default;
};
struct BinPackingResult {
    bool feasible = false;
    std::int64_t capacity = 0;
    std::int64_t totalSize = 0;  // active items
    std::size_t binCount = 0;
    std::size_t lowerBound = 0;
    std::size_t gap = 0;  // binCount - lowerBound
    std::size_t itemCount = 0;  // active items
    // Canonical: ids sorted inside each bin, bins sorted.
    std::vector<std::vector<std::string>> bins;
    std::vector<std::string> blockedItems;   // sorted
    // Infeasible only: active items larger than capacity.
    std::vector<std::string> witnessItems;   // sorted
    bool operator==(const BinPackingResult&) const = default;
};

class BinPacking {
public:
    static constexpr std::size_t kMaxItems = 256;
    static constexpr std::size_t kMaxPairs = 8192;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxSize = 1000000000LL;
    static constexpr std::int64_t kMaxCapacity = 1000000000LL;
    // Exact search is exponential; past this many active
    // items solve() throws instead of approximating.
    static constexpr std::size_t kMaxExactItems = 20;

    BinPacking() = default;
    explicit BinPacking(std::int64_t capacity);
    void setCapacity(std::int64_t capacity);  // > 0
    [[nodiscard]] std::int64_t capacity() const { return capacity_; }

    void addItem(const std::string& id, std::int64_t size);
    void removeItem(const std::string& id);  // strips pairs
    void setSize(const std::string& id, std::int64_t size);
    void setItemBlocked(const std::string& id, bool blocked);
    [[nodiscard]] bool hasItem(const std::string& id) const;
    [[nodiscard]] std::vector<BinPackingItem> items() const {
        return items_;
    }

    // Order of the two ids does not matter; stored sorted.
    void addIncompatibility(const std::string& a,
                            const std::string& b);
    void removeIncompatibility(const std::string& a,
                               const std::string& b);
    [[nodiscard]] bool hasIncompatibility(const std::string& a,
                                          const std::string& b) const;
    [[nodiscard]] std::vector<std::pair<std::string, std::string>>
    incompatibilities() const {
        return pairs_;
    }

    [[nodiscard]] BinPackingResult solve() const;
    // Does `bins` pack every active item exactly once within
    // capacity and incompatibilities, using `claimedBins`
    // bins? No optimality claim.
    [[nodiscard]] bool verifyPacking(
        const std::vector<std::vector<std::string>>& bins,
        std::size_t claimedBins) const;
    [[nodiscard]] bool verifyResult(const BinPackingResult& r) const;

    void clear();  // keeps capacity
    [[nodiscard]] BinPackingStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static BinPacking fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    BinPackingItem& findItem(const std::string& id);
    const BinPackingItem& findItem(const std::string& id) const;
    std::int64_t capacity_ = 1;
    std::vector<BinPackingItem> items_;  // sorted by id
    // sorted, each pair (smaller, larger)
    std::vector<std::pair<std::string, std::string>> pairs_;
    mutable BinPackingStats stats_;
};

}  // namespace lumen::core32
