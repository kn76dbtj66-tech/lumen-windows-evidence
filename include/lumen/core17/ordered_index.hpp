#pragma once
// LUMEN core17 — deterministic ordered index (skip list with spans).
// The substrate under name-ordered show data that also needs
// positional questions: "the 40th preset alphabetically", "how
// many cues sort between 'A' and 'M'", "the entry just before
// this name" — rank/select/range-count in expected O(log n),
// which neither a hash map nor a plain sorted vector gives with
// cheap inserts. Keys are strings, payloads int64 (ids, offsets,
// cue numbers scaled by the caller). Pure logic, no Qt, no I/O,
// no physical output (demo mode only).
//
// Honesty rules:
//  * Levels are derived deterministically from hash(key) ^ seed,
//    so the same key set always builds the same structure (no RNG
//    state to persist, reproducible diagnostics). The flip side
//    is stated, not hidden: an adversary who knows the seed can
//    craft keys that degrade it toward O(n); this is an index for
//    show data, not a hostile-input structure. explain() says so.
//  * rank()/select() are exact inverses on present keys;
//    select() past the end is nullopt, rank() of an absent key is
//    its would-be insertion position (documented, not an error).
//  * Empty/oversize keys, payloads beyond exact JSON range
//    (|v| > 9e15), lo > hi ranges, zero range limits and cap
//    overflows throw atomically; nothing is truncated or evicted.
//    range() returns at most `limit` entries and countInRange()
//    tells the caller whether that truncated — truncation is
//    never silent if the caller checks, and the API makes
//    checking one call.
//  * verify() re-derives every span from level-0 order; it is a
//    real check, not a flag.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core17 {

struct IndexStats {
    std::uint64_t inserts = 0, updates = 0, erases = 0;
    std::uint64_t lookups = 0, rejected = 0;
};

class OrderedIndex {
public:
    static constexpr std::size_t kMaxEntries = 1000000;
    static constexpr std::size_t kMaxKeyLen = 128;
    static constexpr int kMaxLevel = 24;
    static constexpr std::int64_t kMaxAbsValue = 9000000000000000LL;
    static constexpr std::uint64_t kMaxSeed = 9007199254740991ULL;
    static constexpr std::uint64_t kDefaultSeed = 0x4C554D454E17ULL;

    // Seed shapes levels only, never ordering or answers.
    explicit OrderedIndex(std::uint64_t seed = kDefaultSeed);
    ~OrderedIndex();
    OrderedIndex(const OrderedIndex&) = delete;
    OrderedIndex& operator=(const OrderedIndex&) = delete;
    OrderedIndex(OrderedIndex&& other) noexcept;
    OrderedIndex& operator=(OrderedIndex&& other) noexcept;

    // True when the key is new, false when an existing payload was
    // replaced. Throws on invalid key/value or cap overflow (the
    // cap applies to new keys; updating at cap is legal).
    bool upsert(const std::string& key, std::int64_t value);
    [[nodiscard]] std::optional<std::int64_t> get(
        const std::string& key) const;
    [[nodiscard]] bool contains(const std::string& key) const;
    bool erase(const std::string& key);  // false when absent
    void clear();
    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }
    [[nodiscard]] std::uint64_t seed() const { return seed_; }

    using Entry = std::pair<std::string, std::int64_t>;
    [[nodiscard]] std::optional<Entry> first() const;
    [[nodiscard]] std::optional<Entry> last() const;
    // Greatest key <= key / smallest key >= key; nullopt if none.
    [[nodiscard]] std::optional<Entry> floor(const std::string& key) const;
    [[nodiscard]] std::optional<Entry> ceil(const std::string& key) const;
    // Number of keys strictly below `key` (its rank if present,
    // its insertion position if not).
    [[nodiscard]] std::size_t rank(const std::string& key) const;
    // Entry at 0-based position; nullopt when position >= size().
    [[nodiscard]] std::optional<Entry> select(std::size_t position) const;
    // Inclusive key range [lo, hi]; lo > hi throws.
    [[nodiscard]] std::size_t countInRange(const std::string& lo,
                                           const std::string& hi) const;
    [[nodiscard]] std::vector<Entry> range(const std::string& lo,
                                           const std::string& hi,
                                           std::size_t limit) const;
    [[nodiscard]] std::vector<Entry> entries() const;  // sorted

    // Diagnostics: tower height of a present key (nullopt absent),
    // tallest tower in the index (0 when empty).
    [[nodiscard]] std::optional<int> levelOf(const std::string& key) const;
    [[nodiscard]] int maxLevel() const { return currentMaxLevel_; }
    [[nodiscard]] bool verify() const;
    [[nodiscard]] const IndexStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    // lumen-core17-index/1. Strict: unknown/duplicate keys,
    // entries not strictly increasing, invalid keys/values, seed
    // out of range, inserts-erases != size all throw. Levels are
    // re-derived from seed+keys on load, never persisted.
    [[nodiscard]] core::json::Value toJson() const;
    static OrderedIndex fromJson(const core::json::Value& v);

private:
    struct Node {
        std::string key;
        std::int64_t value = 0;
        int level = 1;
        std::vector<Node*> forward;     // level entries
        std::vector<std::size_t> span;  // level-0 steps to forward[i]
    };
    [[noreturn]] void reject(const std::string& msg) const;
    void requireKey(const std::string& key) const;
    int levelForKey(const std::string& key) const;
    // Fills update[i] = last node at level i with key < `key`
    // (head when none); returns that node at level 0.
    Node* findLess(const std::string& key, Node** update) const;
    void freeAll();

    std::uint64_t seed_;
    Node* head_ = nullptr;  // sentinel, kMaxLevel forwards
    std::size_t size_ = 0;
    int currentMaxLevel_ = 0;
    mutable IndexStats stats_;
};

}  // namespace lumen::core17
