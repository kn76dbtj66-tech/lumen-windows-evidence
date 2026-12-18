// LUMEN core16 tests: Merkle tree, quantile sketch, universe packer.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core16/*.cpp tests/core16/main.cpp -o /tmp/core16_tests
//   /tmp/core16_tests
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <numeric>
#include <set>
#include <string>
#include <vector>

#include "lumen/core16/merkle_tree.hpp"
#include "lumen/core16/quantile_sketch.hpp"
#include "lumen/core16/universe_packer.hpp"

using namespace lumen::core16;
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

// ---------------------------------------------------------------- Merkle
static void testMerkleBasics() {
    MerkleTree empty;
    CHECK(empty.empty() && empty.size() == 0 && empty.height() == 0);
    CHECK(empty.root() == MerkleTree().root());  // defined empty root
    CHECK_THROWS(empty.proof(0));
    CHECK(!empty.indexOf("nope").has_value());

    // Every proof verifies, every size 1..65 (odd/even levels,
    // duplicated-last steps included).
    for (std::size_t n = 1; n <= 65; ++n) {
        MerkleTree tree;
        for (std::size_t i = 0; i < n; ++i)
            tree.append("chunk-" + std::to_string(i),
                        "payload-" + std::to_string(i * 7));
        CHECK(tree.size() == n);
        for (std::size_t i = 0; i < n; ++i) {
            const auto p = tree.proof(i);
            CHECK(MerkleTree::verify(tree.root(), p));
            CHECK(MerkleTree::verifyLeaf(
                tree.root(), "chunk-" + std::to_string(i),
                "payload-" + std::to_string(i * 7), p));
            CHECK(!MerkleTree::verifyLeaf(
                tree.root(), "chunk-" + std::to_string(i), "tampered", p));
        }
    }
    // Determinism + name sensitivity: same bytes, other name, other root.
    MerkleTree a, b;
    a.append("cues", "same-bytes");
    b.append("presets", "same-bytes");
    CHECK(a.root() != b.root());
    MerkleTree a2;
    a2.append("cues", "same-bytes");
    CHECK(a.root() == a2.root());
    CHECK(a.proofByName("cues").index == 0);
    CHECK_THROWS(a.proofByName("ghost"));

    // Duplicated-last ambiguity is bound by leaf count:
    // [h1,h2,h3] vs [h1,h2,h3,h3] must not share a root.
    MerkleTree t3, t4;
    t3.appendHash("a", 111); t3.appendHash("b", 222); t3.appendHash("c", 333);
    t4.appendHash("a", 111); t4.appendHash("b", 222); t4.appendHash("c", 333);
    t4.appendHash("d", 333);
    CHECK(t3.root() != t4.root());

    // Tampered proofs never verify (and never throw).
    MerkleTree tree;
    for (int i = 0; i < 16; ++i)
        tree.append("n" + std::to_string(i), "d" + std::to_string(i));
    const auto good = tree.proof(5);
    CHECK(MerkleTree::verify(tree.root(), good));
    auto bad = good; bad.siblings[0].first ^= 1;
    CHECK(!MerkleTree::verify(tree.root(), bad));
    bad = good; bad.siblings[1].second = !bad.siblings[1].second;
    CHECK(!MerkleTree::verify(tree.root(), bad));
    bad = good; bad.index = 6;
    CHECK(!MerkleTree::verify(tree.root(), bad));
    bad = good; bad.leafCount = 15;
    CHECK(!MerkleTree::verify(tree.root(), bad));
    bad = good; bad.siblings.pop_back();
    CHECK(!MerkleTree::verify(tree.root(), bad));
    bad = good; bad.leafHash ^= 1;
    CHECK(!MerkleTree::verify(tree.root(), bad));
    CHECK(!MerkleTree::verify(tree.root() ^ 1, good));
    CHECK(!MerkleTree::verify(tree.root(), MerkleProof{}));

    // Update/remove/clear move the root; rejects are atomic.
    const auto rootBefore = tree.root();
    tree.setLeafByName("n5", "changed");
    CHECK(tree.root() != rootBefore);
    CHECK(MerkleTree::verify(tree.root(), tree.proof(5)));
    const std::uint64_t removedHash = tree.removeLeaf(0);
    CHECK(tree.size() == 15 && tree.nameAt(0) == "n1");
    CHECK(tree.indexOf("n1") == std::optional<std::size_t>(0));
    CHECK(removedHash == MerkleTree::hashLeaf("n0", "d0"));
    const std::size_t sizeBefore = tree.size();
    const auto rootNow = tree.root();
    const auto rejectedBefore = tree.stats().rejected;
    CHECK_THROWS(tree.append("n1", "dup"));
    CHECK_THROWS(tree.append("", "x"));
    CHECK_THROWS(tree.append(std::string(257, 'x'), "x"));
    CHECK_THROWS(tree.setLeaf(999, "x"));
    CHECK_THROWS(tree.removeLeaf(999));
    CHECK_THROWS(tree.nameAt(999));
    CHECK(tree.size() == sizeBefore && tree.root() == rootNow);
    CHECK(tree.stats().rejected == rejectedBefore + 6);
    tree.clear();
    CHECK(tree.empty() && tree.root() == MerkleTree().root());
    CHECK(tree.stats().appends ==
          tree.stats().removes + tree.stats().clearedLeaves);
}

static void testMerkleDiff() {
    MerkleTree a, b;
    for (int i = 0; i < 1024; ++i) {
        a.append("leaf-" + std::to_string(i), "v" + std::to_string(i));
        b.append("leaf-" + std::to_string(i), "v" + std::to_string(i));
    }
    auto d = a.diff(b);
    CHECK(d.changed.empty() && d.added == 0 && d.removed == 0 && d.pruned);
    CHECK(d.visitedNodes == 1);  // equal roots prune everything
    b.setLeaf(777, "different");
    b.setLeaf(3, "also different");
    d = a.diff(b);
    CHECK(d.changed == std::vector<std::size_t>({3, 777}));
    CHECK(d.pruned && d.visitedNodes < 80);  // O(changed log n), not O(n)
    // Name-only difference via caller-supplied hashes is still caught.
    MerkleTree c, e;
    c.appendHash("alpha", 42); c.appendHash("beta", 43);
    e.appendHash("alpha", 42); e.appendHash("gamma", 43);
    d = c.diff(e);
    CHECK(d.changed == std::vector<std::size_t>({1}));
    // Size mismatch: added/removed counted, common part compared.
    MerkleTree f = c;
    f.appendHash("delta", 44);
    d = c.diff(f);
    CHECK(d.added == 1 && d.removed == 0 && d.changed.empty() && !d.pruned);
    d = f.diff(c);
    CHECK(d.removed == 1 && d.added == 0);
    MerkleTree g;
    d = g.diff(g);
    CHECK(d.changed.empty() && d.added == 0 && d.removed == 0);
}

static void testMerkleJson() {
    MerkleTree tree;
    for (int i = 0; i < 40; ++i)
        tree.append("chunk/" + std::to_string(i),
                    std::string(i, 'x') + "data");
    tree.setLeaf(2, "updated");
    (void)tree.proof(3);
    const auto restored = MerkleTree::fromJson(tree.toJson());
    CHECK(restored.root() == tree.root());
    CHECK(restored.size() == tree.size());
    CHECK(MerkleTree::verify(restored.root(), restored.proof(39)));
    // Tamper: unknown key, stats identity, duplicate name, bad format.
    auto v = tree.toJson();
    v.set("surprise", json::Value(1));
    CHECK_THROWS(MerkleTree::fromJson(v));
    v = tree.toJson();
    auto stats = *v.find("stats");
    stats.set("appends", json::Value(999));
    v.set("stats", stats);
    CHECK_THROWS(MerkleTree::fromJson(v));
    v = tree.toJson();
    auto leaves = v.find("leaves")->asArray();
    leaves[1].set("name", json::Value("chunk/0"));
    v.set("leaves", json::Value(leaves));
    CHECK_THROWS(MerkleTree::fromJson(v));
    v = tree.toJson();
    v.set("format", json::Value("lumen-core16-merkle/2"));
    CHECK_THROWS(MerkleTree::fromJson(v));
    CHECK(tree.explain().find("not cryptographic") != std::string::npos);
}

// -------------------------------------------------------------- Quantile
static double exactQuantile(std::vector<double> sorted, double q) {
    std::sort(sorted.begin(), sorted.end());
    const double pos = q * static_cast<double>(sorted.size() - 1);
    const auto lo = static_cast<std::size_t>(std::floor(pos));
    const auto hi = static_cast<std::size_t>(std::ceil(pos));
    return sorted[lo] + (pos - static_cast<double>(lo)) *
                            (sorted[hi] - sorted[lo]);
}

static void testQuantileBasics() {
    CHECK_THROWS(QuantileSketch(19));
    CHECK_THROWS(QuantileSketch(1001));
    QuantileSketch empty;
    CHECK(empty.empty() && !empty.quantile(0.5) && !empty.cdf(1.0));
    CHECK(!empty.min() && !empty.max() && !empty.mean());
    CHECK_THROWS(empty.quantile(-0.1));
    CHECK_THROWS(empty.quantile(1.1));
    CHECK_THROWS(empty.quantile(std::numeric_limits<double>::quiet_NaN()));

    QuantileSketch s(100);
    CHECK_THROWS(s.add(std::numeric_limits<double>::infinity()));
    CHECK_THROWS(s.add(2e15));
    CHECK_THROWS(s.addWeighted(1.0, 0));
    CHECK_THROWS(s.addWeighted(1.0, 1000001));
    CHECK(s.empty() && s.stats().rejected == 4);
    s.addWeighted(10.0, 3);
    s.add(20.0);
    CHECK(s.totalWeight() == 4 && s.adds() == 2);
    CHECK(near(*s.min(), 10.0) && near(*s.max(), 20.0));
    CHECK(near(*s.mean(), 12.5));
    CHECK(near(*s.quantile(0.0), 10.0) && near(*s.quantile(1.0), 20.0));
    CHECK(near(*s.cdf(9.999), 0.0) && near(*s.cdf(20.0), 1.0));
    // Single distinct value: every quantile is that value.
    QuantileSketch one;
    for (int i = 0; i < 100; ++i) one.add(7.5);
    CHECK(near(*one.quantile(0.5), 7.5) && near(*one.quantile(0.99), 7.5));
    CHECK(near(*one.cdf(7.5), 1.0) && near(*one.cdf(7.4), 0.0));
    one.clear();
    CHECK(one.empty() && !one.quantile(0.5));
    CHECK(one.stats().cleared == 1);
}

static void testQuantileAccuracy() {
    // Uniform 0..99999 shuffled deterministically.
    std::vector<double> values(100000);
    std::iota(values.begin(), values.end(), 0.0);
    Lcg rng{12345};
    for (std::size_t i = values.size() - 1; i > 0; --i)
        std::swap(values[i], values[rng.below(static_cast<std::uint32_t>(i + 1))]);
    QuantileSketch sketch(200);
    for (const double v : values) sketch.add(v);
    CHECK(sketch.totalWeight() == 100000);
    CHECK(sketch.centroidCount() < 1200);  // bounded, not the raw stream
    for (const double q : {0.01, 0.1, 0.25, 0.5, 0.75, 0.9, 0.99, 0.999}) {
        const double est = *sketch.quantile(q);
        const double exact = exactQuantile(values, q);
        CHECK(std::abs(est - exact) < 1200.0);  // ~1.2% of range, tails tighter
        if (q >= 0.99) CHECK(std::abs(est - exact) < 600.0);
    }
    CHECK(near(*sketch.min(), 0.0) && near(*sketch.max(), 99999.0));
    CHECK(std::abs(*sketch.mean() - 49999.5) < 1e-6);
    // CDF is monotone and consistent with the median.
    double prev = -1.0;
    for (double v = 0; v <= 100000; v += 2500) {
        const double f = *sketch.cdf(v);
        CHECK(f >= prev && f >= 0.0 && f <= 1.0);
        prev = f;
    }
    CHECK(std::abs(*sketch.cdf(50000) - 0.5) < 0.02);
    // Centroid weights always sum to the total exactly.
    std::uint64_t sum = 0;
    double prevMean = -1e18;
    for (const auto& [mean, w] : sketch.centroids()) {
        sum += w;
        CHECK(mean >= prevMean);
        prevMean = mean;
    }
    CHECK(sum == sketch.totalWeight());

    // Bell-shaped (sum of uniforms): tails still tracked.
    QuantileSketch bell(200);
    std::vector<double> bellValues;
    Lcg rng2{999};
    for (int i = 0; i < 60000; ++i) {
        double v = 0;
        for (int k = 0; k < 6; ++k) v += rng2.below(1000) / 1000.0;
        bell.add(v);
        bellValues.push_back(v);
    }
    for (const double q : {0.001, 0.01, 0.5, 0.99, 0.999}) {
        CHECK(std::abs(*bell.quantile(q) - exactQuantile(bellValues, q)) <
              0.08);
    }
}

static void testQuantileMergeJson() {
    QuantileSketch left(150), right(80), whole(150);
    Lcg rng{4242};
    for (int i = 0; i < 40000; ++i) {
        const double v = rng.below(10000) / 10.0;
        (i % 2 ? right : left).add(v);
        whole.add(v);
    }
    left.merge(right);
    CHECK(left.totalWeight() == whole.totalWeight());
    CHECK(near(*left.min(), *whole.min()) && near(*left.max(), *whole.max()));
    CHECK(std::abs(*left.mean() - *whole.mean()) < 1e-9);
    for (const double q : {0.05, 0.5, 0.95, 0.99})
        CHECK(std::abs(*left.quantile(q) - *whole.quantile(q)) < 15.0);
    // Self-merge doubles weight, keeps distribution.
    const double medianBefore = *left.quantile(0.5);
    left.merge(left);
    CHECK(left.totalWeight() == 80000);
    CHECK(std::abs(*left.quantile(0.5) - medianBefore) < 15.0);
    // Merging empty is a counted no-op.
    QuantileSketch empty;
    left.merge(empty);
    CHECK(left.totalWeight() == 80000 && left.stats().merges == 3);

    const auto restored = QuantileSketch::fromJson(left.toJson());
    CHECK(restored.totalWeight() == left.totalWeight());
    CHECK(restored.centroidCount() == left.centroidCount());
    CHECK(near(*restored.quantile(0.99), *left.quantile(0.99), 1e-12));
    auto v = left.toJson();
    v.set("totalWeight", json::Value(12345));
    CHECK_THROWS(QuantileSketch::fromJson(v));
    v = left.toJson();
    auto cents = v.find("centroids")->asArray();
    std::swap(cents.front(), cents.back());
    v.set("centroids", json::Value(cents));
    CHECK_THROWS(QuantileSketch::fromJson(v));
    v = left.toJson();
    v.set("surprise", json::Value(true));
    CHECK_THROWS(QuantileSketch::fromJson(v));
    CHECK(left.explain().find("estimates") != std::string::npos);
}

// ---------------------------------------------------------------- Packer
// Independent brute force for small cases: try k bins, all
// assignments, and per-bin placement by offset search.
static bool bruteBinPlace(const std::vector<PackItem>& items,
                          const std::vector<std::size_t>& bin,
                          const PackOptions& o, std::size_t k,
                          std::vector<std::pair<int, int>>& occupied) {
    if (k == bin.size()) return true;
    const PackItem& item = items[bin[k]];
    for (int off = 0; off + item.footprint <= o.capacity;
         off += item.alignment) {
        bool clash = false;
        for (const auto& [b, e] : occupied)
            if (off < e && b < off + item.footprint) clash = true;
        if (clash) continue;
        occupied.emplace_back(off, off + item.footprint);
        if (bruteBinPlace(items, bin, o, k + 1, occupied)) return true;
        occupied.pop_back();
    }
    return false;
}
static int bruteMinBins(const std::vector<PackItem>& items,
                        const PackOptions& o) {
    const int n = static_cast<int>(items.size());
    for (int k = 1; k <= n; ++k) {
        std::vector<int> assign(static_cast<std::size_t>(n), 0);
        std::function<bool(int)> dfs = [&](int i) -> bool {
            if (i == n) {
                for (int b = 0; b < k; ++b) {
                    std::vector<std::size_t> bin;
                    for (int j = 0; j < n; ++j)
                        if (assign[static_cast<std::size_t>(j)] == b)
                            bin.push_back(static_cast<std::size_t>(j));
                    auto occupied = o.reserved;
                    if (!bruteBinPlace(items, bin, o, 0, occupied))
                        return false;
                }
                return true;
            }
            int maxUsed = -1;
            for (int j = 0; j < i; ++j)
                maxUsed = std::max(maxUsed, assign[static_cast<std::size_t>(j)]);
            for (int b = 0; b < k && b <= maxUsed + 1; ++b) {
                assign[static_cast<std::size_t>(i)] = b;
                if (dfs(i + 1)) return true;
            }
            return false;
        };
        if (dfs(0)) return k;
    }
    return n;
}

static void testPackerBasics() {
    const auto empty = UniversePacker::pack({});
    CHECK(empty.binsUsed == 0 && empty.optimal && empty.placements.empty());
    CHECK(UniversePacker::lowerBound({}) == 0);

    std::vector<PackItem> four = {{"a", 256}, {"b", 256}, {"c", 256}, {"d", 256}};
    const auto r = UniversePacker::pack(four);
    CHECK(r.binsUsed == 2 && r.lowerBoundBins == 2 && r.optimal);
    CHECK(r.wasteChannels == 0 && r.gap() == 0);
    CHECK(!UniversePacker::verify(four, {}, r.placements).has_value());
    // Placements come back in input order.
    CHECK(r.placements[0].id == "a" && r.placements[3].id == "d");

    // Lower bound not tight: three 16s aligned to 32 in a 32
    // universe each need their own bin, bound (by capacity) says 2.
    PackOptions small; small.capacity = 32;
    std::vector<PackItem> nines = {{"x", 16, 32}, {"y", 16, 32}, {"z", 16, 32}};
    const auto r2 = UniversePacker::pack(nines, small);
    CHECK(r2.binsUsed == 3 && r2.lowerBoundBins == 2 && r2.optimal);
    CHECK(r2.gap() == 1);
    CHECK(UniversePacker::explain(r2).find("optimality proven") !=
          std::string::npos);

    // Alignment + reserved ranges are honoured.
    PackOptions res; res.capacity = 64; res.reserved = {{0, 16}};
    std::vector<PackItem> aligned = {{"mover", 16, 16}, {"wash", 8, 8}};
    const auto r3 = UniversePacker::pack(aligned, res);
    CHECK(r3.binsUsed == 1);
    CHECK(r3.placements[0].offset == 16);
    CHECK(r3.placements[1].offset % 8 == 0 && r3.placements[1].offset >= 32);
    CHECK(!UniversePacker::verify(aligned, res, r3.placements).has_value());

    // Heuristic on a big rig: valid, bound respected, honest flag.
    std::vector<PackItem> rig;
    Lcg rng{77};
    for (int i = 0; i < 500; ++i)
        rig.push_back({"fix-" + std::to_string(i),
                       4 + static_cast<int>(rng.below(40)),
                       1 << static_cast<int>(rng.below(4))});
    const auto hr = UniversePacker::pack(rig);  // >22 items: heuristic path
    CHECK(hr.method.find("best-fit") != std::string::npos);
    CHECK(hr.binsUsed >= hr.lowerBoundBins);
    CHECK(hr.optimal == (hr.binsUsed == hr.lowerBoundBins));
    CHECK(!UniversePacker::verify(rig, {}, hr.placements).has_value());
}

static void testPackerExactVsBrute() {
    Lcg rng{2026};
    for (int trial = 0; trial < 40; ++trial) {
        PackOptions o;
        o.capacity = 32;
        if (trial % 3 == 0) o.reserved = {{0, 4}};
        const int n = 4 + static_cast<int>(rng.below(5));  // 4..8 items
        std::vector<PackItem> items;
        for (int i = 0; i < n; ++i) {
            items.push_back({"i" + std::to_string(i),
                             2 + static_cast<int>(rng.below(14)),
                             1 << static_cast<int>(rng.below(3))});
        }
        const auto exact = UniversePacker::packExact(items, o);
        CHECK(exact.optimal);
        CHECK(exact.binsUsed == bruteMinBins(items, o));
        CHECK(exact.binsUsed >= exact.lowerBoundBins);
        CHECK(!UniversePacker::verify(items, o, exact.placements).has_value());
        const auto heur = UniversePacker::packHeuristic(items, o);
        CHECK(heur.binsUsed >= exact.binsUsed);
        CHECK(!UniversePacker::verify(items, o, heur.placements).has_value());
    }
}

static void testPackerRejectsAndJson() {
    PackOptions small; small.capacity = 32; small.maxBins = 2;
    std::vector<PackItem> nines = {{"x", 16, 32}, {"y", 16, 32}, {"z", 16, 32}};
    // Exact proves maxBins impossible; heuristic wording differs.
    bool proven = false, heuristicWording = false;
    try { (void)UniversePacker::packExact(nines, small); }
    catch (const std::invalid_argument& e) {
        proven = std::string(e.what()).find("proven") != std::string::npos;
    }
    try { (void)UniversePacker::packHeuristic(nines, small); }
    catch (const std::invalid_argument& e) {
        heuristicWording =
            std::string(e.what()).find("not a proof") != std::string::npos;
    }
    CHECK(proven && heuristicWording);

    CHECK_THROWS(UniversePacker::pack({{"a", 0}}));
    CHECK_THROWS(UniversePacker::pack({{"a", 513}}));
    CHECK_THROWS(UniversePacker::pack({{"a", 8, 3}}));       // not power of 2
    CHECK_THROWS(UniversePacker::pack({{"a", 8}, {"a", 8}}));  // duplicate
    CHECK_THROWS(UniversePacker::pack({{"", 8}}));
    PackOptions badCap; badCap.capacity = 8;
    CHECK_THROWS(UniversePacker::pack({{"a", 4}}, badCap));
    PackOptions badRes; badRes.reserved = {{100, 50}};
    CHECK_THROWS(UniversePacker::pack({{"a", 4}}, badRes));
    PackOptions res; res.capacity = 32; res.reserved = {{0, 24}};
    CHECK_THROWS(UniversePacker::pack({{"a", 16}}, res));  // fits nowhere
    std::vector<PackItem> many(23, {"m", 4});
    for (int i = 0; i < 23; ++i) many[static_cast<std::size_t>(i)].id =
        "m" + std::to_string(i);
    CHECK_THROWS(UniversePacker::packExact(many));

    // verify() catches each failure class.
    std::vector<PackItem> two = {{"a", 16, 16}, {"b", 16}};
    CHECK(UniversePacker::verify(two, {}, {{"a", 0, 0}, {"b", 0, 8}})
              .has_value());  // overlap
    CHECK(UniversePacker::verify(two, {}, {{"a", 0, 8}, {"b", 0, 32}})
              .has_value());  // unaligned
    CHECK(UniversePacker::verify(two, {}, {{"a", 0, 0}, {"a", 0, 32}})
              .has_value());  // duplicate/missing
    CHECK(UniversePacker::verify(two, {}, {{"a", 0, 0}}).has_value());
    PackOptions house; house.reserved = {{0, 16}};
    CHECK(UniversePacker::verify(two, house, {{"a", 0, 0}, {"b", 0, 32}})
              .has_value());  // reserved

    // JSON round-trip; optimal downgraded when bins > lower bound.
    PackOptions cap16; cap16.capacity = 32;
    const auto r = UniversePacker::pack(nines, cap16);
    CHECK(r.optimal && r.binsUsed == 3 && r.lowerBoundBins == 2);
    const auto [itemsBack, resultBack] =
        UniversePacker::fromJson(UniversePacker::toJson(nines, r));
    CHECK(itemsBack.size() == 3 && resultBack.binsUsed == 3);
    CHECK(!resultBack.optimal);  // cannot re-prove from JSON: honest
    CHECK(resultBack.wasteChannels == r.wasteChannels);
    auto v = UniversePacker::toJson(nines, r);
    v.set("binsUsed", json::Value(2));
    CHECK_THROWS(UniversePacker::fromJson(v));
    v = UniversePacker::toJson(nines, r);
    auto placements = v.find("placements")->asArray();
    placements[1].set("bin", json::Value(0));
    placements[1].set("offset", json::Value(0));
    v.set("placements", json::Value(placements));
    CHECK_THROWS(UniversePacker::fromJson(v));  // overlap
    v = UniversePacker::toJson(nines, r);
    v.set("surprise", json::Value(1));
    CHECK_THROWS(UniversePacker::fromJson(v));
}

// ------------------------------------------------------------------ Perf
static void testPerfSmoke() {
    const auto t0 = std::chrono::steady_clock::now();
    MerkleTree tree;
    for (int i = 0; i < 100000; ++i)
        tree.append("chunk-" + std::to_string(i),
                    "payload-" + std::to_string(i));
    std::size_t verified = 0;
    for (int i = 0; i < 100000; i += 97)
        if (MerkleTree::verify(tree.root(), tree.proof(
                static_cast<std::size_t>(i))))
            ++verified;
    CHECK(verified > 1000);
    QuantileSketch sketch(200);
    Lcg rng{31337};
    for (int i = 0; i < 200000; ++i) sketch.add(rng.below(100000) / 100.0);
    CHECK(sketch.quantile(0.99).has_value());
    std::vector<PackItem> rig;
    for (int i = 0; i < 20000; ++i)
        rig.push_back({"f" + std::to_string(i),
                       2 + static_cast<int>(rng.below(30)),
                       1 << static_cast<int>(rng.below(4))});
    const auto packed = UniversePacker::pack(rig);
    CHECK(!UniversePacker::verify(rig, {}, packed.placements).has_value());
    const double secs = std::chrono::duration<double>(
                            std::chrono::steady_clock::now() - t0)
                            .count();
    std::cout << "perf smoke: " << secs << " s (merkle 100k leaves h="
              << tree.height() << ", sketch centroids="
              << sketch.centroidCount() << ", pack 20k fixtures into "
              << packed.binsUsed << " universes, lb="
              << packed.lowerBoundBins << ")\n";
    CHECK(secs < 5.0);
}

int main() {
    testMerkleBasics();
    testMerkleDiff();
    testMerkleJson();
    testQuantileBasics();
    testQuantileAccuracy();
    testQuantileMergeJson();
    testPackerBasics();
    testPackerExactVsBrute();
    testPackerRejectsAndJson();
    testPerfSmoke();
    std::cout << "core16: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
