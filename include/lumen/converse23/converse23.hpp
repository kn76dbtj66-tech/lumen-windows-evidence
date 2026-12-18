// LUMEN converse depth-23: purpose / deadline / distributive
// "per / for", restrictive vs appositive relative clauses,
// imminence and phase periphrases ("sta per", "ha smesso di",
// "smetti di"), and reciprocal "a vicenda / each other"
// (converse23).
//
// Depth over converse..converse22 (see converse22 header for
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
// conditional mood, dative, exclamative, con/with).
// Checked first: benefactive "per Marco" and "per favore"
// are converse22, "per esempio" is a converse19 frame,
// "per due ore" duration is converse13 timing, "entro le
// otto" deadlines and "domani" points are converse11
// relative time, "per fixture" distribution is converse15
// pairing, a relative clause fitting either of two nouns
// ("la luce della scena che e' rotta") is converse19
// attachment, cleft "e' il wash che..." is converse10
// presupposition, jussive "che si accenda" is converse21,
// change-of-state triggers ("smetti di" presupposes it was
// ongoing) are converse10, ongoing progressive and "going
// to" future are converse12 aspect, alternating selection
// patterns are converse13/15. None of those covers:
//
//   * per / for: "accendi il wash per illuminare il
//     cantante" states a purpose and is clear; a sole
//     purpose frame ("per illuminare il cantante") delays
//     awaiting the instruction it frames. "Prepara il wash
//     per le otto / per domani / for tomorrow" is a
//     deadline, not a now-instruction, and delays; adding
//     "subito / now" contradicts it and gates. "Un wash per
//     lato / for each side" distributes and is clear. "Per
//     la sera / for the evening" is by-evening or
//     through-the-evening and gates unless "tutta / all" or
//     "prima di / before" settles it;
//   * relative clauses, single head: restrictive "spegni
//     il wash che lampeggia / the wash that is flashing"
//     narrows the selection and is clear; appositive with
//     commas ("spegni il wash, che lampeggia, ...") adds a
//     side remark about the whole head and is clear. A
//     vague restrictive ("il wash che vedi / che dicevo",
//     "the wash that you see") points at shared reference
//     that is not stated and gates. A relative fragment
//     with a trailing comma and no main clause delays; a
//     full relative statement ("il wash che lampeggia e'
//     rosso") instructs nobody and is withheld;
//   * imminence / phase: "il wash sta per spegnersi / is
//     about to go out" announces an imminent event and
//     delays; riding on a real imperative ("sta per
//     iniziare, accendi il wash") it is reported clear.
//     Phase reports ("ha smesso di lampeggiare", "has
//     started flashing") describe, and are withheld.
//     Phase directives ("smetti di lampeggiare", "continua
//     a tenere acceso il wash", "keep the wash on") are
//     clear when fixture or activity is stated, and gate
//     when vague ("continua cosi", "comincia ad abbassare"
//     with no object or value);
//   * reciprocal: "i wash si rincorrono a vicenda / the
//     washes are chasing each other" describes a mutual
//     pattern and is withheld; a directive form ("fai
//     alternare i wash a vicenda", "make the washes chase
//     each other") is clear. A singular head cannot
//     reciprocate ("accendi il wash a vicenda": partner
//     missing) and gates, as does a subjectless reciprocal
//     ("si alternano a vicenda": who?).
//
// All local, deterministic, stdlib-only, no network, no
// file I/O. Demo mode only. This layer can only clarify,
// delay or withhold, never widen what may proceed.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::converse23 {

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

// ------------------------------------------------------- per / for phrases
enum class PerKind {
    None,
    PurposeClause,     // "per illuminare il cantante": frame or settled
    DeadlinePer,       // "per le otto / per domani": delays, not now
    DistributivePer,   // "un wash per lato": clear
    TimeOfDayPer       // "per la sera": by, or through, the evening?
};
struct PerFinding {
    std::string form;  // folded per-phrase as stated
    PerKind kind = PerKind::None;
    std::vector<std::string> readings;  // purpose / deadline / distribution
    bool resolved = false;  // main clause / tutta / prima di settles it
    bool ambiguous = false;
};
struct PerReport {
    PerKind kind = PerKind::None;  // most severe finding
    std::vector<PerFinding> findings;
    bool delay = false;     // sole purpose frame / deadline not yet due
    bool withhold = false;  // (reserved; per-phrases clarify or delay)
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
PerReport analyzePer(const std::string& text);

// --------------------------------------------------------- relative clauses
enum class RelKind {
    None,
    RestrictiveRelative,  // "il wash che lampeggia": narrows, clear
    AppositiveRelative,   // "il wash, che lampeggia,": side remark
    VagueRelative,        // "il wash che vedi": unstated reference, gates
    RelativeStatement     // "il wash che lampeggia e' rosso": withheld
};
struct RelFinding {
    std::string form;  // folded relative form as stated
    RelKind kind = RelKind::None;
    std::vector<std::string> readings;  // narrows selection / side remark
    bool resolved = false;  // commas / stated property settles it
    bool ambiguous = false;
};
struct RelReport {
    RelKind kind = RelKind::None;  // most severe finding
    std::vector<RelFinding> findings;
    bool delay = false;     // relative fragment awaiting its main clause
    bool withhold = false;  // full relative statement, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
RelReport analyzeRelative(const std::string& text);

// ----------------------------------------------------- imminence / phase
enum class PhaseKind {
    None,
    Imminent,        // "sta per spegnersi / about to go out": delays
    PhaseReport,     // "ha smesso di lampeggiare": withheld
    PhaseDirective   // "smetti di / continua a / keep on": clear or vague
};
struct PhaseFinding {
    std::string form;  // folded periphrasis as stated
    PhaseKind kind = PhaseKind::None;
    bool resolved = false;  // imperative rides along / fixture stated
    bool ambiguous = false;  // vague phase directive
};
struct PhaseReport {
    PhaseKind kind = PhaseKind::None;  // most severe finding
    std::vector<PhaseFinding> findings;
    bool delay = false;     // imminent event announced, hold for it
    bool withhold = false;  // phase report, no instruction
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
PhaseReport analyzePhase(const std::string& text);

// -------------------------------------------------------------- reciprocal
enum class RecKind {
    None,
    ReciprocalReport,     // "si rincorrono a vicenda": withheld
    ReciprocalDirective,  // "fai alternare i wash a vicenda": clear
    MissingPartner,       // singular head + a vicenda: gates
    SubjectlessReciprocal // "si alternano a vicenda": who? gates
};
struct RecFinding {
    std::string form;  // folded reciprocal form as stated
    RecKind kind = RecKind::None;
    std::vector<std::string> readings;  // mutual pattern / partner missing
    bool resolved = false;  // plural head + directive settles it
    bool ambiguous = false;
};
struct RecReport {
    RecKind kind = RecKind::None;  // most severe finding
    std::vector<RecFinding> findings;
    bool delay = false;     // (reserved; reciprocals clarify or withhold)
    bool withhold = false;  // mutual-pattern description
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
RecReport analyzeReciprocal(const std::string& text);

// -------------------------------------------------------------- aggregate
struct Converse23Report {
    PerReport per;
    RelReport relative;
    PhaseReport phase;
    RecReport reciprocal;
    bool needsClarification = false;
    bool delay = false;     // purpose frame, deadline, fragment, imminent
    bool withhold = false;  // statement, phase report, mutual description
    std::vector<std::string> reasons;
};
Converse23Report assessConverse23(const std::string& text);

}  // namespace lumen::converse23
