// LUMEN converse depth-22: conditional mood (polite request
// vs hypothetical vs desire vs ability), benefactive /
// ethical / adversative dative, exclamative utterances, and
// instrumental vs comitative "con / with" (converse22).
//
// Depth over converse..converse21 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/questions/evidentiality/politeness,
// conditionals/quantifiers/relative-time/negation/comparison/
// quotation, aspect/spatial/units/coordination/delta/modality,
// selection/sequence/approximation/focus/degree/timing,
// anaphora/ellipsis/colour/fractions/schedule/set-ops,
// pairing/scope/label/number-locale/answers/defaults,
// self-correction/addressee/open-lists/polysemy,
// idioms/homophones/false-friends/acronyms, evaluative
// morphology/annotations/interjections/repetition,
// agency/voice, attachment, expressive orthography,
// non-actual frames, possessive/figurative/nominal/chat,
// metonymy, mood, go-cues, participle fragments).
// Checked first: conditional *clauses* are converse11 and
// politeness/face converse10, but neither reads the
// conditional *mood* ("accenderesti?" polite request or
// hypothetical willingness?); enclitic lo/la/li/le/gli/ne
// anaphora is converse14, but the dative clitics mi/ti/ci/vi
// (beneficiary, possessor or mere emphasis?) are not claimed
// there; sole interjections are converse18 and jussive
// "che si accenda" converse21, but the exclamative proper
// ("che luce!", "what a wash!") is not claimed; a stated
// fixture after "con" settling a metonym is converse21, but
// "con" itself -- means, accompaniment or manner -- is not
// read by any earlier layer. None of those covers:
//
//   * conditional mood: "accenderesti il wash?" / "would you
//     turn on the wash?" is a polite request or a hypothetical
//     question about willingness, and gates unless "per
//     favore / please" settles it as a request. A stated
//     condition ("se potessi, accenderesti...") makes it
//     hypothetical and it is withheld, as are first/third-
//     person hypotheticals ("accenderei / I would turn it
//     on": no commitment, no deadline), the conditional
//     perfect ("avrei acceso / would have turned it on":
//     counterfactual past) and ability ("potrei accendere /
//     I could turn it on": a capability statement).
//     "Vorrei / I would like" is a desire: clear when fixture
//     and state/value (or infinitive + fixture) are stated,
//     gating when vague ("vorrei piu' luce"). Reported
//     conditionals ("ha detto che accenderebbe") belong to
//     quotation (converse11) and are not claimed; "would
//     that" optative is converse21 and not claimed;
//   * dative: "accendimi il wash" -- for me, my wash, or
//     just emphasis (ethical dative)? "Spegnimelo" stacks
//     both clitics and gates the same way, unless an explicit
//     "per me / for me" settles the beneficiary. Proclitic
//     "mi accendi il wash?" is a softened request or a real
//     beneficiary and gates unless "per favore" settles it.
//     The adversative dative ("mi si e' spento il wash",
//     "the wash died on me") is a mishap report and is
//     withheld. An explicit benefactive with no clitic
//     ("accendi il wash per Marco") is reported clear.
//     Recipient imperatives ("dammi luce") state their
//     recipient and are not claimed;
//   * exclamative: "che luce!", "che bel wash!", "quanto e'
//     luminoso!", "what a cue!", "how bright!" evaluate;
//     they instruct nobody and are withheld. The "!" is
//     required: without it the same words are a question or
//     statement for earlier layers. "Che accenda la luce!"
//     is jussive (converse21) and not claimed; a bare
//     interjection ("wow") is converse18 and not claimed.
//     An exclamation riding on a real imperative ("che luce,
//     accendi anche lo spot!") is reported clear and does
//     not withhold the instruction;
//   * con / with: "accendi il wash con Marco" -- Marco helps,
//     or Marco is who the wash should light? Postverbal
//     con + person gates; preverbal ("con Marco, accendi il
//     wash") is a comitative adjunct and clear. "Accendi il
//     wash con lo spot" is both-on or by-means-of and gates
//     unless "insieme / together" or "usando / using"
//     settles it; with no fixture object ("accendi il palco
//     con i wash", "accendi con il wash") the con-phrase
//     states the means and is clear. A control noun ("con il
//     master", "with the fader") is an instrument and clear;
//     manner ("con calma", "with care") is clear. A
//     con-absolute ("con il wash acceso") with no main clause
//     delays awaiting the instruction it frames; with one
//     ("con il wash acceso, spegni lo spot") it is clear.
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

namespace lumen::converse22 {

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
// Lexicon-bounded directive verb / fixture noun in folded text.
bool hasImperativeVerb(const std::string& foldedText);
bool hasFixtureWord(const std::string& foldedText);

// ---------------------------------------------------------- conditional mood
enum class CondKind {
    None,
    PoliteQuestion,      // "accenderesti il wash?": request or hypothetical?
    Hypothetical,        // "accenderei / se potessi...": withheld
    ConditionalPerfect,  // "avrei acceso": counterfactual past, withheld
    DesireConditional,   // "vorrei il wash acceso" / "vorrei piu' luce"
    AbilityConditional   // "potrei accendere": capability, withheld
};
struct CondFinding {
    std::string form;  // folded conditional form as stated
    CondKind kind = CondKind::None;
    bool resolved = false;  // "per favore" / stated fixture+state settles it
    bool ambiguous = false;
};
struct CondReport {
    CondKind kind = CondKind::None;  // most severe finding
    std::vector<CondFinding> findings;
    bool withhold = false;  // hypothetical / perfect / ability
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
CondReport analyzeConditional(const std::string& text);

// ------------------------------------------------------------------- dative
enum class DatKind {
    None,
    EncliticDative,       // "accendimi / spegnimelo": for whom, whose?
    EthicalDative,        // "mi accendi il wash?": softener or beneficiary?
    AdversativeReport,    // "mi si e' spento": mishap report, withheld
    ExplicitBenefactive   // "accendi il wash per Marco": clear
};
struct DatFinding {
    std::string form;  // folded dative form as stated
    DatKind kind = DatKind::None;
    std::vector<std::string> readings;  // beneficiary / possessor / emphasis
    bool resolved = false;  // explicit "per me / for me" settles it
    bool ambiguous = false;
};
struct DatReport {
    DatKind kind = DatKind::None;  // most severe finding
    std::vector<DatFinding> findings;
    bool withhold = false;  // adversative mishap report
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
DatReport analyzeDative(const std::string& text);

// -------------------------------------------------------------- exclamative
enum class ExclKind {
    None,
    NominalExclamative,  // "che luce! / che bel wash!"
    DegreeExclamative,   // "quanto e' luminoso! / che bello!"
    WhatExclamative,     // "what a cue!"
    HowExclamative       // "how bright!"
};
struct ExclFinding {
    std::string form;  // folded exclamative form as stated
    ExclKind kind = ExclKind::None;
    bool resolved = false;  // a real imperative rides along
    bool ambiguous = false;  // (exclamatives withhold, never gate)
};
struct ExclReport {
    ExclKind kind = ExclKind::None;  // most severe finding
    std::vector<ExclFinding> findings;
    bool withhold = false;  // pure evaluation, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
ExclReport analyzeExclamative(const std::string& text);

// ----------------------------------------------------- con / with phrases
enum class ComKind {
    None,
    ComitativePerson,   // "accendi il wash con Marco": helps, or lit?
    InstrumentFixture,  // "accendi il wash con lo spot": both, or means?
    InstrumentControl,  // "con il master": instrument, clear
    MannerCon,          // "con calma / with care": manner, clear
    ConAbsolute         // "con il wash acceso": frame, main clause?
};
struct ComFinding {
    std::string form;  // folded con-phrase as stated
    ComKind kind = ComKind::None;
    std::vector<std::string> readings;  // accompaniment / means / manner
    bool resolved = false;  // preverbal / insieme / usando / main clause
    bool ambiguous = false;
};
struct ComReport {
    ComKind kind = ComKind::None;  // most severe finding
    std::vector<ComFinding> findings;
    bool delay = false;     // con-absolute awaiting its main clause
    bool withhold = false;  // (reserved; con-phrases clarify or delay)
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
ComReport analyzeComitative(const std::string& text);

// -------------------------------------------------------------- aggregate
struct Converse22Report {
    CondReport conditional;
    DatReport dative;
    ExclReport exclamative;
    ComReport comitative;
    bool needsClarification = false;
    bool delay = false;     // con-absolute awaiting its main clause
    bool withhold = false;  // hypothetical, exclamation, mishap report, ...
    std::vector<std::string> reasons;
};
Converse22Report assessConverse22(const std::string& text);

}  // namespace lumen::converse22
