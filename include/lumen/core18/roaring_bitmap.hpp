#pragma once
// LUMEN core18 — Roaring-style compressed bitmap over uint32 ids.
// Fixture/cue/channel selection sets at show scale: tens of
// thousands of ids that are mostly clustered (a truss, a universe,
// a group) compress to a few containers, while set algebra
// (union/intersect/difference/xor), rank and select stay exact.
// Pure logic, no Qt, no I/O, no physical output (demo mode only).
//
// Honesty rules:
//  * Exact structure: every answer is the true set answer, never
//    sampled or approximated. explain() says so, and also says
//    what compression does NOT promise: worst case (scattered ids)
//    is a full bitmap per 64k chunk, reported by byteSize().
//  * Containers are canonical: a 64k chunk is stored as a sorted
//    array iff its cardinality is <= 4096, else as an 8 KiB
//    bitmap. JSON restore refuses a non-canonical container, so a
//    hand-edited file cannot smuggle a bloated/lying encoding.
//  * Cardinality cap overflow, inverted ranges and oversize
//    materialisations throw atomically; nothing is truncated or
//    evicted. valuesInRange() takes an explicit limit and
//    countInRange() tells the caller whether it truncated.
//  * Duplicate add / absent remove are reported (false), not
//    errors and not counted in stats.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core18 {

struct BitmapStats {
    std::uint64_t adds = 0, removes = 0, cleared = 0;
    std::uint64_t lookups = 0, rejected = 0;
};

class RoaringBitmap {
public:
    static constexpr std::size_t kMaxCardinality = 16777216;  // 2^24
    static constexpr std::size_t kArrayMax = 4096;
    static constexpr std::size_t kMaxMaterialise = 1000000;

    RoaringBitmap() = default;

    // True when the value was newly inserted / actually removed.
    bool add(std::uint32_t value);
    bool remove(std::uint32_t value);
    // Inclusive range [lo, hi]; lo > hi throws. Returns how many
    // values were newly added / actually removed. Atomic on cap.
    std::size_t addRange(std::uint32_t lo, std::uint32_t hi);
    std::size_t removeRange(std::uint32_t lo, std::uint32_t hi);
    void clear();

    [[nodiscard]] bool contains(std::uint32_t value) const;
    [[nodiscard]] std::size_t cardinality() const { return cardinality_; }
    [[nodiscard]] bool empty() const { return cardinality_ == 0; }
    [[nodiscard]] std::optional<std::uint32_t> min() const;
    [[nodiscard]] std::optional<std::uint32_t> max() const;
    // Exact rank: number of values < value / <= value.
    [[nodiscard]] std::size_t rankLessThan(std::uint32_t value) const;
    [[nodiscard]] std::size_t rankAtMost(std::uint32_t value) const;
    // k-th smallest, 0-based; nullopt when k >= cardinality.
    [[nodiscard]] std::optional<std::uint32_t> select(std::size_t k) const;
    [[nodiscard]] std::size_t countInRange(std::uint32_t lo,
                                           std::uint32_t hi) const;
    [[nodiscard]] std::vector<std::uint32_t> valuesInRange(
        std::uint32_t lo, std::uint32_t hi, std::size_t limit) const;
    // All values ascending; throws above kMaxMaterialise rather
    // than silently allocating/truncating — page with ranges.
    [[nodiscard]] std::vector<std::uint32_t> values() const;

    // Set algebra: exact, canonical results. Result stats start
    // fresh with adds == cardinality (see JSON identity).
    [[nodiscard]] RoaringBitmap unite(const RoaringBitmap& other) const;
    [[nodiscard]] RoaringBitmap intersect(const RoaringBitmap& other) const;
    [[nodiscard]] RoaringBitmap difference(const RoaringBitmap& other) const;
    [[nodiscard]] RoaringBitmap symmetricDifference(
        const RoaringBitmap& other) const;
    [[nodiscard]] bool isSubsetOf(const RoaringBitmap& other) const;
    [[nodiscard]] bool equals(const RoaringBitmap& other) const;
    // Exact Jaccard as counts; nullopt when both are empty
    // (undefined, not 1). ratio() is the double quotient.
    struct Jaccard {
        std::size_t intersection = 0, unionSize = 0;
        [[nodiscard]] double ratio() const {
            return unionSize == 0
                       ? 0.0
                       : static_cast<double>(intersection) /
                             static_cast<double>(unionSize);
        }
    };
    [[nodiscard]] std::optional<Jaccard> jaccard(
        const RoaringBitmap& other) const;

    // Diagnostics: container census and honest encoded size.
    [[nodiscard]] std::size_t containerCount() const {
        return containers_.size();
    }
    [[nodiscard]] std::size_t arrayContainerCount() const;
    [[nodiscard]] std::size_t bitmapContainerCount() const;
    [[nodiscard]] std::size_t byteSize() const;
    [[nodiscard]] bool verify() const;
    [[nodiscard]] const BitmapStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core18-roaring/1. Strict: canonical containers only,
    // strictly increasing chunk keys, sorted unique array values,
    // bitmap cardinality > kArrayMax, stats identity
    // adds - removes - cleared == cardinality.
    [[nodiscard]] core::json::Value toJson() const;
    static RoaringBitmap fromJson(const core::json::Value& v);

private:
    struct Container {
        bool bitmap = false;
        std::vector<std::uint16_t> array;    // when !bitmap, sorted
        std::vector<std::uint64_t> words;    // when bitmap, 1024 words
        std::size_t card = 0;
    };
    [[noreturn]] void reject(const std::string& msg) const;
    static Container makeContainer(std::vector<std::uint16_t> sortedUnique);
    static std::vector<std::uint16_t> containerValues(const Container& c);
    static bool containerContains(const Container& c, std::uint16_t v);
    void rebuildCardinality();
    void finishAlgebraResult();

    std::map<std::uint16_t, Container> containers_;  // key: high 16 bits
    std::size_t cardinality_ = 0;
    mutable BitmapStats stats_;
};

}  // namespace lumen::core18
