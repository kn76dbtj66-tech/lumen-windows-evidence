#pragma once
// LUMEN core17 — exact range order statistics (wavelet tree).
// The substrate under "in cues 40..120, how many fixtures sat
// above 200, what was the exact median intensity, what was the
// 90th-percentile value" over a recorded value history (DMX
// values, intensities, frame times scaled to integers) that is
// too long to sort per query: the sequence folds once into a
// wavelet tree over its compressed value domain and every query
// is answered exactly in O(log distinct) node visits. Pure
// logic, no Qt, no I/O, no physical output (demo mode only).
//
// Honesty rules:
//  * Answers are EXACT order statistics of the stored sequence,
//    unlike the core16 quantile sketch which estimates. explain()
//    says so, and also says the sequence is immutable: this is a
//    snapshot structure, appending means rebuilding, and it does
//    not pretend otherwise.
//  * Index ranges are inclusive [l, r]; value ranges are
//    inclusive [lo, hi]. Out-of-range indices, l > r, lo > hi
//    and k past the range length throw — nothing is clamped to
//    the nearest legal query, because a clamped answer looks
//    like a real one.
//  * An empty sequence is legal to build; every query on it
//    throws (there is no index to ask about) and min()/max()
//    return nullopt rather than inventing 0.
//  * The size cap refuses instead of truncating the history.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core17 {

struct WaveletStats {
    std::uint64_t queries = 0, rejected = 0;
};

class WaveletTree {
public:
    static constexpr std::size_t kMaxSize = 4000000;

    // Builds over a copy of `values` (kept for at()/values()/JSON;
    // the tree itself stores only prefix counts per node).
    explicit WaveletTree(std::vector<std::uint32_t> values);

    [[nodiscard]] std::size_t size() const { return values_.size(); }
    [[nodiscard]] bool empty() const { return values_.empty(); }
    [[nodiscard]] std::size_t distinct() const { return uniq_.size(); }
    [[nodiscard]] std::optional<std::uint32_t> min() const;
    [[nodiscard]] std::optional<std::uint32_t> max() const;
    [[nodiscard]] std::uint32_t at(std::size_t index) const;  // throws OOB
    [[nodiscard]] const std::vector<std::uint32_t>& values() const {
        return values_;
    }

    // Exact count of values in [lo, hi] within indices [l, r].
    [[nodiscard]] std::uint64_t countInRange(std::size_t l, std::size_t r,
                                             std::uint32_t lo,
                                             std::uint32_t hi) const;
    [[nodiscard]] std::uint64_t countValue(std::size_t l, std::size_t r,
                                           std::uint32_t value) const;
    // Exact count of values < value / <= value within [l, r].
    [[nodiscard]] std::uint64_t countLessThan(std::size_t l, std::size_t r,
                                              std::uint32_t value) const;
    [[nodiscard]] std::uint64_t countLessOrEqual(std::size_t l,
                                                 std::size_t r,
                                                 std::uint32_t value) const;
    // k-th smallest (0-based) within [l, r]; throws if k >= length.
    [[nodiscard]] std::uint32_t kthSmallest(std::size_t l, std::size_t r,
                                            std::size_t k) const;
    // Exact nearest-rank quantile: q=0 is the range minimum, q=1
    // the maximum, otherwise the element at rank ceil(q*len)-1 of
    // the sorted range. q outside [0,1] (or NaN) throws.
    [[nodiscard]] std::uint32_t quantileExact(std::size_t l, std::size_t r,
                                              double q) const;

    [[nodiscard]] const WaveletStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core17-wavelet/1: the values themselves (the tree is
    // rebuilt on load, so a tampered tree cannot be smuggled in).
    // Strict keys, integer values in uint32 range, size cap.
    [[nodiscard]] core::json::Value toJson() const;
    static WaveletTree fromJson(const core::json::Value& v);

private:
    struct Node {
        std::uint32_t lo = 0, hi = 0;  // compressed-code range [lo, hi]
        int left = -1, right = -1;     // child indices into nodes_
        // pref[i] = how many of this node's first i elements went
        // to the left child. pref.size() == segment length + 1.
        std::vector<std::uint32_t> pref;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void requireRange(std::size_t l, std::size_t r) const;
    int build(std::vector<std::uint32_t>& codes, std::size_t begin,
              std::size_t end, std::uint32_t lo, std::uint32_t hi);
    std::uint64_t countRec(int node, std::size_t l, std::size_t r,
                           std::uint32_t qlo, std::uint32_t qhi) const;

    std::vector<std::uint32_t> values_;
    std::vector<std::uint32_t> uniq_;  // sorted distinct values
    std::vector<Node> nodes_;
    int root_ = -1;
    mutable WaveletStats stats_;
};

}  // namespace lumen::core17
