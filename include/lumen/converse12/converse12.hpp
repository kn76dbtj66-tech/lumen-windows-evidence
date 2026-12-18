// LUMEN converse depth-12: aspect, spatial reference, units &
// dimensions, coordination & exclusion, scalar-change (delta)
// semantics, epistemic modality / certainty (converse12).
//
// Depth over converse..converse11 (intent/gates, extraction,
// local-LM, session/teach, governance, common ground, speech
// acts/repair, discourse/belief/affect, implicature/persona,
// presupposition/deontic/questions/evidentiality/politeness,
// conditionals/quantifiers/relative-time/negation/comparison/
// quotation). Those layers decide what was meant, whether it may
// act, and the logical form it commits to; this layer covers the
// readings that silently corrupt an otherwise valid intent:
//
//   * aspect: already done / not yet / still / ongoing /
//     habitual / intended / again. A completed action must not
//     be re-executed and "ancora" (still vs again vs not-yet)
//     must be resolved by context, never guessed;
//   * spatial reference: sopra/sotto/dietro/davanti, vicino/
//     lontano, tra, centro -- and above all sinistra/destra,
//     which is meaningless without a reference frame (stage
//     left vs house/audience left are mirror images). A bare
//     left/right is flagged, never silently framed;
//   * units & dimensions: percent vs DMX value vs degrees vs
//     metres vs kelvin ... with SI conversion, range checks and
//     dimension-mismatch detection. A bare number ("metti a
//     200") is ambiguous between percent and DMX and is flagged,
//     never silently clamped or assumed;
//   * coordination & exclusion: "A e B", "A o B" (inclusive or
//     exclusive?), "sia A sia B", "ne' A ne' B", "tutti tranne
//     A", "A ma non B", "A invece di B" -- item lists, excluded
//     items and the or-ambiguity that decides whether both
//     fixtures change or only one;
//   * scalar change: "alza del 10%" (relative to current? ten
//     points?) vs "alza al 50%" (absolute target) vs "raddoppia"
//     (multiplicative) vs "un po'" (vague). Both readings of an
//     ambiguous delta are computed when the current value is
//     known; saturation at 0/100 is reported, not hidden;
//   * epistemic modality: certo / probabilmente / forse /
//     dubito / non sono sicuro, hedges and boosters, calibrated
//     to a certainty score. Low certainty at high stakes demands
//     confirmation; a certainty question ("sei sicuro?") is not
//     an assertion of certainty.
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

namespace lumen::converse12 {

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

// ---------------------------------------------------------------- aspect
enum class AspectKind {
    Unspecified, Completed, Ongoing, Habitual, Future, Intended,
    NotYet, Still, Repeated, Instant
};
struct AspectReport {
    AspectKind kind = AspectKind::Unspecified;
    bool completed = false;   // gia' fatto / already done
    bool notYet = false;      // non ancora / not yet
    bool still = false;       // ancora acceso / still on
    bool ongoing = false;     // sta salendo / is fading
    bool habitual = false;    // di solito / usually
    bool intended = false;    // voglio / vorrei / I want to
    bool future = false;      // faro' / will / going to
    bool repeated = false;    // di nuovo / again
    bool instant = false;     // subito / right now
    // A completed (or conflicting completed+not-yet) action must
    // not be executed again on the strength of this utterance.
    bool doNotReexecute = false;
    bool conflicting = false;       // e.g. "gia' fatto ma non ancora"
    bool needsClarification = false;
    std::vector<std::string> markers;
    double confidence = 0.0;
};
AspectReport analyzeAspect(const std::string& text);

// ------------------------------------------------------- spatial reference
enum class SpatialRel {
    Above, Below, Left, Right, Front, Behind, Inside, Outside,
    Near, Far, Between, Center, Edge, Upstage, Downstage
};
enum class RefFrame { Unspecified, Stage, Audience, Speaker, Fixture };
struct SpatialExpr {
    SpatialRel rel = SpatialRel::Near;
    std::string text;      // matched phrase (folded)
    std::string landmark;  // "il wash" in "vicino al wash" (may be empty)
    RefFrame frame = RefFrame::Unspecified;
    bool ambiguousFrame = false;  // left/right with no frame
    bool vague = false;           // vicino/lontano: no distance given
};
struct SpatialReport {
    std::vector<SpatialExpr> items;
    bool mirrorAmbiguous = false;  // left/right could mirror-flip
    bool needsFrameClarification = false;
};
SpatialReport analyzeSpatial(const std::string& text);

// ------------------------------------------------------------ units
enum class Dimension {
    Unknown, Percent, DmxValue, Angle, Length, Time, ColorTemp,
    Illuminance, Power, Current, Voltage, Frequency
};
struct Quantity {
    double value = 0.0;        // as stated
    std::string unit;          // as stated (folded, may be empty)
    Dimension dim = Dimension::Unknown;
    double siValue = 0.0;      // percent->0..1, angle->rad, length->m,
                               // time->s, others in their base unit
    std::string siUnit;
    bool outOfRange = false;   // e.g. 150%, DMX 300, -5 metri
    bool ambiguousUnit = false;  // bare number: percent? DMX?
    bool convertible = false;  // percent<->DMX vs the expected dim
    bool mismatch = false;     // dim != expected (and not convertible)
    std::string text;          // matched span (folded)
};
struct UnitReport {
    std::vector<Quantity> items;
    bool needsUnitClarification = false;  // ambiguous or mismatched
    bool anyOutOfRange = false;
    bool anyMismatch = false;
};
// expected: dimension the target slot wants (e.g. Percent for a
// dimmer slot); quantities of another dimension are mismatches,
// except percent<->DMX which is convertible but still reported.
UnitReport analyzeQuantities(
    const std::string& text,
    std::optional<Dimension> expected = std::nullopt);
double percentToDmx(double percent);  // 0..100 -> 0..255, rounded
double dmxToPercent(double dmx);      // 0..255 -> 0..100
// Convert a quantity to a target dimension where a defined
// conversion exists (percent<->DMX, identity); nullopt otherwise.
std::optional<double> convertQuantity(const Quantity& q, Dimension target);

// ---------------------------------------------------------- coordination
enum class CoordKind {
    None, And, Or, ExclusiveOr, BothAnd, NeitherNor, ButNot,
    Except, Instead
};
struct CoordReport {
    CoordKind kind = CoordKind::None;
    std::vector<std::string> items;     // coordinated items (folded)
    std::vector<std::string> excluded;  // tranne / ma non / invece di
    bool exclusive = false;      // exactly one of the items
    bool ambiguousOr = false;    // plain "o/or": inclusive or not?
    bool negated = false;        // ne'...ne' / neither...nor
    bool needsClarification = false;  // ambiguous or at high stakes
};
// stakes 0..1: an ambiguous plain-or only forces clarification
// when acting on both readings would matter (stakes >= 0.5).
CoordReport analyzeCoordination(const std::string& text,
                                double stakes = 0.0);

// ---------------------------------------------------------- scalar delta
enum class DeltaKind {
    None, Relative, AbsoluteTarget, Multiplicative, AdditivePoints,
    ToZero, ToFull, Vague
};
struct DeltaReport {
    DeltaKind kind = DeltaKind::None;
    int direction = 0;  // +1 increase, -1 decrease, 0 target/toggle
    std::optional<double> amountPercent;  // stated amount (del 10%)
    std::optional<double> targetPercent;  // stated target (al 50%)
    std::optional<double> factor;         // raddoppia 2, dimezza 0.5
    // "del 10%": 10% of the current value, or 10 percentage
    // points? True unless "punti percentuali" disambiguates.
    bool ambiguousBasis = false;
    bool needsCurrentValue = false;  // relative/multiplicative/vague
    bool vague = false;              // un po' / a bit: no amount
    // Computed when the caller supplies the current value.
    std::optional<double> resultingIfRelative;  // % of current
    std::optional<double> resultingIfPoints;    // percentage points
    std::optional<double> resulting;            // unambiguous kinds
    bool saturates = false;  // a reading hits the 0/100 rail
};
DeltaReport analyzeDelta(const std::string& text,
                         std::optional<double> currentPercent = std::nullopt);

// ----------------------------------------------------- epistemic modality
enum class Certainty { Unknown, Certain, Probable, Possible, Doubtful };
struct ModalityReport {
    Certainty level = Certainty::Unknown;
    double certainty = 0.5;  // calibrated 0..1; 0.5 = no marker
    bool hedged = false;     // forse / credo / secondo me / maybe
    bool booster = false;    // certamente / sicuramente / definitely
    bool negatedCertainty = false;  // non sono sicuro / not sure
    bool conflicting = false;       // certamente... forse
    bool isQuestion = false;        // "sei sicuro?" asserts nothing
    bool requiresConfirmation = false;  // low certainty, high stakes
    std::vector<std::string> markers;
};
// stakes 0..1: certainty below 0.7 at stakes >= 0.7 requires
// confirmation before the utterance may drive an action.
ModalityReport analyzeModality(const std::string& text,
                               double stakes = 0.0);

}  // namespace lumen::converse12
