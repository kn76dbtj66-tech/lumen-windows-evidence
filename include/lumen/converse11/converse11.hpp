// LUMEN converse depth-11: conditionals/counterfactuals,
// quantification & scope, relative time, negation & polarity,
// comparison & degree, quotation / reported speech (converse11).
//
// Depth over converse..converse10 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/intervals/questions/evidentiality/
// politeness). Those layers decide what was meant and whether it
// may act; this layer covers the logical form an utterance
// commits to -- and the readings that must NOT be acted on:
//
//   * conditionals: open / counterfactual / habitual / causal /
//     concessive / simile ("come se"), antecedent & consequent
//     extraction in either order, clause negation, nesting. A
//     hypothetical antecedent is never an asserted fact and a
//     counterfactual consequent never an instruction;
//   * quantification: universal / existential / negative /
//     proportional / cardinal expressions (IT/EN) with coverage
//     estimates, at-least/at-most bounds, distributive vs
//     collective readings and quantifier-scope ambiguity
//     ("tutti non sono pronti", "ogni operatore ha un wash").
//     A universal at high stakes demands confirmation before it
//     widens an action to every fixture;
//   * relative time: points, durations, deadlines, recurrence
//     and sequence resolved against a caller-supplied anchor
//     epoch (UTC clock times, next occurrence), word numbers,
//     vague markers flagged instead of silently guessed;
//   * negation & polarity: Italian negative concord ("non ...
//     mai/niente/nessuno" stays negative, it does not cancel),
//     true double negation, litotes ("non male"), privative
//     "senza", "non solo ... ma anche" (not a negation), scope
//     extraction and scope ambiguity with quantifiers/modals;
//   * comparison & degree: comparative / superlative / equative
//     / excess / sufficiency with direction, attribute and
//     standard of comparison; an elliptical comparative ("piu'
//     luminoso" -- than what?) is flagged, never resolved by
//     inventing a reference;
//   * quotation & reported speech: direct quotes (all quote
//     styles, nesting, unbalanced detection), reported clauses,
//     mention vs use and scare quotes, speaker attribution. A
//     quoted imperative is data about someone else's words: it
//     is never executable by this layer.
//
// All local, deterministic, stdlib-only, no model, no network, no
// file I/O. Demo mode only: nothing here emits intents or
// physical-output vocabulary. This layer can only clarify, delay
// or withhold the validated-intent path, never widen it.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse11 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s);
std::string foldText(const std::string& s);  // lowercase + fold IT accents
std::string trim(const std::string& s);
std::vector<std::string> splitWords(const std::string& s);
std::string escapeField(const std::string& s);
std::optional<std::string> unescapeField(const std::string& s);
double clamp01(double v);
bool containsPhrase(const std::string& foldedHaystack,
                    const std::string& foldedNeedle);
std::string withChecksum(const std::string& body);
std::optional<std::string> stripChecksum(const std::string& data);
std::vector<std::string> splitTabs(const std::string& line);
// IT/EN word numbers 0..20 and tens (venti..novanta, twenty..ninety),
// digit strings; nullopt when not a number word.
std::optional<long long> parseWordNumber(const std::string& foldedToken);

// ---------------------------------------------------------- conditionals
enum class CondKind {
    None, Open, Counterfactual, Habitual, Causal, Concessive, Simile
};
struct ConditionalReport {
    CondKind kind = CondKind::None;
    std::string antecedent;   // condition / cause / conceded clause
    std::string consequent;   // main clause
    bool antecedentNegated = false;
    bool consequentNegated = false;
    bool hypotheticalOnly = false;  // antecedent not asserted as fact
    bool needsClarification = false;  // missing clause
    int nestingLevel = 0;  // number of conditional markers
    double confidence = 0.0;
};
ConditionalReport analyzeConditional(const std::string& text);

// ---------------------------------------------------------- quantifiers
enum class QuantKind {
    Universal, Existential, Negative, Proportional, Cardinal, FreeChoice
};
struct QuantExpr {
    QuantKind kind = QuantKind::Existential;
    std::string text;
    std::optional<double> coverage;      // 0..1 share of the domain
    std::optional<long long> lowerBound; // at-least / more-than
    std::optional<long long> upperBound; // at-most / less-than
    bool distributive = false;  // ciascuno / each
    bool collective = false;    // insieme / together
    bool vague = false;         // alcuni / some / molti ...
};
struct QuantReport {
    std::vector<QuantExpr> items;
    bool scopeAmbiguous = false;        // quantifier x negation/existential
    bool distributiveAmbiguous = false; // universal, neither distr. nor coll.
    bool requiresConfirmation = false;  // universal/negative at high stakes
    std::optional<double> widestCoverage;  // max coverage among items
};
QuantReport analyzeQuantifiers(const std::string& text, double stakes = 0.0);

// ---------------------------------------------------------- relative time
enum class TemporalKind { Point, Duration, Deadline, Recurring, Sequence };
struct TemporalExpr {
    TemporalKind kind = TemporalKind::Point;
    std::string text;
    std::optional<long long> offsetSeconds;    // from anchor (Point/Deadline)
    std::optional<long long> durationSeconds;  // Duration/Recurring period
    int direction = 0;  // -1 past, 0 now/unspecified, +1 future
    bool vague = false;
};
struct TemporalReport {
    std::vector<TemporalExpr> items;
    // Anchor + offset of the first resolvable Point/Deadline.
    std::optional<long long> resolvedEpoch;
    bool ambiguous = false;  // vague marker or conflicting points
    bool hasPast = false;
    bool hasFuture = false;
};
// anchorEpoch: seconds since epoch supplied by the caller (the
// "now" of the utterance). Clock times ("alle 21:30", "at 9pm")
// resolve in UTC to their next occurrence strictly after anchor.
TemporalReport analyzeTemporal(const std::string& text,
                               long long anchorEpoch);

// ---------------------------------------------------------- negation
enum class NegKind {
    None, Plain, NegativeConcord, DoubleNegation, Litotes, Privative,
    Exceptive  // "non solo ... ma anche": not a negation
};
struct NegationReport {
    NegKind kind = NegKind::None;
    bool negated = false;          // effective polarity is negative
    int markerCount = 0;
    std::vector<std::string> markers;
    std::string scopeText;         // text under the first negation
    bool scopeAmbiguous = false;   // negation x quantifier/modal/perche'
    double strength = 0.0;         // 0..1 (affatto strong, hardly weak)
};
NegationReport analyzeNegation(const std::string& text);

// ---------------------------------------------------------- comparison
enum class CompKind {
    Comparative, Superlative, Equative, Excess, Sufficiency
};
struct CompExpr {
    CompKind kind = CompKind::Comparative;
    int direction = 0;       // +1 more, -1 less, 0 equal/excess/sufficient
    std::string attribute;   // luminoso / bright (may be empty)
    std::string standard;    // clause after di/che/than (may be empty)
    double intensifier = 1.0;  // molto piu' 1.5, poco piu' 0.5
    bool progressive = false;  // sempre piu' / more and more
    bool malformed = false;    // piu' migliore, more brighter
};
struct ComparisonReport {
    std::vector<CompExpr> items;
    bool elliptical = false;  // comparative without a standard
    bool needsReference = false;
};
ComparisonReport analyzeComparisons(const std::string& text);

// ---------------------------------------------------------- quotation
enum class QuoteKind { DirectQuote, ReportedSpeech, Mention, ScareQuote };
struct QuoteSpan {
    QuoteKind kind = QuoteKind::DirectQuote;
    std::string text;        // inside the quotes / reported clause
    std::size_t start = 0;   // byte offset in the original text
    std::size_t end = 0;     // byte offset just past the span
    int depth = 1;           // quote nesting depth
};
struct QuotationReport {
    std::vector<QuoteSpan> spans;
    std::string unquotedText;  // original with quoted spans removed
    std::optional<std::string> speaker;
    bool containsQuotedCommand = false;  // imperative inside quotes
    bool executeQuoted = false;          // always false, by design
    bool unbalanced = false;             // unclosed quote
    bool ambiguousMention = false;       // single-word quote: use or mention?
};
QuotationReport analyzeQuotation(const std::string& text);

}  // namespace lumen::converse11
