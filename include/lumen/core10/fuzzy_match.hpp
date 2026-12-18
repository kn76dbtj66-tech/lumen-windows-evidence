#pragma once
// LUMEN core10 — fuzzy matching, edit distance, glob patterns.
// The substrates under the command palette, fixture/cue/preset search
// ("did you mean…?") and name-pattern selection ("wash*", "beam-[1-4]").
// Stateless pure string logic, byte-oriented (ASCII case rules; non-ASCII
// bytes match only exactly), no I/O, no physical output (demo mode).
//
// fuzzyMatch finds the OPTIMAL subsequence alignment (dynamic programming,
// not greedy) under this exact, documented scoring — the same numbers the
// tests assert and explain() reports:
//   +10 per matched char, +15 if consecutive with the previous match,
//   +20 at a word boundary (start, after a non-alphanumeric, or a
//   lower->Upper camel transition), +1 when the case matches exactly,
//   -1 per skipped char before/between matches (trailing skips are free),
//   +100 for an exact full-string match, +80 if equal ignoring case.
// Smart case: an all-lowercase query matches case-insensitively; any
// uppercase letter in the query makes matching case-sensitive.
// Ranking is a total order: score desc, shorter text, lexicographic,
// original index — identical results on every platform. An empty query
// matches everything with score 0 and rankMatches keeps input order
// (palette default view). Oversize inputs throw instead of truncating.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::core10 {

inline constexpr std::size_t kFuzzyMaxQuery = 256;
inline constexpr std::size_t kFuzzyMaxText = 8192;

struct FuzzyMatch {
    std::string text;
    int score = 0;
    std::vector<std::size_t> positions;  // byte offsets of matched chars
    std::size_t index = 0;               // position in the input list
};

// nullopt when query is not a subsequence of text. Empty query matches
// any text (score 0, no positions). Throws on oversize inputs.
[[nodiscard]] std::optional<FuzzyMatch> fuzzyMatch(const std::string& query,
                                                   const std::string& text);

// All matches in rank order; limit 0 = all. Empty query: every text,
// input order, score 0.
[[nodiscard]] std::vector<FuzzyMatch> rankMatches(
    const std::string& query, const std::vector<std::string>& texts,
    std::size_t limit = 0);

// One-line AI/explain hook, e.g. "'wsh' in 'Front Wash': score 61 at 6,8,9".
// nullopt when there is no match.
[[nodiscard]] std::optional<std::string> fuzzyExplain(const std::string& query,
                                                      const std::string& text);

// Levenshtein distance (insert/delete/substitute, cost 1). With
// maxDistance set, returns nullopt when the true distance exceeds it —
// "too far" is said out loud, never reported as the cap.
[[nodiscard]] std::optional<std::size_t> editDistance(
    const std::string& a, const std::string& b,
    std::optional<std::size_t> maxDistance = std::nullopt);

struct Suggestion {
    std::string text;
    std::size_t index = 0;
    std::size_t distance = 0;
};

// Best "did you mean" candidate within maxDistance (default: max(1,
// query length / 3)); ties break lexicographic, then original index.
// An exact candidate is returned with distance 0. Empty query: nullopt.
[[nodiscard]] std::optional<Suggestion> didYouMean(
    const std::string& query, const std::vector<std::string>& candidates,
    std::optional<std::size_t> maxDistance = std::nullopt);

// Glob match: '*' any run (including empty), '?' any single byte,
// '[abc]' / '[a-z]' / '[!a-z]' character class, '\' escapes the next
// byte literally (also inside classes). No path semantics: '**' == '*'.
// Malformed patterns (unterminated/empty class, reversed range, trailing
// backslash) throw std::invalid_argument naming the offset — a bad
// pattern never silently matches nothing.
[[nodiscard]] bool globMatch(const std::string& pattern, const std::string& text,
                             bool caseSensitive = true);
// All texts matching the pattern, input order preserved.
[[nodiscard]] std::vector<std::string> globFilter(
    const std::string& pattern, const std::vector<std::string>& texts,
    bool caseSensitive = true);

}  // namespace lumen::core10
