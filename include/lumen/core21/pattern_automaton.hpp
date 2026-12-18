#pragma once
// LUMEN core21 — regular-expression pattern automaton: Thompson
// NFA -> subset-construction DFA -> minimised DFA. The substrate
// under cue-name / command-sequence pattern questions where the
// answer must be exact and the running time must not depend on
// how adversarial the pattern is: matching is O(input) on the
// minimised DFA, there is no backtracking, so there is no
// catastrophic-backtracking case to warn about. Pure logic, no
// Qt, no I/O, **no physical output** (demo mode only).
//
// Syntax (bytes, not Unicode scalar values — UTF-8 is matched
// bytewise, no case/accent normalisation beyond the ASCII option):
//   literals, '.' (any byte except '\n', or any byte with dotAll),
//   classes [abc] [a-z] [^...] with POSIX [:alpha:] etc. inside,
//   escapes \d \D \w \W \s \S \n \r \t \f \v \0 \xHH and escaped
//   punctuation, groups (...) and (?:...), alternation '|',
//   quantifiers * + ? {m} {m,} {m,n}.
// Honesty rules:
//  * Unsupported constructs are refused BY NAME with the byte
//    offset, never silently reinterpreted: anchors ^ $ \b,
//    backreferences \1..\9, lookaround (?= (?! (?<= (?<!, lazy
//    quantifiers *? +? ?? {m,n}?, unknown letter escapes.
//    Groups do not capture (language membership only); explain()
//    states that instead of implying capture semantics.
//  * search() is leftmost-longest (POSIX-style), stated openly —
//    not Perl leftmost-first. findAll() is non-overlapping; an
//    empty match advances one byte so it always terminates.
//  * Caps (pattern length, nesting, repeat bound, NFA/DFA states,
//    input length) throw rather than truncating the pattern or
//    the input. equivalentTo() decides language equality exactly
//    by DFA product; shortestAccepted() returns the bytewise-
//    lexicographically smallest accepted string, or nullopt when
//    the language is empty — never a fabricated witness.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core21 {

struct PatternOptions {
    bool caseInsensitive = false;  // ASCII letters only
    bool dotAll = false;           // '.' also matches '\n'
    bool operator==(const PatternOptions&) const = default;
};

struct PatternStats {
    std::uint64_t queries = 0, rejected = 0;
};

struct PatternMatch {
    std::size_t begin = 0;  // byte offset, inclusive
    std::size_t end = 0;    // byte offset, exclusive
    bool operator==(const PatternMatch&) const = default;
};

class PatternAutomaton {
public:
    static constexpr std::size_t kMaxPatternLen = 8192;
    static constexpr std::size_t kMaxNesting = 200;
    static constexpr std::size_t kMaxRepeat = 1000;
    static constexpr std::size_t kMaxNfaStates = 20000;
    static constexpr std::size_t kMaxDfaStates = 20000;
    static constexpr std::size_t kMaxInputLen = 10000000;
    // search()/findAll() rescan per start offset (leftmost-
    // longest), so their input cap is lower and stated.
    static constexpr std::size_t kMaxSearchLen = 200000;

    // Throws std::invalid_argument naming the construct and its
    // byte offset on any syntax error or unsupported construct.
    explicit PatternAutomaton(std::string pattern,
                              PatternOptions options = {});

    [[nodiscard]] const std::string& pattern() const { return pattern_; }
    [[nodiscard]] PatternOptions options() const { return options_; }
    [[nodiscard]] std::size_t nfaStateCount() const { return nfaStates_; }
    [[nodiscard]] std::size_t dfaStateCount() const { return dfaStates_; }
    // Minimised complete DFA (includes the dead sink when one is
    // reachable); matching runs on this machine.
    [[nodiscard]] std::size_t minimizedStateCount() const {
        return trans_.size();
    }
    [[nodiscard]] bool acceptsEmpty() const { return accept_[0]; }

    [[nodiscard]] bool fullMatch(const std::string& input) const;
    // Leftmost-longest match anywhere in input, if any.
    [[nodiscard]] std::optional<PatternMatch> search(
        const std::string& input) const;
    // Non-overlapping leftmost-longest matches, in order.
    [[nodiscard]] std::vector<PatternMatch> findAll(
        const std::string& input) const;
    // Exact language equality (options are baked into each DFA).
    [[nodiscard]] bool equivalentTo(const PatternAutomaton& other) const;
    // Bytewise-lexicographically smallest accepted string.
    [[nodiscard]] std::optional<std::string> shortestAccepted() const;

    [[nodiscard]] PatternStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    // Stores pattern + options + state counts + stats; fromJson
    // recompiles and refuses if the counts do not reproduce.
    [[nodiscard]] core::json::Value toJson() const;
    static PatternAutomaton fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    std::string pattern_;
    PatternOptions options_;
    std::size_t nfaStates_ = 0, dfaStates_ = 0;
    // Minimised complete DFA: start state 0; trans_[s][byteClass].
    std::vector<std::vector<std::uint32_t>> trans_;
    std::vector<bool> accept_;
    std::uint8_t byteClass_[256] = {};
    std::size_t classCount_ = 0;
    mutable PatternStats stats_;
};

}  // namespace lumen::core21
