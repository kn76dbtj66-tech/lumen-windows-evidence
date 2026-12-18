#pragma once
// LUMEN core15 — implicit treap (randomised sequence tree).
// The substrate under cue lists, chases, playlists and executor
// stacks that get edited in the middle: insert / erase / move /
// reverse a range and ask range sum/min/max, all expected O(log n),
// where a plain vector pays O(n) memmove per edit and a linked list
// cannot answer "sum of cues 40..90" at all. Each node carries a
// deterministic seeded priority; the tree is the Cartesian tree of
// the current sequence under the intrinsic precedence key
// (priority, creation sequence), so shape is a pure function of
// (sequence, keys) — which is what makes strict JSON restore exact.
// Pure logic, no Qt, no I/O, no wall clock, no physical output.
//
// Honesty rules:
//  * Indices/ranges are half-open [lo, hi), 0-based; empty or
//    out-of-bounds ranges and out-of-bounds indices throw — nothing
//    is silently clamped to fit. insert() alone accepts index==size
//    (append position). A throwing call changes nothing except
//    stats().rejected.
//  * Values are bounded (|v| <= 2^40) and size is capped (2^20), so
//    every range sum is exact in int64 (|sum| <= 2^60) and every
//    value/counter round-trips exactly through JSON doubles. An
//    insert that would break either bound throws before changing
//    anything; nothing is evicted to make room.
//  * Priorities come from a seeded splitmix64 stream persisted in
//    JSON: same seed + same operations = same shape, bit for bit.
//    Expected depth is O(log n); height() exposes the real depth.
//    JSON restore refuses a shape deeper than kMaxHeight (a
//    hand-crafted monotone-priority chain) instead of recursing
//    into a stack overflow on the next edit.
//  * Queries (at/range*/findFirst) are const and pure from the
//    caller's view; lazy reverse tags are pushed through mutable
//    internals and results never depend on query history.
//    findFirst() prunes by subtree min/max but is O(n) worst case —
//    documented, not hidden. concat() is O(m log n) by design (it
//    re-keys imported elements so precedence keys stay unique).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core15 {

struct SequenceStats {
    std::uint64_t inserts = 0, erases = 0, reversals = 0, moves = 0;
    std::uint64_t rotations = 0, queries = 0, rejected = 0;
};

class SequenceTreap {
public:
    static constexpr std::size_t kMaxSize = std::size_t(1) << 20;
    static constexpr std::int64_t kMaxAbsValue = std::int64_t(1) << 40;
    static constexpr std::size_t kMaxHeight = 1024;

    explicit SequenceTreap(std::uint64_t seed = 0);
    // Build in O(n) (Cartesian tree). Throws on oversize input or
    // out-of-bound values, before building anything.
    static SequenceTreap fromVector(const std::vector<std::int64_t>& values,
                                    std::uint64_t seed = 0);

    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] bool empty() const { return size() == 0; }
    [[nodiscard]] std::size_t height() const;  // 0 when empty
    [[nodiscard]] std::vector<std::int64_t> toVector() const;
    [[nodiscard]] std::int64_t at(std::size_t index) const;
    [[nodiscard]] std::int64_t rangeSum(std::size_t lo,
                                         std::size_t hi) const;
    [[nodiscard]] std::int64_t rangeMin(std::size_t lo,
                                         std::size_t hi) const;
    [[nodiscard]] std::int64_t rangeMax(std::size_t lo,
                                         std::size_t hi) const;
    // First index holding `value`, or nullopt. Min/max-pruned,
    // O(n) worst case.
    [[nodiscard]] std::optional<std::size_t> findFirst(
        std::int64_t value) const;

    void set(std::size_t index, std::int64_t value);
    void insert(std::size_t index, std::int64_t value);  // index<=size
    void pushBack(std::int64_t value);
    // Insert a whole block at index (index<=size), O(m + log n).
    void insertRange(std::size_t index,
                     const std::vector<std::int64_t>& values);
    // Append another sequence's elements (re-keyed), O(m log n).
    // Self-concat duplicates the sequence.
    void concat(const SequenceTreap& other);
    std::int64_t erase(std::size_t index);  // returns erased value
    // Erase [lo,hi); returns the erased values in order (undo data).
    std::vector<std::int64_t> eraseRange(std::size_t lo, std::size_t hi);
    void reverseRange(std::size_t lo, std::size_t hi);
    // Move [lo,hi) so it starts at `dest` in the sequence that
    // remains after removal (dest in [0, size-(hi-lo)]).
    void moveRange(std::size_t lo, std::size_t hi, std::size_t dest);
    // Rotate left by k positions (k any int64, normalised mod size).
    // Throws on an empty sequence.
    void rotateLeft(std::int64_t k);
    void clear();

    [[nodiscard]] const SequenceStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core15-sequencetreap/1. Strict: unknown keys, parallel
    // array size mismatch, duplicate/out-of-range creation
    // sequences, out-of-bound values, a rebuilt shape deeper than
    // kMaxHeight, and a broken inserts-erases==size accounting
    // identity all throw, atomically. Priorities and the RNG state
    // persist bit-exactly as 32-bit halves; the restored tree has
    // exactly the saved shape and continues the priority stream.
    [[nodiscard]] core::json::Value toJson() const;
    static SequenceTreap fromJson(const core::json::Value& v);

private:
    struct Node {
        std::int64_t value = 0;
        std::uint64_t priority = 0;
        std::uint64_t seq = 0;  // creation sequence, unique per tree
        int left = -1, right = -1;
        bool rev = false;
        int subtreeSize = 1;
        std::int64_t sum = 0, mn = 0, mx = 0;
    };

    [[noreturn]] void reject(const std::string& msg) const;
    void checkValue(std::int64_t v, const char* what) const;
    void checkRange(std::size_t lo, std::size_t hi,
                    const char* what) const;
    std::uint64_t nextPriority();
    int newNode(std::int64_t value);
    int buildFrom(const std::vector<std::int64_t>& values);
    void pull(int t) const;
    void push(int t) const;
    int subtreeSizeOf(int t) const {
        return t < 0 ? 0 : pool_[static_cast<std::size_t>(t)].subtreeSize;
    }
    // Split first k nodes to l, rest to r. Merge assumes all keys
    // in a precede all keys in b in sequence order.
    void split(int t, std::size_t k, int& l, int& r) const;
    int merge(int a, int b) const;
    void collect(int t, std::vector<std::int64_t>& out) const;
    void freeSubtree(int t);
    std::optional<std::size_t> findFirstIn(int t, std::int64_t value,
                                           std::size_t base) const;

    mutable std::vector<Node> pool_;
    mutable int root_ = -1;
    std::vector<int> freeList_;
    std::uint64_t rngState_;
    std::uint64_t nextSeq_ = 0;
    mutable SequenceStats stats_;
};

}  // namespace lumen::core15
