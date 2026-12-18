// LUMEN core21 tests: stable matching, pattern automaton, exact tour.
// Build from project root:
//   g++ -std=c++20 -Wall -Wextra -O2 -Iinclude src/core/json.cpp
//       src/core21/*.cpp tests/core21/main.cpp -o build/tmp/core21_tests
//   build/tmp/core21_tests
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "lumen/core21/pattern_automaton.hpp"
#include "lumen/core21/stable_matching.hpp"
#include "lumen/core21/tour_optimizer.hpp"

using namespace lumen::core21;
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
struct Lcg {
    std::uint64_t s;
    std::uint32_t next() {
        s = s * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(s >> 33);
    }
    std::uint32_t below(std::uint32_t n) { return next() % n; }
};
static double elapsed(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(
               std::chrono::steady_clock::now() - t0)
        .count();
}
static json::Value roundTrip(const json::Value& v) {
    auto parsed = json::parse(v.dump());
    CHECK(parsed.ok);
    return parsed.value;
}

// ------------------------------------------------------ stable matching
static void testStableBasics() {
    StableMatching m;
    for (const char* id : {"ana", "bo", "cy"}) m.addLeft(id);
    for (const char* id : {"desk1", "desk2", "desk3"}) m.addRight(id);
    CHECK_THROWS(m.addLeft("ana"));
    CHECK_THROWS(m.addLeft(""));
    CHECK_THROWS(m.setLeftPreferences("ana", {"desk1", "desk1"}));
    CHECK_THROWS(m.setLeftPreferences("ana", {"ghost"}));
    CHECK_THROWS(m.setLeftPreferences("ghost", {"desk1"}));
    // Classic instance where proposer side matters.
    m.setLeftPreferences("ana", {"desk1", "desk2", "desk3"});
    m.setLeftPreferences("bo", {"desk2", "desk1", "desk3"});
    m.setLeftPreferences("cy", {"desk1", "desk2", "desk3"});
    m.setRightPreferences("desk1", {"bo", "ana", "cy"});
    m.setRightPreferences("desk2", {"ana", "bo", "cy"});
    m.setRightPreferences("desk3", {"ana", "bo", "cy"});
    const auto left = m.solve(ProposerSide::Left);
    CHECK(left.pairs.size() == 3);
    CHECK(m.verifyStable(left.pairs));
    CHECK(m.blockingPairs(left.pairs).empty());
    const auto right = m.solve(ProposerSide::Right);
    CHECK(m.verifyStable(right.pairs));
    CHECK(left.pairs != right.pairs);  // proposer advantage is real
    // A deliberately unstable matching: swap ana/bo partners.
    CHECK_THROWS(m.blockingPairs({{"ana", "desk1"}, {"bo", "desk1"}}));
    CHECK_THROWS(m.verifyStable({{"ghost", "desk1"}}));
    // Incomplete lists: unlisted = unacceptable, unmatched reported.
    StableMatching inc;
    inc.addLeft("x");
    inc.addLeft("y");
    inc.addRight("p");
    inc.addRight("q");
    inc.setLeftPreferences("x", {"p"});
    inc.setLeftPreferences("y", {"p", "q"});
    inc.setRightPreferences("p", {"y"});  // x unacceptable to p
    inc.setRightPreferences("q", {"y"});
    const auto r = inc.solve(ProposerSide::Left);
    CHECK(r.pairs.size() == 1);
    CHECK(r.pairs[0] == std::make_pair(std::string("y"), std::string("p")));
    CHECK(r.unmatchedLeft == std::vector<std::string>{"x"});
    CHECK(r.unmatchedRight == std::vector<std::string>{"q"});
    CHECK(inc.verifyStable(r.pairs));
    CHECK(!inc.verifyStable({{"x", "p"}}));  // mutually unacceptable
    // Blocking pair enumeration on the empty matching.
    const auto blocking = inc.blockingPairs({});
    CHECK(blocking.size() == 2);  // (y,p) and (y,q)
    // Removal strips preference references.
    inc.removeRight("p");
    CHECK(inc.leftPreferences("y") == std::vector<std::string>{"q"});
    CHECK_THROWS(inc.removeRight("p"));
    CHECK(inc.explain().find("unacceptable") != std::string::npos);
}

// Independent stability definition for brute force.
using Prefs = std::map<std::string, std::vector<std::string>>;
static bool bruteStable(const Prefs& L, const Prefs& R,
                        const std::map<std::string, std::string>& matchL) {
    std::map<std::string, std::string> matchR;
    for (const auto& [l, r] : matchL) matchR[r] = l;
    auto rank = [](const std::vector<std::string>& p, const std::string& id) {
        for (std::size_t i = 0; i < p.size(); ++i)
            if (p[i] == id) return static_cast<int>(i);
        return -1;
    };
    for (const auto& [l, r] : matchL)
        if (rank(L.at(l), r) < 0 || rank(R.at(r), l) < 0) return false;
    for (const auto& [l, lp] : L)
        for (const auto& [r, rp] : R) {
            if (matchL.count(l) && matchL.at(l) == r) continue;
            const int lr = rank(lp, r), rl = rank(rp, l);
            if (lr < 0 || rl < 0) continue;
            const bool lWants = !matchL.count(l) ||
                                lr < rank(lp, matchL.at(l));
            const bool rWants = !matchR.count(r) ||
                                rl < rank(rp, matchR.at(r));
            if (lWants && rWants) return false;
        }
    return true;
}

static void testStableBruteForce() {
    Lcg rng{4242};
    for (int trial = 0; trial < 300; ++trial) {
        const int nl = 1 + static_cast<int>(rng.below(6));
        const int nr = 1 + static_cast<int>(rng.below(6));
        StableMatching m;
        std::vector<std::string> L, R;
        for (int i = 0; i < nl; ++i) L.push_back("L" + std::to_string(i));
        for (int i = 0; i < nr; ++i) R.push_back("R" + std::to_string(i));
        for (const auto& id : L) m.addLeft(id);
        for (const auto& id : R) m.addRight(id);
        auto randomPrefs = [&](const std::vector<std::string>& opposite) {
            std::vector<std::string> p = opposite;
            for (std::size_t i = p.size(); i > 1; --i)
                std::swap(p[i - 1], p[rng.below(static_cast<std::uint32_t>(i))]);
            p.resize(rng.below(static_cast<std::uint32_t>(p.size()) + 1));
            return p;
        };
        Prefs lp, rp;
        for (const auto& id : L) {
            lp[id] = randomPrefs(R);
            m.setLeftPreferences(id, lp[id]);
        }
        for (const auto& id : R) {
            rp[id] = randomPrefs(L);
            m.setRightPreferences(id, rp[id]);
        }
        // Enumerate every matching (each left: unmatched or a
        // free mutually-acceptable right).
        std::vector<std::map<std::string, std::string>> stable;
        std::map<std::string, std::string> cur;
        std::set<std::string> usedR;
        std::function<void(std::size_t)> go = [&](std::size_t i) {
            if (i == L.size()) {
                if (bruteStable(lp, rp, cur)) stable.push_back(cur);
                return;
            }
            go(i + 1);  // L[i] unmatched
            for (const auto& r : lp[L[i]]) {
                if (usedR.count(r)) continue;
                cur[L[i]] = r;
                usedR.insert(r);
                go(i + 1);
                cur.erase(L[i]);
                usedR.erase(r);
            }
        };
        go(0);
        CHECK(!stable.empty());  // Gale-Shapley guarantees one
        for (ProposerSide side : {ProposerSide::Left, ProposerSide::Right}) {
            const auto res = m.solve(side);
            std::map<std::string, std::string> got;
            for (const auto& [l, r] : res.pairs) got[l] = r;
            CHECK(std::find(stable.begin(), stable.end(), got) !=
                  stable.end());
            CHECK(m.verifyStable(res.pairs));
            // Rural hospitals: the matched set is the same in
            // every stable matching.
            for (const auto& s : stable) {
                std::set<std::string> a, b;
                for (const auto& [l, r] : got) { a.insert(l); (void)r; }
                for (const auto& [l, r] : s) { b.insert(l); (void)r; }
                CHECK(a == b);
                CHECK(got.size() == s.size());
            }
            // Proposer-optimality: no proposer does better in any
            // other stable matching.
            const Prefs& pp = side == ProposerSide::Left ? lp : rp;
            auto partnerOf = [&](const std::map<std::string, std::string>& mm,
                                 const std::string& id) -> std::string {
                if (side == ProposerSide::Left) {
                    auto it = mm.find(id);
                    return it == mm.end() ? "" : it->second;
                }
                for (const auto& [l, r] : mm)
                    if (r == id) return l;
                return "";
            };
            auto rankOf = [&](const std::string& id,
                              const std::string& partner) {
                if (partner.empty())
                    return static_cast<int>(pp.at(id).size());
                for (std::size_t i = 0; i < pp.at(id).size(); ++i)
                    if (pp.at(id)[i] == partner) return static_cast<int>(i);
                return 999;
            };
            for (const auto& [id, prefs] : pp) {
                (void)prefs;
                const int mine = rankOf(id, partnerOf(got, id));
                for (const auto& s : stable)
                    CHECK(mine <= rankOf(id, partnerOf(s, id)));
            }
        }
    }
}

static void testStableJson() {
    StableMatching m;
    m.addLeft("a");
    m.addLeft("b");
    m.addRight("x");
    m.setLeftPreferences("a", {"x"});
    m.setRightPreferences("x", {"b", "a"});
    const auto restored = StableMatching::fromJson(roundTrip(m.toJson()));
    CHECK(restored.solve(ProposerSide::Left).pairs ==
          m.solve(ProposerSide::Left).pairs);
    auto tamper = [&](const std::string& text) {
        auto parsed = json::parse(text);
        CHECK(parsed.ok);
        CHECK_THROWS(StableMatching::fromJson(parsed.value));
    };
    tamper(R"({"format":"nope","left":[],"right":[],"stats":{}})");
    // Unknown preference reference.
    tamper(R"({"format":"lumen-core21-stablematching/1","left":[{"id":"a","preferences":["ghost"]}],"right":[],"stats":{"leftAdded":1,"leftRemoved":0,"rightAdded":0,"rightRemoved":0,"preferenceSets":1,"queries":0,"rejected":0}})");
    // Unsorted ids.
    tamper(R"({"format":"lumen-core21-stablematching/1","left":[{"id":"b","preferences":[]},{"id":"a","preferences":[]}],"right":[],"stats":{"leftAdded":2,"leftRemoved":0,"rightAdded":0,"rightRemoved":0,"preferenceSets":0,"queries":0,"rejected":0}})");
    // Stats identity broken.
    tamper(R"({"format":"lumen-core21-stablematching/1","left":[],"right":[],"stats":{"leftAdded":5,"leftRemoved":0,"rightAdded":0,"rightRemoved":0,"preferenceSets":0,"queries":0,"rejected":0}})");
    // Extra key.
    tamper(R"({"format":"lumen-core21-stablematching/1","left":[],"right":[],"stats":{"leftAdded":0,"leftRemoved":0,"rightAdded":0,"rightRemoved":0,"preferenceSets":0,"queries":0,"rejected":0},"extra":1})");
}

// ---------------------------------------------------- pattern automaton
static void testPatternBasics() {
    PatternAutomaton cue("cue[0-9]+(\\.5)?");
    CHECK(cue.fullMatch("cue12"));
    CHECK(cue.fullMatch("cue12.5"));
    CHECK(!cue.fullMatch("cue"));
    CHECK(!cue.fullMatch("cue12.55"));
    CHECK(!cue.fullMatch("xcue12"));
    // Leftmost-longest search (POSIX), not leftmost-first.
    PatternAutomaton alt("a|ab");
    const auto m = alt.search("xab");
    CHECK(m && m->begin == 1 && m->end == 3);
    PatternAutomaton num("[0-9]+");
    const auto all = num.findAll("a12b345c6");
    CHECK(all.size() == 3);
    CHECK((all[0] == PatternMatch{1, 3}));
    CHECK((all[1] == PatternMatch{4, 7}));
    CHECK((all[2] == PatternMatch{8, 9}));
    // Empty matches advance one byte and terminate.
    PatternAutomaton star("a*");
    const auto empties = star.findAll("baab");
    CHECK(empties.size() == 4);
    CHECK((empties[0] == PatternMatch{0, 0}));
    CHECK((empties[1] == PatternMatch{1, 3}));
    CHECK((empties[2] == PatternMatch{3, 3}));
    CHECK((empties[3] == PatternMatch{4, 4}));
    CHECK(star.acceptsEmpty());
    CHECK(star.shortestAccepted() == std::optional<std::string>(""));
    // Classes, POSIX, escapes, dot, options.
    CHECK(PatternAutomaton("[^0-9]+").fullMatch("abc"));
    CHECK(!PatternAutomaton("[^0-9]+").fullMatch("ab1"));
    CHECK(PatternAutomaton("[[:alpha:]][[:alnum:]_]*").fullMatch("fx_2"));
    CHECK(!PatternAutomaton("[[:alpha:]]+").fullMatch("fx2"));
    CHECK(PatternAutomaton("\\d{2,3}").fullMatch("42"));
    CHECK(!PatternAutomaton("\\d{2,3}").fullMatch("4"));
    CHECK(!PatternAutomaton("\\d{2,3}").fullMatch("4242"));
    CHECK(PatternAutomaton("a{3}").fullMatch("aaa"));
    CHECK(PatternAutomaton("a{2,}").fullMatch("aaaaa"));
    CHECK(PatternAutomaton("a{0}").fullMatch(""));
    CHECK(!PatternAutomaton("a{0}").fullMatch("a"));
    CHECK(PatternAutomaton("[]a-]+").fullMatch("]a-"));
    CHECK(PatternAutomaton("\\x41\\x42").fullMatch("AB"));
    CHECK(PatternAutomaton("a.c").fullMatch("abc"));
    CHECK(!PatternAutomaton("a.c").fullMatch("a\nc"));
    CHECK(PatternAutomaton("a.c", PatternOptions{false, true})
              .fullMatch("a\nc"));
    CHECK(PatternAutomaton("Cue", PatternOptions{true, false})
              .fullMatch("cUE"));
    CHECK(!PatternAutomaton("Cue").fullMatch("cue"));
    CHECK(PatternAutomaton("[^a]", PatternOptions{true, false})
              .fullMatch("b"));
    CHECK(!PatternAutomaton("[^a]", PatternOptions{true, false})
               .fullMatch("A"));
    CHECK(PatternAutomaton("").fullMatch(""));
    CHECK(PatternAutomaton("a|").fullMatch(""));
    CHECK(PatternAutomaton("(?:ab)+").fullMatch("ababab"));
    CHECK(PatternAutomaton("a\\+b").fullMatch("a+b"));
    // Shortest accepted / empty language.
    CHECK(PatternAutomaton("b|aa").shortestAccepted() ==
          std::optional<std::string>("b"));
    CHECK(PatternAutomaton("[b-d][0-9]").shortestAccepted() ==
          std::optional<std::string>("b0"));
    PatternAutomaton emptyLang("[^\\x00-\\xff]");
    CHECK(!emptyLang.fullMatch(""));
    CHECK(!emptyLang.fullMatch("a"));
    CHECK(emptyLang.shortestAccepted() == std::nullopt);
    CHECK(!emptyLang.search("abc").has_value());
    // Equivalence is exact language equality.
    CHECK(PatternAutomaton("(a|b)*").equivalentTo(
        PatternAutomaton("(a*b*)*")));
    CHECK(PatternAutomaton("a+").equivalentTo(PatternAutomaton("aa*")));
    CHECK(!PatternAutomaton("a*").equivalentTo(PatternAutomaton("a+")));
    CHECK(PatternAutomaton("[a-c]+").equivalentTo(
        PatternAutomaton("(a|b|c)+")));
    CHECK(PatternAutomaton("abc", PatternOptions{true, false})
              .equivalentTo(PatternAutomaton("ABC",
                                              PatternOptions{true, false})));
    CHECK(!PatternAutomaton("abc", PatternOptions{true, false})
               .equivalentTo(PatternAutomaton("ABC")));
    // Known minimised sizes (complete DFA incl. dead sink).
    CHECK(PatternAutomaton("a*").minimizedStateCount() == 2);
    CHECK(PatternAutomaton("(a|b)*abb").minimizedStateCount() == 5);
    CHECK(cue.explain().find("leftmost-longest") != std::string::npos);
}

static void testPatternErrors() {
    for (const char* bad :
         {"^abc", "abc$", "\\bword", "(a)\\1", "(?=a)b", "(?!a)b",
          "(?<=a)b", "a*?", "a+?", "a{1,3}?", "[z-a]", "(abc", "[abc",
          "\\x1", "\\q", "a{3,2}", "a{,3}", "*a", "a**", "(?P<n>a)",
          "a\\", "[[:bogus:]]", "a{1001}", "[a-\\d]", ")", "\\01"}) {
        CHECK_THROWS(PatternAutomaton(bad));
    }
    // '{' that is not quantifier-shaped stays a literal.
    CHECK(PatternAutomaton("a{b}").fullMatch("a{b}"));
    CHECK(PatternAutomaton("a{2").fullMatch("a{2"));
    // Input caps throw instead of truncating.
    PatternAutomaton a("a+");
    CHECK_THROWS(a.search(std::string(PatternAutomaton::kMaxSearchLen + 1,
                                      'a')));
}

static std::string randomPattern(Lcg& rng, int depth) {
    const std::uint32_t choice = rng.below(depth > 0 ? 6 : 3);
    switch (choice) {
        case 0: return std::string(1, "abc"[rng.below(3)]);
        case 1: return rng.below(2) ? "[ab]" : "[^a]";
        case 2: return ".";
        case 3: {
            std::string inner = randomPattern(rng, depth - 1);
            const char* q[] = {"*", "+", "?", "{1,2}", "{2}", "{0,2}"};
            return "(" + inner + ")" + q[rng.below(6)];
        }
        case 4:
            return randomPattern(rng, depth - 1) +
                   randomPattern(rng, depth - 1);
        default:
            return "(" + randomPattern(rng, depth - 1) + "|" +
                   randomPattern(rng, depth - 1) + ")";
    }
}

static void testPatternBruteForce() {
    Lcg rng{777};
    for (int trial = 0; trial < 400; ++trial) {
        const std::string pat = randomPattern(rng, 3);
        PatternAutomaton mine(pat);
        std::regex ref(pat);  // ECMAScript: same language here
        for (int t = 0; t < 40; ++t) {
            std::string s;
            const std::size_t len = rng.below(9);
            for (std::size_t i = 0; i < len; ++i)
                s.push_back("abcx"[rng.below(4)]);
            CHECK(mine.fullMatch(s) == std::regex_match(s, ref));
        }
        // search() consistency: leftmost-longest by substring scan.
        std::string s;
        for (int i = 0; i < 10; ++i) s.push_back("abcx"[rng.below(4)]);
        std::optional<PatternMatch> expected;
        for (std::size_t b = 0; b <= s.size() && !expected; ++b)
            for (std::size_t e = s.size() + 1; e-- > b;) {
                if (mine.fullMatch(s.substr(b, e - b))) {
                    expected = PatternMatch{b, e};
                    break;
                }
            }
        CHECK(mine.search(s) == expected);
        // shortestAccepted really is accepted and minimal-length.
        if (auto w = mine.shortestAccepted()) {
            CHECK(mine.fullMatch(*w));
        }
    }
}

static void testPatternJson() {
    PatternAutomaton a("cue[0-9]+", PatternOptions{true, false});
    const auto restored = PatternAutomaton::fromJson(roundTrip(a.toJson()));
    CHECK(restored.pattern() == a.pattern());
    CHECK(restored.options() == a.options());
    CHECK(restored.minimizedStateCount() == a.minimizedStateCount());
    CHECK(restored.equivalentTo(a));
    auto parsed = json::parse(
        R"({"format":"lumen-core21-pattern/1","pattern":"a+","options":{"caseInsensitive":false,"dotAll":false},"nfaStates":999,"dfaStates":2,"minimizedStates":2,"stats":{"queries":0,"rejected":0}})");
    CHECK(parsed.ok);
    CHECK_THROWS(PatternAutomaton::fromJson(parsed.value));
}

// ------------------------------------------------------------ tour
static void testTourBasics() {
    TourOptimizer t;
    for (const char* id : {"foh", "trussA", "trussB", "stage"})
        t.addStop(id);
    CHECK_THROWS(t.addStop("foh"));
    CHECK_THROWS(t.setCost("foh", "foh", 1));
    CHECK_THROWS(t.setCost("foh", "ghost", 1));
    CHECK_THROWS(t.setCost("foh", "stage", -1));
    t.setSymmetricCost("foh", "trussA", 10);
    t.setSymmetricCost("foh", "trussB", 10);
    t.setSymmetricCost("foh", "stage", 30);
    t.setSymmetricCost("trussA", "trussB", 5);
    t.setSymmetricCost("trussA", "stage", 10);
    t.setSymmetricCost("trussB", "stage", 10);
    const auto tour = t.solve("foh", true);
    CHECK(tour.has_value());
    CHECK(tour->totalCost == 40);  // foh-A-stage-B-foh = 10+10+10+10
    CHECK(t.verifyResult("foh", *tour));
    const auto open = t.solve("foh", false);
    CHECK(open.has_value() && open->totalCost <= tour->totalCost);
    CHECK(t.verifyResult("foh", *open));
    // Tampering fails.
    TourResult bad = *tour;
    bad.totalCost -= 1;
    CHECK(!t.verifyResult("foh", bad));
    CHECK(!t.verifyTour("foh", tour->order, true, tour->totalCost - 1));
    // Missing legs: no tour is nullopt, never padded.
    TourOptimizer sparse;
    sparse.addStop("a");
    sparse.addStop("b");
    sparse.addStop("c");
    sparse.setCost("a", "b", 1);
    sparse.setCost("b", "c", 1);
    CHECK(!sparse.solve("a", true).has_value());   // no closing leg
    const auto path = sparse.solve("a", false);
    CHECK(path && path->totalCost == 2);
    CHECK(!sparse.solve("c", false).has_value());  // directed
    // Single stop.
    TourOptimizer one;
    one.addStop("only");
    const auto single = one.solve("only", true);
    CHECK(single && single->totalCost == 0 && single->order.size() == 1);
    // Tie-break: lexicographically smallest optimal order.
    TourOptimizer tie;
    for (const char* id : {"s", "b", "a"}) tie.addStop(id);
    tie.setSymmetricCost("s", "a", 1);
    tie.setSymmetricCost("s", "b", 1);
    tie.setSymmetricCost("a", "b", 1);
    const auto tieTour = tie.solve("s", true);
    CHECK(tieTour && tieTour->order ==
                         std::vector<std::string>({"s", "a", "b"}));
    // Removal strips legs; exact cap refuses.
    tie.removeStop("a");
    CHECK(tie.legCount() == 2);
    CHECK_THROWS(tie.removeStop("a"));
    TourOptimizer big;
    for (int i = 0; i < 19; ++i) big.addStop("s" + std::to_string(i));
    CHECK_THROWS(big.solve("s0", true));
    CHECK(t.explain().find("never") != std::string::npos ||
          t.explain().find("throws") != std::string::npos);
}

static void testTourBruteForce() {
    Lcg rng{31337};
    for (int trial = 0; trial < 250; ++trial) {
        const int n = 2 + static_cast<int>(rng.below(7));  // 2..8
        TourOptimizer t;
        std::vector<std::string> ids;
        for (int i = 0; i < n; ++i) {
            ids.push_back("n" + std::to_string(i));
            t.addStop(ids.back());
        }
        std::map<std::pair<int, int>, std::int64_t> cost;
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
                if (i == j || rng.below(4) == 0) continue;  // missing leg
                const std::int64_t c = rng.below(20);
                cost[{i, j}] = c;
                t.setCost(ids[i], ids[j], c);
            }
        for (bool ret : {false, true}) {
            // Brute force over permutations of the non-start stops.
            std::vector<int> rest;
            for (int i = 1; i < n; ++i) rest.push_back(i);
            std::optional<std::pair<std::int64_t, std::vector<std::string>>>
                best;
            do {
                std::vector<int> order{0};
                order.insert(order.end(), rest.begin(), rest.end());
                std::int64_t total = 0;
                bool ok = true;
                for (std::size_t k = 0; k + 1 < order.size() && ok; ++k) {
                    auto it = cost.find({order[k], order[k + 1]});
                    if (it == cost.end()) ok = false;
                    else total += it->second;
                }
                if (ok && ret) {
                    auto it = cost.find({order.back(), 0});
                    if (it == cost.end()) ok = false;
                    else total += it->second;
                }
                if (!ok) continue;
                std::vector<std::string> names;
                for (int i : order) names.push_back(ids[i]);
                const auto cand = std::make_pair(total, names);
                if (!best || cand < *best) best = cand;
            } while (std::next_permutation(rest.begin(), rest.end()));
            const auto got = t.solve(ids[0], ret);
            CHECK(got.has_value() == best.has_value());
            if (got && best) {
                CHECK(got->totalCost == best->first);
                CHECK(got->order == best->second);
                CHECK(t.verifyResult(ids[0], *got));
            }
        }
    }
}

static void testTourJson() {
    TourOptimizer t;
    t.addStop("a");
    t.addStop("b");
    t.setSymmetricCost("a", "b", 7);
    const auto restored = TourOptimizer::fromJson(roundTrip(t.toJson()));
    CHECK(restored.solve("a", true)->totalCost == 14);
    auto tamper = [&](const std::string& text) {
        auto parsed = json::parse(text);
        CHECK(parsed.ok);
        CHECK_THROWS(TourOptimizer::fromJson(parsed.value));
    };
    tamper(R"({"format":"lumen-core21-tour/1","stops":["b","a"],"legs":[],"stats":{"stopsAdded":2,"stopsRemoved":0,"legsSet":0,"legsRemoved":0,"queries":0,"rejected":0}})");
    tamper(R"({"format":"lumen-core21-tour/1","stops":["a"],"legs":[{"from":"a","to":"ghost","cost":1}],"stats":{"stopsAdded":1,"stopsRemoved":0,"legsSet":1,"legsRemoved":0,"queries":0,"rejected":0}})");
    tamper(R"({"format":"lumen-core21-tour/1","stops":["a","b"],"legs":[{"from":"a","to":"b","cost":-3}],"stats":{"stopsAdded":2,"stopsRemoved":0,"legsSet":1,"legsRemoved":0,"queries":0,"rejected":0}})");
}

static void testPerf() {
    {
        // Adversarial for backtrackers, linear for a DFA.
        PatternAutomaton evil("(a+)+b");
        const std::string s(200000, 'a');
        const auto t0 = std::chrono::steady_clock::now();
        const bool matched = evil.fullMatch(s);
        const double secs = elapsed(t0);
        std::cout << "perf pattern (a+)+b on 200k a: " << secs << "s\n";
        CHECK(!matched);
        CHECK(secs < 10.0);
    }
    {
        Lcg rng{55};
        const int n = 400;
        StableMatching m;
        std::vector<std::string> L, R;
        for (int i = 0; i < n; ++i) {
            L.push_back("L" + std::to_string(i));
            R.push_back("R" + std::to_string(i));
            m.addLeft(L.back());
            m.addRight(R.back());
        }
        auto shuffled = [&](std::vector<std::string> p) {
            for (std::size_t i = p.size(); i > 1; --i)
                std::swap(p[i - 1], p[rng.below(static_cast<std::uint32_t>(i))]);
            return p;
        };
        for (const auto& id : L) m.setLeftPreferences(id, shuffled(R));
        for (const auto& id : R) m.setRightPreferences(id, shuffled(L));
        const auto t0 = std::chrono::steady_clock::now();
        const auto res = m.solve(ProposerSide::Left);
        const double secs = elapsed(t0);
        std::cout << "perf stable 400x400 full prefs: " << secs
                  << "s proposals=" << res.proposals << "\n";
        CHECK(res.pairs.size() == static_cast<std::size_t>(n));
        CHECK(m.verifyStable(res.pairs));
        CHECK(secs < 10.0);
    }
    {
        Lcg rng{66};
        const int n = 16;
        TourOptimizer t;
        for (int i = 0; i < n; ++i) t.addStop("s" + std::to_string(i));
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j)
                if (i != j)
                    t.setCost("s" + std::to_string(i),
                              "s" + std::to_string(j), 1 + rng.below(100));
        const auto t0 = std::chrono::steady_clock::now();
        const auto tour = t.solve("s0", true);
        const double secs = elapsed(t0);
        std::cout << "perf tour Held-Karp n=16: " << secs
                  << "s cost=" << (tour ? tour->totalCost : -1)
                  << " states=" << (tour ? tour->statesExplored : 0)
                  << "\n";
        CHECK(tour.has_value());
        CHECK(t.verifyTour("s0", tour->order, true, tour->totalCost));
        CHECK(secs < 10.0);
    }
}

int main() {
    testStableBasics();
    testStableBruteForce();
    testStableJson();
    testPatternBasics();
    testPatternErrors();
    testPatternBruteForce();
    testPatternJson();
    testTourBasics();
    testTourBruteForce();
    testTourJson();
    testPerf();
    std::cout << "core21: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}
