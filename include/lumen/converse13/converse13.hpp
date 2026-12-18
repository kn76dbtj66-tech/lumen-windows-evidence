// LUMEN converse depth-13: selection sets, sequencing,
// approximation intervals, focus particles, degree semantics,
// fade/timing semantics (converse13).
//
// Depth over converse..converse12 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/questions/evidentiality/politeness,
// conditionals/quantifiers/relative-time/negation/comparison/
// quotation, aspect/spatial/units/coordination/delta/modality).
// Those layers decide what was meant and whether it may act;
// this layer covers the readings that silently pick the wrong
// fixtures, the wrong order, or the wrong number:
//
//   * selection sets: ordinals (il terzo wash), ranges (dal 3
//     al 7, 3-7), parity (pari/dispari), steps (ogni due, uno
//     si' uno no), first/last-N. Resolved against a caller-
//     supplied universe size; out-of-range is reported, never
//     silently clipped into a different selection, and a
//     temporal "prima accendi..." or "secondo me" is not an
//     ordinal;
//   * sequencing: prima... poi... infine, contemporaneamente,
//     uno alla volta, ordine inverso, waits between steps.
//     Simultaneous + one-at-a-time is a conflict, not a plan;
//   * approximation: circa/quasi/almeno/al massimo/piu' di/
//     esattamente and collectives (una cinquantina) as explicit
//     intervals with strictness, so "circa 50" is never stored
//     as an exact 50 and an empty interval (almeno 60, al
//     massimo 50) is flagged;
//   * focus particles: solo (exclusive), anche (additive),
//     perfino (scalar), neppure (negative additive). "Voglio
//     solo accendere il wash" has scope ambiguity (only the
//     action? only the wash?) and "non solo... ma anche" is
//     not exclusive at all;
//   * degree: appena/poco/abbastanza/molto/troppo on a
//     calibrated intensity scale. "Troppo" and "abbastanza"
//     are threshold claims (too/enough FOR WHAT?) and carry
//     needsReference; "non abbastanza" is insufficiency, not
//     sufficiency;
//   * fade/timing: fade in/out, crossfade, dip-to-black, snap,
//     duration vs delay vs hold ("in 3 secondi" != "dopo 3
//     secondi" != "per 3 secondi"), strobe rate with a
//     photosensitivity flash-risk flag above 3 Hz, BPM to beat
//     period. Vague manner (lentamente) suggests a duration
//     but is flagged, never silently fixed.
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

namespace lumen::converse13 {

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

// ---------------------------------------------------------- selection sets
enum class SelKind {
    None, Ordinal, Range, Parity, Step, Alternating, FirstN, LastN
};
struct SelectionReport {
    SelKind kind = SelKind::None;
    // 1-based indices, resolved when the universe size is known.
    // A reversed range keeps descending order (dal 7 al 3).
    std::vector<int> indices;
    std::optional<int> from;   // range start / ordinal position
    std::optional<int> to;     // range end
    std::optional<int> step;   // ogni tre -> 3
    std::optional<int> count;  // primi tre / ultimi due
    bool parityOdd = false;
    bool parityEven = false;
    bool reversed = false;        // dal 7 al 3
    bool inclusive = true;        // dal..al includes both ends
    bool outOfRange = false;      // beyond the universe: reported
    bool needsUniverse = false;   // parity/last/step need a size
    bool ambiguousStart = false;  // uno si' uno no: starting where?
    bool needsClarification = false;
    std::vector<std::string> markers;
};
// universeSize: number of fixtures in the group (0 = unknown).
// Ordinals/ranges resolve without it; parity, step, alternating
// and last-N need it and say so instead of guessing a size.
SelectionReport analyzeSelection(const std::string& text,
                                 int universeSize = 0);

// ------------------------------------------------------------- sequencing
enum class SeqKind { None, Ordered, Simultaneous, OneAtATime, Reverse };
struct SeqStep {
    std::string text;               // folded step text, marker stripped
    int order = 0;                  // 0-based position in the plan
    bool simultaneousWithPrev = false;
};
struct SequenceReport {
    SeqKind kind = SeqKind::None;
    std::vector<SeqStep> steps;
    bool ordered = false;         // prima... poi... infine
    bool simultaneous = false;    // contemporaneamente / insieme
    bool oneAtATime = false;      // uno alla volta / in sequenza
    bool reverseOrder = false;    // ordine inverso / al contrario
    bool incomplete = false;      // "prima X" with no following step
    std::optional<double> waitSeconds;  // aspetta 2 secondi tra...
    bool conflicting = false;     // simultaneous + one-at-a-time
    bool needsClarification = false;
    std::vector<std::string> markers;
};
SequenceReport analyzeSequence(const std::string& text);

// ----------------------------------------------------------- approximation
enum class ApproxKind {
    None, Exact, About, Almost, AtLeast, AtMost, MoreThan, LessThan,
    SlightlyMore, SlightlyLess, Collective
};
struct ApproxReport {
    ApproxKind kind = ApproxKind::None;
    std::optional<double> value;  // stated centre / bound
    std::optional<double> lo;     // interval low (nullopt = unbounded)
    std::optional<double> hi;     // interval high (nullopt = unbounded)
    bool strictLo = false;        // piu' di 50: 50 itself excluded
    bool strictHi = false;        // quasi 50: 50 not yet reached
    bool exact = false;           // esattamente: lo == hi == value
    bool vague = false;           // circa with no number, collectives
    double toleranceFraction = 0.0;  // circa 0.10, collective 0.20
    bool emptyInterval = false;   // almeno 60 e al massimo 50
    bool needsClarification = false;
    std::vector<std::string> markers;
};
ApproxReport analyzeApproximation(const std::string& text);

// ---------------------------------------------------------- focus particles
enum class FocusKind {
    None, Exclusive, Additive, ScalarEven, NegativeAdditive
};
struct FocusReport {
    FocusKind kind = FocusKind::None;
    std::string focused;      // constituent after the particle (folded)
    bool exclusive = false;   // solo / only: everything else excluded
    bool additive = false;    // anche / also: added to a prior set
    bool scalar = false;      // perfino / even: unexpected end of scale
    bool negated = false;     // neppure / not even
    // "voglio solo accendere il wash": only the action, or only
    // the wash? The particle scopes over the verb phrase.
    bool scopeAmbiguous = false;
    bool conflicting = false;  // solo + anche on the same constituent
    bool needsClarification = false;  // scope ambiguity at stakes
    std::vector<std::string> markers;
};
// stakes 0..1: scope ambiguity only forces clarification when
// acting on the wrong reading would matter (stakes >= 0.5).
FocusReport analyzeFocus(const std::string& text, double stakes = 0.0);

// ------------------------------------------------------------------ degree
enum class DegreeKind {
    None, Barely, Slight, Moderate, Enough, Much, Extreme,
    Excessive, Insufficient
};
struct DegreeReport {
    DegreeKind kind = DegreeKind::None;
    std::optional<double> intensity;  // calibrated 0..1
    std::string attribute;            // word after the marker (folded)
    bool excessive = false;     // troppo: above an acceptable threshold
    bool sufficient = false;    // abbastanza: meets a threshold
    bool insufficient = false;  // non abbastanza / troppo poco
    bool barely = false;        // appena: just above zero
    bool negated = false;       // non molto / non troppo
    // troppo/abbastanza are threshold claims: too/enough for
    // what purpose? The reference must come from context.
    bool needsReference = false;
    bool conflicting = false;   // appena... troppo, poco... molto
    std::vector<std::string> markers;
};
DegreeReport analyzeDegree(const std::string& text);

// ------------------------------------------------------------ fade / timing
enum class FadeKind {
    None, FadeIn, FadeOut, Crossfade, DipToBlack, Snap, Strobe
};
struct TimingReport {
    FadeKind kind = FadeKind::None;
    std::optional<double> durationSec;  // in 3 secondi / over 3s
    std::optional<double> delaySec;     // dopo 2 secondi / after 2s
    std::optional<double> holdSec;      // per 5 secondi / hold for 5s
    std::optional<double> rateHz;       // strobo a 10 Hz
    std::optional<double> bpm;          // a 120 bpm
    std::optional<double> periodSec;    // 1/rateHz or 60/bpm
    bool snap = false;                  // istantaneo / di colpo: 0s
    bool vagueDuration = false;         // lentamente / rapidamente
    std::optional<double> suggestedDurationSec;  // manner suggestion
    // Strobe above 3 flashes/s: photosensitivity risk flag.
    // The caller must confirm; this layer never enables it.
    bool flashRisk = false;
    bool conflicting = false;  // snap + a stated duration, in+out
    bool needsClarification = false;
    std::vector<std::string> markers;
};
// stakes 0..1: a vague duration at stakes >= 0.7, and any
// flash-risk rate, require clarification/confirmation.
TimingReport analyzeTiming(const std::string& text, double stakes = 0.0);

}  // namespace lumen::converse13
