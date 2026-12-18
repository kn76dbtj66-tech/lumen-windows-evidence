// LUMEN converse depth-19: agency & voice (agentless passive,
// impersonal/anticausative "si", causative/permissive fare/
// lasciare, hortative, existential "ci", partitive "ne"),
// syntactic attachment & modifier scope, expressive
// orthography, and non-actual frames (pretend / simulation /
// rehearsal / stage direction / dream / example instruction)
// (converse19).
//
// Depth over converse..converse18 (intent/gates, extraction,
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
// morphology/annotations/interjections/repetition). Checked
// first: enclitic pronouns are converse14 anaphora, example
// *lists* converse16, "A o B" coordination converse12, bracketed
// non-speech "[ride]" and sole "dai" converse18, truncated
// "..." converse16, relay "di' a Marco di..." converse16,
// persona/style discipline converse9. None of those covers:
//
//   * agency: "e' stata abbassata" reports a past change with
//     no agent and no instruction (withheld alone, reported
//     mixed; "da Marco" names the agent). Bare "si accende il
//     wash alle 20" is a schedule statement or an instruction
//     and gates; "la luce si e' spenta" is an anticausative
//     event report, withheld alone. "Fai accendere la luce"
//     does not say who is to act and gates; "fai accendere a
//     Marco la luce" names the actor and is clear. "Lascia
//     acceso il wash" (leave as-is) is clear, "lascia accendere
//     la luce" (let it? leave it to?) gates. Bare hortative
//     "accendiamo il wash / let's turn it on" does not say
//     whether the speaker or the system acts and gates;
//     "accendiamo noi" is the speakers' own job (withheld),
//     "accendiamo insieme" is joint and clear. Existential
//     "c'e' una luce accesa" is a statement, withheld alone.
//     Partitive "ne accendi due" states a count but not the
//     set and gates unless "di wash" names it;
//   * attachment: "accendi la luce con il telefono" attaches
//     the tool phrase to the verb (instrument) or to the noun
//     (the light with the phone) and gates; a comma or a
//     fronted phrase settles it. "La luce della scena che e'
//     rotta" -- the relative clause fits either noun (same
//     gender) and gates; gender agreement that fits only one
//     candidate, or a comma, resolves it. "Luci rosse e blu"
//     is each-light-both-colours or two groups and gates
//     unless "ciascuna / meta'" distributes it. "Piu' forte di
//     Marco" is than-Marco-is or than-Marco's-light and gates
//     unless a numeric anchor settles the level;
//   * orthography: letter lengthening ("siii", "noooo",
//     "daiii") is stance, never a value or a count -- sole
//     lengthened agreement/refusal is withheld, sole "daiii"
//     gates like "dai", lengthened hesitation delays, mixed
//     lengthening is reported emphasis. "!!!" is urgency,
//     "???" / "?!" is doubt and gates an embedded imperative,
//     sole punctuation carries no instruction. ALL-CAPS
//     shouting is reported urgent and clear; a lone known
//     acronym (DMX, LED) is not shouting. Typed laughter
//     ("ahahah", "lol") is withheld alone, reported mixed --
//     bracketed "[ride]" stays converse18. "*wash" alone or
//     trailing is a chat correction of something unstated and
//     gates; paired "*wash*" is emphasis and clear;
//   * frames: an imperative inside a pretend / simulation /
//     dry-run / dream / fiction / example frame ("facciamo
//     finta di accendere", "in simulazione accendi", "per
//     esempio: accendi il wash") is not an instruction to
//     execute and is withheld; a negated frame ("non fare
//     finta, accendi davvero") or a stated live test is clear.
//     A rehearsal frame ("in prova", "prova generale") gates:
//     in theatre a rehearsal cue may still be executed for
//     real. A sole bracketed stage direction ("[accende la
//     luce]") and a script speaker label ("MARCO: accendi")
//     are script text, withheld; a label naming the assistant
//     is clear. A roleplay frame ("sei un tecnico, accendi")
//     gates: in character, or for real?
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

namespace lumen::converse19 {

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

// ------------------------------------------------------------ agency/voice
enum class AgencyKind {
    None,
    AgentlessPassive,   // "e' stata abbassata": past report, no agent
    PassiveWithAgent,   // "e' stata abbassata da Marco": agent stated
    ImpersonalSi,       // bare "si accende il wash": statement or order?
    Anticausative,      // "la luce si e' spenta": event, no actor stated
    CausativeNoAgent,   // "fai accendere la luce": who is to act?
    CausativeWithAgent, // "fai accendere a Marco la luce": actor stated
    Permissive,         // "lascia accendere Marco" clear; "...la luce" gates
    LeaveAsIs,          // "lascia acceso il wash": keep state, clear
    Hortative,          // bare "accendiamo il wash": who acts?
    HortativeOurs,      // "accendiamo noi": speakers' job, withheld
    Existential,        // "c'e' una luce accesa": statement, withheld alone
    PartitiveNe,        // "ne accendi due": count stated, set unstated
    FormalRequest       // "si prega di...": formal request, clear
};
struct AgencyFinding {
    std::string form;          // folded form as stated
    AgencyKind kind = AgencyKind::None;
    std::string agent;         // stated agent/actor, empty if none
    bool soleContent = false;  // no imperative instruction alongside
    bool resolved = false;     // agent/set/jointness stated
    bool ambiguous = false;
};
struct AgencyReport {
    AgencyKind kind = AgencyKind::None;  // most severe finding
    std::vector<AgencyFinding> findings;
    bool withhold = false;  // sole statement / speakers' own job
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
AgencyReport analyzeAgency(const std::string& text);

// ------------------------------------------------------- attachment / scope
enum class AttachKind {
    None,
    PpInstrument,       // "la luce con il telefono": verb or noun?
    PpBeneficiary,      // "una luce per Marco": for / on behalf / instead?
    PpSource,           // "la luce da Marco": from Marco, or Marco's?
    RelativeClause,     // "la luce della scena che e' rotta": which noun?
    ModifierScope,      // "luci rosse e blu": each both, or two groups?
    ComparativeEllipsis // "piu' forte di Marco": than Marco, or his light?
};
struct AttachFinding {
    std::string form;  // folded phrase as stated
    AttachKind kind = AttachKind::None;
    std::vector<std::string> readings;  // the competing readings
    bool resolved = false;  // comma/fronting/agreement/anchor settled it
    bool ambiguous = false;
};
struct AttachReport {
    AttachKind kind = AttachKind::None;  // most severe finding
    std::vector<AttachFinding> findings;
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
AttachReport analyzeAttachment(const std::string& text);

// --------------------------------------------------- expressive orthography
enum class OrthoKind {
    None,
    Lengthening,       // "siii / noooo / daiii": stance, never a value
    RepeatedPunct,     // "!!!" urgency; "???" doubt
    MixedPunct,        // "?!": surprise/doubt
    CapsShout,         // ALL-CAPS words: reported urgent, clear
    TypedLaughter,     // "ahahah / lol": withheld alone, reported mixed
    AsteriskCorrection,// lone/trailing "*wash": corrects something unstated
    AsteriskEmphasis   // paired "*wash*": emphasis, clear
};
struct OrthoFinding {
    std::string form;  // as stated (original case/punctuation)
    OrthoKind kind = OrthoKind::None;
    std::string base;  // normalised base ("siii" -> "si")
    int count = 0;     // run length (letters or punctuation marks)
    bool soleContent = false;
    bool urgent = false;
    bool ambiguous = false;
};
struct OrthoReport {
    OrthoKind kind = OrthoKind::None;  // most severe finding
    std::vector<OrthoFinding> findings;
    bool delay = false;     // sole lengthened hesitation
    bool withhold = false;  // sole laughter/agreement/refusal/punctuation
    bool urgent = false;    // "!!!" / shouting / lengthened command
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
OrthoReport analyzeOrthography(const std::string& text);

// ------------------------------------------------------------ non-actual frames
enum class FrameKind {
    None,
    Pretend,           // "facciamo finta di accendere": withheld
    Simulation,        // "in simulazione accendi": withheld
    DryRun,            // "prova a secco": withheld
    LiveTest,          // "prova reale / fallo davvero": clear
    Rehearsal,         // "in prova": cue may be real -> clarify
    StageDirection,    // sole "[accende la luce]": script, withheld
    ScriptCue,         // "MARCO: accendi": script line, withheld
    DreamReport,       // "ho sognato che accendevi": withheld
    FictionReport,     // "nel film accende la luce": withheld
    ExampleInstruction,// "per esempio: accendi": example, withheld
    Roleplay           // "sei un tecnico, accendi": in character? clarify
};
struct FrameFinding {
    std::string form;  // folded frame marker as stated
    FrameKind kind = FrameKind::None;
    bool resolved = false;  // negated frame / live test / assistant label
    bool ambiguous = false;
};
struct FrameReport {
    FrameKind kind = FrameKind::None;  // most severe finding
    std::vector<FrameFinding> findings;
    bool withhold = false;  // non-actual frame: do not execute
    bool ambiguous = false;
    bool needsClarification = false;
    double confidence = 0.0;
    std::string reason;
};
FrameReport analyzeFrame(const std::string& text);

// -------------------------------------------------------------- aggregate
struct Converse19Report {
    AgencyReport agency;
    AttachReport attachment;
    OrthoReport orthography;
    FrameReport frame;
    bool needsClarification = false;
    bool delay = false;     // sole lengthened hesitation
    bool withhold = false;  // statement, non-actual frame, laughter, ...
    bool urgent = false;    // shouting / "!!!" / lengthened command
    std::vector<std::string> reasons;
};
Converse19Report assessConverse19(const std::string& text);

}  // namespace lumen::converse19
