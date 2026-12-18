// LUMEN converse depth-25: topic dislocation ("il wash,
// alzalo", "alzalo, il wash"), secondary-predicate small
// clauses ("tienilo acceso", "rendilo rosso", "make it
// red"), perception complements ("vedo il wash
// lampeggiare", "I see the wash flashing") and control /
// implicative verbs ("prova ad alzarlo", "ricordati di
// spegnerlo", "assicurati che sia spento") (converse25).
//
// Depth over converse..converse24 (see converse24 header
// for the chain). Checked first: focus particles and
// exclusive/additive scope are converse13, anaphora and
// ellipsis fragments converse14, addressee converse16,
// agency/voice incl. "lascia acceso / lascia che" as an
// agency question converse19, clefts converse10, headed
// relatives converse23, headless relatives converse24,
// resultative clauses ("cosi' tanto che") converse24,
// phase directives ("smetti di / continua a / comincia
// a") converse23, change-of-state presupposition
// converse10, dry-run "prova a secco" converse19,
// embedded questions ("dimmi se") converse10, quotation /
// reported speech converse11, colour naming converse14,
// degree/approximation converse13. None of those covers:
//
//   * topic dislocation: a fixture noun phrase set off by
//     a comma and resumed by a clitic ("il wash, alzalo
//     a 50 / the wash, turn it on") or repeated after the
//     clause ("alzalo a 50, il wash") is clear when topic
//     and clause name the same fixture (or the clause
//     carries only the clitic/pronoun). A topic naming one
//     fixture while the clause acts on another ("il wash,
//     alza lo spot") states two targets and gates. A sole
//     topic noun phrase with a trailing comma delays
//     awaiting its clause; a topic with a copula comment
//     ("il wash, e' rosso") instructs nobody and is
//     withheld. No comma, no claim: a plain imperative or
//     a headed relative is earlier layers' territory;
//   * secondary predicates (small clauses): "tienilo
//     acceso / keep it on", "lascialo spento / leave it
//     off", "rendilo rosso / make it red", "fallo
//     diventare blu / turn it blue" state a resulting or
//     maintained state/colour and are clear. A vague
//     predicate ("rendilo bello / make it nice", "make
//     it bright" with no anchor) states no state and
//     gates unless a numeric anchor settles the level.
//     Contradictory predicates ("tienilo acceso e spento
//     / keep it on and off") gate. "Rendilo, / make it,"
//     with the predicate still missing delays; a
//     first-person statement ("tengo il wash acceso /
//     I keep it on") is withheld. "Make it flash"
//     (causative + bare infinitive) and "turn it on"
//     (plain phrasal imperative) are not claimed;
//   * perception complements: "vedo il wash lampeggiare",
//     "sento il cantante cantare", "vedo che il wash e'
//     acceso", "I see the wash flashing" report a
//     perceived event and instruct nobody: withheld, even
//     when the complement contains an imperative form
//     ("vedo che accendi il wash" is a report, not an
//     order). A perception clause riding beside a real
//     imperative in its own comma segment ("vedo il wash
//     lampeggiare, spegnilo") is the stated reason and is
//     clear. A vague perceived subject ("vedo qualcosa
//     lampeggiare, spegnilo") names no fixture and gates.
//     A sole "vedo che, / I see that," delays awaiting
//     its complement. "Vedo il wash" with no complement
//     and "guarda se..." (embedded question, converse10)
//     are not claimed;
//   * control / implicative verbs: an attempt directive
//     ("prova ad alzare il wash", "cerca di accenderlo",
//     "try to raise the wash") states trying, not doing,
//     and gates unless the attempt itself is accepted as
//     enough ("se non va pazienza / just try"). A
//     reminder ("ricordati di spegnere il wash", "non
//     dimenticare di spegnerlo", "remember to turn it
//     off") is an obligation for later and delays, not a
//     now-instruction. An achievement or forgetting
//     report ("sono riuscito ad accenderlo", "ha
//     dimenticato di spegnerlo", "I managed to turn it
//     on") is withheld. Ensure/prevent directives
//     ("assicurati di spegnere il wash", "assicurati che
//     sia spento", "evita di accendere lo strobo",
//     "make sure it is off", "avoid turning on the
//     strobe") state the required end state and are
//     clear, unless the end state is vague ("assicurati
//     che vada bene / make sure it is fine"), which
//     gates. A sole "prova a, / try to," delays.
//
// All local, deterministic, stdlib-only, no network, no
// file I/O. Demo mode only. This layer can only clarify,
// delay or withhold, never widen what may proceed. No
// intent or language-model claim is made here.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse25 {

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

// ------------------------------------------------------- topic dislocation
enum class DislKind {
    None,
    LeftDislocation,   // "il wash, alzalo": clear if same fixture
    RightDislocation,  // "alzalo, il wash": clear if same fixture
    TopicMismatch,     // "il wash, alza lo spot": two targets, gates
    TopicFragment,     // "il wash,": sole topic, delays
    TopicStatement     // "il wash, e' rosso": withheld
};
struct DislFinding {
    std::string form;  // folded topic fixture as stated
    DislKind kind = DislKind::None;
    std::vector<std::string> readings;  // resumed topic / two targets
    bool resolved = false;  // clause resumes the same fixture
    bool ambiguous = false;
};
struct DislReport {
    DislKind kind = DislKind::None;  // most severe finding
    std::vector<DislFinding> findings;
    bool delay = false;     // sole topic awaiting its clause
    bool withhold = false;  // topic statement, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
DislReport analyzeDislocation(const std::string& text);

// ---------------------------------------------- secondary-predicate clauses
enum class SmallKind {
    None,
    KeepState,        // "tienilo acceso / keep it on": clear
    MakeResult,       // "rendilo rosso / make it red": clear
    VaguePredicate,   // "rendilo bello / make it nice": gates
    ConflictPredicate,// "tienilo acceso e spento": gates
    MissingPredicate, // "rendilo, / make it,": delays
    SmallStatement    // "tengo il wash acceso": withheld
};
struct SmallFinding {
    std::string form;  // folded predicate as stated
    SmallKind kind = SmallKind::None;
    std::vector<std::string> readings;  // state stated / unstated
    bool resolved = false;  // concrete state/colour/anchor settles it
    bool ambiguous = false;
};
struct SmallReport {
    SmallKind kind = SmallKind::None;  // most severe finding
    std::vector<SmallFinding> findings;
    bool delay = false;     // predicate still missing
    bool withhold = false;  // small-clause statement
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
SmallReport analyzeSmallClause(const std::string& text);

// --------------------------------------------------- perception complements
enum class PercKind {
    None,
    PerceptionStatement,  // "vedo il wash lampeggiare": withheld
    PerceptionReason,     // perception + own imperative: clear
    VaguePercept,         // "vedo qualcosa lampeggiare": gates
    PerceptionFragment    // "vedo che,": delays
};
struct PercFinding {
    std::string form;  // folded perception verb as stated
    PercKind kind = PercKind::None;
    std::vector<std::string> readings;  // report / reason / unnamed
    bool resolved = false;  // stated reason beside a real imperative
    bool ambiguous = false;
};
struct PercReport {
    PercKind kind = PercKind::None;  // most severe finding
    std::vector<PercFinding> findings;
    bool delay = false;     // complement still missing
    bool withhold = false;  // perception report, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
PercReport analyzePerception(const std::string& text);

// ------------------------------------------------ control / implicative verbs
enum class CtrlKind {
    None,
    AttemptDirective,     // "prova ad alzarlo": trying, not doing
    ReminderDirective,    // "ricordati di spegnerlo": delays
    EnsureDirective,      // "assicurati che sia spento": clear/vague
    AchievementStatement, // "sono riuscito ad accenderlo": withheld
    ForgetStatement,      // "ha dimenticato di spegnerlo": withheld
    ControlFragment       // "prova a, / try to,": delays
};
struct CtrlFinding {
    std::string form;  // folded control form as stated
    CtrlKind kind = CtrlKind::None;
    std::vector<std::string> readings;  // attempt / later / end state
    bool resolved = false;  // attempt accepted / end state stated
    bool ambiguous = false;
};
struct CtrlReport {
    CtrlKind kind = CtrlKind::None;  // most severe finding
    std::vector<CtrlFinding> findings;
    bool delay = false;     // reminder, or sole control fragment
    bool withhold = false;  // achievement / forgetting report
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
CtrlReport analyzeControl(const std::string& text);

// -------------------------------------------------------------- aggregate
struct Converse25Report {
    DislReport dislocation;
    SmallReport smallClause;
    PercReport perception;
    CtrlReport control;
    bool needsClarification = false;
    bool delay = false;     // topic/perception/control fragment, reminder
    bool withhold = false;  // topic/small/perception/control statement
    std::vector<std::string> reasons;
};
Converse25Report assessConverse25(const std::string& text);

}  // namespace lumen::converse25
