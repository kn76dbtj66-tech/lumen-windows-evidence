// LUMEN converse depth-18: evaluative morphology
// (diminutive/augmentative/pejorative), non-speech annotations
// & placeholders & locator tokens, interjections / hesitation /
// fillers, intra-utterance repetition (converse18).
//
// Depth over converse..converse17 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/questions/evidentiality/politeness,
// conditionals/quantifiers/relative-time/negation/comparison/
// quotation, aspect/spatial/units/coordination/delta/modality,
// selection/sequence/approximation/focus/degree/timing,
// anaphora/ellipsis/colour/fractions/schedule/set-ops,
// pairing/scope/label/number-locale/answers/defaults,
// self-correction/addressee/open-lists/polysemy,
// idioms/homophones/false-friends/acronyms). Checked first:
// truncated utterances are converse16, emoji/persona counts
// converse9, comparative/superlative degree converse11,
// greeting/thanks speech acts converse7/9, cross-turn
// repetition loops converse4, parenthetical dropping in
// normalisation converse6. None of those covers:
//
//   * evaluative morphology: "un pochino / un tantino / un
//     attimino / a tad / a smidge" states a small amount but
//     no value, "fortissimo / velocissimo" an intensified
//     scalar but no level -- both gate unless a numeric anchor
//     in the same utterance supplies one. A pejorative
//     ("quella luciaccia") evaluates without identifying, so
//     it gates unless a numeric id does. Affectionate
//     diminutives ("tesorino") and lexicalised forms
//     ("faretto" is a fixture, not a small light) are clear.
//     Suffixes are only read on known stems: "macchina" and
//     "mattina" end in -ina and mean nothing of the sort;
//   * annotations & placeholders & locators: "[ride]",
//     "(a parte: ...)", "*applausi*" are not speech and are
//     withheld when they are the whole utterance, reported
//     when mixed with one. An unfilled placeholder
//     ("{{nome}}", "<valore>", "XXX", "TBD", "[inserire ...]")
//     is never given an invented value: it gates. A URL,
//     e-mail, phone number or file path is withheld and
//     never echoed back -- findings store only a redaction.
//     An unclosed bracket gates as malformed;
//   * interjections & hesitation: a trailing or sole filled
//     pause ("ehm", "uh") means the speaker is still
//     thinking, so the path delays instead of acting on a
//     half-formed instruction. "boh / mah" states the speaker
//     does not know and gates; "eh?" asks for a repeat and
//     gates; sole "dai / forza / come on" is encouragement
//     or a go-command and gates. Sole affect ("uffa", "wow")
//     and sole agreement ("appunto") carry no instruction
//     and are withheld; sole "ops" reports an unspecified
//     mistake and gates. Fillers ("cioe", "insomma", "well")
//     are reported mixed, and delay when they are all there
//     is;
//   * repetition: "vai vai" is emphasis or a count of two
//     and gates unless a stated count ("due volte", "twice",
//     "una volta sola") settles it; "wash wash" is one item
//     stressed or two items and gates likewise. "molto molto"
//     intensifies without a value and gates without an
//     anchor. Lexicalised reduplication ("piano piano",
//     "poco poco", "step by step"), function-word disfluency
//     ("il il wash") and stutter fragments ("ac- accendi")
//     are clear and never read as counts. "no no" alone is a
//     refusal and is withheld; "stop stop" is emphasis on a
//     stop, reported urgent, never a count of stops.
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

namespace lumen::converse18 {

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
// IT/EN word numbers 0..100 and digit strings; nullopt else.
std::optional<long long> parseWordNumber(const std::string& foldedToken);
// Numeric anchor in folded text: digit/% token or word number
// other than the articles un/una/uno/one (which state no value).
std::optional<double> numericAnchor(const std::string& foldedText);

// ------------------------------------------------- evaluative morphology
enum class MorphKind {
    None,
    SmallAmount,   // "un pochino": small, but no value stated
    Intensified,   // "fortissimo": scalar raised, no level stated
    Pejorative,    // "luciaccia": evaluates, does not identify
    Affectionate,  // "tesorino": clear, no value implied
    Lexicalised    // "faretto": a fixture name, not a small light
};
struct MorphFinding {
    std::string form;              // folded form as stated
    MorphKind kind = MorphKind::None;
    std::string base;              // base word / meaning
    std::optional<double> anchor;  // numeric anchor, when stated
    bool resolved = false;         // anchor settled it
    bool ambiguous = false;
};
struct MorphReport {
    MorphKind kind = MorphKind::None;  // most severe finding
    std::vector<MorphFinding> findings;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
MorphReport analyzeMorphology(const std::string& text);

// --------------------------------------- annotations/placeholders/locators
enum class AnnotationKind {
    None,
    NonSpeech,    // "[ride]", "*applausi*": not spoken instruction
    Aside,        // "(a parte: ...)": spoken aside, not addressed here
    Placeholder,  // "{{nome}}", "XXX", "TBD": unfilled, never invent
    Locator,      // URL / e-mail / phone / path: withheld, redacted
    Tag,          // lone "@name" / "#tag": no instruction stated
    Malformed     // unclosed bracket/brace: cannot tell what it held
};
struct AnnotationFinding {
    AnnotationKind kind = AnnotationKind::None;
    // Folded annotation text; for Locator always a redaction
    // ("[redacted-url]" etc.), never the token itself.
    std::string text;
    bool soleContent = false;  // nothing outside the annotation
    bool ambiguous = false;
};
struct AnnotationReport {
    AnnotationKind kind = AnnotationKind::None;  // most severe finding
    std::vector<AnnotationFinding> findings;
    bool withhold = false;  // annotation-only, aside, or locator
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
AnnotationReport analyzeAnnotations(const std::string& text);

// ------------------------------------------------ interjections/hesitation
enum class InterjectionKind {
    None,
    Hesitation,     // "ehm": speaker still thinking -> delay
    Uncertainty,    // "boh / mah": speaker does not know -> clarify
    RepeatRequest,  // "eh?": ask again -> clarify
    Encouragement,  // sole "dai": encouragement or go? -> clarify
    Mistake,        // sole "ops": unspecified mistake -> clarify
    Affect,         // sole "uffa / wow": no instruction -> withhold
    Agreement,      // sole "appunto": no new instruction -> withhold
    Filler          // "cioe / insomma / well": reported; sole -> delay
};
struct InterjectionFinding {
    std::string form;  // folded form as stated
    InterjectionKind kind = InterjectionKind::None;
    bool soleContent = false;
    bool trailing = false;  // last content token of the utterance
    bool ambiguous = false;
};
struct InterjectionReport {
    InterjectionKind kind = InterjectionKind::None;  // most severe
    std::vector<InterjectionFinding> findings;
    bool delay = false;     // hesitation / sole filler: wait
    bool withhold = false;  // sole affect / agreement
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
InterjectionReport analyzeInterjections(const std::string& text);

// -------------------------------------------------------------- repetition
enum class RepetitionKind {
    None,
    Command,       // "vai vai": emphasis or count of two?
    Item,          // "wash wash": one stressed or two items?
    Phrase,        // "a 50 a 50": restated or repeated?
    Intensifier,   // "molto molto": raised, no value stated
    Lexicalised,   // "piano piano": fixed reduplication, clear
    Disfluency,    // "il il wash": function-word repeat, clear
    Stutter,       // "ac- accendi": fragment, never a count
    Refusal,       // sole "no no": refusal, withheld
    UrgentStop     // "stop stop": emphasis, reported urgent
};
struct RepetitionFinding {
    std::string form;  // folded repeated token/phrase
    RepetitionKind kind = RepetitionKind::None;
    int count = 0;     // run length as stated
    std::string meaning;
    bool resolved = false;  // stated count / anchor settled it
    bool ambiguous = false;
};
struct RepetitionReport {
    RepetitionKind kind = RepetitionKind::None;  // most severe
    std::vector<RepetitionFinding> findings;
    bool urgent = false;    // repeated stop: emphasis, not a count
    bool withhold = false;  // sole refusal
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
RepetitionReport analyzeRepetition(const std::string& text);

// -------------------------------------------------------------- aggregate
struct Converse18Report {
    MorphReport morphology;
    AnnotationReport annotations;
    InterjectionReport interjections;
    RepetitionReport repetition;
    bool needsClarification = false;
    bool delay = false;     // hesitation / sole filler
    bool withhold = false;  // annotation-only, locator, refusal, ...
    std::vector<std::string> reasons;
};
Converse18Report assessConverse18(const std::string& text);

}  // namespace lumen::converse18
