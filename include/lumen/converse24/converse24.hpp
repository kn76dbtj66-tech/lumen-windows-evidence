// LUMEN converse depth-24: event-triggered temporal clauses
// ("quando inizia il brano, accendi...", "mentre / finche'"),
// resultative clauses ("cosi' luminoso che...", "tanto da...",
// "so bright that..."), correlative comparatives ("piu' alzi,
// piu' illumina", "the more..., the brighter...") and free /
// headless relatives with universal concessives ("quello che
// lampeggia", "qualunque cosa succeda", "chiunque lo chieda")
// (converse24).
//
// Depth over converse..converse23 (see converse23 header for
// the chain: gates, extraction, session/teach, governance,
// common ground, speech acts/repair, discourse/belief/affect,
// implicature/persona, presupposition/deontic/questions,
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
// metonymy, mood, go-cues, participle fragments,
// conditional mood, dative, exclamative, con/with,
// per/for, headed relative clauses, imminence/phase,
// reciprocal). Checked first: clock points, deadlines and
// recurrence are converse11 relative time, fade duration /
// delay / hold and "dopo 2 secondi" are converse13 timing,
// "prima... poi" sequencing is converse13, temporal
// presupposition triggers ("prima di / quando") are
// converse10, "quando vuoi / quando puoi" as a politeness
// hedge is converse10, "mentre" as a bare discourse-relation
// tag and unbounded "ripeti finche'..." are converse8,
// habitual "ogni volta che / whenever" and concessive
// "anche se / even if" conditionals are converse11, a single
// comparative / equative / excess / sufficiency claim is
// converse11, degree thresholds ("troppo / abbastanza" for
// what) are converse13, "cosi' che / in modo che / so that"
// as a discourse marker is converse8, purpose "per + infinitive"
// is converse23, a headed restrictive/appositive relative
// ("il wash che lampeggia") is converse23, free-choice
// "qualunque wash / any wash" quantification is converse11,
// wh-questions ("quando accendi il wash?") are converse10.
// None of those covers:
//
//   * event-triggered temporal clauses: "quando inizia il
//     brano, accendi il wash / when the song starts, turn on
//     the wash", "non appena / as soon as", "dopo che / after
//     the song", "prima che / before it starts" name an event
//     trigger, not a clock time: with an imperative they
//     delay (not a now-instruction), and adding "subito /
//     now" contradicts the trigger and gates. "Mentre canta,
//     tieni il wash acceso / while she sings, keep the wash
//     on" and "tieni acceso finche' canta / until she stops"
//     bound a hold by a stated event and are clear. A vague
//     trigger ("quando capita", "quando succede qualcosa",
//     "finche' vuoi", "when something happens", "until
//     whenever") states no event and gates. A sole temporal
//     clause delays awaiting its main clause; a full temporal
//     statement ("quando cantava, il wash era acceso")
//     instructs nobody and is withheld;
//   * resultative clauses: "alza il wash cosi' tanto che si
//     veda il cantante", "alzalo tanto da illuminare il
//     palco", "make it so bright that..." state an outcome,
//     not a level, and gate unless a numeric anchor settles
//     the level ("alzalo all'80, cosi' tanto che..."). A
//     resultative statement ("il wash e' cosi' luminoso che
//     abbaglia") is withheld. Excess "troppo luminoso per
//     guardare / too bright to look at" riding on a real
//     imperative ("abbassalo, e' troppo luminoso per
//     guardare") is the stated reason and is clear; alone it
//     is a withheld statement;
//   * correlative comparatives: "piu' alzi il wash, piu'
//     illumina il cantante", "quanto piu' sale la musica,
//     tanto piu' alzi il wash", "the more you raise the
//     wash, the brighter it gets" state a proportion with no
//     mapping and no endpoints and gate, unless two numeric
//     anchors state the range. A correlative statement
//     ("piu' il wash e' alto, piu' abbaglia") is withheld; a
//     sole first half with a trailing comma delays awaiting
//     its second half; "piu' alzi, piu' abbassi" on the same
//     fixture conflicts and gates;
//   * free / headless relatives and universal concessives:
//     "spegni quello che lampeggia / turn off what is
//     flashing" identifies the target by property only, with
//     no fixture head stated, and gates; naming the fixture
//     ("spegni il wash, quello che lampeggia") settles it.
//     Open delegation ("fai quello che vuoi / do whatever
//     you want") states no instruction and gates. "Qualunque
//     cosa succeda, tieni il wash acceso / whatever happens,
//     keep the wash on" is unconditional and clear, while
//     "chiunque lo chieda, accendi il wash / whoever asks..."
//     lets an unstated person trigger it and gates, as does
//     "dovunque sia, seguilo / wherever it is..." with no
//     stated place. A sole free clause delays; a full free
//     statement ("quello che lampeggia e' rosso") is withheld.
//
// All local, deterministic, stdlib-only, no network, no
// file I/O. Demo mode only. This layer can only clarify,
// delay or withhold, never widen what may proceed. No intent
// or language-model claim is made here.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse24 {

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

// ------------------------------------------- event-triggered temporal clauses
enum class TempKind {
    None,
    EventTrigger,      // "quando inizia il brano, accendi": delays
    BoundedWhile,      // "mentre canta / finche' canta": clear hold
    VagueTrigger,      // "quando capita / finche' vuoi": gates
    TemporalStatement  // "quando cantava, il wash era acceso": withheld
};
struct TempFinding {
    std::string form;  // folded temporal marker as stated
    TempKind kind = TempKind::None;
    std::vector<std::string> readings;  // trigger / bounded hold / vague
    bool resolved = false;  // stated event / stated bound settles it
    bool ambiguous = false;
};
struct TempReport {
    TempKind kind = TempKind::None;  // most severe finding
    std::vector<TempFinding> findings;
    bool delay = false;     // event trigger, or sole clause awaiting main
    bool withhold = false;  // temporal statement, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
TempReport analyzeTemporal(const std::string& text);

// ------------------------------------------------------- resultative clauses
enum class ResKind {
    None,
    ResultTarget,     // "cosi' tanto che / tanto da": outcome, no level
    ResultStatement,  // "e' cosi' luminoso che abbaglia": withheld
    ExcessResult      // "troppo luminoso per / too bright to"
};
struct ResFinding {
    std::string form;  // folded resultative form as stated
    ResKind kind = ResKind::None;
    std::vector<std::string> readings;  // outcome stated / level unstated
    bool resolved = false;  // numeric anchor / imperative reason settles it
    bool ambiguous = false;
};
struct ResReport {
    ResKind kind = ResKind::None;  // most severe finding
    std::vector<ResFinding> findings;
    bool delay = false;     // (reserved; resultatives clarify or withhold)
    bool withhold = false;  // resultative / excess statement
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
ResReport analyzeResultative(const std::string& text);

// ------------------------------------------------- correlative comparatives
enum class CorrKind {
    None,
    CorrelativeDirective,  // "piu' alzi, piu' illumina": no mapping, gates
    CorrelativeStatement,  // "piu' e' alto, piu' abbaglia": withheld
    CorrelativeFragment,   // sole first half, trailing comma: delays
    CorrelativeConflict    // "piu' alzi, piu' abbassi": gates
};
struct CorrFinding {
    std::string form;  // folded correlative form as stated
    CorrKind kind = CorrKind::None;
    std::vector<std::string> readings;  // proportion / endpoints unstated
    bool resolved = false;  // two numeric anchors state the range
    bool ambiguous = false;
};
struct CorrReport {
    CorrKind kind = CorrKind::None;  // most severe finding
    std::vector<CorrFinding> findings;
    bool delay = false;     // sole first half awaiting its second half
    bool withhold = false;  // correlative statement, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
CorrReport analyzeCorrelative(const std::string& text);

// -------------------------------------- free relatives / universal concessive
enum class FreeKind {
    None,
    HeadlessRelative,    // "quello che lampeggia": no fixture head, gates
    OpenDelegation,      // "fai quello che vuoi": no instruction, gates
    UniversalConcessive, // "qualunque cosa succeda, tieni acceso": clear
    AuthorityTrigger,    // "chiunque lo chieda / dovunque sia": gates
    FreeStatement        // "quello che lampeggia e' rosso": withheld
};
struct FreeFinding {
    std::string form;  // folded free form as stated
    FreeKind kind = FreeKind::None;
    std::vector<std::string> readings;  // property only / unconditional / who
    bool resolved = false;  // fixture named / unconditional settles it
    bool ambiguous = false;
};
struct FreeReport {
    FreeKind kind = FreeKind::None;  // most severe finding
    std::vector<FreeFinding> findings;
    bool delay = false;     // sole free clause awaiting its main clause
    bool withhold = false;  // free statement, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
FreeReport analyzeFree(const std::string& text);

// -------------------------------------------------------------- aggregate
struct Converse24Report {
    TempReport temporal;
    ResReport resultative;
    CorrReport correlative;
    FreeReport freeRelative;
    bool needsClarification = false;
    bool delay = false;     // event trigger, sole clause, correlative half
    bool withhold = false;  // temporal/resultative/correlative/free statement
    std::vector<std::string> reasons;
};
Converse24Report assessConverse24(const std::string& text);

}  // namespace lumen::converse24
