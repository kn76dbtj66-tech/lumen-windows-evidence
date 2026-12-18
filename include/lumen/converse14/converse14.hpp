// LUMEN converse depth-14: anaphora, ellipsis, colour
// language, fractions/percent/ratios, calendar recurrence,
// set operations (converse14).
//
// Depth over converse..converse13 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/questions/evidentiality/politeness,
// conditionals/quantifiers/relative-time/negation/comparison/
// quotation, aspect/spatial/units/coordination/delta/modality,
// selection/sequence/approximation/focus/degree/timing).
// Those layers decide what was meant; this layer covers the
// readings that silently point at the wrong thing, recover
// the wrong missing words, or turn a relative number into an
// absolute one:
//
//   * anaphora: enclitic/standalone pronouns (accendilo,
//     spegnila, quello, lo stesso, un altro, it/them/that).
//     Resolved only against caller-supplied antecedents with
//     salience; a near-tie is ambiguous and no antecedent is
//     reported, never guessed. "Un altro" excludes the most
//     salient antecedent instead of resolving to it. Articles
//     ("il wash") and "lo spot" are not pronouns;
//   * ellipsis: fragments whose verb/object was dropped
//     ("e il blu?", "anche quello", gapping "il wash al 50,
//     lo spot al 80"). Recovery uses only caller-supplied
//     prior verb/object; without context it needsContext
//     instead of inventing a command. A full clause is not
//     ellipsis;
//   * colour language: IT/EN colour names to hue/saturation/
//     lightness, modifiers (pastello, neon, scuro, chiaro,
//     intenso), white temperature (bianco caldo 2700K vs
//     freddo 6500K; bare "bianco" is temperature-ambiguous),
//     hex/RGB literals, multi-colour mentions that need a
//     stated blend/gradient before they mean one colour;
//   * fractions/percent/ratios: meta', un terzo, due terzi,
//     50%, raddoppia/dimezza, 2:1, uno su tre. "Aumenta del
//     20%" is relative (needs a base), "porta al 20%" is
//     absolute, "20 punti percentuali" is neither; >100% and
//     a zero ratio denominator are flagged, never clamped;
//   * calendar/recurrence: ogni giorno/venerdi', giorni
//     feriali, fine settimana, ogni due settimane, il 15
//     marzo, alle 21:30, alle 9 di sera. Bare "alle 9" is
//     AM/PM-ambiguous; 25:00 and 31 febbraio are invalid,
//     not rolled over into a different schedule;
//   * set operations: tutti tranne X (complement), sia X
//     sia Y (intersection), X ma non Y (difference), ne' X
//     ne' Y, o X o Y (exclusive). Resolved against a caller-
//     supplied labelled universe; complement without a
//     universe and an empty result need clarification.
//
// All local, deterministic, stdlib-only, no model, no network,
// no file I/O. Demo mode only: nothing here emits intents or
// physical-output vocabulary. This layer can only clarify,
// delay or withhold the validated-intent path, never widen it.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse14 {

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
// IT/EN word numbers 0..20 and tens, digit strings; nullopt else.
std::optional<long long> parseWordNumber(const std::string& foldedToken);
// Decimal numbers with '.' or ',' separator ("2.5", "2,5", "-10").
std::optional<double> parseDecimal(const std::string& foldedToken);

// -------------------------------------------------------------- anaphora
enum class AnaKind { None, Pronoun, Demonstrative, Same, Other };
struct Antecedent {
    std::string label;
    double salience = 0.5;  // 0..1, caller-ranked recency/focus
};
struct AnaphoraReport {
    AnaKind kind = AnaKind::None;
    std::string expression;               // folded matched form
    std::vector<std::string> candidates;  // plausible antecedent labels
    std::string resolved;                 // empty when not safely resolved
    std::string excluded;                 // for Other: what it is NOT
    bool ambiguous = false;               // near-tie between antecedents
    bool noAntecedent = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
AnaphoraReport analyzeAnaphora(
    const std::string& text,
    const std::vector<Antecedent>& antecedents = {});

// -------------------------------------------------------------- ellipsis
enum class EllKind { None, Fragment, Gapping, AnswerFragment };
struct EllipsisReport {
    EllKind kind = EllKind::None;
    std::string fragment;         // folded dropped-verb remainder
    std::string recoveredVerb;    // from caller context only
    std::string recoveredObject;  // from caller context only
    std::string recovered;        // verb + fragment, when recoverable
    bool needsContext = false;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
EllipsisReport analyzeEllipsis(const std::string& text,
                               const std::string& priorVerb = "",
                               const std::string& priorObject = "");

// ---------------------------------------------------------------- colour
enum class ColorKind { None, Named, White, Literal, GenericWarmCool };
struct ColorReport {
    ColorKind kind = ColorKind::None;
    std::vector<std::string> names;  // canonical EN colour names found
    std::optional<double> hueDeg;    // 0..360, absent for achromatic
    double saturation = 0.0;         // 0..1
    double lightness = 0.5;          // 0..1
    std::optional<int> kelvin;       // white temperature, when stated
    bool pastel = false, neon = false, dark = false, light = false;
    bool warm = false, cool = false;
    bool multiple = false;           // >1 colour named
    bool blendStated = false;        // sfumatura/gradiente/mix/...
    bool conflict = false;           // e.g. scuro + chiaro, caldo+freddo
    bool ambiguous = false;          // bare bianco, generic "colore caldo"
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
ColorReport analyzeColor(const std::string& text);

// ------------------------------------------------- fractions/percent/ratio
enum class FracKind {
    None, Fraction, PercentAbsolute, PercentRelative,
    PercentagePoints, Multiplier, Ratio
};
struct FractionReport {
    FracKind kind = FracKind::None;
    double factor = 1.0;        // multiplier on a base, when relative
    std::optional<double> percent;   // stated %, when percent-like
    std::optional<double> computed;  // base*factor or absolute value
    bool isRelative = false;
    bool needsBase = false;     // relative claim, no base supplied
    bool exceedsFull = false;   // >100% absolute / factor beyond full
    bool invalid = false;       // e.g. ratio 2:0, fraction x/0
    bool ambiguous = false;     // bare "del 20%" with no verb cue
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
FractionReport analyzeFraction(const std::string& text,
                               std::optional<double> base = std::nullopt);

// ----------------------------------------------------- calendar/recurrence
enum class RecKind {
    None, Daily, Weekly, Weekdays, Weekend, Monthly, OneOff, ClockOnly
};
struct ScheduleReport {
    RecKind kind = RecKind::None;
    std::vector<int> weekdays;  // 1=Mon .. 7=Sun
    int intervalWeeks = 1;
    std::optional<int> hour, minute;
    std::optional<int> dayOfMonth, month;  // 1..31, 1..12
    bool ambiguous = false;     // bare "alle 9": AM or PM?
    bool invalid = false;       // 25:00, 31 febbraio, ...
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
ScheduleReport analyzeSchedule(const std::string& text);

// ---------------------------------------------------------- set operations
enum class SetOpKind {
    None, Union, Intersection, Difference, Complement, ExclusiveOr
};
struct SetReport {
    SetOpKind kind = SetOpKind::None;
    std::vector<std::string> includedTerms;
    std::vector<std::string> excludedTerms;
    std::vector<int> resultIndices;  // 1-based into the universe
    bool needsUniverse = false;
    bool emptyResult = false;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
// Universe labels are caller-supplied, e.g. {"wash blu","spot","beam"}.
// A term matches a label when every term word appears in the label.
SetReport analyzeSetOp(const std::string& text,
                       const std::vector<std::string>& universe = {});

// -------------------------------------------------------------- aggregate
struct Converse14Report {
    AnaphoraReport anaphora;
    EllipsisReport ellipsis;
    ColorReport color;
    FractionReport fraction;
    ScheduleReport schedule;
    SetReport setOp;
    bool needsClarification = false;
    std::vector<std::string> reasons;
};
Converse14Report assessConverse14(
    const std::string& text,
    const std::vector<Antecedent>& antecedents = {},
    const std::vector<std::string>& universe = {},
    std::optional<double> base = std::nullopt);

}  // namespace lumen::converse14
