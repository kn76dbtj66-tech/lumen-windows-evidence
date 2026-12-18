#pragma once
// LUMEN core9 — deterministic priority work queue with aging, deadlines
// and key coalescing, for frame tasks, render jobs and AI requests that
// must not starve or silently pile up. Caller-supplied virtual
// microseconds (core4 style); identical order on every platform.
// Pure logic, no I/O, no threads, no physical output (demo mode).
//
// Ordering at time `now` (total, deterministic):
//   1. overdue jobs (deadline <= now) before non-overdue;
//   2. effective priority desc = priority + agingStep * full aging
//      intervals waited (capped at maxEffectivePriority when set);
//   3. earlier deadline first (no deadline last);
//   4. insertion sequence asc (FIFO within equal priority).
// Honesty rules: a full queue rejects or evicts by explicit policy and
// says which; coalescing keeps the original sequence/enqueue time (a
// re-request cannot jump the queue) and is counted; cancelled/evicted/
// rejected jobs are counted, never silently dropped; backwards time
// throws. Deadlines never auto-drop a job — overdue is surfaced, and
// expireOverdue() is the caller's explicit decision.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core9 {

enum class OverflowPolicy { RejectNew, DropLowest };

struct WorkQueueConfig {
    std::size_t maxSize = 256;              // > 0
    std::int64_t agingIntervalUs = 0;       // 0 = aging off, else > 0
    int agingStep = 1;                      // > 0 when aging on
    std::optional<int> maxEffectivePriority;
    OverflowPolicy overflow = OverflowPolicy::RejectNew;
};

struct WorkJob {
    std::uint64_t id = 0;
    std::string key;                        // empty = never coalesces
    int priority = 0;
    std::int64_t enqueuedUs = 0;
    std::optional<std::int64_t> deadlineUs;
    core::json::Value payload;
    std::uint64_t coalesced = 0;            // re-requests merged into this job
    std::uint64_t sequence = 0;
};

struct PushOutcome {
    bool accepted = false;
    std::uint64_t id = 0;                   // valid when accepted
    bool coalesced = false;                 // merged into an existing job
    std::optional<std::uint64_t> evictedId; // DropLowest victim, if any
};

struct WorkQueueStats {
    std::uint64_t pushed = 0, coalesced = 0, popped = 0, cancelled = 0;
    std::uint64_t evicted = 0, rejected = 0, expired = 0, overduePopped = 0;
    std::int64_t maxWaitUs = 0;
};

class WorkQueue {
public:
    explicit WorkQueue(WorkQueueConfig config, std::int64_t startUs = 0);

    // coalesce=true + non-empty key matching a queued job: payload is
    // replaced, priority = max(old,new), deadline = earliest present,
    // sequence/enqueuedUs kept. Otherwise a new job is created.
    PushOutcome push(std::string key, int priority, core::json::Value payload,
                     std::int64_t nowUs,
                     std::optional<std::int64_t> deadlineUs = std::nullopt,
                     bool coalesce = true);

    [[nodiscard]] std::optional<WorkJob> peek(std::int64_t nowUs) const;
    std::optional<WorkJob> pop(std::int64_t nowUs);
    // Full dispatch order at nowUs (dry run, AI explain hook), optionally
    // truncated to `limit` (0 = all).
    [[nodiscard]] std::vector<WorkJob> peekOrder(std::int64_t nowUs,
                                                 std::size_t limit = 0) const;
    [[nodiscard]] int effectivePriority(const WorkJob& job, std::int64_t nowUs) const;
    [[nodiscard]] bool isOverdue(const WorkJob& job, std::int64_t nowUs) const {
        return job.deadlineUs && *job.deadlineUs <= nowUs;
    }
    [[nodiscard]] std::size_t overdueCount(std::int64_t nowUs) const;
    // Explicitly drop overdue jobs; returns them in dispatch order.
    std::vector<WorkJob> expireOverdue(std::int64_t nowUs);

    bool cancel(std::uint64_t id);                 // false if not queued
    bool cancelKey(const std::string& key);        // first match; false if none
    [[nodiscard]] bool containsKey(const std::string& key) const;
    void clear();

    [[nodiscard]] const WorkQueueConfig& config() const { return config_; }
    [[nodiscard]] const WorkQueueStats& stats() const { return stats_; }
    [[nodiscard]] std::size_t size() const { return jobs_.size(); }
    [[nodiscard]] bool empty() const { return jobs_.empty(); }
    [[nodiscard]] std::int64_t lastUs() const { return lastUs_; }
    [[nodiscard]] std::string explain(std::int64_t nowUs) const;

    [[nodiscard]] core::json::Value toJson() const;  // lumen-core9-workqueue/1
    static WorkQueue fromJson(const core::json::Value& v);  // strict, atomic

private:
    WorkQueue() = default;
    void checkClock(std::int64_t nowUs);
    void checkClockConst(std::int64_t nowUs) const;
    static void validateConfig(const WorkQueueConfig& c);
    // True when `a` dispatches before `b` at nowUs.
    [[nodiscard]] bool before(const WorkJob& a, const WorkJob& b,
                              std::int64_t nowUs) const;
    [[nodiscard]] std::size_t bestIndex(std::int64_t nowUs) const;

    WorkQueueConfig config_{};
    std::vector<WorkJob> jobs_;
    std::uint64_t nextId_ = 1, nextSequence_ = 1;
    std::int64_t lastUs_ = 0;
    WorkQueueStats stats_;
};

}  // namespace lumen::core9
