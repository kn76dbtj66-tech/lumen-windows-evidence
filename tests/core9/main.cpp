// LUMEN core9 tests: streaming stats, weighted LRU cache, work queue.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core9/*.cpp tests/core9/main.cpp -o /tmp/core9_tests
//   /tmp/core9_tests
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "lumen/core9/lru_cache.hpp"
#include "lumen/core9/stats_window.hpp"
#include "lumen/core9/work_queue.hpp"

using namespace lumen::core9;
namespace json = lumen::core::json;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                                            \
    do {                                                                                       \
        ++g_checks;                                                                            \
        if (!(cond)) {                                                                         \
            ++g_failures;                                                                      \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";                               \
        }                                                                                      \
    } while (0)
#define CHECK_THROWS(expr)                                                                     \
    do {                                                                                       \
        ++g_checks;                                                                            \
        bool threw_ = false;                                                                   \
        try { (void)(expr); } catch (const std::invalid_argument&) { threw_ = true; }          \
        if (!threw_) {                                                                         \
            ++g_failures;                                                                      \
            std::cerr << "FAIL " << __LINE__ << ": expected throw: " #expr "\n";               \
        }                                                                                      \
    } while (0)
static bool near(double a, double b, double eps = 1e-9) { return std::abs(a - b) <= eps; }
static bool nearOpt(const std::optional<double>& a, double b, double eps = 1e-9) {
    return a && near(*a, b, eps);
}

// ------------------------------------------------------------------- stats
static void testRunning() {
    RunningStats r(0.5);
    CHECK(r.empty() && !r.mean() && !r.variance() && !r.sampleVariance() && !r.min() &&
          !r.ewma() && !r.zScore(1) && r.sum() == 0);
    CHECK(r.explain() == "no samples");
    r.add(2);
    CHECK(r.count() == 1 && nearOpt(r.mean(), 2) && nearOpt(r.variance(), 0) &&
          !r.sampleVariance() && !r.zScore(2));  // stddev 0
    r.addAll({4, 4, 4, 5, 5, 7, 9});             // classic set with the 2: mean 5
    CHECK(r.count() == 8 && nearOpt(r.mean(), 5) && nearOpt(r.variance(), 4) &&
          nearOpt(r.stddev(), 2) && nearOpt(r.sampleVariance(), 32.0 / 7));
    CHECK(nearOpt(r.min(), 2) && nearOpt(r.max(), 9) && nearOpt(r.range(), 7) &&
          nearOpt(r.last(), 9) && near(r.sum(), 40));
    CHECK(nearOpt(r.zScore(9), 2.0));
    CHECK(r.explain().find("8 samples") == 0);
    // EWMA alpha .5: 2,3,3.5,3.75,4.375,4.6875,5.84375,7.421875
    CHECK(nearOpt(r.ewma(), 7.421875));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    CHECK_THROWS(r.add(nan));
    CHECK_THROWS(r.add(inf));
    CHECK_THROWS(r.addAll({1, nan}));  // atomic
    CHECK(r.count() == 8);
    CHECK_THROWS(RunningStats(0));
    CHECK_THROWS(RunningStats(1.5));
    CHECK_THROWS(RunningStats(nan));

    // Merge equals one-pass (Chan), incl. empty merges.
    RunningStats a(0.25), b(0.25), all(0.25);
    for (double x : {1.0, 3.0, 5.0}) { a.add(x); all.add(x); }
    for (double x : {10.0, 20.0}) { b.add(x); all.add(x); }
    RunningStats empty(0.25);
    a.merge(empty);
    CHECK(a.count() == 3);
    empty.merge(b);
    CHECK(empty.count() == 2 && nearOpt(empty.mean(), 15));
    a.merge(b);
    CHECK(a.count() == 5 && nearOpt(a.mean(), *all.mean()) &&
          nearOpt(a.variance(), *all.variance(), 1e-12) && near(a.sum(), all.sum()) &&
          nearOpt(a.min(), 1) && nearOpt(a.max(), 20) && nearOpt(a.last(), 20));
    RunningStats other(0.5);
    CHECK_THROWS(a.merge(other));

    // JSON round-trip + strict rejection.
    auto back = RunningStats::fromJson(json::parse(r.toJson().dump()).value);
    CHECK(back.count() == 8 && nearOpt(back.mean(), 5) && nearOpt(back.ewma(), 7.421875));
    auto bad = r.toJson();
    bad.set("nope", 1);
    CHECK_THROWS(RunningStats::fromJson(bad));
    bad = r.toJson();
    bad.set("format", "lumen-core9-running/2");
    CHECK_THROWS(RunningStats::fromJson(bad));
    bad = r.toJson();
    bad.set("m2", -1);
    CHECK_THROWS(RunningStats::fromJson(bad));
    r.reset();
    CHECK(r.empty() && !r.mean());
}

static void testWindow() {
    SlidingWindowStats w(4);
    CHECK(w.size() == 0 && !w.mean() && !w.percentile(50) && !w.fractionAbove(0));
    CHECK(!w.add(10) && !w.add(20) && !w.add(30) && !w.add(40));
    CHECK(w.full() && nearOpt(w.mean(), 25) && nearOpt(w.median(), 25));
    CHECK(nearOpt(w.percentile(0), 10) && nearOpt(w.percentile(100), 40) &&
          nearOpt(w.percentile(25), 17.5) && nearOpt(w.percentile(95), 38.5));
    CHECK(nearOpt(w.variance(), 125) && nearOpt(w.min(), 10) && nearOpt(w.max(), 40));
    auto evicted = w.add(50);
    CHECK(evicted && near(*evicted, 10));
    CHECK(w.values() == std::vector<double>({20, 30, 40, 50}));
    CHECK(w.totalAdded() == 5 && w.totalEvicted() == 1);
    CHECK(w.countAbove(30) == 2 && w.countBelow(30) == 1 &&
          nearOpt(w.fractionAbove(30), 0.5));
    CHECK(nearOpt(w.trimmedMean(0.25), 35));  // drop 20 and 50
    CHECK_THROWS(w.percentile(-1));
    CHECK_THROWS(w.percentile(101));
    CHECK_THROWS(w.trimmedMean(0.5));
    CHECK_THROWS(w.add(std::numeric_limits<double>::infinity()));
    CHECK_THROWS(SlidingWindowStats(0));
    CHECK_THROWS(SlidingWindowStats(SlidingWindowStats::kMaxCapacity + 1));
    CHECK(w.explain().find("4/4 samples") == 0);

    // Percentile cross-check on 1..100: p50=50.5, p95=95.05 (type 7).
    SlidingWindowStats big(100);
    for (int i = 1; i <= 100; ++i) big.add(i);
    CHECK(nearOpt(big.percentile(50), 50.5) && nearOpt(big.percentile(95), 95.05) &&
          nearOpt(big.mean(), 50.5));

    auto back = SlidingWindowStats::fromJson(json::parse(w.toJson().dump()).value);
    CHECK(back.values() == w.values() && back.totalAdded() == 5 &&
          back.totalEvicted() == 1 && back.capacity() == 4);
    auto bad = w.toJson();
    bad.set("totalAdded", 99);
    CHECK_THROWS(SlidingWindowStats::fromJson(bad));
    w.clear();
    CHECK(w.size() == 0 && w.totalAdded() == 0);
}

static void testHistogram() {
    Histogram h({0, 10, 20, 30});
    CHECK(h.bucketCount() == 3 && h.total() == 0 && !h.quantileEstimate(50) &&
          !h.bucketFraction(0));
    CHECK(h.bucketIndex(-1) == -1 && h.bucketIndex(0) == 0 && h.bucketIndex(9.99) == 0 &&
          h.bucketIndex(10) == 1 && h.bucketIndex(29.9) == 2 && h.bucketIndex(30) == 3);
    for (double x : {-5.0, 5.0, 5.0, 15.0, 25.0, 99.0}) h.add(x);
    CHECK(h.underflow() == 1 && h.overflow() == 1 && h.total() == 6);
    CHECK(h.counts() == std::vector<std::uint64_t>({2, 1, 1}));
    CHECK(nearOpt(h.bucketFraction(0), 2.0 / 6));
    CHECK_THROWS(h.bucketFraction(3));
    // p50: target 3, under=1, bucket0 holds 2 -> edge 10 exactly.
    CHECK(nearOpt(h.quantileEstimate(50), 10));
    CHECK(nearOpt(h.quantileEstimate(0), 0));     // underflow mass at edge
    CHECK(nearOpt(h.quantileEstimate(100), 30));  // overflow mass at edge
    CHECK_THROWS(h.quantileEstimate(101));
    CHECK_THROWS(h.add(std::numeric_limits<double>::quiet_NaN()));
    CHECK_THROWS(Histogram({1}));
    CHECK_THROWS(Histogram({0, 0, 1}));
    CHECK_THROWS(Histogram({0, std::numeric_limits<double>::infinity()}));

    Histogram h2({0, 10, 20, 30});
    h2.add(5);
    h.merge(h2);
    CHECK(h.counts()[0] == 3 && h.total() == 7);
    Histogram other({0, 5, 30});
    CHECK_THROWS(h.merge(other));
    CHECK(h.explain().find("7 samples") == 0);
    auto back = Histogram::fromJson(json::parse(h.toJson().dump()).value);
    CHECK(back.counts() == h.counts() && back.underflow() == 1 && back.overflow() == 1);
    auto bad = h.toJson();
    bad.set("counts", json::Value(json::Value::Array{json::Value(1)}));
    CHECK_THROWS(Histogram::fromJson(bad));
    h.clear();
    CHECK(h.total() == 0);
}

// --------------------------------------------------------------------- LRU
static void testLru() {
    LruCache c(LruCacheConfig{3, 10, std::nullopt}, 0);
    CHECK(c.size() == 0 && !c.hitRate());
    CHECK(c.put("a", json::Value(1), 0) == PutResult::Stored);
    CHECK(c.put("b", json::Value(2), 0) == PutResult::Stored);
    CHECK(c.put("c", json::Value(3), 0) == PutResult::Stored);
    CHECK(c.keysMruFirst() == std::vector<std::string>({"c", "b", "a"}));
    // peek does not touch; get does.
    CHECK(c.peek("a", 1) && c.peek("a", 1)->asNumber() == 1);
    CHECK(c.keysMruFirst().back() == "a");
    CHECK(c.get("a", 2) && c.keysMruFirst().front() == "a");
    CHECK(!c.get("zz", 2));
    CHECK(c.stats().hits == 1 && c.stats().misses == 1 && nearOpt(c.hitRate(), 0.5));
    // Insert d evicts LRU (b).
    CHECK(c.put("d", json::Value(4), 3) == PutResult::Stored);
    CHECK(!c.contains("b", 3) && c.stats().evictions == 1);
    CHECK(c.keysMruFirst() == std::vector<std::string>({"d", "a", "c"}));
    // Replace keeps size, updates value/weight, moves to MRU.
    CHECK(c.put("c", json::Value(33), 4, 5) == PutResult::Stored);
    CHECK(c.size() == 3 && c.totalWeight() == 7 && c.peek("c", 4)->asNumber() == 33);
    // Weight pressure: e(5) needs evicting d(1)+a(1)... 7+5>10, evict LRU
    // a then d -> weight 5+5=10 fits with c kept.
    CHECK(c.put("e", json::Value(5), 5, 5) == PutResult::Stored);
    CHECK(c.keysMruFirst() == std::vector<std::string>({"e", "c"}) &&
          c.totalWeight() == 10);
    // Oversize rejected by name, nothing evicted.
    CHECK(c.put("big", json::Value(9), 6, 11) == PutResult::RejectedOversize);
    CHECK(c.size() == 2 && c.stats().rejected == 1);
    CHECK_THROWS(c.put("", json::Value(1), 6));
    CHECK_THROWS(c.put("x", json::Value(1), 6, 0));
    CHECK_THROWS(c.put("x", json::Value(1), 6, 1, 0));
    CHECK_THROWS(c.get("e", 5));  // backwards time

    // Pinning: pinned c+e fill the cache; new put rejected atomically.
    CHECK(c.pin("c", 7) && c.pin("e", 7) && !c.pin("nope", 7));
    CHECK(c.isPinned("c") && !c.isPinned("nope"));
    CHECK(c.put("f", json::Value(6), 8, 1) == PutResult::RejectedPinned);
    CHECK(c.size() == 2 && c.peek("c", 8)->asNumber() == 33);
    // Replacing a pinned entry keeps the pin and succeeds at same weight.
    CHECK(c.put("c", json::Value(34), 9, 5) == PutResult::Stored);
    CHECK(c.isPinned("c") && c.peek("c", 9)->asNumber() == 34);
    CHECK(c.unpin("e", 10));
    CHECK(c.put("f", json::Value(6), 11, 5) == PutResult::Stored);  // evicts e
    CHECK(!c.contains("e", 11) && c.contains("f", 11));
    // Resize refused when pinned alone exceed; allowed otherwise.
    CHECK(!c.resize(1, 4, 12));       // pinned c weighs 5
    CHECK(c.config().maxWeight == 10);
    CHECK(c.resize(2, 10, 12));
    CHECK(c.erase("f", 13) && !c.erase("f", 13) && c.stats().erasures == 1);
    CHECK(c.explain(14).find("1/2 entries") == 0);

    // TTL: default + explicit + no-expiry override; expiry counted.
    LruCache t(LruCacheConfig{4, 100, 1000}, 0);
    t.put("a", json::Value(1), 0);                 // expires 1000
    t.put("b", json::Value(2), 0, 1, 500);         // expires 500
    t.putNoExpiry("c", json::Value(3), 0);
    CHECK(t.contains("b", 499) && !t.contains("b", 500));  // expired at boundary
    CHECK(t.stats().expirations == 1);
    CHECK(t.purgeExpired(1000) == 1 && t.size() == 1 && t.contains("c", 5000));
    CHECK(!t.get("a", 5000) && t.stats().misses == 1);
    // Expired space is reclaimed before eviction.
    LruCache t2(LruCacheConfig{1, 10, std::nullopt}, 0);
    t2.put("old", json::Value(1), 0, 1, 100);
    t2.put("new", json::Value(2), 200);
    CHECK(t2.stats().expirations == 1 && t2.stats().evictions == 0 &&
          t2.contains("new", 200));

    // JSON round-trip preserves order/pin/expiry/stats; strict rejection.
    auto back = LruCache::fromJson(json::parse(c.toJson().dump()).value);
    CHECK(back.keysMruFirst() == c.keysMruFirst() && back.isPinned("c") &&
          back.stats().evictions == c.stats().evictions && back.lastUs() == c.lastUs());
    auto bad = c.toJson();
    bad.set("format", "x");
    CHECK_THROWS(LruCache::fromJson(bad));
    bad = t.toJson();
    auto dup = bad;
    // duplicate the single entry
    json::Value arr = *dup.find("entries");
    arr.push(arr.asArray()[0]);
    dup.set("entries", arr);
    CHECK_THROWS(LruCache::fromJson(dup));
    CHECK_THROWS(LruCache(LruCacheConfig{0, 10, std::nullopt}));
    CHECK_THROWS(LruCache(LruCacheConfig{1, 0, std::nullopt}));
    CHECK_THROWS(LruCache(LruCacheConfig{1, 10, 0}));
}

// --------------------------------------------------------------- work queue
static void testWorkQueue() {
    WorkQueue q(WorkQueueConfig{3, 0, 1, std::nullopt, OverflowPolicy::RejectNew}, 0);
    CHECK(q.empty() && !q.peek(0) && !q.pop(0));
    auto o1 = q.push("low", 1, json::Value("L"), 0);
    auto o2 = q.push("high", 5, json::Value("H"), 0);
    auto o3 = q.push("mid", 3, json::Value("M"), 0);
    CHECK(o1.accepted && o2.accepted && o3.accepted && o1.id != o2.id);
    auto order = q.peekOrder(0);
    CHECK(order.size() == 3 && order[0].key == "high" && order[1].key == "mid" &&
          order[2].key == "low");
    CHECK(q.peek(0)->key == "high" && q.size() == 3);  // dry run
    // Full + RejectNew.
    auto o4 = q.push("extra", 99, json::Value(0), 0);
    CHECK(!o4.accepted && q.stats().rejected == 1 && q.size() == 3);
    // Coalesce into existing even when full: payload replaced, priority
    // max, original sequence kept (still behind mid? priority 4 > 3 now).
    auto o5 = q.push("low", 4, json::Value("L2"), 10);
    CHECK(o5.accepted && o5.coalesced && o5.id == o1.id && q.size() == 3);
    order = q.peekOrder(10);
    CHECK(order[1].key == "low" && order[1].payload.asString() == "L2" &&
          order[1].coalesced == 1 && order[1].enqueuedUs == 0);
    CHECK(q.stats().coalesced == 1 && q.containsKey("low") && !q.containsKey("zz"));
    // No-coalesce duplicates allowed; empty keys never coalesce.
    WorkQueue q2(WorkQueueConfig{10, 0, 1, std::nullopt, OverflowPolicy::RejectNew}, 0);
    q2.push("dup", 1, json::Value(1), 0, std::nullopt, false);
    q2.push("dup", 1, json::Value(2), 0, std::nullopt, false);
    q2.push("", 1, json::Value(3), 0);
    q2.push("", 1, json::Value(4), 0);
    CHECK(q2.size() == 4);
    // FIFO within equal priority.
    CHECK(q2.pop(0)->payload.asNumber() == 1 && q2.pop(0)->payload.asNumber() == 2);
    CHECK(q2.cancelKey("dup") == false);  // both dups popped; empties remain
    CHECK_THROWS(q2.cancelKey(""));
    q2.clear();
    CHECK(q2.empty() && q2.stats().cancelled == 2);

    // Pop order + wait stats + cancel by id.
    CHECK(q.pop(100)->key == "high");
    CHECK(q.stats().popped == 1 && q.stats().maxWaitUs == 100);
    CHECK(q.cancel(o3.id) && !q.cancel(o3.id) && q.stats().cancelled == 1);
    CHECK(q.explain(100).find("1/3 jobs") == 0);
    CHECK_THROWS(q.push("x", 1, json::Value(0), 50));  // backwards
    CHECK_THROWS(q.peek(50));

    // Deadlines: overdue first, then priority, earlier deadline tie-break.
    WorkQueue d(WorkQueueConfig{10, 0, 1, std::nullopt, OverflowPolicy::RejectNew}, 0);
    d.push("urgent-later", 9, json::Value(0), 0, 10000);
    d.push("overdue-low", 0, json::Value(0), 0, 100);
    d.push("no-deadline", 9, json::Value(0), 0);
    CHECK(d.peekOrder(50)[0].key == "urgent-later");   // deadline beats none at prio 9
    CHECK(d.overdueCount(100) == 1);
    CHECK(d.peekOrder(100)[0].key == "overdue-low");   // overdue jumps queue
    auto dropped = d.expireOverdue(100);
    CHECK(dropped.size() == 1 && dropped[0].key == "overdue-low" &&
          d.stats().expired == 1 && d.size() == 2);
    // Overdue pop counted.
    WorkQueue d2(WorkQueueConfig{10, 0, 1, std::nullopt, OverflowPolicy::RejectNew}, 0);
    d2.push("late", 0, json::Value(0), 0, 10);
    CHECK(d2.pop(20)->key == "late" && d2.stats().overduePopped == 1);
    // Coalesce keeps earliest deadline.
    WorkQueue d3(WorkQueueConfig{10, 0, 1, std::nullopt, OverflowPolicy::RejectNew}, 0);
    d3.push("k", 1, json::Value(1), 0, 1000);
    d3.push("k", 0, json::Value(2), 0, 500);
    CHECK(d3.peek(0)->deadlineUs && *d3.peek(0)->deadlineUs == 500 &&
          d3.peek(0)->priority == 1);

    // Aging: low job waited 3 intervals gains +3 and overtakes fresh prio 2.
    WorkQueue a(WorkQueueConfig{10, 1000, 1, std::nullopt, OverflowPolicy::RejectNew}, 0);
    a.push("old-low", 0, json::Value(0), 0);
    a.push("fresh", 2, json::Value(0), 3000);
    CHECK(a.effectivePriority(a.peekOrder(3000)[0], 3000) == 3);
    CHECK(a.peek(3000)->key == "old-low");  // starvation bound in action
    // Aging cap.
    WorkQueue cap(WorkQueueConfig{10, 100, 5, 7, OverflowPolicy::RejectNew}, 0);
    cap.push("j", 0, json::Value(0), 0);
    CHECK(cap.effectivePriority(*cap.peek(100000), 100000) == 7);
    CHECK_THROWS(WorkQueue(WorkQueueConfig{0, 0, 1, std::nullopt,
                                           OverflowPolicy::RejectNew}));
    CHECK_THROWS(WorkQueue(WorkQueueConfig{1, -1, 1, std::nullopt,
                                           OverflowPolicy::RejectNew}));
    CHECK_THROWS(WorkQueue(WorkQueueConfig{1, 100, 0, std::nullopt,
                                           OverflowPolicy::RejectNew}));

    // DropLowest: newcomer must outrank the worst queued job.
    WorkQueue dl(WorkQueueConfig{2, 0, 1, std::nullopt, OverflowPolicy::DropLowest}, 0);
    dl.push("a", 5, json::Value(0), 0);
    auto ob = dl.push("b", 1, json::Value(0), 0);
    auto oc = dl.push("c", 3, json::Value(0), 0);
    CHECK(oc.accepted && oc.evictedId && *oc.evictedId == ob.id &&
          dl.stats().evicted == 1 && !dl.containsKey("b"));
    auto od = dl.push("d", 2, json::Value(0), 0);  // worse than c(3): rejected
    CHECK(!od.accepted && dl.stats().rejected == 1 && dl.size() == 2);

    // JSON round-trip: order, ids, stats survive; ids keep advancing.
    auto back = WorkQueue::fromJson(json::parse(dl.toJson().dump()).value);
    CHECK(back.size() == 2 && back.peek(0)->key == "a" &&
          back.stats().evicted == 1 && back.lastUs() == dl.lastUs());
    auto oe = back.push("e", 9, json::Value(0), 0, std::nullopt, false);
    CHECK(!oe.accepted || oe.id > oc.id);  // full DropLowest evicts c, fresh id
    auto bad = dl.toJson();
    bad.set("overflow", "whatever");
    CHECK_THROWS(WorkQueue::fromJson(bad));
    bad = dl.toJson();
    bad.set("nextId", 1);
    CHECK_THROWS(WorkQueue::fromJson(bad));
}

static void testPerfSmoke() {
    const auto t0 = std::chrono::steady_clock::now();
    RunningStats r;
    SlidingWindowStats w(1024);
    Histogram h({0, 4, 8, 12, 16, 20});
    for (int i = 0; i < 200000; ++i) {
        const double x = static_cast<double>(i % 17);
        r.add(x);
        w.add(x);
        h.add(x);
    }
    LruCache c(LruCacheConfig{512, 100000, std::nullopt}, 0);
    for (int i = 0; i < 50000; ++i)
        c.put("k" + std::to_string(i % 2000), json::Value(i), i);
    WorkQueue q(WorkQueueConfig{4096, 1000, 1, std::nullopt,
                                OverflowPolicy::RejectNew},
                0);
    for (int i = 0; i < 20000; ++i) {
        q.push("job" + std::to_string(i % 500), i % 7, json::Value(i), i);
        if (i % 3 == 0) q.pop(i);
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - t0)
                        .count();
    std::cout << "perf smoke: " << ms << " ms (stats 200k, lru 50k, queue 20k)\n";
    CHECK(ms < 5000);
    CHECK(r.count() == 200000 && h.total() == 200000 && w.size() == 1024);
}

int main() {
    testRunning();
    testWindow();
    testHistogram();
    testLru();
    testWorkQueue();
    testPerfSmoke();
    std::cout << "core9: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
