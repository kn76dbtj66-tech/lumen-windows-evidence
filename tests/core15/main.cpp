// LUMEN core15 tests: MinHash, sequence treap, consistent hash ring.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core15/*.cpp tests/core15/main.cpp -o /tmp/core15_tests
//   /tmp/core15_tests
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "lumen/core15/consistent_hash_ring.hpp"
#include "lumen/core15/min_hash.hpp"
#include "lumen/core15/sequence_treap.hpp"

using namespace lumen::core15;
namespace json = lumen::core::json;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++g_checks;                                                            \
        if (!(cond)) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __LINE__ << ": " #cond "\n";               \
        }                                                                      \
    } while (0)
#define CHECK_THROWS(expr)                                                     \
    do {                                                                       \
        ++g_checks;                                                            \
        bool threw_ = false;                                                   \
        try { (void)(expr); } catch (const std::invalid_argument&) {           \
            threw_ = true;                                                     \
        }                                                                      \
        if (!threw_) {                                                         \
            ++g_failures;                                                      \
            std::cerr << "FAIL " << __LINE__ << ": expected throw: " #expr     \
                      << "\n";                                                 \
        }                                                                      \
    } while (0)
static bool near(double a, double b, double eps = 1e-9) {
    return std::abs(a - b) <= eps;
}
struct Lcg {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(s >> 33);
    }
    std::uint32_t below(std::uint32_t n) { return next() % n; }
};

// ---------------------------------------------------------------- MinHash
static void testMinHashBasics() {
    MinHash a(256, 42), b(256, 42);
    CHECK(a.empty() && a.adds() == 0);
    CHECK(!a.estimateJaccard(b).has_value());  // both empty: undefined
    CHECK(a.matchingComponents(b) == 256);     // raw agreement still known
    for (int i = 0; i < 500; ++i) {
        a.add("fixture-" + std::to_string(i));
        b.add("fixture-" + std::to_string(i));
    }
    CHECK(!a.empty() && a.adds() == 500);
    CHECK(near(*a.estimateJaccard(b), 1.0));  // identical sets: exact 1
    MinHash empty(256, 42);
    CHECK(near(*a.estimateJaccard(empty), 0.0));  // one empty: exact 0
    CHECK(near(*empty.estimateJaccard(a), 0.0));
    // Duplicate adds are idempotent on the signature.
    const auto sig = a.signature();
    a.add("fixture-7");
    CHECK(a.signature() == sig && a.adds() == 501);
    // Disjoint large sets estimate near 0.
    MinHash c(512, 7), d(512, 7);
    for (int i = 0; i < 3000; ++i) {
        c.add("alpha-" + std::to_string(i));
        d.add("omega-" + std::to_string(i));
    }
    CHECK(*c.estimateJaccard(d) < 0.05);
    // Known overlap: |A|=|B|=2000, |intersection|=1000 => J = 1/3.
    MinHash e = MinHash::forError(0.02, 99);  // k >= 625
    CHECK(e.hashes() == 625);
    MinHash f(625, 99);
    for (int i = 0; i < 2000; ++i) e.addHash(static_cast<std::uint64_t>(i));
    for (int i = 1000; i < 3000; ++i)
        f.addHash(static_cast<std::uint64_t>(i));
    const double est = *e.estimateJaccard(f);
    // sigma = sqrt(J(1-J)/k) ~ 0.0189; 0.08 is > 4 sigma.
    CHECK(std::abs(est - 1.0 / 3.0) < 0.08);
    CHECK(near(e.standardErrorAt(0.5), e.standardErrorBound()));
    CHECK(near(MinHash(100).standardErrorBound(), 0.05));
    CHECK(e.explain().find("estimate") != std::string::npos);
}

static void testMinHashMergeAndErrors() {
    MinHash a(128, 5), b(128, 5), both(128, 5);
    for (int i = 0; i < 400; ++i) {
        if (i % 2 == 0) a.add("k" + std::to_string(i));
        else b.add("k" + std::to_string(i));
        both.add("k" + std::to_string(i));
    }
    const MinHash uni = a.unionWith(b);  // dry run, pure
    CHECK(uni.signature() == both.signature());
    CHECK(uni.adds() == 400 && a.adds() == 200 && b.adds() == 200);
    a.merge(b);
    CHECK(a.signature() == both.signature() && a.adds() == 400);
    // Self-merge doubles adds, signature unchanged (stream replay).
    const auto sig = a.signature();
    a.merge(a);
    CHECK(a.signature() == sig && a.adds() == 800);
    a.clear();
    CHECK(a.empty());
    CHECK(std::all_of(a.signature().begin(), a.signature().end(),
                      [](std::uint64_t x) {
                          return x ==
                                 std::numeric_limits<std::uint64_t>::max();
                      }));

    CHECK_THROWS(MinHash(7));
    CHECK_THROWS(MinHash(4097));
    CHECK_THROWS(MinHash::forError(0.0));
    CHECK_THROWS(MinHash::forError(0.5));
    CHECK_THROWS(MinHash::forError(0.001));  // below k=4096 floor
    CHECK_THROWS(MinHash::forError(
        std::numeric_limits<double>::quiet_NaN()));
    CHECK(MinHash::forError(0.49).hashes() == MinHash::kMinHashes);
    MinHash m(64, 1);
    CHECK_THROWS(m.add(""));
    CHECK_THROWS(m.add(std::string(1025, 'x')));
    CHECK(m.stats().rejected == 2 && m.empty());
    MinHash otherK(65, 1), otherSeed(64, 2);
    m.add("x");
    const auto before = m.signature();
    CHECK_THROWS(m.merge(otherK));
    CHECK_THROWS(m.merge(otherSeed));
    CHECK_THROWS(m.estimateJaccard(otherK));
    CHECK_THROWS(m.standardErrorAt(1.5));
    CHECK(m.signature() == before && m.adds() == 1);  // atomic refusal
}

static void testMinHashJson() {
    MinHash a(96, 0xDEADBEEF12345678ULL);
    for (int i = 0; i < 300; ++i) a.add("cue-" + std::to_string(i));
    const json::Value v = a.toJson();
    MinHash restored = MinHash::fromJson(v);
    CHECK(restored.signature() == a.signature());
    CHECK(restored.seed() == a.seed() && restored.adds() == a.adds());
    CHECK(restored.toJson() == v);
    // Empty round-trip.
    MinHash e(8, 3);
    CHECK(MinHash::fromJson(e.toJson()).empty());
    // Tamper refusal.
    json::Value bad = v;
    bad.set("adds", json::Value(0.0));  // adds 0 but signature touched
    CHECK_THROWS(MinHash::fromJson(bad));
    bad = v;
    bad.set("bogus", json::Value(1.0));
    CHECK_THROWS(MinHash::fromJson(bad));
    bad = v;
    bad.set("format", json::Value("lumen-core15-minhash/2"));
    CHECK_THROWS(MinHash::fromJson(bad));
    bad = v;
    json::Value::Array shortSig = bad.find("sigHi")->asArray();
    shortSig.pop_back();
    bad.set("sigHi", json::Value(shortSig));
    CHECK_THROWS(MinHash::fromJson(bad));
    bad = v;
    json::Value stats = *bad.find("stats");
    stats.set("adds", json::Value(1.0));  // stats.adds < adds
    bad.set("stats", stats);
    CHECK_THROWS(MinHash::fromJson(bad));
}

// ---------------------------------------------------------------- treap
static std::int64_t naiveSum(const std::vector<std::int64_t>& v,
                             std::size_t lo, std::size_t hi) {
    return std::accumulate(v.begin() + static_cast<std::ptrdiff_t>(lo),
                           v.begin() + static_cast<std::ptrdiff_t>(hi),
                           std::int64_t(0));
}

static void testTreapBasics() {
    SequenceTreap t = SequenceTreap::fromVector({5, -3, 8, 8, 0, 12}, 11);
    CHECK(t.size() == 6 && !t.empty());
    CHECK(t.toVector() == std::vector<std::int64_t>({5, -3, 8, 8, 0, 12}));
    CHECK(t.at(0) == 5 && t.at(5) == 12);
    CHECK(t.rangeSum(0, 6) == 30);
    CHECK(t.rangeMin(0, 6) == -3 && t.rangeMax(0, 6) == 12);
    CHECK(t.rangeSum(2, 4) == 16);
    CHECK(t.findFirst(8) == std::optional<std::size_t>(2));
    CHECK(!t.findFirst(7).has_value());
    CHECK(!t.findFirst(SequenceTreap::kMaxAbsValue + 1).has_value());
    t.set(1, 100);
    CHECK(t.rangeSum(0, 6) == 133 && t.rangeMax(0, 6) == 100);
    t.insert(0, -1);
    t.pushBack(7);
    CHECK(t.toVector() ==
          std::vector<std::int64_t>({-1, 5, 100, 8, 8, 0, 12, 7}));
    CHECK(t.erase(2) == 100);
    auto erased = t.eraseRange(1, 3);
    CHECK(erased == std::vector<std::int64_t>({5, 8}));
    CHECK(t.toVector() == std::vector<std::int64_t>({-1, 8, 0, 12, 7}));
    t.reverseRange(0, 5);
    CHECK(t.toVector() == std::vector<std::int64_t>({7, 12, 0, 8, -1}));
    t.moveRange(0, 2, 3);  // [7,12] after removal [0,8,-1] -> dest 3
    CHECK(t.toVector() == std::vector<std::int64_t>({0, 8, -1, 7, 12}));
    t.moveRange(3, 5, 0);
    CHECK(t.toVector() == std::vector<std::int64_t>({7, 12, 0, 8, -1}));
    t.rotateLeft(2);
    CHECK(t.toVector() == std::vector<std::int64_t>({0, 8, -1, 7, 12}));
    t.rotateLeft(-2);
    CHECK(t.toVector() == std::vector<std::int64_t>({7, 12, 0, 8, -1}));
    t.rotateLeft(10);  // multiple of size: no-op
    CHECK(t.toVector() == std::vector<std::int64_t>({7, 12, 0, 8, -1}));
    t.insertRange(2, {40, 41});
    CHECK(t.toVector() ==
          std::vector<std::int64_t>({7, 12, 40, 41, 0, 8, -1}));
    SequenceTreap other = SequenceTreap::fromVector({1, 2}, 3);
    t.concat(other);
    CHECK(t.size() == 9 && t.at(8) == 2);
    t.concat(t);  // self-concat duplicates
    CHECK(t.size() == 18);
    CHECK(t.height() >= 1 && t.height() < 60);
    CHECK(t.explain().find("size=18") != std::string::npos);
    t.clear();
    CHECK(t.empty() && t.height() == 0);
    CHECK(t.stats().inserts == t.stats().erases);
}

static void testTreapErrors() {
    SequenceTreap t = SequenceTreap::fromVector({1, 2, 3}, 1);
    const auto before = t.toVector();
    CHECK_THROWS(t.at(3));
    CHECK_THROWS(t.set(3, 0));
    CHECK_THROWS(t.insert(4, 0));
    CHECK_THROWS(t.erase(3));
    CHECK_THROWS(t.rangeSum(0, 0));
    CHECK_THROWS(t.rangeSum(2, 1));
    CHECK_THROWS(t.rangeMin(0, 4));
    CHECK_THROWS(t.reverseRange(3, 3));
    CHECK_THROWS(t.moveRange(0, 2, 2));  // dest max is 3-2=1
    CHECK_THROWS(t.insert(0, SequenceTreap::kMaxAbsValue + 1));
    CHECK_THROWS(t.set(0, -SequenceTreap::kMaxAbsValue - 1));
    CHECK_THROWS(t.insertRange(0, {}));
    CHECK_THROWS(t.insertRange(0, {1, SequenceTreap::kMaxAbsValue + 1}));
    CHECK(t.toVector() == before);  // every refusal atomic
    CHECK(t.stats().rejected == 13);
    SequenceTreap empty;
    CHECK_THROWS(empty.rotateLeft(1));
    CHECK_THROWS(empty.rangeSum(0, 1));
    CHECK_THROWS(SequenceTreap::fromVector(
        {SequenceTreap::kMaxAbsValue + 1}));
    // Boundary values are accepted and sums stay exact.
    SequenceTreap big = SequenceTreap::fromVector(
        {SequenceTreap::kMaxAbsValue, SequenceTreap::kMaxAbsValue,
         -SequenceTreap::kMaxAbsValue},
        2);
    CHECK(big.rangeSum(0, 3) == SequenceTreap::kMaxAbsValue);
}

static void testTreapRandomModel() {
    Lcg rng{12345};
    SequenceTreap t(777);
    std::vector<std::int64_t> model;
    for (int step = 0; step < 8000; ++step) {
        const std::uint32_t op = rng.below(10);
        if (model.empty() || op <= 2) {  // insert
            const std::size_t idx =
                model.empty() ? 0 : rng.below(
                                        static_cast<std::uint32_t>(
                                            model.size()) +
                                        1);
            const std::int64_t v =
                static_cast<std::int64_t>(rng.below(2001)) - 1000;
            t.insert(idx, v);
            model.insert(model.begin() + static_cast<std::ptrdiff_t>(idx),
                         v);
        } else if (op == 3) {  // erase range
            const std::size_t lo = rng.below(
                static_cast<std::uint32_t>(model.size()));
            const std::size_t hi =
                lo + 1 + rng.below(static_cast<std::uint32_t>(
                             std::min<std::size_t>(model.size() - lo, 8)));
            auto erased = t.eraseRange(lo, hi);
            CHECK(erased == std::vector<std::int64_t>(
                                model.begin() +
                                    static_cast<std::ptrdiff_t>(lo),
                                model.begin() +
                                    static_cast<std::ptrdiff_t>(hi)));
            model.erase(model.begin() + static_cast<std::ptrdiff_t>(lo),
                        model.begin() + static_cast<std::ptrdiff_t>(hi));
        } else if (op == 4) {  // reverse
            const std::size_t lo = rng.below(
                static_cast<std::uint32_t>(model.size()));
            const std::size_t hi =
                lo + 1 + rng.below(static_cast<std::uint32_t>(
                             model.size() - lo));
            t.reverseRange(lo, hi);
            std::reverse(model.begin() + static_cast<std::ptrdiff_t>(lo),
                         model.begin() + static_cast<std::ptrdiff_t>(hi));
        } else if (op == 5) {  // move
            const std::size_t lo = rng.below(
                static_cast<std::uint32_t>(model.size()));
            const std::size_t len =
                1 + rng.below(static_cast<std::uint32_t>(
                        std::min<std::size_t>(model.size() - lo, 10)));
            const std::size_t dest = rng.below(
                static_cast<std::uint32_t>(model.size() - len) + 1);
            t.moveRange(lo, lo + len, dest);
            std::vector<std::int64_t> seg(
                model.begin() + static_cast<std::ptrdiff_t>(lo),
                model.begin() + static_cast<std::ptrdiff_t>(lo + len));
            model.erase(model.begin() + static_cast<std::ptrdiff_t>(lo),
                        model.begin() +
                            static_cast<std::ptrdiff_t>(lo + len));
            model.insert(model.begin() + static_cast<std::ptrdiff_t>(dest),
                         seg.begin(), seg.end());
        } else if (op == 6) {  // rotate
            const std::int64_t k =
                static_cast<std::int64_t>(rng.below(41)) - 20;
            t.rotateLeft(k);
            const std::int64_t n =
                static_cast<std::int64_t>(model.size());
            std::int64_t kk = k % n;
            if (kk < 0) kk += n;
            std::rotate(model.begin(),
                        model.begin() + static_cast<std::ptrdiff_t>(kk),
                        model.end());
        } else if (op == 7) {  // set
            const std::size_t idx = rng.below(
                static_cast<std::uint32_t>(model.size()));
            const std::int64_t v =
                static_cast<std::int64_t>(rng.below(2001)) - 1000;
            t.set(idx, v);
            model[idx] = v;
        } else {  // queries
            const std::size_t lo = rng.below(
                static_cast<std::uint32_t>(model.size()));
            const std::size_t hi =
                lo + 1 + rng.below(static_cast<std::uint32_t>(
                             model.size() - lo));
            CHECK(t.rangeSum(lo, hi) == naiveSum(model, lo, hi));
            CHECK(t.rangeMin(lo, hi) ==
                  *std::min_element(
                      model.begin() + static_cast<std::ptrdiff_t>(lo),
                      model.begin() + static_cast<std::ptrdiff_t>(hi)));
            CHECK(t.rangeMax(lo, hi) ==
                  *std::max_element(
                      model.begin() + static_cast<std::ptrdiff_t>(lo),
                      model.begin() + static_cast<std::ptrdiff_t>(hi)));
            CHECK(t.at(lo) == model[lo]);
            const std::int64_t probe =
                static_cast<std::int64_t>(rng.below(2001)) - 1000;
            auto hit = t.findFirst(probe);
            auto it = std::find(model.begin(), model.end(), probe);
            CHECK(hit.has_value() == (it != model.end()));
            if (hit) CHECK(*hit == static_cast<std::size_t>(it - model.begin()));
        }
        if (step % 500 == 499) CHECK(t.toVector() == model);
        if (model.size() > 400) {  // keep the model bounded
            t.eraseRange(0, model.size() - 100);
            model.erase(model.begin(),
                        model.begin() +
                            static_cast<std::ptrdiff_t>(model.size() - 100));
        }
    }
    CHECK(t.toVector() == model);
    CHECK(t.stats().inserts - t.stats().erases == t.size());
}

static void testTreapJson() {
    SequenceTreap t(4242);
    Lcg rng{9};
    for (int i = 0; i < 500; ++i)
        t.insert(rng.below(static_cast<std::uint32_t>(t.size()) + 1),
                 static_cast<std::int64_t>(rng.below(10000)) - 5000);
    t.reverseRange(10, 200);
    t.moveRange(0, 50, 300);
    const json::Value v = t.toJson();
    SequenceTreap restored = SequenceTreap::fromJson(v);
    CHECK(restored.toVector() == t.toVector());
    CHECK(restored.height() == t.height());
    CHECK(restored.toJson() == v);  // exact shape + stream state
    // Priority stream continues identically after restore.
    for (int i = 0; i < 100; ++i) {
        const std::int64_t val = i * 3 - 100;
        t.pushBack(val);
        restored.pushBack(val);
    }
    CHECK(restored.toJson() == t.toJson());
    // Empty round-trip (after clear, seq/rng state preserved).
    SequenceTreap e = SequenceTreap::fromVector({1, 2, 3}, 8);
    e.clear();
    SequenceTreap e2 = SequenceTreap::fromJson(e.toJson());
    CHECK(e2.empty() && e2.toJson() == e.toJson());
    // Tamper refusal.
    json::Value bad = v;
    bad.set("bogus", json::Value(1.0));
    CHECK_THROWS(SequenceTreap::fromJson(bad));
    bad = v;
    json::Value::Array seqs = bad.find("seqs")->asArray();
    seqs[1] = seqs[0];  // duplicate seq
    bad.set("seqs", json::Value(seqs));
    CHECK_THROWS(SequenceTreap::fromJson(bad));
    bad = v;
    json::Value::Array values = bad.find("values")->asArray();
    values[0] = json::Value(
        static_cast<double>(SequenceTreap::kMaxAbsValue) * 2.0);
    bad.set("values", json::Value(values));
    CHECK_THROWS(SequenceTreap::fromJson(bad));
    bad = v;
    json::Value stats = *bad.find("stats");
    stats.set("erases", json::Value(0.0));  // accounting identity breaks
    // (only breaks if erases was nonzero; force via inserts instead)
    stats.set("inserts", json::Value(1.0));
    bad.set("stats", stats);
    CHECK_THROWS(SequenceTreap::fromJson(bad));
    // Hand-crafted degenerate chain: monotone priorities.
    auto chainJson = [](std::size_t n) {
        json::Value::Array values, prioHi, prioLo, seqs;
        for (std::size_t i = 0; i < n; ++i) {
            values.emplace_back(static_cast<double>(i));
            prioHi.emplace_back(0.0);
            prioLo.emplace_back(static_cast<double>(i));
            seqs.emplace_back(static_cast<double>(i));
        }
        return json::Value(json::Value::Object{
            {"format", json::Value("lumen-core15-sequencetreap/1")},
            {"rngHi", json::Value(0.0)},
            {"rngLo", json::Value(0.0)},
            {"nextSeq", json::Value(static_cast<double>(n))},
            {"values", json::Value(values)},
            {"prioHi", json::Value(prioHi)},
            {"prioLo", json::Value(prioLo)},
            {"seqs", json::Value(seqs)},
            {"stats", json::Value(json::Value::Object{
                          {"inserts", json::Value(static_cast<double>(n))},
                          {"erases", json::Value(0.0)},
                          {"reversals", json::Value(0.0)},
                          {"moves", json::Value(0.0)},
                          {"rotations", json::Value(0.0)},
                          {"queries", json::Value(0.0)},
                          {"rejected", json::Value(0.0)},
                      })},
        });
    };
    SequenceTreap chain = SequenceTreap::fromJson(chainJson(100));
    CHECK(chain.height() == 100 && chain.size() == 100);
    CHECK(chain.at(99) == 99 && chain.rangeSum(0, 100) == 4950);
    CHECK_THROWS(SequenceTreap::fromJson(chainJson(2000)));
}

// ---------------------------------------------------------------- ring
static std::vector<std::string> sampleKeys(std::size_t n,
                                           const std::string& prefix) {
    std::vector<std::string> keys;
    keys.reserve(n);
    for (std::size_t i = 0; i < n; ++i)
        keys.push_back(prefix + std::to_string(i));
    return keys;
}

static void testRingBasics() {
    ConsistentHashRing ring(128, 17);
    CHECK(ring.empty());
    CHECK_THROWS(ring.lookup("cue-1"));
    CHECK_THROWS(ring.lookupHash(123));
    ring.addNode("main");
    ring.addNode("backup");
    ring.addNode("foh", 2);
    CHECK(ring.nodeCount() == 3);
    CHECK(ring.pointCount() == 128 * 4);
    CHECK(ring.hasNode("main") && !ring.hasNode("stage"));
    CHECK(near(ring.expectedShare("foh"), 0.5));
    CHECK(near(ring.expectedShare("main"), 0.25));
    CHECK_THROWS(ring.expectedShare("stage"));
    const auto nodes = ring.nodes();
    CHECK(nodes.size() == 3 && nodes[0].id == "backup" &&
          nodes[1].id == "foh" && nodes[2].id == "main");
    // Determinism + insertion-order independence.
    ConsistentHashRing same(128, 17);
    same.addNode("foh", 2);
    same.addNode("main");
    same.addNode("backup");
    for (const auto& k : sampleKeys(2000, "fixture-"))
        CHECK(ring.lookup(k) == same.lookup(k));
    // Different seed = different ring (ownership differs somewhere).
    ConsistentHashRing otherSeed(128, 18);
    otherSeed.addNode("main");
    otherSeed.addNode("backup");
    otherSeed.addNode("foh", 2);
    bool differs = false;
    for (const auto& k : sampleKeys(2000, "fixture-"))
        differs |= ring.lookup(k) != otherSeed.lookup(k);
    CHECK(differs);
    // Replicas: distinct, primary first.
    for (const auto& k : sampleKeys(200, "cue-")) {
        auto reps = ring.replicas(k, 3);
        CHECK(reps.size() == 3);
        CHECK(reps[0] == ring.lookup(k));
        CHECK(std::set<std::string>(reps.begin(), reps.end()).size() == 3);
    }
    CHECK_THROWS(ring.replicas("cue-1", 0));
    CHECK_THROWS(ring.replicas("cue-1", 4));
    CHECK_THROWS(ring.lookup(""));
    // Distribution covers every node and sums to the sample.
    auto dist = ring.distribution(sampleKeys(9000, "key-"));
    CHECK(dist.size() == 3);
    std::size_t total = 0;
    for (const auto& [id, count] : dist) total += count;
    CHECK(total == 9000);
    CHECK(dist["foh"] > dist["main"]);  // double weight, more keys
    CHECK_THROWS(ring.distribution({}));
    CHECK(ring.explain().find("3 nodes") != std::string::npos);
}

static void testRingMovement() {
    ConsistentHashRing ring(256, 23);
    ring.addNode("a");
    ring.addNode("b");
    ring.addNode("c");
    const auto keys = sampleKeys(6000, "show-");
    std::map<std::string, std::string> before;
    for (const auto& k : keys) before[k] = ring.lookup(k);
    // Preview add is exact vs the real add, and pure.
    const MovementReport preview = ring.previewAddNode("d", 1, keys);
    CHECK(ring.nodeCount() == 3 && !ring.hasNode("d"));
    CHECK(preview.total == keys.size());
    // Expect ~1/4 of keys move to the new node.
    CHECK(preview.movedFraction() > 0.15 &&
          preview.movedFraction() < 0.35);
    ring.addNode("d");
    std::size_t moved = 0;
    for (const auto& k : keys) {
        const std::string now = ring.lookup(k);
        if (now != before[k]) {
            ++moved;
            CHECK(now == "d");  // keys only move TO the new node
        }
    }
    CHECK(moved == preview.moved);
    CHECK(ring.distribution(keys) == preview.countsAfter);
    // Preview remove exact; keys not on the removed node never move.
    std::map<std::string, std::string> beforeRemove;
    for (const auto& k : keys) beforeRemove[k] = ring.lookup(k);
    const MovementReport previewRemove =
        ring.previewRemoveNode("b", keys);
    CHECK(ring.hasNode("b"));
    ring.removeNode("b");
    std::size_t movedRemove = 0;
    for (const auto& k : keys) {
        const std::string now = ring.lookup(k);
        if (beforeRemove[k] != "b") CHECK(now == beforeRemove[k]);
        if (now != beforeRemove[k]) ++movedRemove;
    }
    CHECK(movedRemove == previewRemove.moved);
    CHECK(ring.distribution(keys) == previewRemove.countsAfter);
    CHECK(previewRemove.countsAfter.count("b") == 0);
    // Weighted share over many keys tracks the weight.
    ConsistentHashRing weighted(256, 31);
    weighted.addNode("heavy", 3);
    weighted.addNode("light", 1);
    auto dist = weighted.distribution(sampleKeys(20000, "w-"));
    const double heavyFrac =
        static_cast<double>(dist["heavy"]) / 20000.0;
    CHECK(heavyFrac > 0.65 && heavyFrac < 0.85);
}

static void testRingErrorsAndJson() {
    CHECK_THROWS(ConsistentHashRing(0));
    CHECK_THROWS(ConsistentHashRing(1025));
    ConsistentHashRing ring(64, 5);
    ring.addNode("main", 2);
    CHECK_THROWS(ring.addNode("main"));
    CHECK_THROWS(ring.addNode(""));
    CHECK_THROWS(ring.addNode(std::string(129, 'x')));
    CHECK_THROWS(ring.addNode("x", 0));
    CHECK_THROWS(ring.addNode("x", 1001));
    CHECK_THROWS(ring.removeNode("ghost"));
    CHECK_THROWS(ring.previewAddNode("main", 1, {"k"}));
    CHECK_THROWS(ring.previewRemoveNode("main", {"k"}));  // last node
    CHECK_THROWS(ring.previewRemoveNode("ghost", {"k"}));
    CHECK(ring.nodeCount() == 1);  // refusals atomic
    // Point cap refuses instead of evicting.
    ConsistentHashRing dense(1024, 1);
    dense.addNode("big", 1000);  // 1,024,000 points < 2^20
    CHECK_THROWS(dense.addNode("big2", 1000));
    CHECK(dense.nodeCount() == 1);
    // JSON round-trip: identical ownership.
    ring.addNode("backup");
    ring.addNode("foh", 3);
    const json::Value v = ring.toJson();
    ConsistentHashRing restored = ConsistentHashRing::fromJson(v);
    for (const auto& k : sampleKeys(1000, "json-"))
        CHECK(restored.lookup(k) == ring.lookup(k));
    CHECK(restored.nodes() == ring.nodes());
    // (stats differ: lookups counted since; compare structure fields)
    json::Value bad = v;
    bad.set("bogus", json::Value(1.0));
    CHECK_THROWS(ConsistentHashRing::fromJson(bad));
    bad = v;
    json::Value::Array nodes = bad.find("nodes")->asArray();
    std::swap(nodes[0], nodes[1]);  // unsorted ids
    bad.set("nodes", json::Value(nodes));
    CHECK_THROWS(ConsistentHashRing::fromJson(bad));
    bad = v;
    nodes = bad.find("nodes")->asArray();
    nodes[1] = nodes[0];  // duplicate id
    bad.set("nodes", json::Value(nodes));
    CHECK_THROWS(ConsistentHashRing::fromJson(bad));
    bad = v;
    json::Value stats = *bad.find("stats");
    stats.set("removes", json::Value(99.0));  // accounting identity
    bad.set("stats", stats);
    CHECK_THROWS(ConsistentHashRing::fromJson(bad));
    // Clear keeps the accounting identity and empties ownership.
    ring.clear();
    CHECK(ring.empty() && ring.pointCount() == 0);
    CHECK_THROWS(ring.lookup("k"));
    ConsistentHashRing cleared =
        ConsistentHashRing::fromJson(ring.toJson());
    CHECK(cleared.empty());
}

// ---------------------------------------------------------------- perf
static void testPerfSmoke() {
    const auto t0 = std::chrono::steady_clock::now();
    SequenceTreap t(1);
    for (int i = 0; i < 200000; ++i) t.pushBack(i % 1000 - 500);
    Lcg rng{3};
    std::int64_t acc = 0;
    for (int i = 0; i < 50000; ++i) {
        const std::size_t lo = rng.below(199000);
        acc += t.rangeSum(lo, lo + 1000);
        if (i % 10 == 0) t.reverseRange(lo, lo + 500);
    }
    CHECK(t.size() == 200000);
    CHECK(t.height() < 100);
    MinHash mh(128, 2);
    for (int i = 0; i < 50000; ++i) mh.addHash(static_cast<std::uint64_t>(i));
    ConsistentHashRing ring(128, 4);
    for (int i = 0; i < 16; ++i) ring.addNode("node-" + std::to_string(i));
    for (const auto& k : sampleKeys(100000, "perf-"))
        acc += static_cast<std::int64_t>(ring.lookup(k).size());
    const double secs = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
    std::cout << "core15 perf smoke: " << secs << " s (acc=" << acc
              << ", treap height=" << t.height() << ")\n";
    CHECK(secs < 5.0);
}

int main() {
    testMinHashBasics();
    testMinHashMergeAndErrors();
    testMinHashJson();
    testTreapBasics();
    testTreapErrors();
    testTreapRandomModel();
    testTreapJson();
    testRingBasics();
    testRingMovement();
    testRingErrorsAndJson();
    testPerfSmoke();
    std::cout << "core15: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
