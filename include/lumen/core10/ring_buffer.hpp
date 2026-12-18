#pragma once
// LUMEN core10 — bounded ring buffer of JSON values.
// The substrate under audio-level/frame history, log tails, recent-cue
// lists and snapshot rings: fixed capacity, O(1) push/pop at both ends,
// and an explicit full-policy instead of silent loss. Single-threaded by
// design (the console frame loop owns it); deterministic order, pure
// logic, no I/O, no physical output (demo mode).
//
// Full policy is chosen at construction and reported on every push:
//   OverwriteOldest — push always succeeds; the evicted oldest value is
//                     returned in the outcome and counted.
//   RejectNew       — push on a full buffer is refused (accepted=false,
//                     counted); the buffer is unchanged.
// pushAll under RejectNew is atomic (all fit or none is added); under
// OverwriteOldest it is exactly sequential pushes, so a batch larger
// than capacity keeps its newest `capacity` values and every eviction
// (including batch members evicted by later batch members) is counted.
// resize keeps the newest values and reports how many were dropped.
// Indexing is 0 = oldest; out-of-range throws std::out_of_range.
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core10 {

enum class RingPolicy { OverwriteOldest, RejectNew };

struct RingPushOutcome {
    bool accepted = false;
    std::optional<core::json::Value> evicted;  // overwritten oldest, if any
};

struct RingBatchOutcome {
    bool accepted = false;              // false only for atomic RejectNew
    std::uint64_t overwritten = 0;      // evictions caused by the batch
};

struct RingStats {
    std::uint64_t pushed = 0, overwritten = 0, rejected = 0, popped = 0;
    std::uint64_t drained = 0, clearedItems = 0, resizeDropped = 0;
    std::size_t highWater = 0;
};

class RingBuffer {
public:
    explicit RingBuffer(std::size_t capacity,
                        RingPolicy policy = RingPolicy::OverwriteOldest);

    RingPushOutcome push(core::json::Value value);
    RingBatchOutcome pushAll(const std::vector<core::json::Value>& values);
    std::optional<core::json::Value> popFront();  // oldest; nullopt if empty
    std::optional<core::json::Value> popBack();   // newest; nullopt if empty
    // All values oldest->newest; buffer becomes empty. Counted as drained.
    std::vector<core::json::Value> drain();
    void clear();  // discarded items counted; stats otherwise kept
    // Keeps the newest values; returns how many oldest were dropped.
    std::size_t resize(std::size_t newCapacity);

    [[nodiscard]] std::optional<core::json::Value> peekFront() const;
    [[nodiscard]] std::optional<core::json::Value> peekBack() const;
    [[nodiscard]] const core::json::Value& at(std::size_t indexFromOldest) const;
    [[nodiscard]] const core::json::Value& atFromNewest(std::size_t index) const;
    [[nodiscard]] std::vector<core::json::Value> snapshot() const;  // oldest first
    [[nodiscard]] bool contains(const core::json::Value& value) const;
    // Index from oldest of the first equal value, or nullopt.
    [[nodiscard]] std::optional<std::size_t> findFirst(
        const core::json::Value& value) const;
    [[nodiscard]] std::size_t countMatching(
        const std::function<bool(const core::json::Value&)>& pred) const;

    [[nodiscard]] std::size_t size() const { return size_; }
    [[nodiscard]] std::size_t capacity() const { return buf_.size(); }
    [[nodiscard]] std::size_t freeSpace() const { return buf_.size() - size_; }
    [[nodiscard]] bool empty() const { return size_ == 0; }
    [[nodiscard]] bool full() const { return size_ == buf_.size(); }
    [[nodiscard]] RingPolicy policy() const { return policy_; }
    [[nodiscard]] const RingStats& stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core10-ring/1
    static RingBuffer fromJson(const core::json::Value& v);  // strict, atomic

private:
    RingBuffer() = default;
    [[nodiscard]] std::size_t slot(std::size_t indexFromOldest) const {
        return (head_ + indexFromOldest) % buf_.size();
    }

    std::vector<core::json::Value> buf_;
    std::size_t head_ = 0;  // slot of the oldest value
    std::size_t size_ = 0;
    RingPolicy policy_ = RingPolicy::OverwriteOldest;
    RingStats stats_;
};

}  // namespace lumen::core10
