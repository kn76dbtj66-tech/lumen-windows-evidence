// LUMEN core7 tests: spatial index, text diff/merge, safe expressions.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core7/*.cpp tests/core7/main.cpp -o /tmp/core7_tests
//   /tmp/core7_tests
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

#include "lumen/core7/expression.hpp"
#include "lumen/core7/spatial_index.hpp"
#include "lumen/core7/text_diff.hpp"

using namespace lumen::core7;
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

// ---------------------------------------------------------------- spatial
static void testSpatial() {
    CHECK_THROWS(SpatialIndex(0.0));
    CHECK_THROWS(SpatialIndex(-1.0));
    CHECK_THROWS(SpatialIndex(std::numeric_limits<double>::quiet_NaN()));
    SpatialIndex idx(2.0);
    CHECK(idx.empty() && !idx.bounds() && !idx.nearest(0, 0));
    idx.insert(3, 3.0, 4.0);
    idx.insert(1, 0.0, 0.0);
    idx.insert(2, -3.0, -4.0);
    idx.insert(4, 3.0, -4.0); // same distance from origin as id 3 and 2
    CHECK(idx.size() == 4 && idx.contains(1) && !idx.contains(9));
    CHECK_THROWS(idx.insert(1, 5, 5));
    CHECK_THROWS(idx.insert(9, std::numeric_limits<double>::infinity(), 0));
    CHECK(idx.get(3)->x == 3.0 && !idx.get(9));
    CHECK(idx.points()[0].id == 1 && idx.points()[3].id == 4); // sorted by id
    auto b = idx.bounds();
    CHECK(b && b->minX == -3 && b->maxX == 3 && b->minY == -4 && b->maxY == 4);

    // Nearest: exact hit, tie broken by lower id, exclusion, cap.
    CHECK(idx.nearest(0, 0)->id == 1);
    CHECK(idx.nearest(0, 0, 1)->id == 2); // ids 2,3,4 all at distance 5
    CHECK(near(idx.nearest(0, 0, 1)->distance, 5.0));
    CHECK(!idx.nearestWithin(0, 0, 4.9, 1));
    CHECK(idx.nearestWithin(0, 0, 5.0, 1)->id == 2); // inclusive cap
    CHECK_THROWS(idx.nearestWithin(0, 0, -1));
    auto knn = idx.kNearest(0, 0, 3);
    CHECK(knn.size() == 3 && knn[0].id == 1 && knn[1].id == 2 && knn[2].id == 3);
    CHECK(idx.kNearest(0, 0, 0).empty());
    CHECK(idx.kNearest(0, 0, 99).size() == 4);
    CHECK(idx.explainNearest(0, 0, 1).find("tie broken by lower id") != std::string::npos);

    // Rect/radius inclusive boundaries, sorted orders.
    auto rect = idx.queryRect(SpatialRect{-3, -4, 3, 4});
    CHECK(rect.size() == 4);
    CHECK(idx.queryRect(SpatialRect{0, 0, 0, 0}).size() == 1);
    CHECK_THROWS(idx.queryRect(SpatialRect{2, 0, 1, 0}));
    auto rad = idx.queryRadius(0, 0, 5.0);
    CHECK(rad.size() == 4 && rad[0].id == 1 && rad[1].id == 2);
    CHECK(idx.queryRadius(0, 0, 4.999).size() == 1);
    CHECK_THROWS(idx.queryRadius(0, 0, -0.5));
    CHECK(idx.countInRadius(0, 0, 5.0) == 4 && idx.countInRect(SpatialRect{0, 0, 3, 4}) == 2);

    // Move/upsert/remove keep the grid honest.
    idx.move(1, 100.0, 100.0);
    CHECK(idx.nearest(0, 0)->id == 2);
    CHECK(idx.queryRect(SpatialRect{-1, -1, 1, 1}).empty());
    CHECK_THROWS(idx.move(77, 0, 0));
    CHECK(idx.upsert(1, 0.0, 0.0));        // replaced
    CHECK(!idx.upsert(5, 0.5, 0.0));       // new
    CHECK(idx.remove(5) && !idx.remove(5));
    auto st = idx.stats();
    CHECK(st.points == 4 && st.cells >= 1 && st.maxCellOccupancy >= 1 && st.cellSize == 2.0);

    // Cross-check grid queries against brute force on a scattered layout
    // (deterministic LCG, negative coordinates, several cell sizes).
    for (double cell : {0.5, 1.0, 7.0, 100.0}) {
        SpatialIndex grid(cell);
        std::vector<SpatialPoint> pts;
        std::uint64_t seed = 12345;
        auto rnd = [&] {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            return static_cast<double>((seed >> 33) % 20000) / 100.0 - 100.0;
        };
        for (int i = 0; i < 500; ++i) {
            SpatialPoint p{i, rnd(), rnd()};
            pts.push_back(p);
            grid.insert(p.id, p.x, p.y);
        }
        const SpatialRect q{-30, -10, 25, 40};
        std::vector<SpatialPoint> bruteRect;
        for (auto& p : pts) if (q.contains(p.x, p.y)) bruteRect.push_back(p);
        CHECK(grid.queryRect(q) == bruteRect);
        std::vector<SpatialHit> bruteRad;
        for (auto& p : pts) {
            double d = std::hypot(p.x - 3, p.y + 7);
            if (d <= 35.0) bruteRad.push_back(SpatialHit{p.id, p.x, p.y, d});
        }
        std::sort(bruteRad.begin(), bruteRad.end(), [](const SpatialHit& a, const SpatialHit& b) {
            return a.distance != b.distance ? a.distance < b.distance : a.id < b.id;
        });
        CHECK(grid.queryRadius(3, -7, 35.0) == bruteRad);
        auto bruteK = bruteRad; // radius 35 covers the 10 nearest here
        auto gotK = grid.kNearest(3, -7, 10);
        CHECK(gotK.size() == 10);
        bool sameK = gotK.size() == 10;
        for (std::size_t i = 0; sameK && i < 10; ++i) sameK = gotK[i].id == bruteK[i].id;
        CHECK(sameK);
        // Huge query rect must not iterate empty space (and stays exact).
        CHECK(grid.queryRect(SpatialRect{-1e9, -1e9, 1e9, 1e9}).size() == 500);
        CHECK(grid.queryRadius(0, 0, 1e12).size() == 500);
    }

    // JSON round-trip + atomic refusals.
    json::Value doc = idx.toJson();
    SpatialIndex restored(9.0);
    std::string err;
    CHECK(restored.fromJson(doc, &err) && restored == idx);
    json::Value bad = doc;
    bad.set("format", json::Value("nope"));
    CHECK(!restored.fromJson(bad, &err) && restored == idx && !err.empty());
    json::Value dup = json::parse(
        R"({"format":"lumen-core7-spatial/1","cellSize":1,"points":[[1,0,0],[1,2,2]]})").value;
    CHECK(!restored.fromJson(dup, &err) && restored == idx);
    json::Value bigId = json::parse(
        R"({"format":"lumen-core7-spatial/1","cellSize":1,"points":[[9007199254740994,0,0]]})").value;
    CHECK(!restored.fromJson(bigId, &err) && restored == idx);
    idx.clear();
    CHECK(idx.empty() && idx.stats().cells == 0);
}

// ------------------------------------------------------------------- diff
static void testDiff() {
    CHECK(splitLines("").empty());
    CHECK(splitLines("a\nb\n") == Lines({"a", "b"}));
    CHECK(splitLines("a\r\n\r\nb") == Lines({"a", "", "b"}));
    CHECK(joinLines({"a", "b"}) == "a\nb\n");
    CHECK(joinLines({}, true).empty());
    CHECK(joinLines({"a"}, false) == "a");

    Lines a{"one", "two", "three", "four"};
    Lines b{"one", "TWO", "three", "four", "five"};
    auto ops = diffLines(a, b);
    CHECK(applyDiff(a, ops) == b);
    auto stats = diffStats(ops);
    CHECK(stats.added == 2 && stats.deleted == 1 && stats.equal == 3);
    CHECK(near(stats.similarity, 6.0 / 9.0));
    CHECK(diffLines(a, a).size() == 4 && diffStats(diffLines(a, a)).similarity == 1.0);
    CHECK(diffLines({}, {}).empty());
    CHECK(applyDiff({}, diffLines({}, b)) == b);
    CHECK(applyDiff(a, diffLines(a, {})).empty());
    // Deletions precede insertions in a replaced block (deterministic).
    auto rep = diffLines({"x"}, {"y"});
    CHECK(rep.size() == 2 && rep[0].kind == DiffOpKind::Delete &&
          rep[1].kind == DiffOpKind::Insert);
    // Stale ops are refused, not half-applied.
    CHECK_THROWS(applyDiff({"other"}, ops));

    // Unified format: round-trip through parse+apply, exact header shape.
    std::string patch = formatUnified(a, b, "show.json", "show.json (AI)");
    CHECK(patch.rfind("--- show.json\n+++ show.json (AI)\n@@ -1,4 +1,5 @@\n", 0) == 0);
    CHECK(patch.find("-two\n+TWO\n") != std::string::npos);
    CHECK(applyUnified(a, patch) == b);
    CHECK(formatUnified(a, a).empty());
    CHECK(applyUnified(a, "").empty() == false); // empty patch = identity
    CHECK(applyUnified(a, "") == a);
    // Pure insertion at start / deletion to empty (zero-count ranges).
    CHECK(applyUnified({"b"}, formatUnified({"b"}, {"a", "b"})) == Lines({"a", "b"}));
    CHECK(applyUnified({"a", "b"}, formatUnified({"a", "b"}, {})) == Lines({}));
    CHECK(applyUnified({}, formatUnified({}, {"x"})) == Lines({"x"}));

    // Distant changes form separate hunks with limited context.
    Lines big, big2;
    for (int i = 0; i < 40; ++i) big.push_back("line" + std::to_string(i));
    big2 = big;
    big2[2] = "CHANGED-A";
    big2[35] = "CHANGED-B";
    auto hunks = makeHunks(diffLines(big, big2), 2);
    CHECK(hunks.size() == 2);
    CHECK(hunks[0].oldStart == 0 && hunks[1].oldStart == 33);
    CHECK(applyUnified(big, formatUnified(big, big2, "a", "b", 2)) == big2);
    CHECK(makeHunks(diffLines(big, big2), 100).size() == 1); // context merges

    // Malformed / stale patches throw by name.
    CHECK_THROWS(parseUnified("@@ nonsense @@\n"));
    CHECK_THROWS(parseUnified("@@ -1,1 +1,1 @@\n?bogus\n"));
    CHECK_THROWS(parseUnified("@@ -1,2 +1,1 @@\n only-one\n"));
    CHECK_THROWS(applyUnified({"zzz", "two", "three", "four"}, patch));
    CHECK_THROWS(applyUnified(a, "@@ -3,1 +3,1 @@\n-three\n+THREE\n@@ -2,1 +2,1 @@\n-two\n+TWO\n"));

    // Randomized round-trip: random edits, diff+unified must reconstruct.
    std::uint64_t seed = 999;
    auto rnd = [&](std::size_t n) {
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::size_t>((seed >> 33) % n);
    };
    for (int trial = 0; trial < 60; ++trial) {
        Lines oldL, newL;
        for (int i = 0; i < 30; ++i) oldL.push_back("v" + std::to_string(rnd(8)));
        newL = oldL;
        for (int e = 0; e < 12; ++e) {
            const std::size_t what = rnd(3);
            if (what == 0 && !newL.empty()) newL.erase(newL.begin() + static_cast<long>(rnd(newL.size())));
            else if (what == 1) newL.insert(newL.begin() + static_cast<long>(rnd(newL.size() + 1)),
                                            "ins" + std::to_string(rnd(5)));
            else if (!newL.empty()) newL[rnd(newL.size())] = "mod" + std::to_string(rnd(5));
        }
        CHECK(applyDiff(oldL, diffLines(oldL, newL)) == newL);
        CHECK(applyUnified(oldL, formatUnified(oldL, newL)) == newL);
    }

    // ---- merge3
    Lines base{"a", "b", "c", "d", "e"};
    auto clean = merge3(base, {"A", "b", "c", "d", "e"}, {"a", "b", "c", "d", "E"});
    CHECK(clean.clean() && clean.lines == Lines({"A", "b", "c", "d", "E"}));
    auto identical = merge3(base, {"a", "B", "c", "d", "e"}, {"a", "B", "c", "d", "e"});
    CHECK(identical.clean() && identical.lines == Lines({"a", "B", "c", "d", "e"}));
    auto oneSide = merge3(base, base, {"x", "a", "b", "c", "d", "e"});
    CHECK(oneSide.clean() && oneSide.lines.front() == "x");
    auto conflict = merge3(base, {"a", "ours", "c", "d", "e"}, {"a", "theirs", "c", "d", "e"});
    CHECK(!conflict.clean() && conflict.conflicts.size() == 1);
    CHECK(conflict.conflicts[0].base == Lines({"b"}) &&
          conflict.conflicts[0].ours == Lines({"ours"}) &&
          conflict.conflicts[0].theirs == Lines({"theirs"}));
    CHECK(conflict.lines[1] == "<<<<<<< ours" && conflict.lines[3] == "=======" &&
          conflict.lines[5] == ">>>>>>> theirs");
    // Edit vs delete of the same line conflicts; delete vs untouched wins.
    auto editDelete = merge3(base, {"a", "c", "d", "e"}, {"a", "B", "c", "d", "e"});
    CHECK(!editDelete.clean());
    auto delClean = merge3(base, {"a", "c", "d", "e"}, base);
    CHECK(delClean.clean() && delClean.lines == Lines({"a", "c", "d", "e"}));
    // Rival insertions at the same point conflict; same insertion merges.
    auto rivalIns = merge3(base, {"a", "x", "b", "c", "d", "e"}, {"a", "y", "b", "c", "d", "e"});
    CHECK(!rivalIns.clean());
    auto sameIns = merge3(base, {"a", "x", "b", "c", "d", "e"}, {"a", "x", "b", "c", "d", "e"});
    CHECK(sameIns.clean() && sameIns.lines.size() == 6);
    // Insertions at different points combine in order.
    auto bothIns = merge3(base, {"top", "a", "b", "c", "d", "e"},
                          {"a", "b", "c", "d", "e", "tail"});
    CHECK(bothIns.clean() && bothIns.lines.front() == "top" && bothIns.lines.back() == "tail");
    CHECK(merge3({}, {}, {}).clean());
    CHECK(merge3({}, {"x"}, {}).lines == Lines({"x"}));
}

// ------------------------------------------------------------- expression
static double eval(const std::string& text, std::map<std::string, double> env = {}) {
    return Expression::parse(text).evaluate(env);
}

static void testExpression() {
    CHECK(near(eval("1 + 2 * 3"), 7));
    CHECK(near(eval("(1 + 2) * 3"), 9));
    CHECK(near(eval("10 / 4"), 2.5));
    CHECK(near(eval("10 % 3"), 1));
    CHECK(near(eval("-2^2"), -4));       // power binds tighter than unary
    CHECK(near(eval("2^-2"), 0.25));
    CHECK(near(eval("2^3^2"), 512));     // right-associative
    CHECK(near(eval("0xFF"), 255));
    CHECK(near(eval("1.5e2 + .5"), 150.5));
    CHECK(near(eval("pi"), 3.141592653589793, 1e-15));
    CHECK(near(eval("true && !false"), 1));
    CHECK(near(eval("1 < 2 == true"), 1));
    CHECK(near(eval("3 >= 3 ? 10 : 20"), 10));
    CHECK(near(eval("clamp(audio.level * 1.2, 0, 1)", {{"audio.level", 0.5}}), 0.6));
    CHECK(near(eval("clamp(2, 0, 1)"), 1));
    CHECK(near(eval("min(3, 1, 2) + max(3, 1, 2)"), 4));
    CHECK(near(eval("lerp(0, 100, 0.25)"), 25));
    CHECK(near(eval("hypot(3, 4) + sqrt(16) + abs(-2)"), 11));
    CHECK(near(eval("floor(1.9) + ceil(1.1) + round(2.5) + sign(-7)"), 1 + 2 + 3 - 1));
    CHECK(near(eval("bpm / 60", {{"bpm", 120}}), 2));
    CHECK(near(eval("sin(deg2rad(90))"), 1, 1e-12));

    // Short-circuit really guards: the dead branch is never evaluated.
    CHECK(near(eval("x != 0 && 10 / x > 1", {{"x", 0}}), 0));
    CHECK(near(eval("x == 0 || 10 / x > 1", {{"x", 0}}), 1));
    CHECK(near(eval("x == 0 ? 0 : 10 / x", {{"x", 0}}), 0));
    CHECK(near(eval("x == 0 ? 0 : 10 / x", {{"x", 2}}), 5));

    // Errors name the cause; tryEvaluate reports instead of throwing.
    auto bad = Expression::parse("10 / x").tryEvaluate({{"x", 0}});
    CHECK(!bad.ok && bad.error.find("division by zero") != std::string::npos);
    CHECK_THROWS(eval("nope + 1"));
    CHECK_THROWS(eval("sqrt(-1)"));
    CHECK_THROWS(eval("log(0)"));
    CHECK_THROWS(eval("asin(2)"));
    CHECK_THROWS(eval("clamp(1, 2, 0)"));
    CHECK_THROWS(eval("1e308 * 10")); // non-finite result, not inf
    CHECK_THROWS(eval("x", {{"x", std::numeric_limits<double>::quiet_NaN()}}));
    CHECK_THROWS(Expression::parse(""));
    CHECK_THROWS(Expression::parse("1 +"));
    CHECK_THROWS(Expression::parse("1 2"));
    CHECK_THROWS(Expression::parse("foo(1)"));
    CHECK_THROWS(Expression::parse("clamp(1, 2)"));
    CHECK_THROWS(Expression::parse("min()"));
    CHECK_THROWS(Expression::parse("(1 + 2"));
    CHECK_THROWS(Expression::parse("1 = 1"));
    CHECK_THROWS(Expression::parse("a..b"));
    CHECK_THROWS(Expression::parse(std::string(300, '(') + "1" + std::string(300, ')')));

    // Introspection + canonical form round-trip.
    Expression e = Expression::parse("clamp(audio.level * gain + bpm / 60, 0, 1)");
    CHECK(e.variables() == std::vector<std::string>({"audio.level", "bpm", "gain"}));
    CHECK(!e.isConstant() && !e.constantValue());
    CHECK(e.nodeCount() > 5 && e.depth() >= 3);
    Expression reparsed = Expression::parse(e.toString());
    CHECK(reparsed == e);
    std::map<std::string, double> env{{"audio.level", 0.5}, {"gain", 2}, {"bpm", 120}};
    CHECK(near(reparsed.evaluate(env), e.evaluate(env)));
    CHECK(Expression::parse("2 * 3 + 1").isConstant());
    CHECK(near(*Expression::parse("2 * 3 + 1").constantValue(), 7));
    CHECK(!Expression::parse("1 / 0").constantValue());
    CHECK(Expression::parse("0.1 + 0.2").toString().find("0.10000000000000001") !=
          std::string::npos); // exact round-trip formatting

    // JSON AST round-trip + strict refusals.
    json::Value doc = e.toJson();
    Expression restored = Expression::fromJson(doc);
    CHECK(restored == e && near(restored.evaluate(env), e.evaluate(env)));
    json::Value tampered = json::parse(
        R"({"format":"lumen-core7-expression/1","root":{"kind":"call","name":"system","kids":[]}})").value;
    CHECK_THROWS(Expression::fromJson(tampered));
    json::Value badOp = json::parse(
        R"({"format":"lumen-core7-expression/1","root":{"kind":"binary","op":";","kids":[{"kind":"number","value":1},{"kind":"number","value":2}]}})").value;
    CHECK_THROWS(Expression::fromJson(badOp));
    json::Value badVar = json::parse(
        R"({"format":"lumen-core7-expression/1","root":{"kind":"variable","name":"a b"}})").value;
    CHECK_THROWS(Expression::fromJson(badVar));
    json::Value extra = e.toJson();
    extra.set("surprise", json::Value(1));
    CHECK_THROWS(Expression::fromJson(extra));
}

int main() {
    testSpatial();
    testDiff();
    testExpression();
    std::cout << "core7: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
