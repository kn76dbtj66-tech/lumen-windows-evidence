// LUMEN converse depth-17: idioms / fixed expressions,
// homophones & accent loss, IT/EN false friends, acronyms
// and abbreviations (converse17).
//
// Depth over converse..converse16 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/questions/evidentiality/politeness,
// conditionals/quantifiers/relative-time/negation/comparison/
// quotation, aspect/spatial/units/coordination/delta/modality,
// selection/sequence/approximation/focus/degree/timing,
// anaphora/ellipsis/colour/fractions/schedule/set-ops,
// pairing/scope/label/number-locale/answers/defaults,
// self-correction/addressee/open-lists/polysemy). Those layers
// decide what was meant; this layer covers the readings that
// take a figure of speech literally, trust a spelling the
// microphone never heard, import the English sense of an
// Italian lookalike (or the reverse), or invent an expansion
// for a string of capital letters:
//
//   * idioms: "a manetta / a palla / a tutto gas" states no
//     level, "a occhio" states no value -- both gate unless a
//     numeric anchor in the same utterance supplies one.
//     "in quattro e quattr'otto / al volo" implies urgency but
//     no deadline (reported, never converted to a time).
//     "in bocca al lupo / break a leg" is a ritual greeting,
//     not an instruction, and is withheld; "acqua in bocca"
//     is a secrecy instruction and is withheld from repetition.
//     "dietro le quinte / sotto i riflettori" are live both
//     literally (on a stage) and figuratively, so they gate
//     unless a stated cue picks a side. "dare una mano" is
//     help, never a hand;
//   * homophones & accent loss: Italian writers and ASR both
//     drop the accent that separates e/e', a/ha, o/ho, la/la',
//     si/si', da/da', ne/ne', se/se', li/li'. A stated syntactic
//     cue resolves the token ("wash e spot", "il wash e
//     acceso", "a 50", "Marco a detto"); without one it gates.
//     English spellings (cue/queue, scene/seen, bass/base,
//     four/for, to/two/too, chord/cord...) are evidence only
//     in writing: from speech they gate unless a cue resolves
//     them ("cue 12", "have seen", "for the wash");
//   * false friends: "camera" (room, not a camera), "estate"
//     (summer, not property), "eventualmente" (possibly, not
//     eventually), "attualmente" (currently, not actually),
//     "sensibile" (sensitive, not sensible), "pretendere"
//     (demand, not pretend), "libreria / parenti / argomento /
//     educato / morbido / fabbrica" and their English twins.
//     The sense follows the language of the utterance --
//     caller hint, else stopword evidence, else a stated cue;
//     a lookalike used against the utterance language, a mixed
//     utterance, or no evidence at all gates;
//   * acronyms & abbreviations: DMX/LED/FOH/MIDI expand
//     uniquely on a desk and are clear. PA, AC, RF, CH, sec.,
//     min., vol. each expand two live ways in a venue and gate
//     unless a stated cue picks one. An unknown all-caps token
//     is never given an invented expansion: it gates unless
//     the caller registry supplies one.
//
// All local, deterministic, stdlib-only, no model, no network,
// no file I/O. Demo mode only: nothing here emits intents or
// physical-output vocabulary. This layer can only clarify,
// delay or withhold the validated-intent path, never widen it.
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse17 {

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

// ---------------------------------------------------------------- idioms
enum class IdiomKind {
    None,
    Figurative,     // recognised figure, no value implied: clear
    Intensity,      // "a manetta": no level stated
    Approximation,  // "a occhio": no value stated
    Urgency,        // "al volo": urgency, but no deadline stated
    Ritual,         // "in bocca al lupo": greeting, not an order
    Secrecy,        // "acqua in bocca": do not repeat
    LiteralOrFigurative  // "dietro le quinte": both live on stage
};
struct IdiomFinding {
    std::string phrase;            // folded idiom as stated
    IdiomKind kind = IdiomKind::None;
    std::string meaning;           // figurative meaning
    std::optional<double> anchor;  // numeric anchor, when stated
    bool resolved = false;         // anchor or cue settled it
    bool ambiguous = false;
};
struct IdiomReport {
    IdiomKind kind = IdiomKind::None;  // most severe finding
    std::vector<IdiomFinding> findings;
    bool urgencyImplied = false;   // never convert to a deadline
    bool withhold = false;         // ritual greeting / secrecy
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
IdiomReport analyzeIdioms(const std::string& text);

// ------------------------------------------------------------ homophones
struct HomophoneFinding {
    std::string token;                    // folded token as stated
    std::vector<std::string> readings;    // every live reading
    std::optional<std::string> resolved;  // reading a cue selected
    std::string cue;                      // folded cue that resolved it
    bool accentLoss = false;              // IT pair split only by accent
    bool ambiguous = false;
};
enum class HomophoneKind { None, Resolved, Ambiguous };
struct HomophoneReport {
    HomophoneKind kind = HomophoneKind::None;
    std::vector<HomophoneFinding> findings;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
// fromSpeech: the text is an ASR transcript, so English spelling
// is the recogniser's guess, not the speaker's evidence.
HomophoneReport analyzeHomophones(const std::string& text,
                                  bool fromSpeech = false);

// ----------------------------------------------------------- false friends
enum class LanguageHint { Unknown, Italian, English };
struct FalseFriendFinding {
    std::string word;             // folded lookalike as stated
    std::string italianMeaning;   // sense of the Italian word
    std::string englishMeaning;   // sense of the English lookalike
    std::optional<std::string> resolved;  // "italian" / "english"
    std::string cue;              // hint, stopwords or stated cue
    bool ambiguous = false;
};
enum class FalseFriendKind { None, Resolved, Ambiguous };
struct FalseFriendReport {
    FalseFriendKind kind = FalseFriendKind::None;
    std::vector<FalseFriendFinding> findings;
    LanguageHint language = LanguageHint::Unknown;  // evidence found
    bool mixedLanguage = false;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
FalseFriendReport analyzeFalseFriends(
    const std::string& text,
    LanguageHint hint = LanguageHint::Unknown);

// --------------------------------------------------------------- acronyms
struct AcronymFinding {
    std::string token;                    // as stated, case preserved
    std::string normalized;               // folded, dots removed
    std::vector<std::string> expansions;  // every live expansion
    std::optional<std::string> resolved;  // expansion a cue selected
    std::string cue;                      // cue / "registry" / "unique"
    bool unknown = false;                 // no expansion known at all
    bool ambiguous = false;
};
enum class AcronymKind { None, Resolved, Ambiguous, Unknown };
struct AcronymReport {
    AcronymKind kind = AcronymKind::None;
    std::vector<AcronymFinding> findings;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
// extraRegistry: caller-supplied expansions (folded key -> text);
// the only way an unknown acronym becomes clear.
AcronymReport analyzeAcronyms(
    const std::string& text,
    const std::map<std::string, std::string>& extraRegistry = {});

// -------------------------------------------------------------- aggregate
struct Converse17Options {
    bool fromSpeech = false;
    LanguageHint language = LanguageHint::Unknown;
    std::map<std::string, std::string> extraAcronyms;
};
struct Converse17Report {
    IdiomReport idioms;
    HomophoneReport homophones;
    FalseFriendReport falseFriends;
    AcronymReport acronyms;
    bool needsClarification = false;
    bool withhold = false;  // ritual greeting / secrecy idiom
    std::vector<std::string> reasons;
};
Converse17Report assessConverse17(const std::string& text,
                                  const Converse17Options& options = {});

}  // namespace lumen::converse17
