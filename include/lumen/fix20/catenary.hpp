#pragma once
// LUMEN fixture depth-20: hanging-cable catenary planning
// (lumen::fix20). fix9 planned electrical distribution (voltage drop
// along a run), fix14 the DMX daisy-chain topology, fix19 the swing
// and deflection of suspended fixtures/spans; none plans the shape
// of the cable itself between two equal-height supports: how much
// cable a declared sag needs, what tension that sag implies, and
// whether the lowest point clears a declared height. This does.
//
// Exact uniform-catenary arithmetic (y = a*cosh(x/a)) from entered
// span and sag, solved numerically; no parabolic shortcut is passed
// off as exact (the parabolic series is offered separately, labelled
// an approximation with a declared domain). Equal-height supports,
// uniform linear mass, static, inextensible cable: wind, ice, point
// loads (a connector mid-span), elastic stretch, unequal supports
// and dynamic snatch are not modelled. Sag 0 is refused, not
// extrapolated: a perfectly taut cable needs unbounded tension in
// this model. Declared planning domain sag <= 2*span. No cable
// rating, clearance or linear mass is built in: caller-declared,
// and unknown linear mass leaves tension unknown, never assumed.
//
// Demo mode only: lengths, tensions and verdicts are data; nothing
// hangs, tensions or powers a fixture or enables physical output.
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fix20 {

inline constexpr const char* kCatenaryDisclaimer =
    "PLANNING ESTIMATE ONLY - exact uniform-catenary arithmetic from "
    "entered span/sag/linear mass (equal supports, static, "
    "inextensible); NOT a rigging design and not a claim that a real "
    "cable run clears or is safe. Verify with a qualified rigger.";

struct CatenaryIssue {
    std::string code;
    std::string detail;
};

// One cable run as entered. linearMassKgPerM absent = unknown:
// geometry still known, every tension figure stays unknown.
struct CatenaryCase {
    double spanM = 0.0;  // > 0, support to support, equal heights
    double sagM = 0.0;   // > 0 and <= 2*spanM, drop at mid-span
    std::optional<double> linearMassKgPerM; // > 0 if present
    double gravityMps2 = 9.80665;           // > 0
};
[[nodiscard]] std::vector<CatenaryIssue> validateCatenaryCase(const CatenaryCase& c);
[[nodiscard]] bool isValidCatenaryCase(const CatenaryCase& c);

// Catenary parameter a (m): horizontal tension / weight per length.
[[nodiscard]] std::optional<double> catenaryParameterM(const CatenaryCase& c);
// Cable length support to support, 2*a*sinh(span/(2a)), m. Always
// strictly greater than the span for a real sag.
[[nodiscard]] std::optional<double> cableLengthM(const CatenaryCase& c);
// Extra cable beyond the straight span, m and percent of span.
[[nodiscard]] std::optional<double> extraLengthM(const CatenaryCase& c);
[[nodiscard]] std::optional<double> extraLengthPercent(const CatenaryCase& c);
// Angle the cable makes with horizontal at the supports, degrees,
// in (0, 90): steepens toward vertical as sag grows.
[[nodiscard]] std::optional<double> supportAngleDeg(const CatenaryCase& c);
// Tensions, N. Nullopt when linear mass is unknown (never assumed).
// Horizontal tension lambda*g*a (constant along the cable); maximum
// at the supports, lambda*g*(a+sag).
[[nodiscard]] std::optional<double> horizontalTensionN(const CatenaryCase& c);
[[nodiscard]] std::optional<double> maxTensionN(const CatenaryCase& c);
// Lowest-point height above a datum given support height, and the
// signed margin over a declared minimum clearance (negative = the
// cable dips below it). Heights >= 0.
[[nodiscard]] std::optional<double> lowestPointHeightM(const CatenaryCase& c,
                                                       double supportHeightM);
[[nodiscard]] std::optional<double> clearanceMarginM(const CatenaryCase& c,
                                                     double supportHeightM,
                                                     double minClearanceM);
// Inverse: support height that puts the lowest point exactly at a
// declared clearance, minClearance + sag, m.
[[nodiscard]] std::optional<double> supportHeightForClearanceM(const CatenaryCase& c,
                                                               double minClearanceM);

// Inverse: sag a given cable length produces over a span, m.
// Length <= span is nullopt (impossible, or the refused taut case);
// a length whose sag would leave the declared domain is nullopt.
[[nodiscard]] std::optional<double> sagForLengthM(double spanM, double cableLengthM);
// Inverse: sag from a declared horizontal tension and known linear
// mass, a*(cosh(span/(2a))-1) with a = H/(lambda*g). Nullopt when
// linear mass unknown or the sag leaves the declared domain.
[[nodiscard]] std::optional<double> sagForHorizontalTensionM(const CatenaryCase& c,
                                                             double horizontalTensionN);

// Declared approximation, NOT the exact length: parabolic series
// span*(1 + 8/3 r^2 - 32/5 r^4), r = sag/span, offered only for
// r <= 0.25; beyond that nullopt rather than a diverging series.
// parabolicLengthErrorM is approx - exact (signed, m).
[[nodiscard]] std::optional<double> parabolicLengthApproxM(const CatenaryCase& c);
[[nodiscard]] std::optional<double> parabolicLengthErrorM(const CatenaryCase& c);

// ---------------------------------------------------------------- fleet
struct CatenaryEntry {
    std::string name;
    std::optional<CatenaryCase> cable;       // unknown if absent
    std::optional<double> supportHeightM;    // unknown if absent, >= 0
    std::optional<double> minClearanceM;     // unknown if absent, >= 0
};
enum class CatenaryVerdict { MeetsClearance, BelowClearance, Unknown, Invalid };
[[nodiscard]] const char* toString(CatenaryVerdict v);

struct CatenaryFleetReport {
    CatenaryVerdict verdict = CatenaryVerdict::Unknown;
    std::size_t knownCount = 0; // entries with case + both heights
    std::vector<std::string> unknownNames;
    std::vector<std::string> belowNames; // margin < 0 (touching passes)
    std::string worstName;               // smallest margin among known
    std::optional<double> worstMarginM;
    std::vector<CatenaryIssue> issues;
    std::string disclaimer = kCatenaryDisclaimer;
};
// Precedence Invalid > BelowClearance > Unknown > MeetsClearance: a
// known dip below clearance is never masked by an unknown neighbour,
// an unknown never lets the fleet pass, empty fleet is Unknown. A
// present-but-invalid field is Invalid even if a partner is absent.
// Boundary: lowest point exactly at the clearance passes.
[[nodiscard]] CatenaryFleetReport catenaryFleetReport(
    const std::vector<CatenaryEntry>& entries);

} // namespace lumen::fix20
