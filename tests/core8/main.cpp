// LUMEN core8 tests: selection masks, frame codec, token bucket.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core8/*.cpp tests/core8/main.cpp -o /tmp/core8_tests
//   /tmp/core8_tests
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "lumen/core8/frame_codec.hpp"
#include "lumen/core8/selection_mask.hpp"
#include "lumen/core8/token_bucket.hpp"

using namespace lumen::core8;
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

// ------------------------------------------------------------------- masks
static void testMaskBasics() {
    SelectionMask m(12);
    CHECK(m.size() == 12 && m.count() == 0 && m.empty() && !m.full() && !m.any());
    CHECK(near(m.fraction(), 0.0));
    m.set(0);
    m.set(2);
    m.setRange(5, 7);
    CHECK(m.count() == 5 && m.test(0) && !m.test(1) && m.test(7));
    CHECK(m.indices() == std::vector<std::size_t>({0, 2, 5, 6, 7}));
    CHECK(m.toRangeString() == "1, 3, 6-8");
    CHECK(m.explain().find("5 of 12 selected") == 0);
    CHECK(m.toggle(0) == false && m.toggle(0) == true);
    m.clearRange(5, 6);
    CHECK(m.indices() == std::vector<std::size_t>({0, 2, 7}));
    m.toggleRange(1, 2);
    CHECK(m.indices() == std::vector<std::size_t>({0, 1, 7}));
    CHECK_THROWS(m.set(12));
    CHECK_THROWS(m.test(99));
    CHECK_THROWS(m.setRange(3, 2));
    CHECK_THROWS(m.setRange(0, 12));
    CHECK_THROWS(SelectionMask(SelectionMask::kMaxSize + 1));

    // Tail bits never leak: size 65, invert twice, count stays exact.
    auto t = SelectionMask::all(65);
    CHECK(t.count() == 65 && t.full() && near(t.fraction(), 1.0));
    CHECK(t.inverted().count() == 0);
    CHECK(t.inverted().inverted() == t);
    CHECK(SelectionMask::none(0).empty() && SelectionMask::all(0).full());
    CHECK(SelectionMask(0).toRangeString().empty());
    CHECK(near(SelectionMask(0).fraction(), 0.0));

    // Factories / patterns.
    CHECK(SelectionMask::range(10, 2, 4).indices() ==
          std::vector<std::size_t>({2, 3, 4}));
    CHECK(SelectionMask::everyNth(10, 2).indices() ==
          std::vector<std::size_t>({0, 2, 4, 6, 8}));  // odd fixtures 1,3,5..
    CHECK(SelectionMask::everyNth(10, 2, 1).indices() ==
          std::vector<std::size_t>({1, 3, 5, 7, 9}));
    CHECK(SelectionMask::everyNth(5, 1) == SelectionMask::all(5));
    CHECK(SelectionMask::blocks(10, 2, 2).indices() ==
          std::vector<std::size_t>({0, 1, 4, 5, 8, 9}));
    CHECK_THROWS(SelectionMask::everyNth(10, 0));
    CHECK_THROWS(SelectionMask::everyNth(10, 2, 2));
    CHECK_THROWS(SelectionMask::blocks(10, 0, 2));
    CHECK_THROWS(SelectionMask::blocks(10, 2, 0));
}

static void testMaskAlgebra() {
    auto a = SelectionMask::parseRangeString(10, "1-4, 7");
    auto b = SelectionMask::parseRangeString(10, "3-6, 7");
    CHECK((a | b).toRangeString() == "1-7");
    CHECK((a & b).toRangeString() == "3-4, 7");
    CHECK((a - b).toRangeString() == "1-2");
    CHECK((a ^ b).toRangeString() == "1-2, 5-6");
    CHECK((~a).toRangeString() == "5-6, 8-10");
    CHECK(a.isSubsetOf(a | b) && !(a | b).isSubsetOf(a));
    CHECK(a.overlaps(b) && !a.disjoint(b));
    CHECK(SelectionMask::range(10, 0, 1).disjoint(SelectionMask::range(10, 5, 6)));
    CHECK_THROWS(a.united(SelectionMask(9)));
    CHECK_THROWS(a.isSubsetOf(SelectionMask(11)));

    // Brute-force cross-check over pseudo-random masks at odd sizes.
    std::uint64_t rng = 0x9e3779b97f4a7c15ull;
    auto rnd = [&] { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
    for (std::size_t size : {1u, 63u, 64u, 65u, 130u, 512u}) {
        SelectionMask x(size), y(size);
        std::set<std::size_t> sx, sy;
        for (std::size_t i = 0; i < size; ++i) {
            if (rnd() & 1) { x.set(i); sx.insert(i); }
            if (rnd() & 1) { y.set(i); sy.insert(i); }
        }
        CHECK(x.count() == sx.size());
        for (std::size_t i = 0; i < size; ++i) {
            CHECK((x | y).test(i) == (sx.count(i) || sy.count(i)));
            CHECK((x & y).test(i) == (sx.count(i) && sy.count(i)));
            CHECK((x - y).test(i) == (sx.count(i) && !sy.count(i)));
            CHECK((x ^ y).test(i) == (sx.count(i) != sy.count(i)));
            CHECK((~x).test(i) == !sx.count(i));
        }
        // De Morgan + absorption identities.
        CHECK(~(x | y) == (~x & ~y));
        CHECK((x | (x & y)) == x);
    }

    // Traversal.
    auto m = SelectionMask::parseRangeString(100, "5, 64-66, 100");
    CHECK(m.firstSet() == std::optional<std::size_t>(4));
    CHECK(m.lastSet() == std::optional<std::size_t>(99));
    CHECK(m.nextSet(5) == std::optional<std::size_t>(63));
    CHECK(m.nextSet(64) == std::optional<std::size_t>(64));
    CHECK(!m.nextSet(100));
    CHECK(m.prevSet(62) == std::optional<std::size_t>(4));
    CHECK(m.prevSet(1000) == std::optional<std::size_t>(99));  // clamps query
    CHECK(m.nthSet(0) == std::optional<std::size_t>(4));
    CHECK(m.nthSet(4) == std::optional<std::size_t>(99));
    CHECK(!m.nthSet(5));
    CHECK(!SelectionMask(10).firstSet() && !SelectionMask(10).lastSet());

    // Shift / rotate / resize.
    auto s = SelectionMask::parseRangeString(8, "1, 8");
    CHECK(s.shifted(1).toRangeString() == "2");       // 8 falls off
    CHECK(s.shifted(-1).toRangeString() == "7");
    CHECK(s.shifted(100).empty() && s.shifted(-100).empty());
    CHECK(s.rotated(1).toRangeString() == "1-2");     // 8 wraps to 1
    CHECK(s.rotated(-1).toRangeString() == "7-8");
    CHECK(s.rotated(8) == s && s.rotated(16) == s);
    CHECK(SelectionMask(0).rotated(3).size() == 0);
    CHECK(s.resized(4).toRangeString() == "1");
    CHECK(s.resized(16).toRangeString() == "1, 8");
    CHECK(s.resized(16).size() == 16);
}

static void testMaskTextJson() {
    CHECK(SelectionMask::parseRangeString(10, "").empty());
    CHECK(SelectionMask::parseRangeString(10, " none ").empty());
    CHECK(SelectionMask::parseRangeString(10, "ALL").full());
    CHECK(SelectionMask::parseRangeString(10, " 1 - 3 , 5 ,5 ").toRangeString() ==
          "1-3, 5");  // duplicates tolerated in text form
    CHECK(SelectionMask::parseRangeString(10, "9-9").toRangeString() == "9");
    CHECK_THROWS(SelectionMask::parseRangeString(10, "0"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "11"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "5-3"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "1,,2"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "1,"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "a"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "1-2-3"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "-3"));
    CHECK_THROWS(SelectionMask::parseRangeString(10, "99999999999999999999"));
    // Round-trip through range string at several sizes.
    for (std::size_t size : {1u, 12u, 512u}) {
        auto m = SelectionMask::blocks(size, 3, 2);
        CHECK(SelectionMask::parseRangeString(size, m.toRangeString()) == m);
    }
    // JSON round-trip + strict rejection.
    auto m = SelectionMask::parseRangeString(512, "1, 256-260, 512");
    CHECK(SelectionMask::fromJson(m.toJson()) == m);
    CHECK(SelectionMask::fromJson(SelectionMask(0).toJson()).size() == 0);
    auto bad = m.toJson();
    bad.set("format", json::Value("nope"));
    CHECK_THROWS(SelectionMask::fromJson(bad));
    bad = m.toJson();
    bad.set("extra", json::Value(1));
    CHECK_THROWS(SelectionMask::fromJson(bad));
    bad = m.toJson();
    bad.set("indices", json::Value(json::Value::Array{json::Value(0), json::Value(0)}));
    CHECK_THROWS(SelectionMask::fromJson(bad));  // duplicate
    bad = m.toJson();
    bad.set("indices", json::Value(json::Value::Array{json::Value(512)}));
    CHECK_THROWS(SelectionMask::fromJson(bad));  // out of range
    bad = m.toJson();
    bad.set("size", json::Value(-1));
    CHECK_THROWS(SelectionMask::fromJson(bad));
    CHECK_THROWS(SelectionMask::fromJson(json::Value(42)));
}

// ------------------------------------------------------------------- codec
static std::vector<std::uint8_t> dmxFrame(std::uint8_t base) {
    std::vector<std::uint8_t> f(512, 0);
    for (int i = 0; i < 512; i += 16) f[static_cast<std::size_t>(i)] = base;
    return f;
}
static void testCodecBasics() {
    CHECK(crc32({}) == 0);
    const std::string digits = "123456789";
    CHECK(crc32(std::span<const std::uint8_t>(
              reinterpret_cast<const std::uint8_t*>(digits.data()), digits.size())) ==
          0xcbf43926u);  // standard CRC-32 check value

    // Empty, tiny, all-same, incompressible-ish, long literal runs.
    std::vector<std::vector<std::uint8_t>> cases = {
        {},
        {0},
        {1, 2},
        std::vector<std::uint8_t>(512, 0),
        std::vector<std::uint8_t>(512, 255),
        dmxFrame(200),
    };
    std::vector<std::uint8_t> ramp(1000);
    for (std::size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = static_cast<std::uint8_t>(i % 251);  // no repeats of 3
    cases.push_back(ramp);
    std::vector<std::uint8_t> litEdge;
    for (int i = 0; i < 300; ++i) litEdge.push_back(static_cast<std::uint8_t>(i % 7));
    for (int i = 0; i < 200; ++i) litEdge.push_back(9);  // long repeat > 130 cap
    for (int i = 0; i < 300; ++i) litEdge.push_back(static_cast<std::uint8_t>(i % 5));
    cases.push_back(litEdge);
    // Short runs (2) at literal boundaries.
    std::vector<std::uint8_t> pairs;
    for (int i = 0; i < 200; ++i) {
        pairs.push_back(static_cast<std::uint8_t>(i));
        pairs.push_back(static_cast<std::uint8_t>(i));
    }
    cases.push_back(pairs);

    for (const auto& f : cases) {
        auto e = encodeFrame(f);
        CHECK(e.originalSize == f.size());
        CHECK(decodeFrame(e.bytes) == f);
        auto d = encodeDeltaFrame(f, f);  // identical: delta is all zeros
        CHECK(decodeFrame(d.bytes, f) == f);
        if (f.size() >= 512) CHECK(d.kind == FrameKind::DeltaRle);
    }
    // A sparse DMX frame compresses hard; raw would be 512+header.
    auto sparse = encodeFrame(dmxFrame(200));
    CHECK(sparse.kind == FrameKind::Rle);
    CHECK(sparse.bytes.size() < 160);
    CHECK(sparse.ratio() < 0.32);
    // Incompressible data never expands beyond header + raw.
    auto raw = encodeFrame(ramp);
    CHECK(raw.bytes.size() <= ramp.size() + 16);
    CHECK(std::string(frameKindName(FrameKind::DeltaRle)) == "delta-rle");

    // Delta with a few changed channels beats standalone.
    auto a = dmxFrame(100), b = a;
    b[10] = 255;
    b[300] = 128;
    auto d = encodeDeltaFrame(a, b);
    CHECK(d.kind == FrameKind::DeltaRle);
    CHECK(d.bytes.size() < encodeFrame(b).bytes.size());
    CHECK(decodeFrame(d.bytes, a) == b);
    CHECK_THROWS(encodeDeltaFrame(a, std::vector<std::uint8_t>(256)));
    CHECK_THROWS(decodeFrame(d.bytes));  // delta without previous
    CHECK_THROWS(decodeFrame(d.bytes, std::vector<std::uint8_t>(256)));
    // Wrong previous decodes to wrong bytes but CRC catches it.
    CHECK_THROWS(decodeFrame(d.bytes, dmxFrame(7)));
}

static void testCodecCorruption() {
    auto f = dmxFrame(42);
    auto good = encodeFrame(f).bytes;
    CHECK(decodeFrame(good) == f);
    CHECK_THROWS(decodeFrame({}));
    CHECK_THROWS(decodeFrame(std::span<const std::uint8_t>(good.data(), 3)));
    auto bad = good;
    bad[0] = 'X';
    CHECK_THROWS(decodeFrame(bad));  // magic
    bad = good;
    bad[4] = 9;
    CHECK_THROWS(decodeFrame(bad));  // unknown kind
    bad = good;
    bad.pop_back();
    CHECK_THROWS(decodeFrame(bad));  // truncated
    bad = good;
    bad.push_back(0);
    CHECK_THROWS(decodeFrame(bad));  // trailing
    // Flip every payload byte in turn: CRC or structure must reject each.
    for (std::size_t i = 8; i < good.size(); ++i) {
        bad = good;
        bad[i] ^= 0xff;
        bool threw = false;
        try {
            (void)decodeFrame(bad);
        } catch (const std::invalid_argument&) {
            threw = true;
        }
        CHECK(threw);
    }
    // Non-canonical varint: original-size 512 as 0x80 0x84 0x00 style padding.
    bad = good;
    // good layout: magic(4) kind(1) varint(512)=2B varint(payload) crc(4)...
    bad.insert(bad.begin() + 5, 0x80);  // pad first varint with leading group
    // fix: make it a valid-but-noncanonical encoding of 512: 80 84 00
    bad[5] = 0x80;
    bad[6] = 0x84;
    bad[7] = 0x00;
    CHECK_THROWS(decodeFrame(bad));
}

static void testCodecStream() {
    FrameStreamEncoder enc;
    FrameStreamDecoder dec;
    CHECK(!enc.hasPrevious() && !dec.hasPrevious());
    auto f1 = dmxFrame(10), f2 = dmxFrame(11), f3 = f2;
    f3[0] = 99;
    for (const auto* f : {&f1, &f2, &f3, &f3}) {
        auto e = enc.encodeNext(*f);
        CHECK(dec.decodeNext(e.bytes) == *f);
    }
    CHECK(enc.stats().frames == 4 && dec.stats().frames == 4);
    CHECK(enc.stats().deltaRle >= 2);
    CHECK(enc.stats().inputBytes == 4 * 512);
    CHECK(enc.stats().savedFraction() > 0.8);
    CHECK(enc.stats().explain().find("4 frames") == 0);
    // Size change mid-stream: standalone frame, decoder follows.
    std::vector<std::uint8_t> small(64, 3);
    CHECK(dec.decodeNext(enc.encodeNext(small).bytes) == small);
    CHECK(dec.decodeNext(enc.encodeNext(f1).bytes) == f1);
    // Corrupt input leaves decoder state untouched; resync via reset.
    auto e = enc.encodeNext(f2);
    auto corrupt = e.bytes;
    corrupt.back() ^= 0xff;
    CHECK_THROWS(dec.decodeNext(corrupt));
    CHECK(dec.decodeNext(e.bytes) == f2);  // state preserved, retry works
    enc.reset();
    dec.reset();
    CHECK(!enc.hasPrevious() && enc.stats().frames == 0);
    CHECK(dec.decodeNext(enc.encodeNext(f1).bytes) == f1);

    // Randomized round-trip: evolving frames, occasional size changes.
    std::uint64_t rng = 12345;
    auto rnd = [&] { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; };
    FrameStreamEncoder e2;
    FrameStreamDecoder d2;
    std::vector<std::uint8_t> cur(512, 0);
    for (int step = 0; step < 200; ++step) {
        if (step == 100) cur.assign(256, 0);
        for (int k = 0; k < 8; ++k)
            cur[rnd() % cur.size()] = static_cast<std::uint8_t>(rnd());
        if (step % 17 == 0)
            for (auto& byte : cur) byte = static_cast<std::uint8_t>(rnd());
        CHECK(d2.decodeNext(e2.encodeNext(cur).bytes) == cur);
    }
}

// ------------------------------------------------------------------ bucket
static void testBucketBasics() {
    CHECK_THROWS(TokenBucket(TokenBucketConfig{0, 1}));
    CHECK_THROWS(TokenBucket(TokenBucketConfig{-1, 1}));
    CHECK_THROWS(TokenBucket(TokenBucketConfig{10, -1}));
    CHECK_THROWS(TokenBucket(TokenBucketConfig{std::numeric_limits<double>::quiet_NaN(), 1}));
    CHECK_THROWS(TokenBucket(TokenBucketConfig{10, std::numeric_limits<double>::infinity()}));

    TokenBucket b(TokenBucketConfig{10, 5}, 0);  // 10 burst, 5/s
    CHECK(near(b.available(0), 10));
    CHECK(b.tryAcquire(10, 0));
    CHECK(near(b.available(0), 0));
    CHECK(!b.tryAcquire(1, 0));
    CHECK(b.waitTimeUs(1, 0) == std::optional<std::int64_t>(200000));  // 1/5 s
    CHECK(b.waitTimeUs(5, 0) == std::optional<std::int64_t>(1000000));
    CHECK(near(b.available(1000000), 5));
    CHECK(b.waitTimeUs(5, 1000000) == std::optional<std::int64_t>(0));
    CHECK(b.tryAcquire(5, 1000000));
    // Refill caps at capacity even after a long idle gap.
    CHECK(near(b.available(100000000), 10));
    // Oversize can never be granted and says so.
    CHECK(!b.tryAcquire(11, 100000000));
    CHECK(!b.waitTimeUs(11, 100000000));
    CHECK(b.stats().rejectedOversize == 1);
    CHECK(near(b.available(100000000), 10));  // rejection consumed nothing
    // Bad costs and backwards time throw.
    CHECK_THROWS(b.tryAcquire(0, 100000000));
    CHECK_THROWS(b.tryAcquire(-1, 100000000));
    CHECK_THROWS(b.tryAcquire(std::numeric_limits<double>::quiet_NaN(), 100000000));
    CHECK_THROWS(b.available(99999999));
    CHECK_THROWS(b.tryAcquire(1, 0));

    // Partial acquire + refund capped at capacity.
    TokenBucket c(TokenBucketConfig{4, 0}, 0, /*initiallyFull=*/false);
    CHECK(near(c.available(0), 0));
    CHECK(!c.waitTimeUs(1, 0));  // refill 0, nothing banked: never
    CHECK(near(c.acquireUpTo(2, 0), 0));
    CHECK(near(c.refund(10, 0), 4));  // credited only up to capacity
    CHECK(near(c.acquireUpTo(10, 0), 4));
    CHECK(near(c.available(0), 0));
    CHECK(c.stats().granted == 1 && c.stats().refunds == 1);
    CHECK(c.explain(0).find("0/4 tokens") == 0);

    // Reconfigure: settle under old rate, clamp to new capacity.
    TokenBucket d(TokenBucketConfig{10, 10}, 0);
    CHECK(d.tryAcquire(10, 0));
    d.setConfig(TokenBucketConfig{3, 1}, 500000);  // 5 banked -> clamp 3
    CHECK(near(d.available(500000), 3));
    CHECK(near(d.available(1500000), 3));  // already full at new capacity
    CHECK_THROWS(d.setConfig(TokenBucketConfig{0, 1}, 1500000));
    CHECK(near(d.config().capacity, 3));  // failed setConfig changed nothing

    // Exact sustained rate: 40/s for 250ms steps grants exactly 10 each.
    TokenBucket e(TokenBucketConfig{10, 40}, 0, false);
    for (int i = 1; i <= 8; ++i) {
        CHECK(e.tryAcquire(10, i * 250000));
        CHECK(near(e.available(i * 250000), 0));
    }
    CHECK(e.stats().granted == 8 && near(e.stats().grantedTokens, 80));
}

static void testBucketJson() {
    TokenBucket b(TokenBucketConfig{10, 5}, 1000);
    CHECK(b.tryAcquire(3, 1000));
    CHECK(!b.tryAcquire(100, 1000));
    auto restored = TokenBucket::fromJson(b.toJson());
    CHECK(near(restored.available(1000), 7));
    CHECK(restored.lastUs() == 1000);
    CHECK(restored.stats().granted == 1 && restored.stats().rejectedOversize == 1);
    CHECK(restored.tryAcquire(7, 1000));
    auto bad = b.toJson();
    bad.set("tokens", json::Value(999));
    CHECK_THROWS(TokenBucket::fromJson(bad));
    bad = b.toJson();
    bad.set("format", json::Value("x"));
    CHECK_THROWS(TokenBucket::fromJson(bad));
    bad = b.toJson();
    bad.set("surprise", json::Value(1));
    CHECK_THROWS(TokenBucket::fromJson(bad));
    bad = b.toJson();
    bad.set("capacity", json::Value("ten"));
    CHECK_THROWS(TokenBucket::fromJson(bad));
}

static void testKeyedLimiter() {
    // Per-key 2 burst; global 3 burst. Both refill 1/s.
    KeyedRateLimiter lim(TokenBucketConfig{2, 1}, TokenBucketConfig{3, 1}, 0);
    CHECK(lim.hasGlobal() && lim.keyCount() == 0);
    CHECK(lim.canAcquire("u1", 2, 0));
    CHECK(lim.keyCount() == 0);  // dry run creates nothing
    CHECK(!lim.canAcquire("u1", 3, 0));  // above per-key capacity
    CHECK(lim.tryAcquire("u1", 2, 0));
    CHECK(lim.tryAcquire("u2", 1, 0));   // global now empty
    CHECK(!lim.tryAcquire("u2", 1, 0));  // global refuses...
    // ...and u2's own bucket was NOT charged for the refused acquire:
    CHECK(lim.waitTimeUs("u2", 1, 0) == std::optional<std::int64_t>(1000000));
    CHECK(lim.keyStats("u2")->granted == 1);
    CHECK(lim.globalStats()->rejected >= 1);
    CHECK(lim.tryAcquire("u2", 1, 1000000));  // 1s later both refilled
    CHECK(!lim.waitTimeUs("u1", 3, 1000000)); // oversize per-key: never
    CHECK_THROWS(lim.tryAcquire("", 1, 1000000));
    CHECK_THROWS(lim.tryAcquire("u1", 0, 1000000));
    CHECK(lim.keys() == std::vector<std::string>({"u1", "u2"}));
    CHECK(lim.explain("u1", 1000000).find("u1:") == 0);
    CHECK(lim.explain("fresh", 1000000).find("fresh bucket") != std::string::npos);
    CHECK(!lim.keyStats("nope"));

    // Custom per-key config survives pruning; idle default buckets prune.
    KeyedRateLimiter lim2(TokenBucketConfig{1, 100}, std::nullopt, 0);
    CHECK(!lim2.hasGlobal() && !lim2.globalStats());
    CHECK(lim2.tryAcquire("a", 1, 0));
    lim2.setKeyConfig("vip", TokenBucketConfig{100, 100}, 0);
    CHECK(lim2.tryAcquire("vip", 50, 0));
    CHECK(lim2.pruneIdle(10000000, 1000000) == 1);  // "a" full+idle, vip kept
    CHECK(lim2.keys() == std::vector<std::string>({"vip"}));
    CHECK(lim2.removeKey("vip") && !lim2.removeKey("vip"));
    CHECK_THROWS(KeyedRateLimiter(TokenBucketConfig{0, 1}));
    CHECK_THROWS(KeyedRateLimiter(TokenBucketConfig{1, 1}, TokenBucketConfig{-1, 1}));
}

int main() {
    testMaskBasics();
    testMaskAlgebra();
    testMaskTextJson();
    testCodecBasics();
    testCodecCorruption();
    testCodecStream();
    testBucketBasics();
    testBucketJson();
    testKeyedLimiter();
    std::cout << "core8: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
