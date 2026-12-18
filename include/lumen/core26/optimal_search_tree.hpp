#pragma once
// LUMEN core26 — exact optimal binary search tree.
// Substrate under "arrange the ordered command/cue/fixture-name
// lookup so the weighted number of comparisons is provably
// minimal, counting searches that miss" (command palette index,
// name resolution over a sorted catalogue). core25's prefix code
// gives shortest labels when order does not matter; a search tree
// must keep keys in sorted order and pays for unsuccessful
// searches too, which Huffman cannot express. Exact O(n^3) DP
// over key intervals (no Knuth shortcut: the plain DP keeps the
// stated tie-break honest at this cap).
// Pure logic, no Qt, no I/O, **no physical output** (demo only).
//
// Cost convention, stated once and used everywhere: a successful
// search for a key at depth d (root = 0) costs d+1 comparisons;
// an unsuccessful search falling into a gap whose parent key is
// at depth d costs d+1 comparisons. The empty tree costs 0.
// weightedCost = sum(weight * comparisons) over keys and gaps.
//
// Honesty rules:
//  * Key order is the lexicographic id order — renaming a key is
//    how its position changes; the tree never reorders keys.
//  * Zero weights are allowed (a key/gap never searched still
//    occupies the tree); negative or over-bound weights throw.
//    If every weight is zero, weightedCost is 0 and
//    expectedComparisons is reported 0 (undefined, stated).
//  * Ties choose the smallest root id at every subtree,
//    recursively, so the tree is reproducible from the weights.
//  * A pinned root is a what-if: the result carries the
//    unpinned optimum and the pin penalty next to the pinned
//    cost, never presenting the pinned tree as unconstrained.
//  * Gap weights attach to the key they precede (gapBefore) plus
//    one trailing gap; removing a key whose gapBefore is
//    non-zero, or the pinned root, throws instead of silently
//    merging weights. Duplicate ids and cap overflows throw
//    atomically.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core26 {

struct SearchTreeStats {
    std::uint64_t keysAdded = 0, keysRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct SearchKey {
    std::string id;
    std::int64_t weight = 1;     // successful-search weight, 0..cap
    std::int64_t gapBefore = 0;  // miss weight just before this key
    bool operator==(const SearchKey&) const = default;
};

struct SearchTreeNode {
    std::string id;
    int depth = 0;                    // root = 0
    std::optional<std::string> parent;
    std::optional<std::string> left;
    std::optional<std::string> right;
    bool operator==(const SearchTreeNode&) const = default;
};

struct SearchTreeResult {
    std::optional<std::string> root;         // empty iff no keys
    std::vector<SearchTreeNode> nodes;       // sorted by id
    std::int64_t totalWeight = 0;            // keys + all gaps
    std::int64_t weightedCost = 0;           // optimum (pinned if set)
    std::int64_t unpinnedCost = 0;           // optimum without the pin
    std::int64_t pinPenalty = 0;             // weightedCost - unpinned
    double expectedComparisons = 0.0;  // cost/total, 0 if total is 0
    int height = 0;                    // key levels, 0 when empty
    int minPossibleHeight = 0;         // ceil(log2(keys+1))
    // How many roots achieve the (pinned, if set) optimum.
    std::size_t optimalRootCount = 0;
    bool operator==(const SearchTreeResult&) const = default;
};

class OptimalSearchTree {
public:
    static constexpr std::size_t kMaxKeys = 512;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::int64_t kMaxWeight = 1000000000LL;

    void addKey(const std::string& id, std::int64_t weight = 1,
                std::int64_t gapBefore = 0);
    void removeKey(const std::string& id);
    void setWeight(const std::string& id, std::int64_t weight);
    void setGapBefore(const std::string& id, std::int64_t weight);
    void setTrailingGap(std::int64_t weight);
    [[nodiscard]] std::int64_t trailingGap() const { return trailingGap_; }
    // Force the root (what-if), or nullopt to clear.
    void setPinnedRoot(std::optional<std::string> id);
    [[nodiscard]] std::optional<std::string> pinnedRoot() const {
        return pinnedRoot_;
    }
    [[nodiscard]] bool hasKey(const std::string& id) const;
    [[nodiscard]] std::vector<SearchKey> keys() const { return keys_; }
    [[nodiscard]] std::size_t keyCount() const { return keys_.size(); }

    // Exact minimum-cost tree for the current weights/pin.
    [[nodiscard]] SearchTreeResult solve() const;
    // Root-to-key id path in the optimal tree. Unknown id throws.
    [[nodiscard]] std::vector<std::string> searchPath(
        const std::string& id) const;
    // Root-to-parent id path for gap `gapIndex` (0 = before the
    // first key, keyCount = trailing). Out of range throws.
    [[nodiscard]] std::vector<std::string> gapPath(
        std::size_t gapIndex) const;
    // Is `nodes` a valid BST over exactly the current keys
    // (inorder = id order, consistent parent/child/depth) whose
    // recomputed cost equals `claimedCost`? No optimality claim.
    [[nodiscard]] bool verifyTree(const std::vector<SearchTreeNode>& nodes,
                                  std::int64_t claimedCost) const;
    [[nodiscard]] bool verifyResult(const SearchTreeResult& r) const;

    void clear();
    [[nodiscard]] SearchTreeStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static OptimalSearchTree fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id) const;
    void requireWeight(std::int64_t w, const char* what) const;
    SearchKey& findKey(const std::string& id);
    const SearchKey& findKey(const std::string& id) const;
    std::vector<SearchKey> keys_;  // sorted by id = search order
    std::int64_t trailingGap_ = 0;
    std::optional<std::string> pinnedRoot_;
    mutable SearchTreeStats stats_;
};

}  // namespace lumen::core26
